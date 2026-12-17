/* Splash-sound candidates rendered with the firmware's own engine (e8eng.c: the same tables, voice, SOFT tone and
 * envelopes as the FM-1 plays), timed to the intro: a soft pad while the fractal grows (0 .. 2.6 s), the jingle when
 * the logo appears (2.6 s), its tail to 5 s. Mono, as the FM-1's voice: program A = the pad, B = the jingle, the
 * A-B blend moved at 2.6 s.
 *   clang -O2 -I. -o build/jingle tools/jingle.c e8eng.c && build/jingle build/splash */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "e8eng.h"

enum { EV_FORM, EV_TONE, EV_ENV, EV_MIX, EV_NOTE, EV_OFF, EV_GLIDE, EV_SPD, EV_TRAMP, EV_MRAMP, EV_END };
/* EV_TRAMP: program g's TONE from a to b over c ms; EV_MRAMP: the A-B blend from a to b over c ms; EV_SPD: SPEED step a */
typedef struct { int ms, type, g; const char *f; int a, b, c, d; } ev_t;
static uint8_t tab[2][65536];
static e8_prog_t prog[2];
static char form[2][128];
static int tone[2], spd[2] = {E8_SPD_1, E8_SPD_1};

static void make(int g) { e8_parse(form[g], &prog[g]); e8_fill(&prog[g], tab[g], spd[g], tone[g]); }

static void render(const char *path, const ev_t *ev, int secs)
{
    const int SR = 44100, N = SR * secs;
    static float out[44100 * 9];
    e8_voice_t v;
    int i, k = 0, glide = 0;
    float pk = 0;
    memset(&v, 0, sizeof v);
    memset(out, 0, sizeof out);
    v.tab[0] = tab[0];
    v.tab[1] = tab[1];
    v.level = 0.64f / 256.0f;
    int tr_on[2] = {0, 0}, tr_a[2], tr_b[2], tr_t0[2], tr_d[2], mr_on = 0, mr_a = 0, mr_b = 0, mr_t0 = 0, mr_d = 1;
    spd[0] = spd[1] = E8_SPD_1;
    tone[0] = tone[1] = 0;
    for (i = 0; i < N; i += 256) {
        int ms = i * 1000 / SR, g;
        for (g = 0; g < 2; g++)
            if (tr_on[g]) {   /* a TONE ramp: the table made again each 5 steps */
                int p = ms - tr_t0[g] >= tr_d[g] ? tr_d[g] : ms - tr_t0[g];
                int t = tr_a[g] + (tr_b[g] - tr_a[g]) * p / tr_d[g];
                t = t / 5 * 5;
                if (t != tone[g]) {
                    tone[g] = t;
                    make(g);
                }
                if (p >= tr_d[g])
                    tr_on[g] = 0;
            }
        if (mr_on) {
            int p = ms - mr_t0 >= mr_d ? mr_d : ms - mr_t0;
            v.mix = (float)(mr_a + (mr_b - mr_a) * p / mr_d) / 100.0f;
            if (p >= mr_d)
                mr_on = 0;
        }
        while (ev[k].type != EV_END && ev[k].ms <= ms) {
            const ev_t *e = &ev[k++];
            switch (e->type) {
            case EV_FORM: strcpy(form[e->g], e->f); make(e->g); break;
            case EV_TONE: tone[e->g] = e->a; make(e->g); break;
            case EV_ENV: v.env[e->g].a_ms = (uint16_t)e->a; v.env[e->g].d_ms = (uint16_t)e->b; v.env[e->g].s = (uint8_t)e->c; v.env[e->g].r_ms = (uint16_t)e->d; break;
            case EV_MIX: v.mix = (float)e->a / 100.0f; break;
            case EV_GLIDE: glide = e->a; break;
            case EV_NOTE:
                v.level = 0.64f * ((float)e->b / 127.0f) / 256.0f;
                e8_voice_note(&v, 440.0f * powf(2.0f, (float)(e->a - 69) / 12.0f), e->c, e->c && glide ? (uint32_t)(glide * 44) : 0u);
                break;
            case EV_OFF: e8_voice_off(&v); break;
            case EV_SPD: spd[e->g] = e->a; make(e->g); break;
            case EV_TRAMP: tr_on[e->g] = 1; tr_a[e->g] = e->a; tr_b[e->g] = e->b; tr_t0[e->g] = ms; tr_d[e->g] = e->c > 0 ? e->c : 1; break;
            case EV_MRAMP: mr_on = 1; mr_a = e->a; mr_b = e->b; mr_t0 = ms; mr_d = e->c > 0 ? e->c : 1; break;
            }
        }
        e8_voice_render(&v, out + i, (uint32_t)(N - i < 256 ? N - i : 256), 44100.0f);
    }
    for (i = 0; i < N; i++)
        pk = fabsf(out[i]) > pk ? fabsf(out[i]) : pk;
    {
        FILE *f = fopen(path, "wb");
        int32_t sr = SR, br = SR * 2, sz = N * 2;
        int16_t ch = 1, al = 2, bits = 16, fmt = 1;
        int32_t riff = 36 + sz, fl = 16;
        fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f);
        fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&al, 2, 1, f); fwrite(&bits, 2, 1, f);
        fwrite("data", 1, 4, f); fwrite(&sz, 4, 1, f);
        for (i = 0; i < N; i++) {
            int16_t s = (int16_t)(out[i] / (pk > 0 ? pk : 1) * 0.7f * 32767.0f);
            fwrite(&s, 2, 1, f);
        }
        fclose(f);
    }
    printf("%s\n", path);
}

#define F(ms, g, f) {ms, EV_FORM, g, f, 0, 0, 0, 0}
#define T(ms, g, t) {ms, EV_TONE, g, 0, t, 0, 0, 0}
#define E(ms, g, a, d, s, r) {ms, EV_ENV, g, 0, a, d, s, r}
#define M(ms, m) {ms, EV_MIX, 0, 0, m, 0, 0, 0}
#define N_(ms, key, vel, leg) {ms, EV_NOTE, 0, 0, key, vel, leg, 0}
#define O(ms) {ms, EV_OFF, 0, 0, 0, 0, 0, 0}
#define G(ms, gl) {ms, EV_GLIDE, 0, 0, gl, 0, 0, 0}
#define S(ms, g, sp) {ms, EV_SPD, g, 0, sp, 0, 0, 0}
#define TR(ms, g, a, b, d) {ms, EV_TRAMP, g, 0, a, b, d, 0}
#define MR(ms, a, b, d) {ms, EV_MRAMP, 0, 0, a, b, d, 0}
#define END {0, EV_END, 0, 0, 0, 0, 0, 0}

/* The startup sounds, v3 (the user liked 2 and 4's low fractal sound, not the jingles): t & t >> 8, the intro's own
 * triangle, low and soft, moving with the picture. A = the sound while the fractal grows, B = the same formula brighter
 * or faster, morphed in at the logo (2.6 s); the release fades it with the dissolve. No melody. */
/* 5. Fractal bloom: from a deep rumble the pitch rises two octaves while the tone opens; at the logo it morphs into
 *    the same pattern at double speed and brighter, then fades */
static const ev_t BLOOM[] = {F(0, 0, "t&t>>8"), T(0, 0, -100), E(0, 0, 500, 0, 100, 1800), F(0, 1, "t&t>>8"), S(0, 1, 7), T(0, 1, -40),
    E(0, 1, 500, 0, 100, 1800), M(0, 0), G(0, 2200), N_(0, 24, 110, 0), N_(60, 48, 110, 1), TR(0, 0, -100, -55, 2400),
    MR(2500, 0, 100, 700), O(3300), END};
/* 6. Fractal steps: the same sound jumps an octave as each level of the triangle appears (C1, C2, C3), the tone
 *    opening a little each time; in the zoom the pattern speeds up; at the logo it settles and fades */
static const ev_t STEPS[] = {F(0, 0, "t&t>>8"), T(0, 0, -100), E(0, 0, 300, 0, 100, 1600), F(0, 1, "t&t>>8"), S(0, 1, 8), T(0, 1, -50),
    E(0, 1, 300, 0, 100, 1600), M(0, 0), N_(0, 24, 110, 0), N_(600, 36, 110, 1), T(600, 0, -85), N_(1200, 48, 110, 1), T(1200, 0, -70),
    S(1800, 0, 6), S(2200, 0, 7), MR(2600, 0, 100, 400), O(3200), END};
/* 7. Fractal breath: a low drone whose tone opens and closes like a breath while the fractal grows; at the logo the
 *    pattern doubles its speed and the tone opens once more, then a long fade */
static const ev_t BREATH[] = {F(0, 0, "t&t>>8"), T(0, 0, -100), E(0, 0, 700, 0, 100, 2200), F(0, 1, "t&t>>8"), S(0, 1, 7), T(0, 1, -100),
    E(0, 1, 700, 0, 100, 2200), M(0, 0), N_(0, 31, 110, 0), TR(0, 0, -100, -50, 900), TR(900, 0, -50, -95, 900),
    TR(1800, 0, -95, -60, 800), MR(2600, 0, 100, 300), TR(2600, 1, -100, -45, 700), O(3100), END};

/* 8. Fractal bloom fitted to the final intro (XORBIT 0.1.21: 4.3 s, the splits 0.2 .. 1.8 s, the logo 1.8 s, the
 *    dissolve 3.9 .. 4.3 s): the rise of two octaves and the opening tone over the splits, the morph at the logo, the
 *    brighter pattern held (its tone opening a little more) under the logo, then the fade with the dissolve. The
 *    firmware plays the same (app.c intro_sound_run / intro_sound_tables) */
static const ev_t BLOOM_FIT[] = {F(0, 0, "(t+32768)&(t+32768)>>8"), T(0, 0, -100), E(0, 0, 40, 0, 100, 1400),
    F(0, 1, "(t+32768)&(t+32768)>>8"), S(0, 1, 7), T(0, 1, -40), E(0, 1, 40, 0, 100, 1400), M(0, 0), G(0, 1700),
    N_(0, 24, 110, 0), N_(30, 48, 110, 1), TR(0, 0, -100, -55, 1700), MR(1700, 0, 100, 500), TR(2100, 1, -40, -30, 800),
    O(2900), END};   /* (0.1.25: starts half way into t & t >> 8, where it is loud, with a 40 ms attack: heard from the
                      * first frame; the pattern comes round again at the logo) */

int main(int argc, char **argv)
{
    char p[512];
    const char *d = argc > 1 ? argv[1] : ".";
    snprintf(p, sizeof p, "%s/5-fractal-bloom.wav", d); render(p, BLOOM, 5);
    snprintf(p, sizeof p, "%s/6-fractal-steps.wav", d); render(p, STEPS, 5);
    snprintf(p, sizeof p, "%s/7-fractal-breath.wav", d); render(p, BREATH, 5);
    snprintf(p, sizeof p, "%s/8-fractal-bloom-fitted.wav", d); render(p, BLOOM_FIT, 5);
    return 0;
}
