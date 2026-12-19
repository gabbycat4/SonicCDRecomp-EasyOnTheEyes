/* Main processor Original / Fast: in the levels, four times the work in the same
 * time. Everything else (sound, second processor, drive, picture) keeps its
 * clock, and the game still makes one step a picture: only the steps it could
 * not finish in time, and showed the old picture instead, are gone. */
#ifndef EOTE_PROCESSOR_H
#define EOTE_PROCESSOR_H
#include "machine.h"
void eote_processor_start(void);         /* EOTE_PROCESSOR=original|fast|2..8 (times) */
void eote_processor_fast(int on);
int  eote_processor_is_fast(void);
void eote_processor_between_frames(SegaCDMachine *machine);
void eote_processor_report(void);
#endif
