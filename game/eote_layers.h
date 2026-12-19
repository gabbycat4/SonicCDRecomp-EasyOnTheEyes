/* Stage pictures as moving layers (Step 4, 240 pictures a second).
 *
 * A finished wide stage picture is taken apart, back to front, in the order of
 * the picture chip: backdrop and background low, foreground low, sprites low,
 * background high, foreground high, sprites high. The planes are larger than
 * the picture by EOTE_LAYER_MARGIN on every side, read from the level itself,
 * so that they can be moved without showing a hole.
 *
 * The background is kept by its own rows, not by lines of the screen: every
 * row has its own place and its own step since the last frame. *
 * The sprites are kept piece by piece, each with the step of its own object.
 * In a picture between the last frame (phase 0) and this one (phase 1) a thing
 * stands at: its place now - its step x (1 - phase). Planes: + the step of
 * their camera x (1 - phase). */
#ifndef EOTE_LAYERS_H
#define EOTE_LAYERS_H
#include "sonic_cd_render.h"

enum { EOTE_LAYER_MARGIN=24, EOTE_LAYER_MAX_WIDTH=512, EOTE_LAYER_LINES=224,
       EOTE_LAYER_ROWS=EOTE_LAYER_LINES+2*EOTE_LAYER_MARGIN,
       EOTE_LAYER_STRIDE=EOTE_LAYER_MAX_WIDTH+2*EOTE_LAYER_MARGIN };
enum { EOTE_SPRITES=256, EOTE_CELL=32, EOTE_CELLS_A_ROW=16, EOTE_ATLAS=EOTE_CELL*EOTE_CELLS_A_ROW };
typedef struct { int16_t x,y,w,h,dx,dy; int high,hud; } EoteSprite; /* cell n belongs to sprite n */
typedef struct {
    uint64_t version;                    /* another number for every frame */
    int ok;                              /* the layers make exactly the game's picture */
    int cut;                             /* nothing may move from the last frame to this one */
    unsigned width;
    uint32_t backdrop[EOTE_LAYER_LINES]; /* a line of the screen */
    int x,y,dx,dy;                       /* foreground: place of the view, step */
    int wave[EOTE_LAYER_ROWS];           /* water: how far a foreground row is off x (already in the pixels) */
    int by,bdy;                          /* background: row of line 0, step */
    float still_before,still;            /* 1 the camera rests .. 0 it moves: last frame, this one */
    int row_x[EOTE_LAYER_ROWS];          /* background row r (by-margin+r): place of column 0 */
    int row_dx[EOTE_LAYER_ROWS];         /* its step */
    /* ARGB, 0 = transparent; [0] low, [1] high priority */
    uint32_t foreground[2][EOTE_LAYER_ROWS*EOTE_LAYER_STRIDE];
    uint32_t background[2][EOTE_LAYER_ROWS*EOTE_LAYER_STRIDE];
    uint32_t sprites[2][EOTE_LAYER_LINES*EOTE_LAYER_MAX_WIDTH];
    /* the same sprites in pieces, the front one first */
    int sprite_count;
    EoteSprite sprite[EOTE_SPRITES];
    uint32_t atlas[EOTE_ATLAS*EOTE_ATLAS];
} EoteLayers;

/* EOTE_LAYERS_CHECK=file.csv: build and check the layers of every frame. */
int  eote_layers_checking(void);
/* Layers for pictures in between (main thread, between two frames). */
void eote_layers_enable(int on);
int  eote_layers_wanted(void);           /* one of the two */
/* Between two frames, main thread: the layers of the frame that just ended.
 * They stay as they are while the next frame runs on another thread. */
void eote_layers_publish(void);
const EoteLayers *eote_layers_shown(void); /* NULL: show the game's own picture */
/* Each active line of a frame, after the line was drawn. */
void eote_layers_line(unsigned line,const GVDP *vdp);
/* After the last line. picture: the wide picture (width x 224), or NULL when
 * this frame was not rebuilt from the level (then the next one is a cut). */
void eote_layers_frame(const SegaCDRender *render,const GVDP *vdp,
                       const uint32_t *picture,uint64_t frame);
/* The machine was replaced (a loaded state). */
void eote_layers_forget(void);
/* 0 off; 1, 2: blur along the way, 25 and 50 %; 3, 4: a paler but sharp
 * pattern, 35 and 55 % (eote_soften.h) */
void eote_layers_soften(int level);
int  eote_layers_soften_level(void);
void eote_layers_hide(void);             /* main thread: nothing to show any more */
void eote_layers_report(void);
#endif
