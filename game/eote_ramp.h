/* Palmtree Panic 1, the ramp into the depth: background without the rush. */
#ifndef EOTE_RAMP_H
#define EOTE_RAMP_H
#include "machine.h"
/* Call once, before the first frame. EOTE_RAMP=original or calm in the
 * environment wins over the menu's file for that run. */
void eote_ramp_install(SegaCDMachine *);
void eote_ramp_calm(int on);
int eote_ramp_is_calm(void);
#endif
