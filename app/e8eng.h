/* XORBIT: the bytebeat sound engine, with SPEED / TONE, ported from a JavaScript
 * reference engine (e8Parse, e8Fn, e8Table, e8Fx, class Bit8), byte for byte.
 * Reading rules: 32-bit wrap; x / 0 = 0, x % 0 = 0 (and / -1, % -1 as JS's); shifts & 31; '<' gives 0 or 1. Order of
 * signs as C's and JavaScript's (1.0; before, the old engine's own: e8_parse_old), tightest first: a minus in front,
 * * / %, + -, << >>, <, &, ^, |.
 * A table: t = 0..65535, stored (v - 0x80) & 255. One note cycle is 256 t (the low byte), the high byte the rhythm. */
#pragma once
#include <stdint.h>

#define E8_LEN 128                 /* a formula: up to 127 letters */
#define E8_RPN_MAX 160             /* the reader's limit (e8Parse) */
#define E8_DEPTH_MAX 64
#define E8_SPD_N 10
#define E8_SPD_1 5                 /* SPEED step 5 = x1 */
#define E8_TONE_MIN (-100)         /* TONE in percent: -100 SOFT .. 0 CLEAN .. 100 CRUSH */
#define E8_TONE_MAX 100

enum { E8O_T, E8O_K, E8O_ADD, E8O_SUB, E8O_MUL, E8O_DIV, E8O_MOD, E8O_SHL, E8O_SHR, E8O_LT, E8O_AND, E8O_OR, E8O_XOR };
typedef struct {
    uint8_t op[E8_RPN_MAX];
    int32_t k[E8_RPN_MAX];
    int n;
} e8_prog_t;

/* read a formula: -1 = it reads (p filled), else the letter where reading stops (the red mark) */
int e8_parse(const char *s, e8_prog_t *p);
/* the same in the order codes had before 1.0 (tightest first << >>, * / %, + -, <, & | one level, ^; no minus in front) */
int e8_parse_old(const char *s, e8_prog_t *p);
/* a code saved before 1.0 in the new order, the same sound: 1 changed (brackets added, spaces dropped), 0 the same
 * both ways (out = old), below 0 left as it is (-1 it never read, -2 too long with the brackets) */
int e8_convert_old(const char *old, char *out, int max);
/* the formula's value at t (32-bit, before & 255) */
int32_t e8_eval(const e8_prog_t *p, int32_t t);
/* the same at n values of t (t0, t0 + step, ...), & 255: many at once, faster (the main loop's, not the render's) */
void e8_eval_bytes(const e8_prog_t *p, int32_t t0, int32_t step, uint8_t *out, int n);
void e8_eval_list(const e8_prog_t *p, const int32_t *t, uint8_t *out, int n);   /* at the n values t[] */
/* the 64 KB table, as the engine stores it, reworked by SPEED (0..9, 5 = x1) and TONE (-100..100): plain = the clean table */
void e8_fill(const e8_prog_t *p, uint8_t *tab, int spd, int tone);
/* the same in steps (the main loop between frames): start, then call until it returns 1 */
typedef struct {
    const e8_prog_t *p;
    uint8_t *tab;
    int spd, tone, stage;
    uint32_t i;
} e8_job_t;
void e8_job_start(e8_job_t *j, const e8_prog_t *p, uint8_t *tab, int spd, int tone);
int e8_job_step(e8_job_t *j, uint32_t n);   /* n table bytes a call (the soft pass counts double); 1 = done */

/* ---- the voice (Bit8): mono, phase 16.16, step = trunc(2^24 / rate * freq), out = (A[i] gA >> 15) + (B[i] gB >> 15),
 * times VOLUME and velocity; a hard gate (the plain one) or, as + feature, an ADSR each for A and B; then the DC blocker */
typedef struct {
    uint16_t a_ms, d_ms, r_ms;     /* attack, decay, release; 0 = a jump */
    uint8_t s;                     /* sustain 0..100 */
    uint8_t xf;                    /* (0.1.88: was the struct's padding, 0 in old saves; the app's bits, not the voice's:
                                    * env[0] bit 0 the envelope OFF, bits 1-2 DRIFT's WHAT, 3-5 its WHEN; env[1] bits 0-1
                                    * HOW FAR, 2-4 HOME) */
} e8_adsr_t;
typedef struct {
    const uint8_t *tab[2];         /* A and B (swapped in by the main loop; read once a block) */
    float mix;                     /* A-B: 0 A .. 1 B */
    float level;                   /* VOLUME^2 x velocity x 1/256 (Bit8's lv) */
    e8_adsr_t env[2];
    /* the playing state */
    int on;                        /* a note held (the gate) */
    uint32_t ph;                   /* 16.16 */
    float f0, f1;                  /* glide: from, to (Hz) */
    uint32_t gn, gi;               /* glide length and place, frames */
    float eg[2];                   /* each program's envelope level 0..1 */
    uint8_t stage[2];              /* 0 off, 1 attack, 2 decay, 3 sustain, 4 release */
    float x1, y1;                  /* the DC blocker */
    uint32_t cyc;                  /* note cycles played (index >> 8 steps): the visualizers' clock */
    uint16_t idx;                  /* the table index now (for the visualizers) */
    float bend;                    /* the pitch times this (MIDI pitch bend; 0 = 1) */
    /* TIME (XORBIT 0.1.74, after the Prismatic Spray II): the table's high byte (the rhythm) apart from its low byte
     * (the note's cycle). All 0: the plain playback, untouched. */
    uint8_t sync;                  /* 1: the rhythm runs on tstep (the tempo), the keys only set the pitch */
    int8_t skip;                   /* the rhythm's steps: -8 .. 8 (0 and 1 = x1), below 0 backwards */
    uint8_t slow;                  /* 100 - RATE: 0 the rhythm at speed .. 100 frozen on one cycle */
    uint8_t loop;                  /* 0 off, n: a loop of 2^n cycles from lstart */
    uint8_t lstart;                /* the loop's first cycle */
    uint8_t sync_free;             /* SYNC: a new note does not start the rhythm over (the sequencer sets it) */
    uint8_t was_split;             /* (TIME was on last block: off again, t goes on from the rhythm's place) */
    uint8_t shi;                   /* (0.2.77) SYNC: the row heard, moved to the rhythm's only where a cycle starts */
    uint16_t racc;                 /* RATE's share of a step (keys) */
    uint32_t rp;                   /* the rhythm's place: cycles 8.24 (its high byte the table's high byte) */
    uint32_t tstep;                /* SYNC: rp a frame at x1 (8.24) */
    float lp_a, lp_y;              /* FILTER: a one-pole low-pass (0 = open) */
    uint8_t oneshot;               /* (1.1: a drum: a note-off is ignored, the note ends where t passes the table's
                                    * end (no repeat while held, the whole drum on a tap)) */
    uint8_t crush;                 /* (0.2.97, JAM's CRUSH) low bits of each sample dropped: 0 none */
    float duck, dk;                /* (0.2.97, JAM's CHOP / DROP) 0 .. 1 how far the output is ducked; dk its smoothed
                                    * value (0 = as ever) */
    uint8_t capi, cap[2][128];     /* (0.3.07) A's and B's samples as heard, every 2nd, the last 128: JAM's LED meter
                                    * reads their tones */
    uint8_t lwas;                  /* (0.2.98) the loop last block: a loop ended, the rhythm goes on from the place heard
                                    * (not where it would have been) */
} e8_voice_t;

void e8_voice_note(e8_voice_t *v, float hz, int legato, uint32_t glide_frames);
void e8_voice_off(e8_voice_t *v);   /* the gate closes: release (or silence: the hard gate) */
void e8_voice_kill(e8_voice_t *v);
/* n frames added into out (mono, about -1..1), at rate */
void e8_voice_render(e8_voice_t *v, float *out, uint32_t n, float rate);
