/* Host checks of the formula logic (e8plus.c): RANDOM, the dice (every move, SMALL and BIG, with a LOCK), the number
 * knobs, undo / redo / BACK. Prints what it made; exits 1 on a failure. Host only. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "e8plus.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL " __VA_ARGS__); printf("\n"); } } while (0)
static uint32_t ms(void) { return (uint32_t)(clock() * 1000.0 / CLOCKS_PER_SEC); }
int main(void)
{
    char o[E8_LEN], o2[E8_LEN], locks[E8_LOCKS][E8_LEN];
    int i, mv, big, ok = 0, n = 0;
    uint32_t t0, worst = 0;
    e8_clock = ms;
    for (i = 0; i < 30; i++) {
        t0 = ms();
        CHECK(e8_random(o), "random %d", i);
        if (ms() - t0 > worst) worst = ms() - t0;
        CHECK(e8_reads(o) && e8s_len(o) <= E8_SHORT, "random reads: %s", o);
        if (i < 5) printf("RANDOM  %s\n", o);
    }
    printf("random: worst %u ms\n", worst);
    worst = 0;
    for (i = 0; i < E8_NLIB; i++)
        for (mv = 0; mv < E8_NMV; mv++)
            for (big = 0; big < 2; big++) {
                t0 = ms();
                n++;
                if (e8_dice(E8_LIB[i].f, o, mv, big, locks, 0)) {
                    ok++;
                    CHECK(e8_reads(o) && e8s_len(o) <= E8_SHORT, "dice reads: %s", o);
                    CHECK(!e8s_eq(o, E8_LIB[i].f), "dice changed nothing: %s", o);
                    if (i == 0) printf("%-6s%s  %s -> %s\n", E8_MV_NAME[mv], big ? " BIG" : "", E8_LIB[i].f, o);
                }
                if (ms() - t0 > worst) worst = ms() - t0;
            }
    printf("dice: %d of %d made a change, worst %u ms\n", ok, n, worst);
    CHECK(ok >= n * 8 / 10, "too few dice results");
    /* a lock keeps its text */
    strcpy(locks[0], "t>>5");
    for (i = 0; i < 6; i++)
        if (e8_dice("t*(t>>5|t>>8)", o, E8_MV_TWEAK, 0, locks, 1)) CHECK(strstr(o, "t>>5") != 0, "lock lost: %s", o);
    /* the number knobs */
    CHECK(e8_num_set("t*(t>>5|t>>8)", 0, 9, o) && !strcmp(o, "t*(t>>9|t>>8)"), "num_set: %s", o);
    CHECK(e8_num_set("t*(t>>5|t>>8)", 1, 99, o) && !strcmp(o, "t*(t>>5|t>>31)"), "num_set shift cap: %s", o);
    { int32_t lo, hi; e8_num_range("t*(42&t>>10)", 0, &lo, &hi); CHECK(lo == 0 && hi == 255, "range"); e8_num_range("t*(42&t>>10)", 1, &lo, &hi); CHECK(hi == 31, "range shift"); }
    /* the engine's rule: no change that would not play */
    CHECK(!e8_audible("t&0") && !e8_audible("0") && !e8_audible("t>>31"), "silence counted as heard");
    CHECK(e8_audible("t") && e8_audible("t&128") && e8_audible("t*(t>>5|t>>8)"), "a sound counted as silent");
    for (i = 0; i < E8_NLIB; i++) {   /* every sign step lands on a formula that plays and sounds different */
        int at[48], len[48], nm[48], k = 0, j;
        uint8_t kind[48];
        k = e8_tokens(E8_LIB[i].f, at, len, kind, nm, 48);
        for (j = 0; j < k; j++)
            if (kind[j] && e8_sign_step(E8_LIB[i].f, at[j], len[j], 1, o))
                CHECK(e8_audible(o) && e8_differs(o, E8_LIB[i].f), "sign step %s -> %s", E8_LIB[i].f, o);
    }
    /* undo / redo / BACK */
    {
        static e8_hist_t h;
        e8h_use(&h, "", "t");
        e8h_use(&h, "t", "t*2");
        e8h_use(&h, "t*2", "t*3");
        CHECK(e8h_undo(&h, "t*3", o, 0) && !strcmp(o, "t*2"), "undo 1: %s", o);
        CHECK(e8h_undo(&h, "t*2", o, 0) && !strcmp(o, "t"), "undo 2: %s", o);
        CHECK(!e8h_undo(&h, "t", o, 0), "undo past the start");
        CHECK(e8h_undo(&h, "t", o, 1) && !strcmp(o, "t*2"), "redo: %s", o);
        CHECK(e8h_back(&h, "t*3", o2) && !strcmp(o2, "t*2"), "back: %s", o2);
    }
    printf(fails ? "%d FAILED\n" : "ALL PASS\n", fails);
    return fails ? 1 : 0;
}
