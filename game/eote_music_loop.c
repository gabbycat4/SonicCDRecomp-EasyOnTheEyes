/* Smooth music loop ("Easy on the Eyes" fork).
 *
 * The zone songs are CD tracks that the game plays with MSCPLAYR (repeat).
 * Every recording fades out, then the drive seeks back to its start: two to
 * three quiet seconds in the middle of play. Here a song never reaches its
 * fade. At a chosen place it crosses over, in 107 ms, into an earlier place
 * of the same song where the music is the same, and goes on from there.
 *
 * Nothing is added to the disc or the program. Only the sectors the drive
 * delivers around that place are mixed, and then the drive's own position
 * moves back, so the BIOS and the game see a track that simply goes on. The
 * drive's position is the whole state: pause, fades, seeks and a restored
 * machine work as before. Other tracks (jingles, films) are never touched.
 */
#include "eote_music_loop.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BLEND=8, SAMPLES=588, RAW=2352, DRIVE_PLAY=1 };
/* Sectors (1/75 s) from the start of the song: the cross-over begins at
 * `from`; the music `back` sectors earlier is the same. `same_wave` marks a
 * repeat that is identical sample for sample (plain instead of equal-power
 * cross-over). Found by measurement, confirmed by ear. */
static const struct { uint8_t track; int32_t from,back; uint8_t same_wave; } places[]={
    { 3, 7756, 4683,1},
    { 4, 5219, 3512,0},
    { 5, 5864, 3512,0},
    { 6, 6985, 4535,0},
    { 7, 5564, 3547,0},
    { 8, 5538, 3229,0},
    { 9, 8093, 2118,0},
    {10, 5483, 3692,0},
    {11, 5403, 3600,0},
    {12, 4893, 3600,0},
    {13, 5281, 3600,0},
    {14, 4351, 3600,0},
    {15, 6413, 5143,0},
    {16, 3545, 2182,0},
    {17, 5581, 2974,0},
    {18, 7927, 6306,0},
    {19, 5032, 2805,0},
    {20, 3922, 2000,0},
    {21, 5892, 1800,0},
    {22, 4574, 1636,0},
    {23, 4540, 1560,0},
    {24, 5048, 1894,0},
    {25, 4998, 1894,0},
};
enum { COUNT=sizeof places/sizeof *places };
static SegaCDMachine *owner;
static SegaCDReadSector original;
static int32_t first[COUNT];           /* disc position of each cross-over */
static uint8_t (*incoming)[BLEND][RAW];/* the earlier place, read in advance */
static float gain[2][BLEND*SAMPLES][2];
static int enabled;

static int16_t sample(const uint8_t *p){return (int16_t)(p[0]|(unsigned)p[1]<<8);}
static void mix(uint8_t *out,const uint8_t *in,const float (*g)[2])
{
    for(unsigned n=0;n<SAMPLES;++n)for(unsigned side=0;side<2;++side) {
        uint8_t *p=out+n*4u+side*2u;
        float v=sample(p)*g[n][0]+sample(in+n*4u+side*2u)*g[n][1];
        int s=v>32767.f?32767:v<-32768.f?-32768:(int)lrintf(v);
        p[0]=(uint8_t)s;p[1]=(uint8_t)((unsigned)s>>8);
    }
}
static int read_sector(void *media,int32_t lba,uint8_t raw[RAW])
{
    if(!original(media,lba,raw))return 0;
    SegaCDDrive *d=&owner->devices.drive;
    if(!enabled || d->status!=DRIVE_PLAY || d->lba!=lba)return 1;
    for(unsigned i=0;i<COUNT;++i) {
        if(lba<first[i] || lba>=first[i]+BLEND)continue;
        unsigned at=(unsigned)(lba-first[i]);
        mix(raw,incoming[i][at],(const float (*)[2])gain[places[i].same_wave]+at*SAMPLES);
        if(at==BLEND-1) {
            /* The drive adds one after this delivery. */
            d->lba=lba-places[i].back;
            printf("Music loop: track %u, %d sectors back, frame %llu\n",places[i].track,
                   (int)places[i].back,(unsigned long long)owner->frames);
        }
        break;
    }
    return 1;
}
void eote_music_loop_enable(int on){enabled=on&&original;}
int eote_music_loop_enabled(void){return enabled;}
void eote_music_loop_install(SegaCDMachine *machine,const SegaCDImage *image)
{
    SegaCDIO *io=&machine->coordinator.io;
    enabled=0;original=NULL;owner=machine;
    if(!image || !io->read_sector)return;
    const SegaCDTOC *toc=segacd_image_toc(image);
    if(!toc)return;
    free(incoming);incoming=malloc(COUNT*sizeof *incoming);
    if(!incoming)return;
    for(unsigned i=0;i<COUNT;++i) {
        if(places[i].track>toc->count)return;
        const SegaCDTrack *t=&toc->track[places[i].track-1u];
        first[i]=t->start+places[i].from;
        if(t->data || places[i].from<places[i].back || first[i]+BLEND>t->end)return;
        for(unsigned n=0;n<BLEND;++n)
            if(!io->read_sector(io->media_user,first[i]-places[i].back+(int32_t)n,incoming[i][n]))return;
    }
    for(unsigned n=0;n<BLEND*SAMPLES;++n) {
        float in=((float)n+.5f)/(float)(BLEND*SAMPLES);
        gain[0][n][0]=sqrtf(1.f-in);gain[0][n][1]=sqrtf(in);
        gain[1][n][0]=1.f-in;gain[1][n][1]=in;
    }
    /* The media handle and its prefetch owner stay the engine's. */
    original=io->read_sector;io->read_sector=read_sector;
    const char *choice=getenv("EOTE_MUSIC_LOOP");
    enabled=!choice || strcmp(choice,"0")!=0;
    printf("Music loop: %s, %u songs\n",enabled?"smooth":"original",(unsigned)COUNT);
}
