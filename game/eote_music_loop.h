/* Zone songs go on without the fade and the gap at their end. */
#ifndef EOTE_MUSIC_LOOP_H
#define EOTE_MUSIC_LOOP_H
#include "machine.h"
#include "disc_image.h"
/* Call once after the disc is mounted, before the first frame.
 * EOTE_MUSIC_LOOP=0 in the environment starts with the original behavior. */
void eote_music_loop_install(SegaCDMachine *,const SegaCDImage *);
void eote_music_loop_enable(int);
int eote_music_loop_enabled(void);
#endif
