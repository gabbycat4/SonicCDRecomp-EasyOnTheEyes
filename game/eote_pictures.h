/* Smooth motion: pictures between two game frames, at the display's rate. The
 * layers come from eote_layers.c, the graphics card places them. */
#ifndef EOTE_PICTURES_H
#define EOTE_PICTURES_H
#include "app_title.h"
extern const SegaCDAppPictures eote_pictures;
void eote_pictures_start(void);          /* EOTE_SMOOTH=0/1 decides before the menu */
void eote_pictures_enable(int on);
int  eote_pictures_enabled(void);
/* Still softening, percent: while the camera rests the picture gets a very light
 * blur, as soft as it looks on this kind of monitor while it moves; so starting
 * and stopping does not change the sharpness at once. EOTE_STILL=0..100 */
void eote_pictures_still(int percent);
int  eote_pictures_still_percent(void);
#endif
