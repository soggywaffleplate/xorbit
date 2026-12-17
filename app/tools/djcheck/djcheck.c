/* the paste page's check (docs/XORBIT DOLL paste.html): the FM1's own song engine (dollj.c) in WebAssembly, with a
 * song's room (SONG_MEM, app.c), so the page says before sending what the FM1 would do. Built by build.sh (emcc) */
#include "../../dollj.h"
#define SONG_MEM 42496u
static unsigned char mem[65536] __attribute__((aligned(16)));
static char src[4096], err[64];
static int at_t, why;
char *chk_src(void) { return src; }
char *chk_err(void) { return err; }
int chk_pos(void) { return dj_err_pos(); }
int chk_t(void) { return at_t; }
int chk_why(void) { return why; }
int chk_room(void) { return dj_room(mem); }
int chk_mem(void) { int room; return dj_mem(mem, &room); }
/* 0 plays, 1 does not read (chk_err, chk_pos), 2 a sample fails (chk_t, chk_why: 1 no room, 2 not a function, 3 a
 * loop without end), 3 silent (every sample the same) */
int chk_run(int rate, int n)
{
    int t, k;
    float l, r, first = 0.0f;
    int same = 1;
    err[0] = 0;
    at_t = 0;
    why = 0;
    if (dj_compile(src, mem, SONG_MEM, err, sizeof err))
        return 1;
    dj_rate(mem, (float)rate);
    for (t = 0; t < n; t++) {
        k = dj_eval(mem, (float)t, &l, &r);
        if (k <= 0) {
            at_t = t;
            why = -k;
            return 2;
        }
        if (t == 0)
            first = l;
        else if (l != first && !(l != l && first != first))
            same = 0;
    }
    return same ? 3 : 0;
}
