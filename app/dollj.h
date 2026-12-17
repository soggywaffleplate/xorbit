/* dollj: the SONG engine (xorbit doll, 0.1.89): the JavaScript that bytebeat songs are written in (dollchan's composer,
 * MIT; this engine is our own), read once into a compact code and run a sample at a time, in single floats (the FM1's
 * FPU). Expressions with variables, lists, strings, Math's functions, arrow functions (and their { } bodies: return,
 * let / var / const, if / else, for, while), forEach / map / reduce, stereo [L, R]. All in the memory the caller gives
 * (a sound's 64 KB table while it plays a song): nothing else is allocated. */
#ifndef DOLLJ_H
#define DOLLJ_H
#include <stdint.h>

int dj_compile(const char *src, void *mem, uint32_t size, char *err, int errn);   /* 0 ok, else err says what (and
                                                    * where): mem is then unusable */
void dj_reset(void *mem);                          /* the variables back to undefined (a song from its start) */
int dj_eval(void *mem, float t, float *l, float *r);   /* one sample at t: 1 mono (l), 2 stereo (l, r); 0 or less an
                                                    * error (l = r = NaN; 0.2.25: -1 no room for its lists, -2 called what
                                                    * is not a function, -3 a loop that never ends; 0.2.33: -4 calls too
                                                    * deep (recursion, callbacks 7 deep)) */
int32_t dj_int32(float v);                         /* JavaScript's ToInt32 (NaN, infinities: 0) */
void dj_rate(void *mem, float rate);               /* (0.2.24: a funcbeat's sample rate: its t in seconds) */
int dj_is_func(void *mem);                         /* (0.2.24: 1 when the code is a funcbeat: return a function) */
int dj_why(void *mem);                             /* (0.2.25: why a sample failed (then cleared): 1 no room for its
                                                    * lists, 2 called what is not a function, 3 a loop that never ends,
                                                    * 0.2.33 4 calls too deep) */
int dj_err_pos(void);                              /* (0.2.25: where the last reading error was, a character number) */
int dj_room(void *mem);                            /* (0.2.25: bytes for a song's lists) */
void dj_shrink(void *mem, uint32_t size);          /* (0.2.26: no kept lists: its room back to size) */
int dj_mem(void *mem, int *room);                  /* (0.2.26: the bytes its kept lists use now; room: what they may;
                                                    * 0.2.33: live at the last cleanup, one asked for when more is used) */
int dj_probe_state(void *mem);                     /* (once after dj_compile) whether it really keeps a running total:
                                                    * then dj_stateful says so */
int dj_clone(void *mem, void *ctx, uint32_t size);   /* a second working copy (another core's): dj_eval(ctx, ...);
                                                    * ctx inside mem's 64 KB */
int dj_keeps(void *mem);                           /* (0.2.26: it keeps lists from sample to sample: make every one) */
int dj_stateful(void *mem);                        /* 1: it keeps a running total from sample to sample
                                                    * (a += ...): none may be skipped */                         /* JavaScript's ToInt32 (NaN, infinities: 0) */

#endif
