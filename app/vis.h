/* XORBIT: the two pictures.
 * 1. The sound picture (viznut's look): one column per screen frame, the note cycle playing then, a column of 240 rows
 *    (256 t squeezed), the waveform line over it.
 * 2. The colour image: the sound's own formula run over a pixel pattern (a map from x, y to t), its shape worked out once
 *    per sound from how the sound behaves (vis_recipe), then only the colours move (a phase from the rhythm). */
#pragma once
#include <stdint.h>
#include "e8eng.h"
#include "e8plus.h"

#define VIS_W 240

/* the sound picture: one column (VIS_W values 0..255) of the cycle `cyc` of A and B mixed by gA, gB (Q15); each
 * program's values stretched from its own range rng = {loA, hiA, loB, hiB} (a quiet formula shows whole) */
void vis_column(uint8_t *col, const uint8_t *A, const uint8_t *B, int32_t gA, int32_t gB, uint32_t cyc, const uint8_t *rng);
/* a table's range of values (the formula's & 255): lo, hi */
void vis_range(const uint8_t *tab, uint8_t *lo, uint8_t *hi);
/* its palette (RGB565, black to a cool cyan to white) */
extern uint16_t VIS_SOUND_PAL[256];
#define VIS_NPAL 6
extern const char *const VIS_PAL_NAME[VIS_NPAL];
void vis_palette_into(int which, uint16_t *out);   /* the sound picture's colours, ramp `which`, into out[256] */
void vis_palette_rgb(int r, int g, int b, uint16_t *out);   /* a ramp from one colour (B in each theme) */
void vis_init(void);

/* the colour image's recipe */
enum { VM_RAW, VM_SQUARE, VM_DROP, VM_RING, VM_HYP, VM_MUL, VM_XOR, VM_SWIRL, VM_HYP2, VM_MUL2, VM_RING2, VM_POLAR, VM_N };
extern const char *const VIS_MAP_NAME[VM_N];
typedef struct {
    e8_prog_t prog;
    int map, lo, sp;               /* the pattern, and the contrast stretch */
    int tier;                      /* 0 simple, 1 plain, 2 colourful, 3 acid, 4 noise */
    int breathe;                   /* 1 colours shift back and forth, 0 they flow */
    int speed16;                   /* flow: palette steps per 16 note-cycle steps; breathe: its depth */
    int shade_b;                   /* a sound of few values (a square): each band shaded by t's bits below this one; 0 none */
    float cx;                      /* how complex the sound is (0 .. ~1.2) */
    /* the geometry, from the sound's seed (fixed while the sound is edited): turned, zoomed, moved, folded */
    uint32_t seed;
    float rc, rs, zoom;            /* rotation cos / sin, zoom */
    int ox, oy, fold;              /* centre offset; fold 0 none, 1 mirror, 2 four-way, 3 eight-way */
    uint16_t pal[256];
    int ok;
    uint32_t look;                 /* the seed this picture was made from (the sound's, or one from a big change) */
    int pal_shift;
    int change;                    /* the last update: 0 the same picture, 1 colours / view changed, 2 a new picture */
    e8_fp_t anchor;                /* the sound the picture was made for (its listening fingerprint) */
} vis_recipe_t;
/* listen to f and choose (a few ms of work); pal_shift > 0 picks another palette family by hand (HOME + PRESET).
 * seed: the sound's identity. keep: the same sound being edited: then how far f has moved from the sound the picture
 * was made for decides: a little = the same picture (its shape follows f), more = new colours and view of the same
 * pattern, a whole new sound = an entirely new picture (and the new reference) */
extern int vis_wide;
extern int vis_pure;
extern int vis_force_map, vis_force_pal;          /* (0.3.63: a preset's own shape (VM_*) and colours (13 .. 24), -1 none) */                               /* (0.3.10: 1 = PURE CODE: t across and down, no layout) */                               /* (0.2.77: 1 = a code that is no preset's shape: its colours from
                                                    * the whole wheel (AUTO only); the app sets it before vis_recipe) */
void vis_recipe(vis_recipe_t *r, const char *f, int pal_shift, uint32_t seed, int keep);
/* a pixel's t under the recipe's map and geometry (x, y 0..239) */
int32_t vis_map_r(const vis_recipe_t *r, int x, int y);
/* the shape cache, VIS_W x VIS_W values, rows y0 .. y0+n (call over frames) */
void vis_image_rows(const vis_recipe_t *r, uint8_t *img, int y0, int n);
void vis_image_third(const vis_recipe_t *r, uint8_t *img, int y0, int n);   /* a third the size (80 x 80): rows y0 .. */
/* the colour phase now, from the voice's rhythm clock (note cycles played) */
int vis_phase(const vis_recipe_t *r, uint32_t cyc);
