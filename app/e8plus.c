/* XORBIT: making and changing formulas (e8plus.h). A port of a PC version's e8plus.c, sections "listening to a
 * formula", "making formulas: RANDOM and the mutations", "state, undo, history", page v2's dice and LOCK. Its sizes,
 * bands and tries are the PC's; the FM-1 adds a time limit (e8_clock) so a dice press never holds the screen long. */
#include "e8plus.h"

/* ------------------------------------------------------------------ the library --- */
/* (1.0: written in C's order of signs; CLATTER, RUMBLE and the four noise drums got the brackets that keep their old
 * sound: tests/codeconv.c checks every one against the old reader) */
const e8_lib_t E8_LIB[] = {
    {"ARCADE", "t*(t>>5|t>>8)", E8C_LEAD},    /* (0.2.72, the user: off the list (E8_LIB_HIDDEN); its number kept, as
                                                    * saves, looks and the host tests use it; was BUZZSAW, before that ARCADE) */
             {"FORTY TWO", "t*(42&t>>10)", E8C_LEAD},
    {"ROBOT TALK", "t*((t>>12|t>>8)&63&t>>4)", E8C_FX}, {"SPACE ARP", "t*(t>>11&t>>8&123&t>>3)", E8C_LEAD},
    {"SQUARES", "t&t>>8", E8C_PAD},                 {"GLITCH RAIN", "(t*5&t>>7)|(t*3&t>>10)", E8C_FX},
    {"SIERPINSKI", "t*(1+(t>>14&1))*((t&(t>>8&63))<1)", E8C_PAD},   /* (0.1.50: the triangle again and again, every other one an octave up: no quiet half; was t*((t&t>>8)<1)) */
    {"BUBBLES", "t*(t>>9|t>>13)&16", E8C_FX},       {"CLATTER", "(((t*9&t>>4|t*5)&t>>7|t*3)&t/1024)-1", E8C_FX},
    {"VIZNUT", "t*((t>>9|t>>13)&25&t>>6)", E8C_LEAD}, {"HAPPY CHIP", "t>>4|t>>5|t*2", E8C_LEAD},
    {"LASER", "t*(t>>10)", E8C_FX},                 {"WOBBLE", "t*(t>>5&t>>8)", E8C_FX},
    {"STAIRS", "t*(t>>11)&t>>3", E8C_PAD},          {"RUMBLE", "t>>6^(t>>8|t>>12|t)&63", E8C_BASS},
    {"PURE SAW", "t", E8C_BASS},                    {"SQUARE LEAD", "t&128", E8C_LEAD},
    {"OCTAVE HOP", "t*(1+(t>>13&1))", E8C_BASS},    {"CRUNCH BASS", "(t>>6|t|t>>(t>>16))*10+(t>>11&7)", E8C_BASS},
    {"BLEEPS", "t*(t>>8|t>>9)&46&t>>8^(t&t>>13|t>>6)", E8C_FX}, {"BUZZSAW", "(t*(t>>5|t>>8))>>(t>>16)", E8C_PAD},   /* (0.2.72, the user: was TWINKLE) */
    {"PRISM", "t*2&t>>6^t*3&t>>8", E8C_PAD},        /* (0.2.03, the user: it was SIERPINSKI's code with another look;
                                                    * now its own: two harmonics, gated apart, XORed: a shimmer) */
    /* one-shot drums (0.1.59, the user: more drums to play and sample): each starts at a key and dies away (the
     * shifts stop at a cut-off, as shifts past 31 would wrap and sound again) */
    {"KICK", "(((4096*t/(t+384)&128)>>(t>>11))-(64>>(t>>11)))*(t<16384)", E8C_DRUM},
    {"SNARE", "((((t>>2)*(t>>2)*(t>>2)>>8&255)-128)>>1+(t>>11))*(t<12000)+((((t*11/16+2048*t/(t+4096))&128)-64)>>(t>>10))*(t<4096)", E8C_DRUM},   /* (1.1, the user's pick A: NES-style, noise held
                                                    * 4 samples stepping down + a falling square snap; the old one's noise was not noise (metallic)) */
    {"CLOSED HAT", "(((t*t*t>>8&255)-128)*(2600-t>>4)*(2600-t>>4)>>15)*(t<2600)", E8C_DRUM},   /* (1.1, the user's pick A:
                                                    * plain white noise, a quick smooth fade (~60 ms); was HAT) */
    {"OPEN HAT", "(((t*t*(t>>5)&255)>>(t>>11))-(128>>(t>>11)))*(t<16384)", E8C_DRUM},
    {"CLAP", "((((t>>3)*(t>>3)*(t>>3)>>8&255)-128)*((t<1800)*(256>>(t%450>>6))+(1799<t)*(t<12000)*(12000-t)/48)>>8)", E8C_DRUM},   /* (1.1, the user's pick B: 8-bit, gritty noise held 8 samples:
                                                    * 4 bursts ~10 ms apart, then a tail) */
    {"TOM", "(((((t*7/16+4096*t/(t+16384))^-((t*7/16+4096*t/(t+16384))>>7&1))&127)*2-127)*(24000-t)>>15)*(t<24000)", E8C_DRUM},   /* (1.1, the user's pick B: a floor tom, a triangle 120 to 75 Hz; the old one
                                                    * was a square sweep, KICK's family) */
    {"RIM", "(((t*40&128)>>(t>>8))-(64>>(t>>8)))*(t<2048)", E8C_DRUM},
    {"COWBELL", "(((t*31/10&128)+(t*46/10&128)-128)*(16384-t)*7>>17)*(t<16384)", E8C_DRUM},   /* (1.1, the user's pick A: 808-style, two squares at
                                                    * 540 / 800 Hz; was 210 / 295) */
};
const int E8_NLIB = (int)(sizeof E8_LIB / sizeof *E8_LIB);
const char *const E8_CAT_NAME[E8C_N] = {"PAD", "LEAD", "BASS", "DRUM", "FX"};
const char *const E8_MV_NAME[E8_NMV] = {"TWEAK", "RHYTHM", "PITCH", "WILD"};

/* ------------------------------------------------------------------ text --- */
int e8s_len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}
void e8s_cpy(char *d, const char *s, int max)
{
    int i = 0;
    if (d == s)
        return;
    for (; s[i] && i < max - 1; i++)
        d[i] = s[i];
    d[i] = 0;
}
int e8s_eq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
const char *e8s_find(const char *s, const char *sub)
{
    int i, j;
    if (!sub[0])
        return s;
    for (i = 0; s[i]; i++) {
        for (j = 0; sub[j] && s[i + j] == sub[j]; j++)
            ;
        if (!sub[j])
            return s + i;
    }
    return 0;
}
static int has(const char *s, char c)
{
    for (; *s; s++)
        if (*s == c)
            return 1;
    return 0;
}
static int isdig(char c) { return c >= '0' && c <= '9'; }
int e8s_atoi(const char *s)
{
    int64_t v = 0;
    while (*s == ' ')
        s++;
    while (isdig(*s)) {
        if (v < 100000000000LL)
            v = v * 10 + (*s - '0');
        s++;
    }
    return v > 2147483647LL ? 2147483647 : (int)v;
}
void e8s_int(char *b, int32_t v)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -(int64_t)v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}
/* builders into a buffer of E8_LEN: cut at 127 letters, as snprintf does */
static void cat(char *o, const char *s)
{
    int n = e8s_len(o);
    while (*s && n < E8_LEN - 1)
        o[n++] = *s++;
    o[n] = 0;
}
static void catn(char *o, const char *s, int k)
{
    int n = e8s_len(o);
    while (k-- > 0 && *s && n < E8_LEN - 1)
        o[n++] = *s++;
    o[n] = 0;
}
static void cati(char *o, int32_t v)
{
    char t[12];
    e8s_int(t, v);
    cat(o, t);
}
/* o = f with f[at .. at+len) replaced by w */
static void put(char *o, const char *f, int at, int len, const char *w)
{
    char t[E8_LEN];
    t[0] = 0;
    catn(t, f, at);
    cat(t, w);
    cat(t, f + at + len);
    e8s_cpy(o, t, E8_LEN);
}

/* ------------------------------------------------------------------ listening --- */
e8_prog_t e8_tmp[2];                     /* (0.3.21, the user: RAM was full: the listening helpers each kept an 804 B
                                          * program of their own; they share these two now. None calls another while
                                          * it holds one: e8_differs takes both, vis_recipe [1] (it calls e8_fp, which
                                          * takes [0]), the rest [0]) */
int e8_reads(const char *f)
{
    return e8_parse(f, &e8_tmp[0]) < 0;
}
uint32_t e8_scratch32[2048];
#define fp_v ((uint8_t *)e8_scratch32)   /* (1.1: the shared scratch, e8plus.h) */
static int sounds(const e8_prog_t *p)    /* enough different values and changes to be heard */
{
    uint8_t seen[256];
    int kinds = 0, changes = 0, last = -1, i;
    for (i = 0; i < 256; i++)
        seen[i] = 0;
    e8_eval_bytes(p, 0, 3, fp_v, 5462);      /* t = 0, 3 .. 16383 */
    for (i = 0; i < 5462; i++) {
        int v = fp_v[i];
        if (!seen[v]) {
            seen[v] = 1;
            kinds++;
        }
        if (v != last)
            changes++;
        last = v;
    }
    return kinds >= 6 && changes >= 200;
}
static void fp_prog(const e8_prog_t *p, e8_fp_t *o)
{
    static const int L[12] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2000};
    int i, k;
    int32_t sum = 0, mad = 0;
    float mean, var = 0.0f;
    for (k = 0; k < 8; k++)
        o->hist[k] = 0.0f;
    e8_eval_bytes(p, 0, 2, fp_v, 8192);
    for (i = 0; i < 8192; i++) {
        sum += fp_v[i];
        o->hist[fp_v[i] >> 5] += 1.0f / 8192.0f;
        if (i)
            mad += fp_v[i] > fp_v[i - 1] ? fp_v[i] - fp_v[i - 1] : fp_v[i - 1] - fp_v[i];
    }
    mean = (float)sum / 8192.0f;
    o->mad = (float)mad / 8191.0f / 128.0f;
    for (i = 0; i < 4096; i++)
        var += ((float)fp_v[i] - mean) * ((float)fp_v[i] - mean);
    for (k = 0; k < 12; k++) {
        float c = 0.0f;
        for (i = 0; i < 4096; i++)
            c += ((float)fp_v[i] - mean) * ((float)fp_v[i + L[k]] - mean);
        o->ac[k] = var > 1.0f ? c / var : 0.0f;
    }
    o->ok = 1;
}
void e8_fp(const char *f, e8_fp_t *o)
{
    e8_prog_t *p = &e8_tmp[0];
    o->ok = 0;
    if (e8_parse(f, p) >= 0)
        return;
    fp_prog(p, o);
}
static float fabs_(float x) { return x < 0.0f ? -x : x; }
float e8_fp_dist(const e8_fp_t *a, const e8_fp_t *b)
{
    float h = 0.0f, r = 0.0f;
    int k;
    for (k = 0; k < 8; k++)
        h += fabs_(a->hist[k] - b->hist[k]);
    for (k = 0; k < 12; k++)
        r += fabs_(a->ac[k] - b->ac[k]);
    return h * 0.25f + fabs_(a->mad - b->mad) * 0.8f + r / 12.0f * 1.2f;
}
static int noisy(const e8_fp_t *x)          /* hiss: nothing repeats from 8 samples up, and it jumps around */
{
    float best = 0.0f;
    int k;
    for (k = 3; k < 12; k++)
        if (x->ac[k] > best)
            best = x->ac[k];
    return best < 0.2f && x->mad > 0.3f;
}
static int match(const char *s, int i)
{
    int d = 0, j;
    for (j = i; s[j]; j++) {
        if (s[j] == '(')
            d++;
        else if (s[j] == ')' && --d == 0)
            return j;
    }
    return -1;
}
static void del(char *f, int i)
{
    for (; f[i]; i++)
        f[i] = f[i + 1];
}
/* out go brackets round a single t or number, a pair right inside another, and one round the whole formula */
static void tidy(char *f)
{
    int changed = 1, guard;
    for (guard = 0; changed && guard < 64; guard++) {
        int L = e8s_len(f), i;
        changed = 0;
        for (i = 0; i < L && !changed; i++) {
            int j, atom, k, dbl, whole;
            if (f[i] != '(')
                continue;
            j = match(f, i);
            if (j < 0)
                return;
            atom = j > i + 1;
            for (k = i + 1; k < j && atom; k++)
                if (!(isdig(f[k]) || f[k] == 't'))
                    atom = 0;
            dbl = f[i + 1] == '(' && match(f, i + 1) == j - 1;
            whole = i == 0 && j == L - 1;
            if (atom || dbl || whole) {
                del(f, j);
                del(f, i);
                changed = 1;
            }
        }
    }
}
/* a made formula: worth playing? (short, has t, reads, is heard, no hiss, the right size of change) */
static int good(const char *o, const e8_fp_t *from, float dmin, float dmax, float *dist)
{
    e8_prog_t *p = &e8_tmp[0];
    e8_fp_t y;
    float d;
    if (!o[0] || e8s_len(o) > E8_SHORT || !has(o, 't') || e8_parse(o, p) >= 0 || !sounds(p))
        return 0;
    fp_prog(p, &y);
    if (noisy(&y))
        return 0;
    d = from && from->ok ? e8_fp_dist(from, &y) : 1.0f;
    if (dist)
        *dist = d;
    return d >= dmin && d <= dmax;
}

/* ------------------------------------------------------------------ making formulas --- */
static uint32_t rng_s = 12345;
uint32_t (*e8_clock)(void);
void e8_seed(uint32_t s) { rng_s ^= s * 2654435761u; }
static int rnd(int n)
{
    rng_s = rng_s * 1103515245u + 12345u + (e8_clock ? e8_clock() : 0u);
    return (int)((rng_s >> 8) % (uint32_t)(n > 0 ? n : 1));
}
static int late(uint32_t t0, uint32_t ms) { return e8_clock && e8_clock() - t0 > ms; }

static void gen(char *o, int d)   /* a random piece: t, t>>N, t*N, N, or (piece OP piece) */
{
    static const char *const OP[] = {"|", "&", "^", "+", "-", "*", "|", "&"};
    o[0] = 0;
    if (d <= 0 || rnd(10) < 3) {
        switch (rnd(5)) {
        case 0: cat(o, "t"); break;
        case 1:
        case 2: cat(o, "t>>"); cati(o, 3 + rnd(11)); break;
        case 3: cat(o, "t*"); cati(o, 2 + rnd(14)); break;
        default: {
            static const int K[] = {7, 15, 31, 42, 63, 99, 123, 127};
            cati(o, K[rnd(8)]);
        }
        }
        return;
    }
    {
        char a[E8_LEN], b[E8_LEN];
        gen(a, d - 1);
        gen(b, d - 1);
        cat(o, "(");
        cat(o, a);
        cat(o, OP[rnd(8)]);
        cat(o, b);
        cat(o, ")");
    }
}

int e8_random(char *o)
{
    int tries;
    uint32_t t0 = e8_clock ? e8_clock() : 0;
    for (tries = 0; tries < 60 && !late(t0, 900); tries++) {
        char a[E8_LEN], b[E8_LEN];
        gen(a, 2);
        gen(b, 1);
        o[0] = 0;
        switch (rnd(4)) {
        case 0: cat(o, "t*("); cat(o, a); cat(o, "&t>>"); cati(o, 4 + rnd(9)); cat(o, ")"); break;
        case 1: cat(o, "t*(t>>"); cati(o, 3 + rnd(8)); cat(o, "|t>>"); cati(o, 6 + rnd(8)); cat(o, ")&"); cat(o, b); break;
        case 2: cat(o, "("); cat(o, a); cat(o, ")|("); cat(o, b); cat(o, ")"); break;
        default: cat(o, "t*"); cat(o, a); break;
        }
        {                                          /* (1.0: these pieces are put together in the old order of signs, as
                                                    * the dice were made: written in the new one, the same sound) */
            char c[E8_LEN];
            if (e8_convert_old(o, c, E8_LEN) == 1)
                e8s_cpy(o, c, E8_LEN);
        }
        tidy(o);
        if (good(o, 0, 0.0f, 9.0f, 0))
            return 1;
    }
    return 0;
}

int e8_nums(const char *f, int *at, int *len, int max)
{
    int k = 0, i;
    for (i = 0; f[i] && k < max; i++)
        if (isdig(f[i]) && (i == 0 || !isdig(f[i - 1]))) {
            at[k] = i;
            len[k] = 0;
            while (isdig(f[i + len[k]]))
                len[k]++;
            k++;
        }
    return k;
}
static int is_ts(const char *f, int i) { return f[i] == 't'; }

enum { K_NUDGE, K_TWIST, K_LAYER, K_WILD, K_SHIFT, K_SPEED, K_MASK, K_STRIP };
static int mut_once(const char *f, char *o, int type)
{
    int at[32], len[32], k, i;
    switch (type) {
    case K_NUDGE: {   /* one or two numbers a little up / down (never under 1) */
        int r, reps = 1 + rnd(2);
        e8s_cpy(o, f, E8_LEN);
        for (r = 0; r < reps; r++) {
            int j, v, d;
            char num[12];
            if (!(k = e8_nums(o, at, len, 32)))
                return 0;
            j = rnd(k);
            v = e8s_atoi(o + at[j]);
            d = 1 + rnd(v / 4 + 1);
            v = rnd(2) ? v + d : v - d;
            if (v < 1)
                v = 1;
            e8s_int(num, v);
            put(o, o, at[j], len[j], num);
        }
        return 1;
    }
    case K_TWIST: {   /* one sign for another of its kind */
        static const char *const FROM[] = {"&", "|", "^", "+", "-", ">>", "*"};
        static const char *const TO[][3] = {{"|", "^", "+"}, {"&", "^", "+"}, {"|", "&", "-"}, {"^", "|", "-"},
                                            {"+", "^", "|"}, {"<<", ">>", ">>"}, {"&", "|", "^"}};
        int pos[64], which[64], c = 0, w, j;
        for (i = 0; f[i] && c < 64; i++)
            for (w = 0; w < 7; w++) {
                int l = e8s_len(FROM[w]), m;
                for (m = 0; m < l && f[i + m] == FROM[w][m]; m++)
                    ;
                if (m == l && !(l == 1 && (f[i] == '<' || f[i] == '>')) &&
                    !(w < 5 && (f[i + 1] == '<' || f[i + 1] == '>'))) {
                    pos[c] = i;
                    which[c++] = w;
                    break;
                }
            }
        if (!c)
            return 0;
        j = rnd(c);
        w = which[j];
        put(o, f, pos[j], e8s_len(FROM[w]), TO[w][rnd(3)]);
        return 1;
    }
    case K_LAYER: {   /* a second part on top; a long formula first loses one of its outer parts */
        static const char *const JOIN[] = {"|", "^", "+"};
        char b[E8_LEN], base[E8_LEN];
        gen(b, 1);
        {                                          /* (1.0: the piece in the new order, the same sound: as RANDOM's) */
            char c[E8_LEN];
            if (e8_convert_old(b, c, E8_LEN) == 1)
                e8s_cpy(b, c, E8_LEN);
        }
        if (!has(b, 't')) {
            b[0] = 0;
            cat(b, "t>>");
            cati(b, 3 + rnd(9));
        }
        e8s_cpy(base, f, E8_LEN);
        if (e8s_len(base) + e8s_len(b) + 5 > E8_SHORT) {
            char cut[E8_LEN];
            if (!mut_once(base, cut, K_STRIP))
                return 0;
            e8s_cpy(base, cut, E8_LEN);
        }
        o[0] = 0;
        cat(o, "(");
        cat(o, base);
        cat(o, ")");
        cat(o, JOIN[rnd(3)]);
        cat(o, "(");
        cat(o, b);
        cat(o, ")");
        return 1;
    }
    case K_SHIFT: {   /* one >> or << amount a step or two up / down (1-24) */
        int pos[32], c = 0, j, l = 0, v;
        char num[8];
        for (i = 0; f[i] && f[i + 1] && c < 32; i++)
            if ((f[i] == '>' && f[i + 1] == '>') || (f[i] == '<' && f[i + 1] == '<')) {
                int m = i + 2;
                while (f[m] == ' ')
                    m++;
                if (isdig(f[m]))
                    pos[c++] = m;
                i++;
            }
        if (!c)
            return 0;
        j = pos[rnd(c)];
        while (isdig(f[j + l]))
            l++;
        v = e8s_atoi(f + j) + (rnd(2) ? 1 : -1) * (1 + rnd(2));
        v = v < 1 ? 1 : v > 24 ? 24 : v;
        e8s_int(num, v);
        put(o, f, j, l, num);
        return 1;
    }
    case K_SPEED: {   /* one t faster or slower */
        static const char *const SP[] = {"(t*2)", "(t*3)", "(t>>1)", "(t*3/2)", "(t*5/4)"};
        int ts[32], c = 0;
        for (i = 0; f[i] && c < 32; i++)
            if (is_ts(f, i))
                ts[c++] = i;
        if (!c)
            return 0;
        put(o, f, ts[rnd(c)], 1, SP[rnd(5)]);
        return 1;
    }
    case K_MASK: {    /* a part kept to a few bits: (formula)&N, or one t as (t&N) */
        static const int K[] = {31, 63, 127, 85, 170, 255};
        int kk = K[rnd(6)];
        if (rnd(2)) {
            o[0] = 0;
            cat(o, "(");
            cat(o, f);
            cat(o, ")&");
            cati(o, kk);
        } else {
            int ts[32], c = 0;
            char w[16];
            for (i = 0; f[i] && c < 32; i++)
                if (is_ts(f, i))
                    ts[c++] = i;
            if (!c)
                return 0;
            w[0] = 0;
            cat(w, "(t&");
            cati(w, kk * 16 + 15);
            cat(w, ")");
            put(o, f, ts[rnd(c)], 1, w);
        }
        return 1;
    }
    case K_STRIP: {   /* one side of a | ^ & + - at the outside goes (inside a bracket round everything, if any) */
        char inner[E8_LEN];
        const char *g = f;
        int L = e8s_len(f), ops[32], c = 0, d = 0, j;
        if (L > 2 && f[0] == '(' && f[L - 1] == ')') {
            int dd = 0, whole = 1;
            for (i = 0; i < L && whole; i++) {
                if (f[i] == '(')
                    dd++;
                else if (f[i] == ')' && --dd == 0 && i != L - 1)
                    whole = 0;
            }
            if (whole) {
                inner[0] = 0;
                catn(inner, f + 1, L - 2);
                g = inner;
            }
        }
        for (i = 0; g[i] && c < 32; i++) {
            if (g[i] == '(')
                d++;
            else if (g[i] == ')')
                d--;
            else if (!d && i > 0 && (g[i] == '|' || g[i] == '^' || g[i] == '&' || g[i] == '+' || g[i] == '-'))
                ops[c++] = i;
        }
        if (!c)
            return 0;
        j = ops[rnd(c)];
        o[0] = 0;
        if (rnd(2))
            catn(o, g, j);
        else
            cat(o, g + j + 1);
        return 1;
    }
    default: {        /* WILD: two or three of the others, and maybe the speed */
        static const char *const SP[] = {"(t*2)", "(t*3)", "(t>>1)", "(t*3/2)"};
        char a[E8_LEN], b[E8_LEN];
        int r, reps = 2 + rnd(2), ts[32], c = 0;
        e8s_cpy(a, f, E8_LEN);
        for (r = 0; r < reps; r++)
            if (mut_once(a, b, rnd(3)))
                e8s_cpy(a, b, E8_LEN);
        for (i = 0; a[i] && c < 32; i++)
            if (a[i] == 't' || a[i] == 'T')
                ts[c++] = i;
        if (c && rnd(2)) {
            put(b, a, ts[rnd(c)], 1, SP[rnd(4)]);
            e8s_cpy(a, b, E8_LEN);
        }
        e8s_cpy(o, a, E8_LEN);
        return 1;
    }
    }
}

/* PITCH: every t becomes one wrapper (t*A/B) with the pattern's whole ratio, snapped to musical ratios 1/4 .. 4; a
 * wrapper made before is read back first so the ratios combine instead of nesting */
static int gcd(int a, int b)
{
    while (b) {
        int r = a % b;
        a = b;
        b = r;
    }
    return a < 1 ? 1 : a;
}
static int wrapper(const char *c, int *a, int *b)   /* "(t*A/B)", "(t*A)" or "(t>>1)" at c: its length, 0 = none */
{
    int i = 3, x = 0, y = 0, nd = 0;
    if (c[0] == '(' && c[1] == 't' && c[2] == '>' && c[3] == '>' && c[4] == '1' && c[5] == ')') {
        *a = 1;
        *b = 2;
        return 6;
    }
    if (!(c[0] == '(' && c[1] == 't' && c[2] == '*'))
        return 0;
    while (isdig(c[i]) && nd < 9)
        x = x * 10 + (c[i++] - '0'), nd++;
    if (!nd || x <= 0)
        return 0;
    if (c[i] == ')') {
        *a = x;
        *b = 1;
        return i + 1;
    }
    if (c[i] != '/')
        return 0;
    i++;
    nd = 0;
    while (isdig(c[i]) && nd < 9)
        y = y * 10 + (c[i++] - '0'), nd++;
    if (!nd || y <= 0 || c[i] != ')')
        return 0;
    *a = x;
    *b = y;
    return i + 1;
}
static int pitch_once(const char *f, char *o)
{
    static const int R[5][2] = {{2, 1}, {3, 2}, {4, 3}, {1, 2}, {3, 4}};
    static const int M[11][2] = {{1, 4}, {1, 3}, {1, 2}, {2, 3}, {3, 4}, {1, 1}, {4, 3}, {3, 2}, {2, 1}, {3, 1}, {4, 1}};
    int A = 1, B = 1, pass, g, bi = 5, k;
    char base[E8_LEN], src[E8_LEN], w[24];
    float bd = 1e30f;
    const int *r;
    e8s_cpy(src, f, E8_LEN);
    for (pass = 0; pass < 6; pass++) {
        int found = 0, n = 0;
        const char *c = src;
        while (*c && n + 1 < E8_LEN) {
            int a, b, l = wrapper(c, &a, &b);
            if (l) {
                if (!found) {
                    A *= a;
                    B *= b;
                    g = gcd(A, B);
                    A /= g;
                    B /= g;
                }
                found++;
                base[n++] = 't';
                c += l;
            } else {
                base[n++] = *c++;
            }
        }
        base[n] = 0;
        e8s_cpy(src, base, E8_LEN);
        if (!found)
            break;
        if (A > 1000000 || B > 1000000) {
            A = B = 1;
        }
    }
    if (A > 8 * B || B > 8 * A)
        A = B = 1;
    r = R[rnd(5)];
    A *= r[0];
    B *= r[1];
    g = gcd(A, B);
    A /= g;
    B /= g;
    for (k = 0; k < 11; k++) {   /* the nearest musical ratio (|log| distance, as a ratio of ratios) */
        float q = ((float)M[k][0] * (float)B) / ((float)M[k][1] * (float)A);
        float dd = q >= 1.0f ? q : 1.0f / q;
        if (dd < bd) {
            bd = dd;
            bi = k;
        }
    }
    A = M[bi][0];
    B = M[bi][1];
    if (A > 4 * B || B > 4 * A)
        return 0;
    w[0] = 0;
    if (A == B)
        e8s_cpy(w, "t", 24);
    else {
        char t[12];
        e8s_cpy(w, "(t*", 24);
        e8s_int(t, A);
        e8s_cpy(w + e8s_len(w), t, 12);
        if (B != 1) {
            int n = e8s_len(w);
            w[n] = '/';
            w[n + 1] = 0;
            e8s_int(t, B);
            e8s_cpy(w + e8s_len(w), t, 12);
        }
        k = e8s_len(w);
        w[k] = ')';
        w[k + 1] = 0;
    }
    {
        int n = 0, wl = e8s_len(w);
        const char *c;
        for (c = base; *c && n + wl + 1 < E8_LEN; c++) {
            if (*c == 't') {
                int m;
                for (m = 0; m < wl; m++)
                    o[n++] = w[m];
            } else {
                o[n++] = *c;
            }
        }
        o[n] = 0;
        return n > 0;
    }
}

static int move_depth;
static int do_move(const char *f, char *o, int mv)
{
    static const float DMIN[E8_NMV] = {0.02f, 0.06f, 0.04f, 0.25f}, DMAX[E8_NMV] = {0.22f, 9.0f, 9.0f, 9.0f};
    e8_fp_t from;
    char best[E8_LEN];
    float bestd = -1.0f, target = (DMIN[mv] + (DMAX[mv] < 5.0f ? DMAX[mv] : DMIN[mv] * 2.0f)) / 2.0f;
    int tries;
    uint32_t t0 = e8_clock ? e8_clock() : 0;
    e8_fp(f, &from);
    best[0] = 0;
    for (tries = 0; tries < 80 && !late(t0, 700); tries++) {
        char c[E8_LEN];
        int ok = 0;
        float d = 0.0f;
        switch (mv) {
        case E8_MV_TWEAK: ok = mut_once(f, c, rnd(3) ? K_NUDGE : K_SHIFT); break;
        case E8_MV_RHYTHM: {
            static const int K[4] = {K_SHIFT, K_MASK, K_TWIST, K_SHIFT};
            ok = mut_once(f, c, K[rnd(4)]);
        } break;
        case E8_MV_PITCH: ok = pitch_once(f, c); break;
        default: ok = mut_once(f, c, rnd(3) ? K_WILD : K_LAYER); break;
        }
        if (ok)
            tidy(c);
        if (!ok || e8s_eq(c, f))
            continue;
        if (good(c, &from, DMIN[mv], DMAX[mv], &d)) {
            e8s_cpy(o, c, E8_LEN);
            return 1;
        }
        if (d > 0.01f && good(c, &from, 0.01f, 9.0f, &d) &&
            (bestd < 0.0f || fabs_(d - target) < fabs_(bestd - target))) {
            e8s_cpy(best, c, E8_LEN);
            bestd = d;
        }
    }
    if (bestd >= 0.0f) {
        e8s_cpy(o, best, E8_LEN);
        return 1;
    }
    if (e8s_len(f) > 40 && !move_depth) {   /* no room: trim one outer part and try the move on that, once */
        int t2;
        for (t2 = 0; t2 < 8; t2++) {
            char g[E8_LEN];
            if (mut_once(f, g, K_STRIP)) {
                tidy(g);
                if (e8s_len(g) < e8s_len(f) && good(g, 0, 0.0f, 9.0f, 0)) {
                    int ok;
                    move_depth = 1;
                    ok = do_move(g, o, mv);
                    move_depth = 0;
                    if (ok)
                        return 1;
                }
            }
        }
    }
    return 0;
}

static int locks_kept(const char *o, char locks[][E8_LEN], int nlock)
{
    int k;
    for (k = 0; k < nlock; k++)
        if (!e8s_find(o, locks[k]))
            return 0;
    return 1;
}

int e8_dice(const char *f, char *o, int mv, int big, char locks[][E8_LEN], int nlock)
{
    int tries;
    uint32_t t0 = e8_clock ? e8_clock() : 0;
    if (mv < 0 || mv >= E8_NMV || !f[0] || !e8_reads(f))
        return 0;
    for (tries = 0; tries < (nlock ? 14 : 1) && !late(t0, 1500); tries++) {   /* (the FM-1: 1.5 s at most) */
        char a[E8_LEN], b[E8_LEN];
        if (!do_move(f, a, mv))
            continue;
        if (big && do_move(a, b, mv) && !e8s_eq(b, f))   /* (BIG: the move twice; a second move back home keeps the first) */
            e8s_cpy(a, b, E8_LEN);
        if (locks_kept(a, locks, nlock)) {
            e8s_cpy(o, a, E8_LEN);
            return 1;
        }
    }
    return 0;
}

int e8_drift(const char *f, char *o, char locks[][E8_LEN], int nlock)
{
    e8_fp_t from;
    int tries;
    uint32_t t0 = e8_clock ? e8_clock() : 0;
    if (!f[0] || !e8_reads(f))
        return 0;
    e8_fp(f, &from);
    for (tries = 0; tries < 60 && !late(t0, 300); tries++)
        if (mut_once(f, o, K_NUDGE) && (tidy(o), !e8s_eq(o, f)) && good(o, &from, 0.015f, 9.0f, 0) &&
            locks_kept(o, locks, nlock))
            return 1;                              /* (a nudge on a locked number: try another) */
    return 0;
}

/* ------------------------------------------------------------------ numbers --- */
static int after_shift(const char *f, int at)
{
    int b = at - 1;
    while (b >= 0 && f[b] == ' ')
        b--;
    return b >= 1 && ((f[b] == '>' && f[b - 1] == '>') || (f[b] == '<' && f[b - 1] == '<'));
}
void e8_num_range(const char *f, int i, int32_t *lo, int32_t *hi)
{
    int at[48], len[48], k = e8_nums(f, at, len, 48);
    int32_t v;
    *lo = 0;
    *hi = 255;
    if (i < 0 || i >= k)
        return;
    v = e8s_atoi(f + at[i]);
    if (after_shift(f, at[i]))
        *hi = 31;
    else if (v > 255)
        *hi = 4095;
    if (v > *hi)
        *hi = v;
}
int e8_num_set(const char *f, int i, int32_t v, char *o)
{
    int at[48], len[48], k = e8_nums(f, at, len, 48);
    char num[12], t[E8_LEN];
    if (i < 0 || i >= k)
        return 0;
    v = v < 0 ? 0 : after_shift(f, at[i]) && v > 31 ? 31 : v > 65535 ? 65535 : v;
    e8s_int(num, v);
    put(t, f, at[i], len[i], num);
    if (e8s_len(t) >= E8_LEN - 1 || e8s_eq(t, f) || !e8_reads(t))
        return 0;
    e8s_cpy(o, t, E8_LEN);
    return 1;
}

static const char *const SIGNS[11] = {"+", "-", "*", "/", "%", "&", "|", "^", "<<", ">>", "<"};
static int sign_at(const char *f, int i)          /* the sign's length at f[i], 0 = none */
{
    char c = f[i];
    if ((c == '<' || c == '>') && f[i + 1] == c)
        return 2;
    return c == '+' || c == '-' || c == '*' || c == '/' || c == '%' || c == '&' || c == '|' || c == '^' || c == '<';
}
int e8_tokens(const char *f, int *at, int *len, uint8_t *kind, int *num, int max)
{
    int k = 0, i = 0, nn = 0;
    while (f[i] && k < max) {
        int l;
        if (isdig(f[i])) {
            at[k] = i;
            l = 0;
            while (isdig(f[i + l]))
                l++;
            len[k] = l;
            kind[k] = 0;
            num[k] = nn++;
            k++;
            i += l;
        } else if ((l = sign_at(f, i)) > 0) {
            at[k] = i;
            len[k] = l;
            kind[k] = 1;
            num[k] = -1;
            k++;
            i += l;
        } else {
            i++;
        }
    }
    return k;
}
int e8_audible(const char *f)
{
    e8_prog_t *pp = &e8_tmp[0];
    uint8_t seen[256];
    int t, i, kinds = 0, changes = 0, last = -1;
    if (e8_parse(f, pp) >= 0)
        return 0;
    for (i = 0; i < 256; i++)
        seen[i] = 0;
    for (t = 0; t < 65536; t += 5) {
        int v;
        if (t % 1280 == 0)                   /* (256 at a time: the fast path) */
            e8_eval_bytes(pp, t, 5, fp_v, t + 1280 <= 65536 ? 256 : (65536 - t + 4) / 5);
        v = fp_v[t % 1280 / 5];
        if (!seen[v]) {
            seen[v] = 1;
            kinds++;
        }
        if (v != last)
            changes++;
        last = v;
    }
    return kinds >= 2 && changes >= 2;   /* (silence: one value all through; anything that moves can be heard) */
}
int e8_differs(const char *a, const char *b)
{
    e8_prog_t *p = &e8_tmp[0], *q = &e8_tmp[1];
    int i;
    if (e8_parse(a, p) >= 0 || e8_parse(b, q) >= 0)
        return 1;
    {
        int32_t *tv = (int32_t *)e8_scratch32 + 1024;   /* (1.1: the scratch's upper half; fp_v uses bytes 0 .. 2047) */
        for (i = 0; i < 1024; i++)
            tv[i] = (int32_t)((uint32_t)i * 64u + (uint32_t)(i * 7 & 63));
        e8_eval_list(p, tv, fp_v, 1024);
        e8_eval_list(q, tv, fp_v + 1024, 1024);
        for (i = 0; i < 1024; i++)
            if (fp_v[i] != fp_v[1024 + i])
                return 1;
    }
    return 0;
}
int e8_sign_step(const char *f, int at, int len, int dir, char *o)
{
    int s = -1, k, n;
    char cur[3] = {f[at], len > 1 ? f[at + 1] : 0, 0}, t[E8_LEN];
    for (k = 0; k < 11; k++)
        if (e8s_eq(SIGNS[k], cur))
            s = k;
    if (s < 0)
        return 0;
    for (n = 1; n < 11; n++) {   /* the next sign along that reads (and stays short enough) */
        k = ((s + (dir > 0 ? n : -n)) % 11 + 11) % 11;
        put(t, f, at, len, SIGNS[k]);
        if (e8s_len(t) < E8_LEN - 1 && e8_audible(t) && e8_differs(t, f)) {   /* (heard, and a change you hear) */
            e8s_cpy(o, t, E8_LEN);
            return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ undo, redo, the last 8 --- */
void e8h_add(e8_hist_t *h, const char *f)
{
    int i;
    for (i = 0; i < h->nhist; i++)
        if (e8s_eq(h->hist[i], f)) {   /* no repeats: it moves to the front */
            for (; i < h->nhist - 1; i++)
                e8s_cpy(h->hist[i], h->hist[i + 1], E8_LEN);
            h->nhist--;
            break;
        }
    for (i = E8_HIST - 1; i > 0; i--)
        e8s_cpy(h->hist[i], h->hist[i - 1], E8_LEN);
    e8s_cpy(h->hist[0], f, E8_LEN);
    if (h->nhist < E8_HIST)
        h->nhist++;
    h->back = 0;
}
static void push(char st[][E8_LEN], int *n, const char *f)
{
    int i;
    if (*n == E8_UNDO) {
        for (i = 0; i < E8_UNDO - 1; i++)
            e8s_cpy(st[i], st[i + 1], E8_LEN);
        (*n)--;
    }
    e8s_cpy(st[(*n)++], f, E8_LEN);
}
void e8h_use(e8_hist_t *h, const char *was, const char *now)
{
    if (was[0] && !e8s_eq(was, now))
        push(h->undo, &h->nundo, was);
    h->nredo = 0;
    e8h_add(h, now);
}
int e8h_undo(e8_hist_t *h, const char *cur, char *o, int redo)
{
    char (*from)[E8_LEN] = redo ? h->redo : h->undo, (*to)[E8_LEN] = redo ? h->undo : h->redo;
    int *nf = redo ? &h->nredo : &h->nundo, *nt = redo ? &h->nundo : &h->nredo;
    if (!*nf)
        return 0;
    e8s_cpy(o, from[--*nf], E8_LEN);
    push(to, nt, cur);
    return 1;
}
void e8h_drop(e8_hist_t *h, int i)
{
    if (i < 0 || i >= h->nundo)
        return;
    for (; i < h->nundo - 1; i++)
        e8s_cpy(h->undo[i], h->undo[i + 1], E8_LEN);
    h->nundo--;
}
int e8h_back(e8_hist_t *h, const char *cur, char *o)
{
    int k;
    if (h->nhist < 2)
        return 0;
    for (k = 0; k < h->nhist; k++) {
        h->back = (h->back + 1) % h->nhist;
        if (!e8s_eq(h->hist[h->back], cur)) {
            e8s_cpy(o, h->hist[h->back], E8_LEN);
            push(h->undo, &h->nundo, cur);
            h->nredo = 0;
            return 1;
        }
    }
    return 0;
}
