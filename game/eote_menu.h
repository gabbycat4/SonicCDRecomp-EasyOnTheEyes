/* The fork's own rows in the F1 menu: save states, smooth music loop. F5 saves
 * at once into the chosen slot. */
#ifndef EOTE_MENU_H
#define EOTE_MENU_H
#include "app_title.h"
extern const SegaCDAppMenu eote_menu;
/* The safe point between two completed frames: does what was asked for. */
void eote_menu_between_frames(SegaCDMachine *);
#endif
