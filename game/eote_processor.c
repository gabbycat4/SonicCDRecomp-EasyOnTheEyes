#include "eote_processor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint8_t g_ram[0x10000];
enum { LEVEL_FRAMES=0x1504, LIST=120 };
static unsigned factor=4; /* twice: 62 of 7,503 lost, four times: 8 of 8,311, under title cards */
static struct { unsigned long long frame;unsigned still,zone,act,time,x,y,plc; } list[LIST];static unsigned listed;
static int fast=1,fixed;
static size_t level_code;                /* where the level program was recognised */
static unsigned last,still;static int in_level,known;
static unsigned long long lost[2],steps[2],in_a_row;

void eote_processor_start(void)
{
    const char *e=getenv("EOTE_PROCESSOR");
    if(e&&*e){fast=strcmp(e,"original")!=0;fixed=1;if(e[0]>='2'&&e[0]<='8')factor=(unsigned)(e[0]-'0');}
}
void eote_processor_fast(int on){if(!fixed)fast=on!=0;}
int eote_processor_is_fast(void){return fast;}

/* The object spawner's first words: in the 70 level programs, nowhere else. */
static int is_level(const uint8_t *word)
{
    static const uint8_t code[]={0x70,0x00,0x10,0x38,0xF7,0x6C,0x30,0x3B};
    if(level_code&&!memcmp(word+level_code,code,sizeof code))return 1;
    level_code=0;
    for(size_t i=0x200;i<0x10000;i+=2)
        if(word[i]==0x70&&!memcmp(word+i,code,sizeof code)){level_code=i;return 1;}
    return 0;
}
static unsigned word(unsigned a){return (unsigned)g_ram[a]<<8|g_ram[a+1];}
static void count_steps(const SegaCDMachine *m)
{
    in_level=is_level(m->devices.word);
    /* The level's own frame counter stands still when the game was not ready
     * in time. Longer rests are a pause, a title card, a loading level. */
    unsigned now=((unsigned)g_ram[LEVEL_FRAMES]<<8)|g_ram[LEVEL_FRAMES+1];
    if(!in_level){known=0;return;}
    if(!known){known=1;last=now;still=1000;return;}
    if(now==last){++still;return;}
    if(((now-last)&0xffffu)==1) {
        ++steps[fast];
        if(still&&still<=4){
            if(listed<LIST) {
                list[listed].frame=m->frames;list[listed].still=still;list[listed].zone=g_ram[0x1506];list[listed].act=g_ram[0x1507];
                list[listed].time=g_ram[0x152e];list[listed].x=word(0xF700);list[listed].y=word(0xF704);
                list[listed++].plc=word(0xF680)!=0||word(0xF682)!=0;
            }
            lost[fast]+=still;if(still>in_a_row)in_a_row=still;}
    }
    last=now;still=0;
}
void eote_processor_between_frames(SegaCDMachine *m)
{
    count_steps(m);
    /* Only while a level really runs: a special stage can leave the level's
     * program in its place, and its own speed must stay as it is. */
    segacd_coordinator_main_speed(fast&&in_level&&known&&still<=120?factor:1);
}
void eote_processor_report(void)
{
    static const char *const name[]={"original","fast"};
    for(int i=0;i<2;++i)if(steps[i])
        printf("[PROCESSOR] %s: %llu steps in levels, %llu pictures lost (%.2f %%)\n",name[i],steps[i],lost[i],
            100.0*(double)lost[i]/(double)(steps[i]+lost[i]));
    if(listed)printf("[PROCESSOR] lost at frame:pictures zone.act.time camera (art loading):");
    for(unsigned i=0;i<listed;++i)printf(" %llu:%u %u.%u.%u %u,%u%s",list[i].frame,list[i].still,list[i].zone,list[i].act,list[i].time,list[i].x,list[i].y,list[i].plc?" L":"");
    if(listed)puts("");
    if(in_a_row)printf("[PROCESSOR] most lost in a row: %llu\n",in_a_row);
}
