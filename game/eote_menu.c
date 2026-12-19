#include "eote_menu.h"
#include "eote_slots.h"
#include "eote_layers.h"
#include "eote_pictures.h"
#include "eote_processor.h"
#include "eote_music_loop.h"
#include "eote_ramp.h"
#include "backup.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* A request waits here until the game is between two frames. */
static int request, request_slot;
enum { NONE, SAVE, LOAD };
static int slot=1;                     /* 1..9, then undo */
static char ini[4096];
static char names[EOTE_SLOTS][32];     /* what the slot row shows */
static const char *const slot_names[EOTE_SLOTS]={names[0],names[1],names[2],names[3],names[4],
    names[5],names[6],names[7],names[8],names[9]};
static const char *const loop_names[]={"Original","Smooth"};
static const char *const smooth_names[]={"60 a second","Display rate"};
static const char *const processor_names[]={"Original","Fast"};
static const char *const soften_names[]={"Off","Blur 25 %","Blur 50 %","Paler 35 %","Paler 55 %"};
static const char *const soften_keys[]={"Off","Blur25","Blur50","Paler35","Paler55"};
static const char *const still_names[]={"Off","30 %","40 %","50 %"};
static const int still_percent[]={0,30,40,50};
static const char *const ramp_names[]={"Original","Calm"};
static char note[160];
static Uint32 note_until;

static const RecompRuntimeUiItem items[]={
    {"eote.state_slot","Save states","State slot","undo: the game before the last load",
     RECOMP_RUNTIME_UI_CHOICE,1,EOTE_SLOTS,1,slot_names,EOTE_SLOTS,NULL},
    {"eote.save_state","Save states","Save state","F5 saves at once. In-game saves stay",
     RECOMP_RUNTIME_UI_ACTION,0,0,0,NULL,0,NULL},
    {"eote.load_state","Save states","Load state","Back to the state chosen above",
     RECOMP_RUNTIME_UI_ACTION,0,0,0,NULL,0,NULL},
    {"eote.smooth","Comfort","Smooth motion","Pictures in between, above 60 Hz",
     RECOMP_RUNTIME_UI_CHOICE,0,1,1,smooth_names,2,NULL},
    {"eote.soften","Comfort","Speed softening","Calmer ground when Sonic runs fast",
     RECOMP_RUNTIME_UI_CHOICE,0,4,1,soften_names,5,NULL},
    {"eote.still","Comfort","Still softening","Standing as soft as moving looks",
     RECOMP_RUNTIME_UI_CHOICE,0,3,1,still_names,4,NULL},
    {"eote.processor","Comfort","Processor","Fast: no lost pictures in busy levels",
     RECOMP_RUNTIME_UI_CHOICE,0,1,1,processor_names,2,NULL},
    {"eote.music_loop","Comfort","Music loop","Smooth: no fade or gap in zone songs",
     RECOMP_RUNTIME_UI_CHOICE,0,1,1,loop_names,2,NULL},
    {"eote.ramp","Comfort","Ramp background","Calm: no rush on the ramp, first level",
     RECOMP_RUNTIME_UI_CHOICE,0,1,1,ramp_names,2,NULL},
};
static int is(const char *key,const char *name){return key&&!strcmp(key,name);}

static void refresh_names(void)
{
    for(int n=1;n<=EOTE_SLOTS;++n) {
        char date[24]="empty";int64_t when=0;
        if(eote_slots_when(n,&when)) {
            time_t t=(time_t)when;struct tm local;
            if(!localtime_r(&t,&local)||!strftime(date,sizeof date,"%b %d %H:%M",&local))snprintf(date,sizeof date,"saved");
        }
        if(n==EOTE_SLOT_UNDO)snprintf(names[n-1],sizeof names[0],"undo  %s",date);
        else snprintf(names[n-1],sizeof names[0],"%d  %s",n,date);
    }
}
static void show(const char *text)
{
    snprintf(note,sizeof note,"%s",text);note_until=SDL_GetTicks()+2000u;
    printf("[SLOTS] %s\n",text);
}
static const char *notice(void)
{
    if(note[0]&&(Sint32)(SDL_GetTicks()-note_until)>=0)note[0]=0;
    return note[0]?note:NULL;
}

/* ---- the file: one "Key = Value" a line ---------------------------------- */
static void load_choices(void)
{
    FILE *f=ini[0]?fopen(ini,"r"):NULL;if(!f)return;
    char line[256],key[64],value[64];
    while(fgets(line,sizeof line,f)) {
        if(sscanf(line," %63[A-Za-z] = %63s",key,value)!=2)continue;
        if(!strcmp(key,"StateSlot")) {
            int n=!strcmp(value,"undo")?EOTE_SLOT_UNDO:atoi(value);
            if(n>=1&&n<=EOTE_SLOTS)slot=n;
        } else if(!strcmp(key,"MusicLoop")&&!getenv("EOTE_MUSIC_LOOP"))
            eote_music_loop_enable(strcmp(value,"Original")!=0);
        else if(!strcmp(key,"SmoothMotion"))eote_pictures_enable(strcmp(value,"Off")!=0);
        else if(!strcmp(key,"Processor"))eote_processor_fast(strcmp(value,"Original")!=0);
        else if(!strcmp(key,"StillSoftening"))eote_pictures_still(atoi(value));
        else if(!strcmp(key,"SpeedSoftening")) {
            for(int i=0;i<5;++i)if(!strcmp(value,soften_keys[i]))eote_layers_soften(i);
        } else if(!strcmp(key,"RampBackground"))eote_ramp_calm(strcmp(value,"Original")!=0);
    }
    fclose(f);
}
static void save_choices(void)
{
    char text[512],number[16];
    if(!ini[0])return;
    if(slot==EOTE_SLOT_UNDO)snprintf(number,sizeof number,"undo");else snprintf(number,sizeof number,"%d",slot);
    int n=snprintf(text,sizeof text,"# Easy on the Eyes: choices of the F1 menu\nStateSlot = %s\nMusicLoop = %s\nRampBackground = %s\nSmoothMotion = %s\nProcessor = %s\nSpeedSoftening = %s\nStillSoftening = %d\n",
        number,loop_names[eote_music_loop_enabled()?1:0],ramp_names[eote_ramp_is_calm()?1:0],eote_pictures_enabled()?"On":"Off",processor_names[eote_processor_is_fast()?1:0],
        soften_keys[eote_layers_soften_level()],eote_pictures_still_percent());
    if(n>0&&!segacd_atomic_file_store(ini,text,(size_t)n))show("Could not save the settings");
}

/* ---- the rows ------------------------------------------------------------ */
static int get(const char *key,int *value)
{
    if(is(key,"eote.state_slot"))*value=slot;
    else if(is(key,"eote.music_loop"))*value=eote_music_loop_enabled()?1:0;
    else if(is(key,"eote.smooth"))*value=eote_pictures_enabled()?1:0;
    else if(is(key,"eote.processor"))*value=eote_processor_is_fast()?1:0;
    else if(is(key,"eote.still")) {
        int p=eote_pictures_still_percent();*value=p<15?0:p<35?1:p<45?2:3;
    }
    else if(is(key,"eote.soften"))*value=eote_layers_soften_level();
    else if(is(key,"eote.ramp"))*value=eote_ramp_is_calm()?1:0;
    else return 0;
    return 1;
}
static int set(const char *key,int value)
{
    if(is(key,"eote.state_slot")&&value>=1&&value<=EOTE_SLOTS)slot=value;
    else if(is(key,"eote.music_loop")&&(value==0||value==1))eote_music_loop_enable(value);
    else if(is(key,"eote.smooth")&&(value==0||value==1))eote_pictures_enable(value);
    else if(is(key,"eote.processor")&&(value==0||value==1))eote_processor_fast(value);
    else if(is(key,"eote.still")&&value>=0&&value<=3)eote_pictures_still(still_percent[value]);
    else if(is(key,"eote.soften")&&value>=0&&value<=4)eote_layers_soften(value);
    else if(is(key,"eote.ramp")&&(value==0||value==1))eote_ramp_calm(value);
    else return 0;
    save_choices();return 1;
}
static int enabled(const char *key)
{
    if(is(key,"eote.save_state"))return slot!=EOTE_SLOT_UNDO;      /* made by itself */
    if(is(key,"eote.load_state"))return !strstr(names[slot-1],"empty");
    return 1;
}
static int action(const char *key)
{
    if(!is(key,"eote.save_state")&&!is(key,"eote.load_state"))return 0;
    request=is(key,"eote.save_state")?SAVE:LOAD;request_slot=slot;
    return 2;                          /* the menu closes, the game does it */
}
static int look(const char *key)
{
    if(is(key,"eote.state_slot"))
        return strstr(names[slot-1],"empty")?RECOMP_RUNTIME_UI_LOOK_IDLE:
            slot==1?RECOMP_RUNTIME_UI_LOOK_USUAL:RECOMP_RUNTIME_UI_LOOK_CHANGED;
    if(is(key,"eote.music_loop"))
        return eote_music_loop_enabled()?RECOMP_RUNTIME_UI_LOOK_USUAL:RECOMP_RUNTIME_UI_LOOK_CHANGED;
    if(is(key,"eote.smooth"))return eote_pictures_enabled()?RECOMP_RUNTIME_UI_LOOK_USUAL:RECOMP_RUNTIME_UI_LOOK_CHANGED;
    if(is(key,"eote.processor"))return eote_processor_is_fast()?RECOMP_RUNTIME_UI_LOOK_USUAL:RECOMP_RUNTIME_UI_LOOK_CHANGED;
    if(is(key,"eote.still"))return eote_pictures_still_percent()==0?RECOMP_RUNTIME_UI_LOOK_USUAL:RECOMP_RUNTIME_UI_LOOK_CHANGED;
    if(is(key,"eote.soften"))return eote_layers_soften_level()==0?RECOMP_RUNTIME_UI_LOOK_USUAL:RECOMP_RUNTIME_UI_LOOK_CHANGED;
    if(is(key,"eote.ramp"))return eote_ramp_is_calm()?RECOMP_RUNTIME_UI_LOOK_USUAL:RECOMP_RUNTIME_UI_LOOK_CHANGED;
    return RECOMP_RUNTIME_UI_LOOK_THEME;
}
static void visibility(int open){if(open)refresh_names();}
static int hotkey(int scancode)
{
    if(scancode!=SDL_SCANCODE_F5)return 0;
    request=SAVE;request_slot=slot==EOTE_SLOT_UNDO?1:slot;
    return 1;
}

static void start(SegaCDMachine *machine,const char *backup_path,const char *settings_path)
{
    (void)machine;
    const char *slash=settings_path?strrchr(settings_path,'/'):NULL;
    int n=slash?snprintf(ini,sizeof ini,"%.*s/easy-on-the-eyes.ini",(int)(slash-settings_path),settings_path):
        snprintf(ini,sizeof ini,"easy-on-the-eyes.ini");
    if(n<0||(size_t)n>=sizeof ini)ini[0]=0;
    if(!eote_slots_init(backup_path))fprintf(stderr,"[SLOTS] no folder for save states\n");
    eote_layers_soften(0);eote_pictures_start();eote_processor_start();load_choices();refresh_names();
}
static void stop(void)
{
    eote_processor_report();eote_layers_report();
    eote_slots_shutdown();
    char text[160];if(eote_slots_poll(text,sizeof text))printf("[SLOTS] %s\n",text);
}
void eote_menu_between_frames(SegaCDMachine *machine)
{
    char text[160];
    if(eote_slots_poll(text,sizeof text)){show(text);refresh_names();}
    if(!request)return;
    int what=request;request=NONE;
    EoteSlotResult r=what==SAVE?eote_slots_save(machine,request_slot):eote_slots_load(machine,request_slot);
    eote_slots_message(r,request_slot,what==SAVE,text,sizeof text);
    if(r!=EOTE_SLOT_SAVING)show(text);  /* "saved" comes when the file is safe */
    refresh_names();
}
const SegaCDAppMenu eote_menu={items,sizeof items/sizeof *items,get,set,enabled,action,look,
    visibility,hotkey,notice,start,stop};
