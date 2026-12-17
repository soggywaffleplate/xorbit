/* 1.0's order of signs: every built-in code converted from the old order, and the same value at every t
 *   cc -I. tests/codeconv.c e8eng.c e8plus.c -o codeconv && ./codeconv [codes...]   (prints each: old -> new) */
#include <stdio.h>
#include <string.h>
#include "e8eng.h"
#include "e8plus.h"
static int bad;
static const struct { const char *name, *f; } OLD_LIB[] = {   /* the presets as written before 1.0 (old order) */
    {"ARCADE", "t*(t>>5|t>>8)"},
    {"FORTY TWO", "t*(42&t>>10)"},
    {"ROBOT TALK", "t*((t>>12|t>>8)&63&t>>4)"},
    {"SPACE ARP", "t*(t>>11&t>>8&123&t>>3)"},
    {"SQUARES", "t&t>>8"},
    {"GLITCH RAIN", "(t*5&t>>7)|(t*3&t>>10)"},
    {"SIERPINSKI", "t*(1+(t>>14&1))*((t&(t>>8&63))<1)"},
    {"BUBBLES", "t*(t>>9|t>>13)&16"},
    {"CLATTER", "(t*9&t>>4|t*5&t>>7|t*3&t/1024)-1"},
    {"VIZNUT", "t*((t>>9|t>>13)&25&t>>6)"},
    {"HAPPY CHIP", "t>>4|t>>5|t*2"},
    {"LASER", "t*(t>>10)"},
    {"WOBBLE", "t*(t>>5&t>>8)"},
    {"STAIRS", "t*(t>>11)&t>>3"},
    {"RUMBLE", "t>>6^t>>8|t>>12|t&63"},
    {"PURE SAW", "t"},
    {"SQUARE LEAD", "t&128"},
    {"OCTAVE HOP", "t*(1+(t>>13&1))"},
    {"CRUNCH BASS", "(t>>6|t|t>>(t>>16))*10+(t>>11&7)"},
    {"BLEEPS", "t*(t>>8|t>>9)&46&t>>8^(t&t>>13|t>>6)"},
    {"BUZZSAW", "(t*(t>>5|t>>8))>>(t>>16)"},
    {"PRISM", "t*2&t>>6^t*3&t>>8"},
    {"KICK", "(((4096*t/(t+384)&128)>>(t>>11))-(64>>(t>>11)))*(t<16384)+128"},
    {"SNARE", "(((t*t*t>>11&255)>>(t>>10))-(128>>(t>>10)))*(t<8192)+(((t*24&128)>>(t>>9))-(64>>(t>>9)))*(t<4096)+128"},
    {"HAT", "(((t*t*t>>7&255)>>(t>>8))-(128>>(t>>8)))*(t<2048)+128"},
    {"OPEN HAT", "(((t*t*t>>5&255)>>(t>>11))-(128>>(t>>11)))*(t<16384)+128"},
    {"CLAP", "(((t*t*t>>9&255)>>((t>>9)+(t>>7&1)))-(128>>((t>>9)+(t>>7&1))))*(t<4096)+128"},
    {"TOM", "(((8192*t/(t+512)&128)>>(t>>12))-(64>>(t>>12)))*(t<32768)+128"},
    {"RIM", "(((t*40&128)>>(t>>7))-(64>>(t>>7)))*(t<1024)+128"},
    {"COWBELL", "((((t*5&128)+(t*7&128))>>((t>>11)+1))-(128>>((t>>11)+1)))*(t<16384)+128"},
};
static void one(const char *name, const char *old)
{
    char nw[E8_LEN];
    e8_prog_t a, b;
    int r = e8_convert_old(old, nw, sizeof nw), t, diff = 0;
    if (e8_parse_old(old, &a) >= 0) {
        printf("OLD DOES NOT READ  %-12s %s\n", name, old);
        bad++;
        return;
    }
    if (e8_parse(nw, &b) >= 0) {
        printf("NEW DOES NOT READ  %-12s %s -> %s (%d)\n", name, old, nw, r);
        bad++;
        return;
    }
    for (t = 0; t < 65536; t++)
        if (e8_eval(&a, t) != e8_eval(&b, t))
            diff++;
    if (diff)
        bad++;
    printf("%s %-12s %s%s%s\n", diff ? "DIFFERS" : r == 1 ? "changed" : "same   ", name, old, r == 1 ? "  ->  " : "",
           r == 1 ? nw : "");
}
int main(int argc, char **argv)
{
    int i;
    for (i = 0; i < E8_NLIB; i++) {       /* each preset now (new order) = the one before (old order), every t */
        e8_prog_t a, b;
        int t, diff = 0;
        if (i >= (int)(sizeof OLD_LIB / sizeof *OLD_LIB) || strcmp(OLD_LIB[i].name, E8_LIB[i].name) ||
            e8_parse_old(OLD_LIB[i].f, &a) >= 0 || e8_parse(E8_LIB[i].f, &b) >= 0) {
            printf("FAIL  %s: missing or does not read\n", E8_LIB[i].name);
            bad++;
            continue;
        }
        if (!strcmp(E8_LIB[i].name, "CLAP")) {   /* (1.0: made anew on purpose, the user) */
            printf("new     %-12s %s\n", E8_LIB[i].name, E8_LIB[i].f);
            continue;
        }
        for (t = 0; t < 65536; t++)
            diff += e8_eval(&a, t) != e8_eval(&b, t);
        printf("%s %-12s %s\n", diff ? "DIFFERS" : "ok     ", E8_LIB[i].name, E8_LIB[i].f);
        bad += diff != 0;
        one(OLD_LIB[i].name, OLD_LIB[i].f);   /* (and the converter on the old text) */
    }
    for (i = 1; i < argc; i++)
        one("(arg)", argv[i]);
    {   /* the new reader: a minus in front, C's order */
        static const struct { const char *f; int t; int32_t v; } N[] = {
            {"-t", 5, -5}, {"t*-3", 4, -12}, {"t>>4+1", 64, 2}, {"1+2*3", 0, 7}, {"t*5&t>>7|t*3&t>>10", 1000, ((1000*5)&(1000>>7))|((1000*3)&(1000>>10))},
            {"- -t", 3, 3}, {"2-(-3)", 0, 5}, {"t<<1+1", 1, 4}, {"6^3&1", 0, 6 ^ (3 & 1)}, {"1<2<3", 0, 1}};
        for (i = 0; i < (int)(sizeof N / sizeof *N); i++) {
            e8_prog_t p;
            int32_t v = e8_parse(N[i].f, &p) < 0 ? e8_eval(&p, N[i].t) : 0x7fffffff;
            printf("%s %s at t=%d: %d (want %d)\n", v == N[i].v ? "ok  " : "FAIL", N[i].f, N[i].t, (int)v, (int)N[i].v);
            bad += v != N[i].v;
        }
    }
    printf(bad ? "codeconv: %d FAILED\n" : "codeconv: all ok\n", bad);
    return bad != 0;
}
