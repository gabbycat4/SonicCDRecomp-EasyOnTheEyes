/* Stage pictures as moving layers (Step 4, 240 pictures a second).
 *
 * A finished wide stage picture is taken apart, back to front, in the order of
 * the picture chip: backdrop and background low, foreground low, sprites low,
 * background high, foreground high, sprites high. The planes are larger than
 * the picture by EOTE_LAYER_MARGIN on every side, read from the level itself,
 * so that they can be moved without showing a hole.
 *
 * The background is kept by its own rows, not by lines of the screen: every
 * row has its own place and its own step since the last frame. */
#ifndef EOTE_LAYERS_H
#define EOTE_LAYERS_H
#include "sonic_cd_render.h"

enum { EOTE_LAYER_MARGIN=24, EOTE_LAYER_MAX_WIDTH=512, EOTE_LAYER_LINES=224,
       EOTE_LAYER_ROWS=EOTE_LAYER_LINES+2*EOTE_LAYER_MARGIN,
       EOTE_LAYER_STRIDE=EOTE_LAYER_MAX_WIDTH+2*EOTE_LAYER_MARGIN };
typedef struct {
    int ok;                              /* the layers make exactly the game's picture */
    int cut;                             /* nothing may move from the last frame to this one */
    unsigned width;
    uint32_t backdrop[EOTE_LAYER_LINES]; /* a line of the screen */
    int x,y,dx,dy;                       /* foreground: place of the view, step */
    int wave[EOTE_LAYER_ROWS];           /* water: how far a foreground row is off x (already in the pixels) */
    int by,bdy;                          /* background: row of line 0, step */
    int row_x[EOTE_LAYER_ROWS];          /* background row r (by-margin+r): place of column 0 */
    int row_dx[EOTE_LAYER_ROWS];         /* its step */
    /* ARGB, 0 = transparent; [0] low, [1] high priority */
    uint32_t foreground[2][EOTE_LAYER_ROWS*EOTE_LAYER_STRIDE];
    uint32_t background[2][EOTE_LAYER_ROWS*EOTE_LAYER_STRIDE];
    uint32_t sprites[2][EOTE_LAYER_LINES*EOTE_LAYER_MAX_WIDTH];
} EoteLayers;

/* EOTE_LAYERS_CHECK=file.csv: build and check the layers of every frame. */
int  eote_layers_wanted(void);
/* Each active line of a frame, after the line was drawn. */
void eote_layers_line(unsigned line,const GVDP *vdp);
/* After the last line. picture: the wide picture (width x 224), or NULL when
 * this frame was not rebuilt from the level (then the next one is a cut). */
void eote_layers_frame(const SegaCDRender *render,const GVDP *vdp,
                       const uint32_t *picture,uint64_t frame);
/* The machine was replaced (a loaded state). */
void eote_layers_forget(void);
void eote_layers_report(void);
#endif
