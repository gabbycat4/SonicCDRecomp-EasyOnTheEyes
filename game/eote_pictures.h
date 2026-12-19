/* Smooth motion: pictures between two game frames, at the display's rate. The
 * layers come from eote_layers.c, the graphics card places them. */
#ifndef EOTE_PICTURES_H
#define EOTE_PICTURES_H
#include "app_title.h"
extern const SegaCDAppPictures eote_pictures;
void eote_pictures_start(void);          /* EOTE_SMOOTH=0/1 decides before the menu */
void eote_pictures_enable(int on);
int  eote_pictures_enabled(void);
#endif
