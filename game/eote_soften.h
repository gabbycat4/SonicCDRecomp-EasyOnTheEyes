/* Speed softening: the faster the ground or the background moves, the calmer
 * its pattern. Every pixel goes some way towards the mean of its neighbours
 * along the movement; only pixels of the same plane count, and no pixel
 * appears or disappears, so platforms keep their sharp outline. Sonic, rings,
 * enemies and the score are sprites and are never touched. */
#ifndef EOTE_SOFTEN_H
#define EOTE_SOFTEN_H
#include <stdint.h>
enum { EOTE_SOFTEN_MOST=33 };            /* longest mean, pixels */
/* One row. low and high: the two priorities, at most one of them opaque. */
void eote_soften_row(uint32_t *low,uint32_t *high,int width,int length,int amount /* 0..128 */);
/* The same down the columns. */
void eote_soften_columns(uint32_t *low,uint32_t *high,int stride,int width,int rows,int length,int amount);
/* Less contrast instead of blur: towards the mean of a wide surrounding (33 x 17
 * pixels), so that a pattern stays sharp and only becomes paler. amount[y]: one
 * for every row, 0..128. */
void eote_soften_contrast(uint32_t *low,uint32_t *high,int stride,int width,int rows,const int *amount);
#endif
