/* Calm ramp background ("Easy on the Eyes" fork).
 *
 * While Sonic runs up the ramp that turns into the depth, Palmtree Panic 1
 * adds his own speed to the three background layers: once to the near and the
 * far one, twice to the middle one. A layer that moves one pixel a frame then
 * moves twelve to fifteen, for half a second, twice in the act.
 *
 *     btst   #1,player.flags        on the ramp?
 *     beq    skip
 *     tst.w  camera_x_step          is the camera moving?
 *     beq    skip
 *     move.w player.x_speed,d5      <- this instruction
 *     ext.l  d5 ; asl.l #8,d5
 *
 * Only that one instruction is replaced, where exactly these words stand. In
 * "Calm" it reads a speed of zero; flags and cycles are those of a zero, so
 * the program goes on as it does when Sonic stands. In "Original" it does what
 * the original does. No other level program contains this code. */
#include "eote_ramp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PLAYER_X_SPEED=0xFFD010, MAX_MODULES=64 };
static int calm=1,fixed;

static void read_speed(M68kStepContext *cpu)
{
    uint16_t speed=m68k_step_read16(cpu,PLAYER_X_SPEED);
    if(cpu->state.fault)return;
    if(calm)speed=0;
    cpu->state.regs.D[5]=(cpu->state.regs.D[5]&0xFFFF0000u)|speed;
    cpu->state.regs.SR=(uint16_t)((cpu->state.regs.SR&~0x0Fu)|(speed&0x8000u?8u:0u)|(speed?0u:4u));
}
/* R11A__.MMD (Present) and DEMO11A.MMD */
static const M68kStepEntry entries[]={
    {.pc=0x202A88,.words={0x3A38,0xD010},.word_count=2,.cycles=12,.execute=read_speed},
    {.pc=0x202AD8,.words={0x3A38,0xD010},.word_count=2,.cycles=12,.execute=read_speed},
};
static const M68kStepModule ramp={.name="Calm ramp background",.image_base=0x200000,.image_size=0x40000,
    .entries=entries,.count=sizeof entries/sizeof *entries};
static const M68kStepModule *modules[MAX_MODULES];

void eote_ramp_calm(int on){if(!fixed)calm=on!=0;}
int eote_ramp_is_calm(void){return calm;}
void eote_ramp_install(SegaCDMachine *machine)
{
    SegaCDCoordinator *c=&machine->coordinator;
    size_t count=c->module_count[SEGACD_MAIN];
    const char *choice=getenv("EOTE_RAMP");
    if(choice&&*choice){calm=strcmp(choice,"original")!=0;fixed=1;}
    if(count+1>MAX_MODULES)return;
    modules[0]=&ramp;
    if(count)memcpy(modules+1,c->modules[SEGACD_MAIN],count*sizeof *modules);
    if(!segacd_coordinator_modules(c,SEGACD_MAIN,modules,count+1))
        fprintf(stderr,"Calm ramp background is not available\n");
}
