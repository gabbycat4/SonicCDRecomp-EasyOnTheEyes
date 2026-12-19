#include "eote_layers.h"
#include "eote_soften.h"
#include "sonic_cd_view.h"
#include "genesis_dac.h"
#include "genesis_tile_row.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define M EOTE_LAYER_MARGIN
#define STRIDE EOTE_LAYER_STRIDE
enum { MOST_STEP=32, MOST_PATCHED=256, LINES=EOTE_LAYER_LINES, ROWS=EOTE_LAYER_ROWS, MAXW=EOTE_LAYER_MAX_WIDTH };
/* why a frame has no layers */
enum { NO_PICTURE, WIDTH, DISPLAY, MODE, SHADOW, VSCROLL, REGISTERS, LEVEL, ROWS_UNEVEN, DIFFERENT, REASONS };
static const char *const reason_name[REASONS]={"not a stage picture","too wide","display off","other mode",
    "shadow mode","vertical scroll changes on the way","registers change on the way",
    "level data","background rows not in order","NOT EQUAL"};

static EoteLayers bank[2];static int hidden;static int fresh,visible; /* fresh: a frame ended since publish */
static int enabled;static const uint32_t *palette[LINES];
static struct { int valid,id,mode,x,y; } object[128];static int objects_known;
static int patch[256],patch_count;static uint64_t versions;
static uint64_t quad_frames,quad_bad,quad_pixels,quad_most,too_many;
static FILE *csv;static int wanted=-1;
static GVDP first;                        /* registers, colours, scroll of line 0 */
static uint16_t line_cram[LINES][64];
static int vram_line,patched_pixels;static uint64_t patched;
static int16_t line_a[LINES],line_b[LINES];
static int changed_palette,changed_vscroll,changed_registers,lines;
static struct { int ok,x,y,by,wpx,hpx;unsigned width;int row_x[ROWS];
                uint32_t picture[LINES*MAXW];uint8_t sprite[LINES*MAXW]; } before;
static uint8_t sprite_line[LINES*MAXW];
static uint64_t frames,good,cuts,why[REASONS],moving,compared,unequal,jump_rows;
static double time_sum,time_max;

static double now_ms(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (double)t.tv_sec*1e3+(double)t.tv_nsec/1e6;}
static uint16_t be16(const uint8_t *p){return (uint16_t)((unsigned)p[0]<<8|p[1]);}
static int tiles(unsigned code){return code==1?64:code==3?128:32;}
static int wrapped(int d,int period){d%=period;if(d<0)d+=period;return d>=period/2?d-period:d;}
/* the world place nearest to `target` that the chip shows as `at` */
static int lift(int at,int target,int period)
{
    int d=target-at,n=d>=0?(d+period/2)/period:-((-d+period/2)/period);
    return at+n*period;
}
int eote_layers_checking(void)
{
    if(wanted<0) {
        const char *path=getenv("EOTE_LAYERS_CHECK");
        wanted=path&&*path;
        if(wanted&&(csv=fopen(path,"w"))!=NULL)
            fprintf(csv,"frame,ok,reason,cut,dx,dy,bdy,row_steps,jump_rows,differ,prev_compared,prev_unequal,ms,x0,y0,x1,y1,vram_line,colours_change\n");
    }
    return wanted;
}
int eote_layers_wanted(void){return eote_layers_checking()||enabled;}
void eote_layers_enable(int on){enabled=on!=0;if(!on)visible=0;}
void eote_layers_publish(void)
{
    visible=fresh&&bank[hidden].ok;
    if(fresh)hidden^=1;
    fresh=0;
}
const EoteLayers *eote_layers_shown(void){return visible?&bank[hidden^1]:NULL;}
void eote_layers_forget(void){before.ok=0;objects_known=0;}
void eote_layers_hide(void){visible=0;fresh=0;}
void eote_layers_line(unsigned line,const GVDP *v)
{
    if(line>=LINES)return;
    if(!line) {
        memcpy(first.cram,v->cram,sizeof first.cram);memcpy(first.reg,v->reg,sizeof first.reg);
        memcpy(first.vsram,v->vsram,4);vram_line=-1;memcpy(first.vram,v->vram,sizeof first.vram);changed_palette=changed_vscroll=changed_registers=lines=0;
    }
    unsigned mode=v->reg[11]&3u,row=mode==0?0:mode==2?line&~7u:line;
    const uint8_t *entry=v->vram+((((v->reg[13]&63u)<<10)+row*4u)&0xffffu);
    line_a[line]=(int16_t)be16(entry);line_b[line]=(int16_t)be16(entry+2);
    memcpy(line_cram[line],v->cram,sizeof line_cram[line]);
    if(vram_line<0&&memcmp(first.vram,v->vram,sizeof first.vram))vram_line=(int)line;
    changed_palette|=memcmp(first.cram,v->cram,sizeof first.cram)!=0;
    changed_vscroll|=memcmp(first.vsram,v->vsram,4)!=0;
    static const uint8_t picture_registers[]={1,2,3,4,5,7,11,12,13,16,17,18};
    for(unsigned i=0;i<sizeof picture_registers;++i)
        changed_registers|=first.reg[picture_registers[i]]!=v->reg[picture_registers[i]];
    ++lines;
}

/* One row of a plane: `count` pixels from world column x on. */
static int plane_row(const SegaCDWorldMap *world,const GVDP *v,SegaCDWorldPlane plane,
                     int x,int y,unsigned count,int wrap,const uint32_t *palette,uint32_t *low,uint32_t *high)
{
    for(unsigned at=0;at<count;) {
        int wx=wrap?(x+(int)at)&(wrap-1):x+(int)at;
        unsigned run=8u-((unsigned)wx&7u);if(run>count-at)run=count-at;
        uint16_t attr=0;SegaCDWorldResult r=SEGACD_WORLD_UNAVAILABLE;
        if(plane!=SEGACD_WORLD_FOREGROUND || (wx>=0 && wx<(int)world->plane_width[0]*256))
            r=segacd_world_pattern_at_native(world,plane,wx,y,&attr);
        /* beyond the picture: nothing. In it, the comparison finds it. */
        if(r!=SEGACD_WORLD_OK&&r!=SEGACD_WORLD_EMPTY)attr=0;
        memset(low+at,0,run*sizeof *low);memset(high+at,0,run*sizeof *high);
        if(r==SEGACD_WORLD_OK||r==SEGACD_WORLD_EMPTY) {
            GenesisTileRow t;gtile_row_begin(&t,v->vram,attr,wx,y);
            if(t.bits) {
                uint32_t *out=(attr&0x8000u?high:low)+at;
                for(unsigned i=0;i<run;++i){uint8_t p=gtile_row_pixel(&t);if(p)out[i]=palette[p];}
            }
        }
        at+=run;
    }
    return 1;
}

static int build(const SegaCDRender *r,const GVDP *v,EoteLayers *l,int *wpx_out,int *hpx_out,int *steps,int *jumps)
{
    const SegaCDWorldMap *world=r->world;
    int wpx=tiles(v->reg[16]&3u)*8,hpx=tiles((v->reg[16]>>4)&3u)*8;
    int camera_x=be16(world->main_ram+0x1926),camera_y=be16(world->main_ram+0x192a);
    int margin=((int)r->width-320)/2,left=(int)segacd_view_left_margin(r->width,(unsigned)camera_x);
    static uint32_t palettes[LINES][64];
    for(int y=0;y<LINES;++y) { /* the water line changes the colours */
        if(y&&!memcmp(line_cram[y],line_cram[y-1],sizeof line_cram[y])){palette[y]=palette[y-1];continue;}
        for(int i=0;i<64;++i)palettes[y][i]=genesis_dac_cram_to_argb(line_cram[y][i],0)|0xff000000u;
        palette[y]=palettes[y];
    }
    l->width=r->width;for(int y=0;y<LINES;++y)l->backdrop[y]=palette[y][v->reg[7]&63u];
    /* the foreground has one place for the whole screen; under water its
     * lines swing around it */
    l->x=camera_x-left;
    for(int y=0;y<LINES;++y)l->wave[M+y]=lift(-(line_a[y]&0x3ff)&(wpx-1),camera_x,wpx)-camera_x;
    for(int k=1;k<=M;++k){l->wave[M-k]=l->wave[M];l->wave[M+LINES-1+k]=l->wave[M+LINES-1];}
    l->y=lift((v->vsram[0]&0x3ff)&(hpx-1),camera_y,hpx);
    /* the background's rows: from the lines of the screen */
    int wrap[ROWS],known[ROWS];memset(known,0,sizeof known);
    for(int y=0;y<LINES;++y) {
        SegaCDWorldBackgroundBand band;
        if(segacd_world_background_band_at(world,y,&band)!=SEGACD_WORLD_OK)return LEVEL;
        int row=lift((y+(v->vsram[1]&0x3ff))&(hpx-1),band.camera_y+y,hpx);
        if(!y)l->by=row;else if(row!=l->by+y)return ROWS_UNEVEN;
        int at=-(line_b[y]&0x3ff)&(wpx-1);
        if(!band.static_x)at=lift(at,band.camera_x,wpx);
        l->row_x[M+y]=at-margin;wrap[M+y]=band.static_x?wpx:0;known[M+y]=1;
    }
    /* steps since the last frame */
    int can=before.ok&&before.width==l->width&&before.wpx==wpx&&before.hpx==hpx;
    l->dx=l->x-before.x;l->dy=wrapped(l->y-before.y,0x800); /* levels repeat every 2048 rows */
    l->bdy=wrapped(l->by-before.by,hpx);
    l->cut=!can||abs(l->dx)>M||abs(l->dy)>M||abs(l->bdy)>M;
    *jumps=0;*steps=0;
    if(l->cut)l->dx=l->dy=l->bdy=0;
    memset(l->row_dx,0,sizeof l->row_dx);
    if(!l->cut) {
        int good_row[ROWS];
        for(int i=0;i<ROWS;++i) {
            /* the same row in the last frame */
            int j=i+l->bdy;good_row[i]=0;
            if(!known[i]||j<M||j>=M+LINES)continue;
            int d=wrapped(l->row_x[i]-before.row_x[j],wpx);
            if(abs(d)>M){++*jumps;continue;}
            l->row_dx[i]=d;good_row[i]=1;
        }
        /* a row without a past moves with its nearest neighbour */
        for(int i=0;i<ROWS;++i)if(!good_row[i])
            for(int k=1;k<ROWS;++k) {
                if(i-k>=0&&good_row[i-k]){l->row_dx[i]=l->row_dx[i-k];break;}
                if(i+k<ROWS&&good_row[i+k]){l->row_dx[i]=l->row_dx[i+k];break;}
            }
        int seen[2*M+1];memset(seen,0,sizeof seen);
        for(int i=M;i<M+LINES;++i)if(!seen[l->row_dx[i]+M]){seen[l->row_dx[i]+M]=1;++*steps;}
    }
    /* rows above and below the picture: the last frame's place plus the step,
     * or the nearest row's when that frame did not show them either */
    for(int side=0;side<2;++side)for(int k=1;k<=M;++k) {
        int i=side?M+LINES-1+k:M-k,near=side?i-1:i+1,j=i+l->bdy;
        SegaCDWorldBackgroundBand band={0};
        int is_static=segacd_world_background_band_at(world,i-M,&band)==SEGACD_WORLD_OK&&band.static_x;
        wrap[i]=is_static?wpx:0;
        if(!l->cut&&j>=M&&j<M+LINES)l->row_x[i]=before.row_x[j]+l->row_dx[i];
        else l->row_x[i]=l->row_x[near];
        if(!wrap[i]&&band.camera_address)
            l->row_x[i]=lift(l->row_x[i]+margin,band.camera_x,wpx)-margin;
    }
    unsigned count=r->width+2*M;
    for(int i=0;i<ROWS;++i) {
        const uint32_t *colours=palette[i<M?0:i>=M+LINES?LINES-1:i-M];
        if(!plane_row(world,v,SEGACD_WORLD_FOREGROUND,l->x+l->wave[i]-M,l->y-M+i,count,0,colours,
                      l->foreground[0]+i*STRIDE,l->foreground[1]+i*STRIDE)||
           !plane_row(world,v,SEGACD_WORLD_BACKGROUND,l->row_x[i]-M,l->by-M+i,count,wrap[i],colours,
                      l->background[0]+i*STRIDE,l->background[1]+i*STRIDE))return LEVEL;
    }
    SegaCDRender own=*r;
    for(int y=0;y<LINES;++y) {
        own.sprite_line=sprite_line+y*MAXW;own.sprite_line_bytes=MAXW;
        segacd_render_sprites(&own,v,(unsigned)y,left);
        uint32_t *low=l->sprites[0]+y*MAXW,*high=l->sprites[1]+y*MAXW;
        for(unsigned x=0;x<r->width;++x) {
            uint8_t s=own.sprite_line[x];uint32_t c=s&0x40u?palette[y][s&63u]:0;
            low[x]=s&0x80u?0:c;high[x]=s&0x80u?c:0;
        }
    }
    *wpx_out=wpx;*hpx_out=hpx;
    return -1;
}
/* The sprites as pieces, after the picture was compared: the patched pixels of
 * l->sprites[1] belong to them too. */
static void build_sprites(const SegaCDRender *r,const GVDP *v,EoteLayers *l,const uint32_t *picture)
{
    static struct { int valid,id,mode,x,y; } now[128];
    int margin=((int)r->width-320)/2;
    int left_margin=(int)segacd_view_left_margin(r->width,be16(r->world->main_ram+0x1926));
    memset(now,0,sizeof now);l->sprite_count=0;
    for(size_t n=0;n<r->scene->piece_count;++n) {
        const SegaCDScenePiece *p=&r->scene->pieces[n];
        int w=(((p->size>>2)&3)+1)*8,h=((p->size&3)+1)*8;
        int side=p->world_relative?(p->camera_mode==1?left_margin:margin):p->hud_slot?0:margin;
        int x=p->x+side,y=p->y,ox=p->origin_x+side,oy=p->origin_y;
        unsigned slot=(p->object_ram_offset-0xD000u)/0x40u;
        if(slot>=128)continue;
        now[slot].valid=1;now[slot].id=p->object_id;now[slot].mode=p->camera_mode;now[slot].x=ox;now[slot].y=oy;
        /* The object's own step on the screen. A new one, or one that jumped,
         * goes with the ground it stands on; the score stays. */
        int dx=0,dy=0;
        if(!l->cut&&!p->hud_slot) {
            int same=objects_known&&object[slot].valid&&object[slot].id==p->object_id&&object[slot].mode==p->camera_mode;
            dx=ox-object[slot].x;dy=oy-object[slot].y;
            if(!same||abs(dx)>MOST_STEP||abs(dy)>MOST_STEP) {
                dx=p->camera_mode==1?-l->dx:0;dy=p->camera_mode==1?-l->dy:0;
            }
        }
        /* outside, also on the way */
        if(x-(dx<0?0:dx)>=(int)r->width||x+w-(dx<0?dx:0)<=0||y-(dy<0?0:dy)>=LINES||y+h-(dy<0?dy:0)<=0)continue;
        if(l->sprite_count==EOTE_SPRITES){++too_many;break;}
        int k=l->sprite_count++,high=(p->tile_attribute&0x8000u)!=0;
        l->sprite[k]=(EoteSprite){(int16_t)x,(int16_t)y,(int16_t)w,(int16_t)h,(int16_t)dx,(int16_t)dy,high,p->hud_slot};
        uint32_t *cell=l->atlas+(size_t)(k/EOTE_CELLS_A_ROW)*EOTE_CELL*EOTE_ATLAS+(k%EOTE_CELLS_A_ROW)*EOTE_CELL;
        for(int cy=0;cy<EOTE_CELL;++cy) {
            uint32_t *out=cell+(size_t)cy*EOTE_ATLAS;
            memset(out,0,EOTE_CELL*sizeof *out);
            if(cy>=h)continue;
            int line=y+cy,sy=p->tile_attribute&0x1000u?h-1-cy:cy;
            const uint32_t *colours=palette[line<0?0:line>=LINES?LINES-1:line]+((p->tile_attribute>>9)&0x30u);
            for(int cx=0;cx<w;++cx) {
                int sx=p->tile_attribute&0x0800u?w-1-cx:cx,column=x+cx;
                unsigned tile=((p->tile_attribute&0x7ffu)+(unsigned)(sx/8)*(unsigned)(h/8)+(unsigned)(sy/8))&0x7ffu;
                unsigned byte=v->vram[tile*32u+((unsigned)sy&7u)*4u+((unsigned)sx&7u)/2u],nib=sx&1?byte&15u:byte>>4;
                if(!nib)continue;
                /* The chip takes the front sprite first and looks at its
                 * priority after that: a low one in front hides a high one. */
                if(high&&line>=0&&line<LINES&&column>=0&&column<(int)r->width&&
                   (sprite_line[line*MAXW+column]&0xc0u)==0x40u)continue;
                out[cx]=colours[nib];
            }
        }
    }
    memcpy(object,now,sizeof object);objects_known=1;
    for(int n=0;n<patch_count;++n) {
        int px=patch[n]%MAXW,py=patch[n]/MAXW;
        for(int k=0;k<l->sprite_count;++k) {
            const EoteSprite *s=&l->sprite[k];
            if(!s->high||px<s->x||px>=s->x+s->w||py<s->y||py>=s->y+s->h)continue;
            l->atlas[((size_t)(k/EOTE_CELLS_A_ROW)*EOTE_CELL+(size_t)(py-s->y))*EOTE_ATLAS+(size_t)((k%EOTE_CELLS_A_ROW)*EOTE_CELL+px-s->x)]=
                picture[(size_t)py*r->width+(size_t)px]|0xff000000u;
            break;
        }
    }
}
/* ---- speed softening ------------------------------------------------------ */
static int soften_level;static double speed_x,speed_y;static float share[ROWS];static double soften_sum,soften_max;static uint64_t soften_frames;
void eote_layers_soften(int level){soften_level=level<0?0:level>4?4:level;}
int eote_layers_soften_level(void){return soften_level;}
/* The speed that is used follows the real one without jumps: from a spring or
 * into a wall it takes some frames, so nothing pops. */
static double follow(double now,int step)
{
    double to=abs(step);
    return to>now+1.0?now+1.0:to<now-0.5?now-0.5:to;
}
static double part_of(double v,double from,double to){v=(v-from)/(to-from);return v<0?0:v>1?1:v;}
static int odd(double length){return 2*(int)(length/2+0.5)+1;}
static void soften(EoteLayers *l)
{
    /* her verdict, 19 Dec: 85 % blur "awful", 50 % less strain but blurry. So a
     * fainter blur, and the same calm without blur: less contrast. From 2 pixels
     * a frame on, all of it from 7. Running is 6. */
    static const double most[]={0,32,64,45,70};int paler=soften_level>=3;
    /* Paler goes on from there: 65 and 80 % at 15, the speed shoes and free
     * falls (the camera's limit is 16). More blur would only be uglier. */
    static const double top[]={0,32,64,83,102};
    speed_x=l->cut?0:follow(speed_x,l->dx);speed_y=l->cut?0:follow(speed_y,l->dy);
    /* For still softening (eote_pictures.c): gone from 1.5 pixels a frame on,
     * never faster than in six frames. */
    static float still=1;
    double fastest=abs(l->dx)>abs(l->dy)?abs(l->dx):abs(l->dy),rest=1-part_of(fastest,0,1.5);
    l->still_before=still;
    still+=(float)(rest-still>1/6.0?1/6.0:rest-still<-1/6.0?-1/6.0:rest-still);
    l->still=still;
    double amount_x=most[soften_level]*part_of(speed_x,2,7)+(top[soften_level]-most[soften_level])*part_of(speed_x,7,15);
    double amount_y=most[soften_level]*part_of(speed_y,3,9)+(top[soften_level]-most[soften_level])*part_of(speed_y,9,15);
    for(int i=0;i<ROWS;++i)if(l->dx) { /* a background row's share of the ground's speed */
        float now=(float)abs(l->row_dx[i])/(float)abs(l->dx);if(now>1)now=1;
        share[i]+=(now-share[i])*0.1f;
    }
    if(!soften_level||(amount_x<1&&amount_y<1))return;
    double t=now_ms();int width=(int)l->width+2*M;
    if(paler) {
        int near_amount[ROWS],far_amount[ROWS];
        double amount=amount_x>amount_y?amount_x:amount_y,far_y=abs(l->bdy)<speed_y?abs(l->bdy):speed_y;
        for(int i=0;i<ROWS;++i) {
            double own=speed_x*share[i];if(far_y>own)own=far_y;
            near_amount[i]=(int)amount;far_amount[i]=(int)(amount*part_of(own,0.5,3));
        }
        eote_soften_contrast(l->foreground[0],l->foreground[1],STRIDE,width,ROWS,near_amount);
        eote_soften_contrast(l->background[0],l->background[1],STRIDE,width,ROWS,far_amount);
        amount_x=amount_y=0;
    }
    if(amount_x>=1)for(int i=0;i<ROWS;++i) {
        eote_soften_row(l->foreground[0]+i*STRIDE,l->foreground[1]+i*STRIDE,width,odd(speed_x),(int)amount_x);
        double own=speed_x*share[i];
        eote_soften_row(l->background[0]+i*STRIDE,l->background[1]+i*STRIDE,width,odd(own),
            (int)(amount_x*part_of(own,0.5,3)));
    }
    if(amount_y>=1) {
        eote_soften_columns(l->foreground[0],l->foreground[1],STRIDE,width,ROWS,odd(speed_y),(int)amount_y);
        double own=abs(l->bdy)<speed_y?abs(l->bdy):speed_y;
        eote_soften_columns(l->background[0],l->background[1],STRIDE,width,ROWS,odd(own),
            (int)(amount_y*part_of(own,0.5,3)));
    }
    t=now_ms()-t;soften_sum+=t;++soften_frames;if(t>soften_max)soften_max=t;
}
/* For the check: the picture at phase 1, put together from the pieces. */
static uint64_t compare_pieces(const EoteLayers *l,const uint32_t *picture)
{
    static uint32_t p[LINES*MAXW];uint64_t bad=0;
    for(int y=0;y<LINES;++y)for(unsigned x=0;x<l->width;++x) {
        uint32_t c=l->foreground[0][(M+y)*STRIDE+M+(int)x];
        if(!c)c=l->background[0][(M+y)*STRIDE+M+(int)x];
        p[y*MAXW+(int)x]=c?c:l->backdrop[y];
    }
    for(int high=0;high<2;++high) {
        if(high)for(int y=0;y<LINES;++y)for(unsigned x=0;x<l->width;++x) {
            uint32_t c=l->foreground[1][(M+y)*STRIDE+M+(int)x];
            if(!c)c=l->background[1][(M+y)*STRIDE+M+(int)x];
            if(c)p[y*MAXW+(int)x]=c;
        }
        for(int k=l->sprite_count-1;k>=0;--k) {
            const EoteSprite *s=&l->sprite[k];if(s->high!=high)continue;
            for(int cy=0;cy<s->h;++cy)for(int cx=0;cx<s->w;++cx) {
                int x=s->x+cx,y=s->y+cy;if(x<0||y<0||x>=(int)l->width||y>=LINES)continue;
                uint32_t c=l->atlas[((size_t)(k/EOTE_CELLS_A_ROW)*EOTE_CELL+(size_t)cy)*EOTE_ATLAS+(size_t)((k%EOTE_CELLS_A_ROW)*EOTE_CELL+cx)];
                if(c)p[y*MAXW+x]=c;
            }
        }
    }
    for(int y=0;y<LINES;++y)for(unsigned x=0;x<l->width;++x)
        bad+=((p[y*MAXW+(int)x]^picture[(size_t)y*l->width+x])&0xffffffu)!=0;
    return bad;
}
/* The picture at (x,y): back=0 this frame's, back=1 the last frame's places. */
static uint32_t pixel(const EoteLayers *l,int x,int y,int back)
{
    int f=(M+y-(back?l->dy:0))*STRIDE+M+x-(back?l->dx:0);
    int r=M+y-(back?l->bdy:0),b=r*STRIDE+M+x-(back?l->row_dx[r]:0),s=y*MAXW+x;
    uint32_t c;
    if((c=l->sprites[1][s])!=0||(c=l->foreground[1][f])!=0||(c=l->background[1][b])!=0||
       (c=l->sprites[0][s])!=0||(c=l->foreground[0][f])!=0||(c=l->background[0][b])!=0)return c;
    return l->backdrop[y];
}

void eote_layers_frame(const SegaCDRender *r,const GVDP *v,const uint32_t *picture,uint64_t frame)
{
    EoteLayers *l=&bank[hidden];int checking=eote_layers_checking();double t0=now_ms();
    l->version=++versions;patch_count=0;
    int x0=-1,y0=-1,x1=-1,y1=-1,reason=-1,wpx=0,hpx=0,steps=0,jumps=0;uint64_t differ=0,cmp=0,uneq=0;double ms=0;
    ++frames;l->ok=0;l->cut=1;l->dx=l->dy=l->bdy=0;
    if(!picture||!r||!r->scene||lines!=LINES)reason=NO_PICTURE;
    else if(r->width>MAXW)reason=WIDTH;
    else if(!(v->reg[1]&0x40u))reason=DISPLAY;
    else if(changed_registers)reason=REGISTERS;
    else if(v->reg[12]&8u)reason=SHADOW;
    else if(changed_vscroll)reason=VSCROLL;
    else {
        reason=build(r,v,l,&wpx,&hpx,&steps,&jumps);
    }
    if(reason<0) {
        for(int y=0;y<LINES;++y)for(unsigned x=0;x<r->width;++x) {
            uint32_t want=picture[(size_t)y*r->width+x];
            if(!((pixel(l,(int)x,y,0)^want)&0xffffffu))continue;
            if(!differ){x0=x1=(int)x;y0=y;}
            if((int)x<x0)x0=(int)x;
            if((int)x>x1)x1=(int)x;
            y1=y;++differ;
            /* A few pixels of a pattern that the game replaced while the
             * picture was being drawn: they go on top as they are. */
            if(differ<=MOST_PATCHED){l->sprites[1][y*MAXW+(int)x]=want|0xff000000u;patch[patch_count++]=y*MAXW+(int)x;}
        }
        if(differ>MOST_PATCHED)reason=DIFFERENT;
        else if(differ){++patched;patched_pixels=(int)differ>patched_pixels?(int)differ:patched_pixels;}
    }
    if(reason<0) {
        l->ok=1;++good;cuts+=l->cut;jump_rows+=(unsigned)jumps;
        build_sprites(r,v,l,picture);
        ms=now_ms()-t0;time_sum+=ms;if(ms>time_max)time_max=ms;
        if(checking) {
            uint64_t bad=compare_pieces(l,picture);
            ++quad_frames;quad_bad+=bad!=0;quad_pixels+=bad;if(bad>quad_most)quad_most=bad;
        }
        if(checking&&!l->cut&&(l->dx||l->dy||l->bdy||steps>1)) {
            /* moved back by their steps the planes must show the last picture */
            ++moving;
            for(int y=0;y<LINES;++y)for(unsigned x=0;x<r->width;++x) {
                size_t i=(size_t)y*MAXW+x;
                if((before.sprite[i]|sprite_line[i])&0x40u)continue;
                ++cmp;uneq+=((pixel(l,(int)x,y,1)^before.picture[i])&0xffffffu)!=0;
            }
            compared+=cmp;unequal+=uneq;
        }
        before.ok=1;before.x=l->x;before.y=l->y;before.by=l->by;before.wpx=wpx;before.hpx=hpx;before.width=r->width;
        memcpy(before.row_x,l->row_x,sizeof before.row_x);
        if(checking)memcpy(before.sprite,sprite_line,sizeof before.sprite);
        soften(l);
        if(checking)for(int y=0;y<LINES;++y)memcpy(before.picture+y*MAXW,picture+(size_t)y*r->width,r->width*sizeof *picture);
    } else {eote_layers_forget();++why[reason];}
    fresh=1;
    if(csv)fprintf(csv,"%llu,%d,%d,%d,%d,%d,%d,%d,%d,%llu,%llu,%llu,%.3f,%d,%d,%d,%d,%d,%d\n",(unsigned long long)frame,l->ok,reason,l->cut,
        l->dx,l->dy,l->bdy,steps,jumps,(unsigned long long)differ,(unsigned long long)cmp,(unsigned long long)uneq,ms,x0,y0,x1,y1,vram_line,changed_palette);
}
void eote_layers_report(void)
{
    if(!frames)return;
    if(soften_frames)printf("[SOFTEN] %llu frames, %.2f ms each, longest %.2f\n",(unsigned long long)soften_frames,soften_sum/(double)soften_frames,soften_max);
    printf("[LAYERS] frames %llu, exact layers %llu, cuts %llu\n",(unsigned long long)frames,
        (unsigned long long)good,(unsigned long long)cuts);
    for(int i=0;i<REASONS;++i)if(why[i])printf("[LAYERS]   without: %s %llu\n",reason_name[i],(unsigned long long)why[i]);
    printf("[LAYERS]   of the exact ones, a few pixels patched: %llu (most %d)\n",(unsigned long long)patched,patched_pixels);
    uint64_t built=good;
    if(quad_frames)printf("[LAYERS] put together from pieces: %llu frames, %llu not equal (%llu pixels, most %llu), too many sprites %llu\n",
        (unsigned long long)quad_frames,(unsigned long long)quad_bad,(unsigned long long)quad_pixels,(unsigned long long)quad_most,(unsigned long long)too_many);
    printf("[LAYERS] moved back one step: %llu frames, %.4f %% of the pixels differ from the last picture; background rows that jump %llu\n",
        (unsigned long long)moving,compared?100.0*(double)unequal/(double)compared:0.0,(unsigned long long)jump_rows);
    printf("[LAYERS] building: %.2f ms a frame, longest %.2f\n",built?time_sum/(double)built:0.0,time_max);
    if(csv){fclose(csv);csv=NULL;}
}
