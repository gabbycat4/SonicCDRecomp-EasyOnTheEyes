#include "eote_pictures.h"
#include "eote_layers.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>

enum { M=EOTE_LAYER_MARGIN, STRIDE=EOTE_LAYER_STRIDE, ROWS=EOTE_LAYER_ROWS };
enum { FAR_LOW, NEAR_LOW, FAR_HIGH, NEAR_HIGH, PIECES, TEXTURES };
static int on=1,fixed;
static SDL_Texture *texture[TEXTURES];
static SDL_Texture *soft[3];static int soft_w,soft_h,soft_bad,still,still_fixed;
static uint64_t uploaded;                /* version of the layers in the textures */

void eote_pictures_start(void)
{
    const char *e=getenv("EOTE_SMOOTH");
    if(e&&*e){on=*e!='0';fixed=1;}
    e=getenv("EOTE_STILL");if(e&&*e){eote_pictures_still(atoi(e));still_fixed=1;}
}
void eote_pictures_enable(int value){if(!fixed)on=value!=0;}
int eote_pictures_enabled(void){return on;}

void eote_pictures_still(int percent){if(!still_fixed)still=percent<0?0:percent>100?100:percent;}
int eote_pictures_still_percent(void){return still;}

/* The method of Ninja Gaiden 1 (cyc_sdl.c): no shader, the card's linear filter.
 * Half a pixel up and left is the mean of 2 x 2, half a pixel back again makes
 * 1-2-1 both ways. soft[0] the picture, [1] the first mean, [2] the second. */
static void soft_reset(void)
{
    for(int i=0;i<3;++i){if(soft[i])SDL_DestroyTexture(soft[i]);soft[i]=NULL;}
    soft_w=soft_h=0;
}
static int soft_ready(SDL_Renderer *r,int w,int h)
{
    if(soft_bad||w<=0||h<=0)return 0;
    if(soft[0]&&soft_w==w&&soft_h==h)return 1;
    soft_reset();
    for(int i=0;i<3;++i) {
        if(!SDL_RenderTargetSupported(r)||!(soft[i]=SDL_CreateTexture(r,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_TARGET,w,h))) {
            fprintf(stderr,"[SMOOTH] still softening is not possible: %s\n",SDL_GetError());
            soft_reset();soft_bad=1;return 0;
        }
        SDL_SetTextureScaleMode(soft[i],SDL_ScaleModeLinear);
        SDL_SetTextureBlendMode(soft[i],i==2?SDL_BLENDMODE_BLEND:SDL_BLENDMODE_NONE);
    }
    soft_w=w;soft_h=h;return 1;
}
static void soft_finish(SDL_Renderer *r,float amount)
{
    SDL_Rect whole={0,0,soft_w,soft_h};
    SDL_FRect up={-0.5f,-0.5f,(float)soft_w,(float)soft_h},down={0.5f,0.5f,(float)soft_w,(float)soft_h};
    SDL_SetRenderTarget(r,soft[1]);
    SDL_RenderCopy(r,soft[0],NULL,&whole);SDL_RenderCopyF(r,soft[0],NULL,&up);
    SDL_SetRenderTarget(r,soft[2]);
    SDL_RenderCopy(r,soft[1],NULL,&whole);SDL_RenderCopyF(r,soft[1],NULL,&down);
    SDL_SetRenderTarget(r,NULL);
    SDL_RenderSetLogicalSize(r,0,0);
    SDL_RenderCopy(r,soft[0],NULL,&whole);
    SDL_SetTextureAlphaMod(soft[2],(Uint8)(amount*255.0f+0.5f));
    SDL_RenderCopy(r,soft[2],NULL,&whole);
    SDL_SetTextureAlphaMod(soft[2],255);
}
static void reset(void)
{
    soft_reset();
    for(int i=0;i<TEXTURES;++i){if(texture[i])SDL_DestroyTexture(texture[i]);texture[i]=NULL;}
    uploaded=0;
}
static int upload(SDL_Renderer *r,const EoteLayers *l)
{
    if(uploaded==l->version)return 1;
    const uint32_t *pixels[TEXTURES]={l->background[0],l->foreground[0],l->background[1],l->foreground[1],l->atlas};
    for(int i=0;i<TEXTURES;++i) {
        int w=i==PIECES?EOTE_ATLAS:STRIDE,h=i==PIECES?EOTE_ATLAS:ROWS;
        if(!texture[i]) {
            texture[i]=SDL_CreateTexture(r,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,w,h);
            if(!texture[i]){fprintf(stderr,"[SMOOTH] texture: %s\n",SDL_GetError());return 0;}
            SDL_SetTextureBlendMode(texture[i],SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(texture[i],SDL_ScaleModeNearest);
        }
        SDL_Rect part={0,0,i==PIECES?w:(int)l->width+2*M,h};
        if(i==PIECES)part.h=(l->sprite_count+EOTE_CELLS_A_ROW-1)/EOTE_CELLS_A_ROW*EOTE_CELL;
        if(part.h&&SDL_UpdateTexture(texture[i],&part,pixels[i],w*(int)sizeof(uint32_t))!=0)return 0;
    }
    uploaded=l->version;return 1;
}
/* A plane in strips: neighbouring rows with the same step go together. */
static int far_plane(SDL_Renderer *r,SDL_Texture *t,const EoteLayers *l,float back)
{
    float y=(float)-M+(float)l->bdy*back;
    for(int from=0;from<ROWS;) {
        int to=from+1;while(to<ROWS&&l->row_dx[to]==l->row_dx[from])++to;
        SDL_Rect src={0,from,(int)l->width+2*M,to-from};
        SDL_FRect dst={(float)-M+(float)l->row_dx[from]*back,y+(float)from,(float)src.w,(float)src.h};
        if(SDL_RenderCopyF(r,t,&src,&dst)!=0)return 0;
        from=to;
    }
    return 1;
}
static int near_plane(SDL_Renderer *r,SDL_Texture *t,const EoteLayers *l,float back)
{
    SDL_Rect src={0,0,(int)l->width+2*M,ROWS};
    SDL_FRect dst={(float)-M+(float)l->dx*back,(float)-M+(float)l->dy*back,(float)src.w,(float)src.h};
    return SDL_RenderCopyF(r,t,&src,&dst)==0;
}
enum { ALL, WITHOUT_SCORE, ONLY_SCORE };
static int pieces(SDL_Renderer *r,const EoteLayers *l,int high,float back,int which)
{
    for(int k=l->sprite_count-1;k>=0;--k) {
        const EoteSprite *s=&l->sprite[k];if(s->high!=high||(which!=ALL&&(which==ONLY_SCORE)!=(s->hud!=0)))continue;
        SDL_Rect src={k%EOTE_CELLS_A_ROW*EOTE_CELL,k/EOTE_CELLS_A_ROW*EOTE_CELL,s->w,s->h};
        SDL_FRect dst={(float)s->x-(float)s->dx*back,(float)s->y-(float)s->dy*back,(float)s->w,(float)s->h};
        if(SDL_RenderCopyF(r,texture[PIECES],&src,&dst)!=0)return 0;
    }
    return 1;
}
static int draw(SDL_Renderer *r,double phase,int width,int height)
{
    const EoteLayers *l=eote_layers_shown();
    if(!on||!l||(int)l->width!=width||height!=EOTE_LAYER_LINES||!upload(r,l))return 0;
    float back=(float)(1.0-phase);
    float amount=(l->still_before+(l->still-l->still_before)*(float)phase)*(float)still/100.0f;
    int out_w=0,out_h=0,softening=0;
    if(amount>0.004f&&SDL_GetRendererOutputSize(r,&out_w,&out_h)==0&&soft_ready(r,out_w,out_h))
        softening=SDL_SetRenderTarget(r,soft[0])==0;
    SDL_RenderSetLogicalSize(r,width,height);
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r,0,0,0,255);
    if(SDL_RenderClear(r)!=0)return 0;
    SDL_Rect view={0,0,width,height};SDL_RenderSetClipRect(r,&view);
    for(int from=0;from<height;) {
        int to=from+1;while(to<height&&l->backdrop[to]==l->backdrop[from])++to;
        uint32_t c=l->backdrop[from];SDL_Rect line={0,from,width,to-from};
        SDL_SetRenderDrawColor(r,(Uint8)(c>>16),(Uint8)(c>>8),(Uint8)c,255);
        SDL_RenderFillRect(r,&line);from=to;
    }
    int ok=far_plane(r,texture[FAR_LOW],l,back)&&near_plane(r,texture[NEAR_LOW],l,back)&&pieces(r,l,0,back,ALL)&&
        far_plane(r,texture[FAR_HIGH],l,back)&&near_plane(r,texture[NEAR_HIGH],l,back)&&pieces(r,l,1,back,softening?WITHOUT_SCORE:ALL);
    SDL_RenderSetClipRect(r,NULL);SDL_SetRenderDrawColor(r,0,0,0,255);
    if(softening) {
        soft_finish(r,amount);           /* the window is the target again */
        SDL_RenderSetLogicalSize(r,width,height);
        ok=ok&&pieces(r,l,1,back,ONLY_SCORE); /* the score never moves: always sharp */
    }
    return ok;
}
const SegaCDAppPictures eote_pictures={eote_pictures_enabled,eote_layers_enable,eote_layers_publish,draw,reset};
