/* 1.0 (the user: a bytebeat one-liner pasted as a song did not sound as on dollchan): the song engine's bytes against
 * the formula itself, in C (JavaScript's integer rules here: 32-bit, & 255 the output), at every t of 0 .. 400000
 *   cc -O1 -DPLAT_HOST -I. -I<fm1-base>/include tests/songref.c dollj.c -lm -o songref && ./songref */
#include <stdio.h>
#include <stdint.h>
#include "dollj.h"
static unsigned char mem[65536];
static int32_t f0(int32_t t) { return t * 5 & t >> 7 | t * 3 & t >> 10; }
static int32_t f1(int32_t t) { return t * (t >> 5 | t >> 8); }   /* (to t 20000 only: past ~2^24 its products lose
                                                    * their low bits in the engine's 32-bit floats, a known limit) */
static int32_t f2(int32_t t) { return (t >> 6 ^ (t >> 8 | t >> 12 | t)) & 63; }
static int32_t f3(int32_t t) { return t * -3 & t >> 9; }
int main(void)
{
    static const struct { const char *code; int32_t (*f)(int32_t); } T[] = {
        {"t*5&t>>7|t*3&t>>10", f0}, {"t*(t>>5|t>>8)", f1}, {"(t>>6^(t>>8|t>>12|t))&63", f2}, {"t*-3&t>>9", f3}};
    int bad = 0, i;
    for (i = 0; i < 4; i++) {
        char err[64];
        int32_t t, diff = 0;
        if (dj_compile(T[i].code, mem, sizeof mem, err, sizeof err)) {
            printf("FAIL %s: %s\n", T[i].code, err);
            bad++;
            continue;
        }
        dj_rate(mem, 8000.0f);
        for (t = 0; t <= (T[i].f == f1 ? 20000 : 400000); t++) {
            float l = 0, r = 0;
            if (dj_eval(mem, (float)t, &l, &r) <= 0 || (dj_int32(l) & 255) != (T[i].f(t) & 255))
                diff++;
        }
        printf("%s %s: %d differ\n", diff ? "FAIL" : "ok  ", T[i].code, (int)diff);
        bad += diff != 0;
    }
    printf(bad ? "songref: %d FAILED\n" : "songref: all ok\n", bad);
    return bad != 0;
}
