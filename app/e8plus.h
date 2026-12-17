/* XORBIT: making and changing formulas, ported from a PC version's e8plus.c (the library, listening to a formula,
 * RANDOM, the dice TWEAK / RHYTHM / PITCH / WILD with SMALL / BIG, LOCK, undo / redo, the history). Text only, no DSP:
 * runs in the main loop on a button press. No libc beyond what fm1-base has. */
#pragma once
#include <stdint.h>
#include "e8eng.h"

#define E8_SHORT 72                /* a made formula stays this short */
#define E8_UNDO 16
#define E8_HIST 8
#define E8_LOCKS 4

/* the library: 20 named formulas in 5 categories (each checked against the reference engine) */
enum { E8C_PAD, E8C_LEAD, E8C_BASS, E8C_DRUM, E8C_FX, E8C_N };   /* (PAD first: the user, 0.1.50; 0.2.06 LEAD second) */
typedef struct { const char *name, *f; uint8_t cat; } e8_lib_t;
extern e8_prog_t e8_tmp[2];   /* (0.3.21: two programs the listening helpers share, one job at a time: e8plus.c) */
extern uint32_t e8_scratch32[2048];   /* (1.1: 8 KB scratch the main loop's short jobs share, one at a time, nothing
                                       * kept between calls: the fingerprint, e8_differs, vis.c's features and score;
                                       * was four buffers, ~24 KB of the 96 KB) */
extern const e8_lib_t E8_LIB[];
extern const int E8_NLIB;
#define E8_LIB_HIDDEN 0                             /* (0.2.72, the user: the old BUZZSAW: in no list, its number kept) */
extern const char *const E8_CAT_NAME[E8C_N];

/* the moves (the dice) */
enum { E8_MV_TWEAK, E8_MV_RHYTHM, E8_MV_PITCH, E8_MV_WILD, E8_NMV };
extern const char *const E8_MV_NAME[E8_NMV];

/* text helpers (fixed buffers of E8_LEN) */
int e8s_len(const char *s);
void e8s_cpy(char *d, const char *s, int max);
int e8s_eq(const char *a, const char *b);
const char *e8s_find(const char *s, const char *sub);   /* strstr */
int e8s_atoi(const char *s);
void e8s_int(char *b, int32_t v);

/* listening (e8_fp): 2 s at 8 kHz: the value spread, brightness, how it repeats */
typedef struct { float hist[8], mad, ac[12]; int ok; } e8_fp_t;
void e8_fp(const char *f, e8_fp_t *o);
float e8_fp_dist(const e8_fp_t *a, const e8_fp_t *b);
int e8_reads(const char *f);                /* 1 = it reads */

/* the random source; seeded from the clock now and then */
void e8_seed(uint32_t s);
/* a time limit for the searches (ms since boot, from the app); 0 = none */
extern uint32_t (*e8_clock)(void);

/* RANDOM: a fresh formula that is heard (1 = o filled) */
int e8_random(char *o);
/* a dice move on f (1 = o filled): the move, BIG (twice), keeping every locked text */
int e8_dice(const char *f, char *o, int mv, int big, char locks[][E8_LEN], int nlock);
/* DRIFT: one small NUDGE that is heard, keeping the locks */
int e8_drift(const char *f, char *o, char locks[][E8_LEN], int nlock);

/* the formula's numbers: where they are (for K1-K4); and one set to v (shift amounts 0..31); 1 = o filled */
int e8_nums(const char *f, int *at, int *len, int max);
int e8_num_set(const char *f, int i, int32_t v, char *o);
void e8_num_range(const char *f, int i, int32_t *lo, int32_t *hi);
/* the K knobs' parts: every number and every sign, in order (kind 0 a number, 1 a sign); num: the number's index */
int e8_tokens(const char *f, int *at, int *len, uint8_t *kind, int *num, int max);
/* the sign at f[at .. at+len) stepped dir places through + - * / % & | ^ << >> < (only to one that reads); 1 = o filled */
int e8_sign_step(const char *f, int at, int len, int dir, char *o);
/* the engine's rule: a change that would not play is not taken. Audible: it reads and its values move (at least 2 of them,
 * changing often enough over the table); differs: a and b give different values somewhere */
int e8_audible(const char *f);
int e8_differs(const char *a, const char *b);

/* one program's history: undo / redo (16 each) and the last 8 sounds (BACK) */
typedef struct {
    char undo[E8_UNDO][E8_LEN], redo[E8_UNDO][E8_LEN];
    int nundo, nredo;
    char hist[E8_HIST][E8_LEN];
    int nhist, back;               /* back: where BACK has stepped to (0 = the newest) */
} e8_hist_t;
void e8h_use(e8_hist_t *h, const char *was, const char *now);   /* a change the user made: one undo step */
void e8h_add(e8_hist_t *h, const char *f);                      /* into the last-8 list only (DRIFT) */
int e8h_undo(e8_hist_t *h, const char *cur, char *o, int redo); /* 1 = o is the formula to go to */
void e8h_drop(e8_hist_t *h, int i);                              /* undo step i out (0 the oldest) */
int e8h_back(e8_hist_t *h, const char *cur, char *o);           /* the next older sound in the list, round */
