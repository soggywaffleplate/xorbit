/* dollj: the SONG engine (dollj.h). A JavaScript subset for bytebeat songs: read once (tokens, then a recursive-descent
 * reader that writes a stack code), then run each sample. Values are single floats with a kind (number, list, function,
 * string, one character, Math, a built-in, a method of a list); lists made while a sample runs live in a scratch heap
 * that starts again each sample; the lists written in the code (all numbers or lists) are made once. Variables not
 * declared are the song's own and keep their values from sample to sample, as in the browser. */
#include "dollj.h"
#ifdef DJ_PROF
unsigned long dj_prof[128], dj_bicnt[40], dj_pair[128][128];
static int dj_lastop;
#endif
#include <stdint.h>
#define inline inline __attribute__((always_inline))   /* (0.1.92: fastmath's helpers inlined into the RAM code: an
                                                    * out-of-line copy would sit in the flash, out of its reach) */
#include "fastmath.h"
#undef inline
#include "plat.h"
/* (0.1.92: the running part in RAM, out of the flash cache's way; what both parts use is inlined into each) */
#define DJ_RAM PLAT_RAM_CODE __attribute__((noinline))
#define DJ_IN static inline __attribute__((always_inline))
#define DJ_COLD static __attribute__((noinline))  /* (0.2.26: the RAM code's room: rare parts in the flash, called through
                                                     * PLAT_FAR from the RAM code (out of a direct call's reach)) */

enum { K_NUM, K_ARR, K_FUN, K_STR, K_CH, K_MATH, K_BI, K_METH, K_KARR };   /* (0.2.26: K_KARR a kept list,
                                                     * dollj_kept.inc) */
typedef struct { float n; uint16_t r; uint8_t k, x; } dv;          /* x: a method's own number */
typedef struct { uint16_t len, cap; dv e[1]; } darr;               /* (allocated with its elements after it) */

enum {
    O_K, O_UND, O_STR, O_ARRK, O_GG, O_SG, O_GL, O_SL, O_BI, O_MATH, O_POP, O_DUP,
    O_ADD, O_SUB, O_MUL, O_DIV, O_MOD, O_POW, O_AND, O_OR, O_XOR, O_SHL, O_SHR, O_USHR,
    O_LT, O_GT, O_LE, O_GE, O_EQ, O_NE, O_NEG, O_POS, O_NOT, O_BNOT,
    O_JMP, O_JZ, O_JZK, O_JNZK, O_IDX, O_SETIDX, O_MEM, O_CALL, O_FUN, O_RET, O_NEWA, O_ROT3, O_SWAP,
    O_FUSED                                         /* (0.1.92: the binary operators O_ADD..O_NE again, joined to what
                                                     * the reader wrote before them: + DJ_NB with a number "x op 5", + 2
                                                     * DJ_NB with a variable and a number "t >> 12") */
};
#define DJ_NB (O_NE - O_ADD + 1)
#define O_XK(op) (O_FUSED + (op) - O_ADD)
#define O_GK(op) (O_FUSED + DJ_NB + (op) - O_ADD)
#define O_XG(op) (O_FUSED + 2 * DJ_NB + (op) - O_ADD)     /* (+ 3 DJ_NB: "x op t", a variable on the right) */
#define O_GADD (O_FUSED + 3 * DJ_NB)               /* (0.1.95: a variable += / -= a value, its running total kept
                                                     * exact: the float's lost bits carried (Kahan), as a double would) */
#define O_GSUB (O_GADD + 1)
#define O_POWDIVG (O_GADD + 2)                      /* (x ** k / c with c past the float's range, as one: t**18/8e106) */
#define O_POWDIVX (O_GADD + 3)
#define O_THROW (O_GADD + 4)                        /* (throw: the sample is an error) */
#define O_SEL (O_GADD + 5)                          /* (0.1.96: [a, b, c][i]: only item i worked out, as the browser's
                                                     * result when the items change nothing: a melody's list) */
#define O_SELRET (O_GADD + 6)
#define O_SEL1 (O_GADD + 7)
#define O_JNZ (O_GADD + 8)                          /* (0.1.97: a loop's test at its bottom: one jump a turn, was 3) */
#define O_SGP (O_GADD + 9)                          /* (a variable stored, the value not wanted: a = ..., b = ...) */
#define O_SLP (O_GADD + 10)
#define O_GINC (O_GADD + 11)                        /* (0.2.11: i++ / i-- / ++i as a statement: g += k, nothing pushed;
                                                     * was 6 steps: GG DUP K SUB SGP POP) */
#define O_JGK (O_GADD + 12)                         /* (a loop's test "i >= 0" and its jump back as one: g cmp k) */
#define O_JZC (O_GADD + 13)                         /* (if (x <= y): the compare and its jump as one) */
#define O_IDXLG (O_GADD + 14)                       /* (ar[i]: a function's list by a variable, as one) */
#define O_LK (O_GADD + 15)                          /* (a local op a number: "q >> 2"; the op a byte after it) */
#define O_XL (O_GADD + 16)                          /* (a value op a local: "3 + y") */
#define O_JZCL (O_GADD + 17)                        /* (if (x <= a local): the compare and its jump) */
#define O_NUL (O_GADD + 18)                         /* (0.2.24: a ?? b, a ??= b: b where a is undefined) */
#define O_DUP2 (O_GADD + 19)                        /* (0.2.24: a[i] op= v: the list and the index twice) */
#define O_NEWO (O_GADD + 20)                        /* (0.2.26: an object: an empty list with room for 16 values) */
#define O_TYPEOF (O_GADD + 21)                      /* (0.2.26: typeof v: one of five names in the code (offsets after)) */
#define O_CLOS (O_GADD + 22)                        /* (0.2.33, the audit A4: a function and the list of the names it uses
                                                     * from the functions around it, copied as it is made: one value) */
#define DJ_NOPS (O_GADD + 23)
enum { BI_SIN, BI_COS, BI_TAN, BI_ASIN, BI_ACOS, BI_ATAN, BI_ATAN2, BI_SINH, BI_COSH, BI_TANH, BI_SQRT, BI_CBRT,
       BI_ABS, BI_FLOOR, BI_CEIL, BI_ROUND, BI_TRUNC, BI_SIGN, BI_MIN, BI_MAX, BI_POW, BI_EXP, BI_LOG, BI_LOG2,
       BI_LOG10, BI_HYPOT, BI_RANDOM, BI_FROUND, BI_LOG1P, BI_EXPM1, BI_PARSEINT, BI_ATANH, BI_ASINH, BI_ACOSH, BI_ISNAN, BI_ARRAY, BI_N };
static const char *const BI_NAME[BI_N] = {"sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh", "cosh", "tanh",
    "sqrt", "cbrt", "abs", "floor", "ceil", "round", "trunc", "sign", "min", "max", "pow", "exp", "log", "log2",
    "log10", "hypot", "random", "fround", "log1p", "expm1", "parseInt", "atanh", "asinh", "acosh", "isNaN", "Array"};   /* (0.2.24: the
                                                     * last three: I THINK SHE'D RATHER SLEEP) */
static const struct { const char *n; float v; } MK[] = {{"PI", 3.14159265f}, {"E", 2.71828183f}, {"SQRT2", 1.41421356f},
    {"SQRT1_2", 0.70710678f}, {"LN2", 0.69314718f}, {"LN10", 2.30258509f}, {"LOG2E", 1.44269504f},
    {"LOG10E", 0.43429448f}};
enum { M_FOREACH, M_MAP, M_REDUCE, M_FILL, M_PUSH, M_CCA, M_SHIFT, M_SORT, M_FROM, M_KEYS, M_FILTER, M_CONCAT, M_N };
static const char *const M_NAME[M_N] = {"forEach", "map", "reduce", "fill", "push", "charCodeAt", "shift", "sort", "from",
                                        "keys", "filter", "concat"};   /* (0.2.33 concat: [a, ...b, c] too) */

#define DJ_MAXG 96                                  /* the song's variables */
#define DJ_MAXF 48                                  /* its functions */
#define DJ_MAXL 16                                  /* a function's own names (its parameters, let / var / const) */
#define DJ_STACK 192
#define DJ_DEPTH 6                                 /* (the second core's stack: 2.8 KB) */
#define DJ_NAMEL 11
typedef struct { uint16_t code; uint8_t np, nl; } dfun;   /* (0.2.33: local np, after its parameters, is where the names it
                                                    * uses from around it come in, a list: the audit A4) */
typedef struct {
    uint32_t magic, size, heap0, heap, heapend;     /* (the scratch heap: lists made while a sample runs) */
    uint8_t *base;                                  /* (0.2.00: where lists and strings are counted from: the song's
                                                     * memory, shared by a second working copy, dj_clone) */
    uint8_t *code;
    uint32_t ncode, cap;
    float *kon;
    uint16_t nk, capk;
    uint16_t ng, nf;
    char gname[DJ_MAXG][DJ_NAMEL + 1];
    dv g[DJ_MAXG];
    dfun f[DJ_MAXF];
    uint32_t rng;
    int err;
    uint32_t kbot;                                  /* (0.2.26: the kept heap's bottom: kept lists from here to heapend;
                                                     * the scratch heap below it) */
    uint8_t kept, npn, kgc, keeps;                  /* (keeps: dj_probe_state saw it keep lists: stays through dj_reset) */                         /* (a kept list made: the song keeps state; its objects' names;
                                                     * kgc: clean the kept heap up before the next sample) */
    char pname[16][8];
    uint8_t why;                                    /* (0.2.25: why the last sample failed: 1 no room for its lists,
                                                     * 2 called what is not a function, 3 a loop that never ends; 0.2.33 4
                                                     * calls too deep; 0 none) */
    uint8_t kenv;                                   /* (0.2.33: functions' names kept in the kept heap: its cleanup runs) */
    uint16_t klive;                                 /* (0.2.33: the kept heap's live bytes / 4 + 1 at the last cleanup; 0 none
                                                     * yet) */
    int stateful;                                   /* (0.1.96: the song keeps a running total (a += ...): each sample
                                                     * needs the one before, none may be skipped; 0.1.98: confirmed by
                                                     * dj_probe_state, not just a += in it: ANDROID's f = 0; f += ...) */
    int testing;                                    /* (dj_probe_state running: random() fixed) */
    int16_t fbf, fbg, fbk;                         /* (0.2.24: a funcbeat: its setup function, the variable keeping the
                                                    * function it gives back, the numbers 1 / rate and rate; -1 none) */
    dv st[DJ_STACK];
    int sp;
    int depth;
    float mx[8], my[8], mr[8];
    float gc[DJ_MAXG];                             /* (O_GADD: each variable's lost low bits) */
    float px[16], py[16], pr[16];                  /* (0.1.97: powers remembered by their numbers: a note's 2 ** (n / 12)
                                                    * comes back sample after sample, from any place in the code) */                     /* (0.1.92: the last powers and sines, by where in the code: a
                                                     * note's 2 ** (n / 12) is the same for thousands of samples) */
} dj_t;
#define DJ_MAGIC 0x4C4C4F44u                        /* "DOLL" */

/* ---- numbers as JavaScript has them (in floats) ---- */
DJ_IN float trf(float x) { return x < 0.0f ? -fm_floorf(-x) : fm_floorf(x); }
static inline __attribute__((always_inline)) int32_t dj_i32s(float v);
static inline __attribute__((always_inline)) int32_t dj_i32(float v)   /* (the common case first: NaN fails it) */
{
    if (v >= -2147483648.0f && v < 2147483648.0f)
        return (int32_t)v;
    return dj_i32s(v);
}
int32_t dj_int32(float v) { return dj_i32(v); }
int dj_clone(void *mem, void *ctx, uint32_t size)  /* (0.2.00: a second working copy of a read song, in ctx (inside
                                                     * the song's 64 KB: lists are counted from its start): the code
                                                     * shared, its own variables, stack, scratch heap; 0 if no room) */
{
    dj_t *d = (dj_t *)mem, *c = (dj_t *)ctx;
    uint8_t *p = (uint8_t *)ctx, *q;
    uint32_t i, at, end;
    if (d->magic != DJ_MAGIC || size < sizeof(dj_t) + 1024u)
        return 0;
    at = (uint32_t)(p - d->base) + (((uint32_t)sizeof(dj_t) + 7u) & ~7u);
    end = (uint32_t)(p - d->base) + size;
    if (p < d->base || end > 65536u)
        return 0;
    q = (uint8_t *)d;
    for (i = 0; i < (uint32_t)sizeof(dj_t); i++)
        p[i] = q[i];
    c->heap0 = c->heap = at;
    c->heapend = end;
    c->kbot = end;
    c->sp = 0;
    c->depth = 0;
    c->rng = d->rng ^ 0x9E3779B9u;                  /* (its own noise: not the first copy's again) */
    dj_reset(ctx);
    return 1;
}
int dj_keeps(void *mem) { return ((dj_t *)mem)->magic == DJ_MAGIC ? ((dj_t *)mem)->keeps : 0; }
int dj_stateful(void *mem) { return ((dj_t *)mem)->magic == DJ_MAGIC ? ((dj_t *)mem)->stateful : 0; }
int dj_probe_state(void *mem)                       /* (0.1.98: a += in it: does skipping samples change it? 48 samples
                                                     * one by one, then every 2nd from a fresh start, compared) */
{
    dj_t *d = (dj_t *)mem;
    float al[48], ar[48];
    int k, diff = 0;
    if (d->magic != DJ_MAGIC)
        return 0;
    if (!d->stateful) {                             /* (0.2.26: a song that keeps lists keeps state) */
        float l, r;
        d->testing = 1;
        dj_reset(mem);
        for (k = 0; k < 8 && !d->kept; k++)
            PLAT_FAR(dj_eval)(mem, (float)k, &l, &r);
        d->testing = 0;
        k = d->kept;
        dj_reset(mem);
        if (!k)
            return 0;
        d->stateful = 1;
        d->keeps = 1;
        return 1;
    }
    d->testing = 1;
    dj_reset(mem);
    for (k = 0; k < 48; k++)
        PLAT_FAR(dj_eval)(mem, (float)k, &al[k], &ar[k]);   /* (dj_eval is in RAM: out of a direct call's reach) */
    if (d->kept)
        d->keeps = 1;                               /* (0.2.26: a running total and kept lists (UNREAL SUPER HERO 3)) */
    dj_reset(mem);
    for (k = 0; k < 48 && !diff; k += 2) {
        float l, r;
        PLAT_FAR(dj_eval)(mem, (float)k, &l, &r);
        if (!((l == al[k] || (l != l && al[k] != al[k])) && (r == ar[k] || (r != r && ar[k] != ar[k]))))
            diff = 1;
    }
    d->testing = 0;
    dj_reset(mem);
    d->stateful = diff;
    return diff;
}
static inline __attribute__((always_inline)) int32_t dj_i32s(float v)
{
    float m;
    if (!(v == v) || v > 3.0e38f || v < -3.0e38f)
        return 0;
    if (v >= -2147483648.0f && v < 2147483648.0f)
        return (int32_t)v;
    v = trf(v);
    m = v - 4294967296.0f * fm_floorf(v / 4294967296.0f);           /* [0, 2^32) */
    return (int32_t)(uint32_t)(m >= 4294967296.0f ? 0.0f : m);
}
static DJ_RAM float fmodj(float a, float b)
{
    float q;
    if (!(a == a) || !(b == b) || b == 0.0f || a > 3e38f || a < -3e38f)
        return 0.0f / 0.0f;
    if (b > 3e38f || b < -3e38f)
        return a;
    q = trf(a / b);
    a -= q * b;
    if (b > 0.0f ? (a >= b || a <= -b) : (a <= b || a >= -b))     /* (the float's rounding: once more) */
        a -= trf(a / b) * b;
    return a;
}
static DJ_RAM float powj(float x, float y)
{
    float r;
    int neg = 0;
    if (!(y == y))
        return y;
    if (y == 0.0f)
        return 1.0f;
    if (!(x == x))
        return x;
    if (x == 0.0f)
        return y > 0.0f ? 0.0f : 1.0f / 0.0f;
    if (x < 0.0f) {
        if (trf(y) != y)
            return 0.0f / 0.0f;
        neg = fmodj(y, 2.0f) != 0.0f;
        x = -x;
    }
    if (y == 1.0f)
        r = x;
    else if (y == 2.0f)
        r = x * x;
    else if (y == 0.5f)
        r = fm_sqrtf(x);
    else if (x == 2.0f)
        r = fm_exp2f(y);
    else
        r = fm_exp2f(y * fm_log2f(x));
    return neg ? -r : r;
}
static DJ_RAM float atanj(float x)                         /* (a rational approximation, ~1e-5) */
{
    float a = fm_fabsf(x), r;
    int inv = a > 1.0f;
    if (inv)
        a = 1.0f / a;
    r = a * (1.0f + 0.0f * a);
    {
        float a2 = a * a;
        r = a * (0.99997726f + a2 * (-0.33262347f + a2 * (0.19354346f + a2 * (-0.11643287f + a2 * (0.05265332f -
            a2 * 0.01172120f)))));
    }
    if (inv)
        r = 1.57079633f - r;
    return x < 0.0f ? -r : r;
}
/* strings (0.1.95): a K_STR's r is its offset from the engine's start (the code's strings and the ones joined while a
 * sample runs, in the scratch heap); a K_CH is one character, its code in n */
DJ_IN const char *sptr(const dj_t *d, dv v) { return (const char *)d->base + v.r; }
static DJ_RAM float str_num(const char *s, int n)  /* JavaScript's Number(string) */
{
    int i = 0, neg = 0, any = 0;
    float v = 0.0f;
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' || s[n - 1] == '\r' || (uint8_t)s[n - 1] == 0xA0))
        n--;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r' || (uint8_t)s[i] == 0xA0))
        i++;
    if (i >= n)
        return 0.0f;
    if (n - i > 2 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X' || s[i + 1] == 'b' || s[i + 1] == 'B' ||
                                       s[i + 1] == 'o' || s[i + 1] == 'O')) {
        int base = s[i + 1] == 'x' || s[i + 1] == 'X' ? 16 : s[i + 1] == 'b' || s[i + 1] == 'B' ? 2 : 8;
        for (i += 2; i < n; i++) {
            char c = s[i];
            int dg = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : c >= 'A' && c <= 'Z' ?
                     c - 'A' + 10 : 99;
            if (dg >= base)
                return 0.0f / 0.0f;
            v = v * (float)base + (float)dg;
        }
        return v;
    }
    if (s[i] == '+' || s[i] == '-')
        neg = s[i++] == '-';
    if (n - i == 8 && s[i] == 'I' && s[i + 1] == 'n' && s[i + 7] == 'y')
        return neg ? -1.0f / 0.0f : 1.0f / 0.0f;
    while (i < n && s[i] >= '0' && s[i] <= '9') {
        v = v * 10.0f + (float)(s[i++] - '0');
        any = 1;
    }
    if (i < n && s[i] == '.') {
        float f = 0.1f;
        for (i++; i < n && s[i] >= '0' && s[i] <= '9'; i++) {
            v += f * (float)(s[i] - '0');
            f *= 0.1f;
            any = 1;
        }
    }
    if (!any)
        return 0.0f / 0.0f;
    if (i < n && (s[i] == 'e' || s[i] == 'E')) {
        int en = 0, e = 0;
        i++;
        if (i < n && (s[i] == '+' || s[i] == '-'))
            en = s[i++] == '-';
        if (i >= n || s[i] < '0' || s[i] > '9')
            return 0.0f / 0.0f;
        while (i < n && s[i] >= '0' && s[i] <= '9')
            e = e * 10 + (s[i++] - '0');
        while (e-- > 0 && v != 0.0f && v < 3e38f)
            v = en ? v * 0.1f : v * 10.0f;
    }
    if (i != n)
        return 0.0f / 0.0f;
    return neg ? -v : v;
}
static DJ_RAM float tonum_s(const dj_t *d, dv v);
DJ_IN float tonum(const dj_t *d, dv v)
{
    if (v.k == K_NUM)
        return v.n;
    return tonum_s(d, v);
}
static DJ_RAM float tonum_s(const dj_t *d, dv v)
{
    if (v.k == K_CH) {
        char c = (char)(int)v.n;
        return str_num(&c, 1);
    }
    if (v.k == K_STR) {                             /* a whole string: its number, if it is one */
        const char *s = sptr(d, v);
        int n = 0;
        while (s[n])
            n++;
        return str_num(s, n);
    }
    if (v.k == K_ARR) {                             /* [] is 0, [x] is x, more is NaN */
        const darr *a = (const darr *)(d->base + v.r);
        if (!a->len)
            return 0.0f;
        if (a->len == 1)
            return tonum(d, a->e[0]);
    }
    return 0.0f / 0.0f;
}
DJ_IN int truthy(const dj_t *d, dv v)
{
    (void)d;
    if (v.k == K_NUM)
        return v.n != 0.0f && v.n == v.n;
    if (v.k == K_STR)
        return sptr(d, v)[0] != 0;
    return 1;
}
DJ_IN dv num(float n) { dv v; v.n = n; v.r = 0; v.k = K_NUM; v.x = 0; return v; }
#define DJ_UNDB 0x7FC00A5Du                         /* (0.2.33, the audit A16: undefined is a NaN of its own: === undefined,
                                                     * == null, ??, a default, typeof tell it from 0 / 0, a number) */
DJ_IN float und_f(void) { union { uint32_t u; float f; } b; b.u = DJ_UNDB; return b.f; }
DJ_IN int is_und(float f) { union { uint32_t u; float f; } b; b.f = f; return b.u == DJ_UNDB; }
DJ_IN dv und(void) { return num(und_f()); }

/* ---- reading: tokens ---- */
enum { T_EOF, T_NUM, T_STR, T_ID, T_OP };
typedef struct { uint8_t t; uint8_t op; uint16_t pos, len; } tok_t;   /* (0.2.33, the audit A15: 6 bytes, was 12 with its
                                                     * number (read again from the text: tk_num): twice the code reads) */
static const char *const OPS[] = {">>>=", "...", "<<=", ">>=", "**=", "?\?=", "===", "!==", ">>>", "=>", "==", "!=", "<=",
    ">=", "&&", "||", "**", "<<", ">>", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "??",
    "+", "-", "*", "/", "%", "&", "|", "^", "~", "!", "<", ">", "=", "?", ":", ",", ";", "(", ")", "[", "]", "{", "}", "."};
#define NOPS ((int)(sizeof OPS / sizeof *OPS))
static int op_id(const char *s)
{
    int i;
    for (i = 0; i < NOPS; i++) {
        const char *a = OPS[i], *b = s;
        while (*a && *a == *b) {
            a++;
            b++;
        }
        if (!*a && !*b)
            return i;
    }
    return -1;
}
typedef struct {
    dj_t *d;
    const char *src;
    tok_t *tk;
    int nt, i;
    uint8_t *mem;
    char lname[DJ_MAXL][DJ_NAMEL + 1];             /* the function being read: its own names */
    int nl, infun;
    void *up;                                      /* (0.2.33, the audit A4: the functions around this one, their names
                                                    * kept (scope_t); was one hidden variable a name, shared by all) */
    int16_t ctok[DJ_MAXL];                         /* (the names it uses from around it: a token each, in the order of
                                                    * its list (made with it, O_CLOS; read in the local es)) */
    int nc, es, inparams, instep, wantmem;
    int ldecl[DJ_MAXL];                             /* (0.2.33: where each local was declared (let / var / const), -1 a
                                                    * parameter: a name two functions share is read again as a song
                                                    * variable, dj_box) */
    int16_t ptok[16];                               /* (0.2.33, the audit A17: each object name's first token: whole names
                                                    * compared) */
    uint16_t pdef;                                  /* (0.2.33, the audit A14: the object names given a value somewhere) */
    int16_t mtok[16];                               /* (.. and the ones called: o.f(): a name never given one is unknown,
                                                    * said when all is read: UNKNOWN: .POP()) */
    int nmcall;
    uint16_t lcap, lwr, ccap, cwr, cwself;         /* (its names (locals, from around) a function made in it copied,
                                                    * wrote; what it writes of its own from around) */
    uint8_t gst[(DJ_MAXG + 7) / 8];                 /* (0.2.25: the song's variables given a value somewhere) */
    int16_t callg[24], callp[24];                   /* (.. and the ones called: a call of one never given a value is an
                                                     * unknown function: said when it is read) */
    int ncall;
    int kat, gat, tgt, pwat, side, sgat, slat;
    int lat, incat, gkat, cmpat, xlat;              /* (0.2.11: the last GL, x++'s load, GK compare, plain compare,
                                                     * XL compare) */
    float kl2;                                     /* (the last number's log2: kat's) */                             /* (0.1.92: where the last number / variable was written; the
                                                     * furthest a jump lands: joins never cross it) */
    char *err;
    int errn, bad;
} rd_t;
static int isid0(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$'; }
static int isdig(char c) { return c >= '0' && c <= '9'; }
static int dj_errat = -1;                           /* (0.2.25: where the last reading error was, a character number) */
int dj_err_pos(void) { return dj_errat; }
static void fail(rd_t *r, const char *m, int pos)
{
    int i = 0, n;
    if (r->bad)
        return;
    r->bad = 1;
    dj_errat = pos;
    if (!r->err || r->errn < 2)
        return;
    {                                               /* (0.2.25: "... AT n" errors say what is there: CAN'T READ: x) */
        int L = 0;
        while (m[L])
            L++;
        if (L >= 2 && m[L - 2] == 'A' && m[L - 1] == 'T' && pos >= 0 && r->src) {
            const char *h = "CAN'T READ: ";
            int k;
            for (k = 0; h[k] && i < r->errn - 1; k++)
                r->err[i++] = h[k];
            for (k = 0; k < 12 && r->src[pos + k] && i < r->errn - 1; k++) {
                char c = r->src[pos + k];
                r->err[i++] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c == '\n' || c == '\t' ? ' ' : c;
            }
            r->err[i] = 0;
            return;
        }
    }
    while (m[i] && i < r->errn - 8) {
        r->err[i] = m[i];
        i++;
    }
    r->err[i++] = ' ';
    n = pos < 0 ? 0 : pos;                          /* (where, as a character number) */
    {
        char b[8];
        int k = 0;
        do {
            b[k++] = (char)('0' + n % 10);
            n /= 10;
        } while (n && k < 7);
        while (k && i < r->errn - 1)
            r->err[i++] = b[--k];
    }
    r->err[i] = 0;
}
static float rdnum(const char *s, int *len, float *l2)
{
    int i = 0;
    float n = 0.0f;
    *l2 = -1000.0f;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X' || s[1] == 'b' || s[1] == 'B' || s[1] == 'o' || s[1] == 'O')) {
        int base = s[1] == 'x' || s[1] == 'X' ? 16 : s[1] == 'b' || s[1] == 'B' ? 2 : 8;
        i = 2;
        for (;;) {
            char c = s[i];
            int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ?
                    c - 'A' + 10 : c == '_' ? -2 : -1;
            if (v == -2) {
                i++;
                continue;
            }
            if (v < 0 || v >= base)
                break;
            n = n * (float)base + (float)v;
            i++;
        }
        *len = i;
        if (n > 0.0f)
            *l2 = fm_log2f(n);
        return n;
    }
    while (isdig(s[i]) || s[i] == '_') {
        if (s[i] != '_')
            n = n * 10.0f + (float)(s[i] - '0');
        i++;
    }
    if (s[i] == '.') {
        float f = 0.1f;
        i++;
        while (isdig(s[i])) {
            n += f * (float)(s[i] - '0');
            f *= 0.1f;
            i++;
        }
    }
    if (s[i] == 'e' || s[i] == 'E') {
        int neg = 0, e = 0, j = i + 1;
        if (s[j] == '+' || s[j] == '-')
            neg = s[j++] == '-';
        if (isdig(s[j])) {
            while (isdig(s[j]))
                e = e * 10 + (s[j++] - '0');
            i = j;
            if (n > 0.0f)
                *l2 = fm_log2f(n) + (float)(neg ? -e : e) * 3.32192809f;
            while (e-- > 0 && n != 0.0f && n < 3e38f)
                n = neg ? n * 0.1f : n * 10.0f;
            *len = i;
            return n;
        }
    }
    *len = i;
    if (n > 0.0f)
        *l2 = fm_log2f(n);
    return n;
}
static int lex(rd_t *r, uint32_t room)
{
    const char *s = r->src;
    int i = 0, max = (int)(room / sizeof(tok_t));
    r->nt = 0;
    for (;;) {
        tok_t *t;
        while (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r' ||
               (s[i] == '/' && (s[i + 1] == '/' || s[i + 1] == '*'))) {
            if (s[i] == '/' && s[i + 1] == '/') {
                while (s[i] && s[i] != '\n')
                    i++;
            } else if (s[i] == '/' && s[i + 1] == '*') {
                i += 2;
                while (s[i] && !(s[i] == '*' && s[i + 1] == '/'))
                    i++;
                if (s[i])
                    i += 2;
            } else
                i++;
        }
        if (r->nt >= max - 1) {
            fail(r, "TOO LONG TO READ:", i);
            return 0;
        }
        t = &r->tk[r->nt++];
        t->pos = (uint16_t)i;
        if (!s[i]) {
            t->t = T_EOF;
            t->len = 0;
            return 1;
        }
        if (isdig(s[i]) || (s[i] == '.' && isdig(s[i + 1]))) {
            int l;
            t->t = T_NUM;
            {
                float l2;
                rdnum(s + i, &l, &l2);
            }
            t->len = (uint16_t)l;
            i += l;
        } else if (isid0(s[i])) {
            int j = i;
            while (isid0(s[j]) || isdig(s[j]))
                j++;
            t->t = T_ID;
            t->len = (uint16_t)(j - i);
            i = j;
        } else if (s[i] == '\'' || s[i] == '"' || s[i] == '`') {
            char q = s[i];
            int j = i + 1;
            while (s[j] && s[j] != q) {
                if (s[j] == '\\' && s[j + 1])
                    j++;
                j++;
            }
            if (!s[j]) {
                fail(r, "STRING NOT CLOSED", i);
                return 0;
            }
            t->t = T_STR;
            t->len = (uint16_t)(j + 1 - i);
            i = j + 1;
        } else if (s[i] == '?' && s[i + 1] == '.' && (s[i + 2] == '[' || s[i + 2] == '(')) {   /* (0.2.33, the audit
                                                     * A22: a?.[i], f?.(x): as a[i], f(x)) */
            i += 2;
            r->nt--;
        } else if (s[i] == '?' && s[i + 1] == '.' && !isdig(s[i + 2])) {   /* (0.2.26: a?.b as a.b: undefined has no
                                                     * error here, its member undefined as the browser gives) */
            t->t = T_OP;
            t->op = (uint8_t)op_id(".");
            t->len = 2;
            i += 2;
        } else {
            int k, best = -1, bl = 0;
            for (k = 0; k < NOPS; k++) {
                const char *o = OPS[k];
                int l = 0;
                while (o[l] && o[l] == s[i + l])
                    l++;
                if (!o[l] && l > bl) {
                    bl = l;
                    best = k;
                }
            }
            if (best < 0) {
                fail(r, "WHAT IS THIS:", i);
                return 0;
            }
            t->t = T_OP;
            t->op = (uint8_t)best;
            t->len = (uint16_t)bl;
            i += bl;
            if (bl == 1 && s[i - 1] == '.' && r->nt >= 2 && r->tk[r->nt - 2].t == T_ID && r->tk[r->nt - 2].len == 4 &&
                s[r->tk[r->nt - 2].pos] == 't' && s[r->tk[r->nt - 2].pos + 1] == 'h' && s[r->tk[r->nt - 2].pos + 2] == 'i' &&
                s[r->tk[r->nt - 2].pos + 3] == 's')
                r->nt -= 2;                         /* (0.2.24: this.v is the song's own v, as the browser's globals) */
        }
    }
}

/* ---- reading: the code ---- */
static float tk_num(rd_t *r, tok_t *t) { int l; float l2; return rdnum(r->src + t->pos, &l, &l2); }
static tok_t *cur(rd_t *r) { return &r->tk[r->i < r->nt ? r->i : r->nt - 1]; }
static tok_t *peekt(rd_t *r, int k) { int j = r->i + k; return &r->tk[j < r->nt ? j : r->nt - 1]; }
static int isop(tok_t *t, const char *o) { return t->t == T_OP && t->op == op_id(o); }
static int accept(rd_t *r, const char *o)
{
    if (isop(cur(r), o)) {
        r->i++;
        return 1;
    }
    return 0;
}
static void expect(rd_t *r, const char *o)
{
    if (!accept(r, o))
        fail(r, o[0] == ')' ? "A ) MISSING AT" : o[0] == ']' ? "A ] MISSING AT" : o[0] == '}' ? "A } MISSING AT" :
                "UNEXPECTED AT", cur(r)->pos);
}
static int ideq(rd_t *r, tok_t *t, const char *w)
{
    int i;
    if (t->t != T_ID)
        return 0;
    for (i = 0; i < t->len; i++)
        if (r->src[t->pos + i] != w[i])
            return 0;
    return w[i] == 0;
}
static int dj_codefull;                             /* (0.2.26: the code's room ran out: read again with a third) */
static void emit(rd_t *r, int b)
{
    dj_t *d = r->d;
    if (d->ncode >= d->cap) {
        dj_codefull = 1;
        fail(r, "TOO BIG", cur(r)->pos);
        return;
    }
    d->code[d->ncode++] = (uint8_t)b;
}
static void emit16(rd_t *r, int v) { emit(r, v & 255); emit(r, (v >> 8) & 255); }
static int konst(rd_t *r, float n)
{
    dj_t *d = r->d;
    int i;
    for (i = 0; i < d->nk; i++)
        if (d->kon[i] == n || (n != n && d->kon[i] != d->kon[i]))
            return i;
    if (d->nk >= d->capk) {
        fail(r, "TOO MANY NUMBERS", cur(r)->pos);
        return 0;
    }
    d->kon[d->nk] = n;
    return d->nk++;
}
static void emitk(rd_t *r, float n) { int k = konst(r, n); r->kat = (int)r->d->ncode; r->kl2 = -1000.0f; emit(r, O_K); emit16(r, k); }
static int gslot(rd_t *r, tok_t *t)
{
    dj_t *d = r->d;
    int i, l = t->len > DJ_NAMEL ? DJ_NAMEL : t->len;
    for (i = 0; i < d->ng; i++) {
        int j;
        for (j = 0; j < l && d->gname[i][j] == r->src[t->pos + j]; j++)
            ;
        if (j == l && !d->gname[i][l])
            return i;
    }
    if (d->ng >= DJ_MAXG) {
        fail(r, "TOO MANY NAMES", t->pos);
        return 0;
    }
    for (i = 0; i < l; i++)
        d->gname[d->ng][i] = r->src[t->pos + i];
    d->gname[d->ng][l] = 0;
    d->g[d->ng] = und();
    return d->ng++;
}
static int lslot(rd_t *r, tok_t *t, int add)
{
    int i, l = t->len > DJ_NAMEL ? DJ_NAMEL : t->len;
    if (!r->infun)
        return -1;
    for (i = 0; i < r->nl; i++) {
        int j;
        for (j = 0; j < l && r->lname[i][j] == r->src[t->pos + j]; j++)
            ;
        if (j == l && !r->lname[i][l])
            return i;
    }
    if (!add)
        return -1;
    if (r->nl >= DJ_MAXL) {
        fail(r, "TOO MANY NAMES", t->pos);
        return 0;
    }
    for (i = 0; i < l; i++)
        r->lname[r->nl][i] = r->src[t->pos + i];
    r->lname[r->nl][l] = 0;
    r->ldecl[r->nl] = -1;
    return r->nl++;
}
typedef struct scope_s {                            /* (0.2.33) a function's names, kept while one inside it is read */
    struct scope_s *up;
    char n[DJ_MAXL][DJ_NAMEL + 1];
    int16_t ctok[DJ_MAXL];
    int ldecl[DJ_MAXL];
    int nl, nc, es, infun, inparams;
    uint16_t lcap, lwr, ccap, cwr, cwself;
} scope_t;
static int nm_is(rd_t *r, const char *nm, tok_t *t)
{
    int j, l = t->len > DJ_NAMEL ? DJ_NAMEL : t->len;
    for (j = 0; j < l && nm[j] == r->src[t->pos + j]; j++)
        ;
    return j == l && !nm[l];
}
static int tk_is(rd_t *r, int a, tok_t *t)
{
    tok_t *u = &r->tk[a];
    int j, l = t->len > DJ_NAMEL ? DJ_NAMEL : t->len, m = u->len > DJ_NAMEL ? DJ_NAMEL : u->len;
    if (l != m)
        return 0;
    for (j = 0; j < l; j++)
        if (r->src[u->pos + j] != r->src[t->pos + j])
            return 0;
    return 1;
}
static int cslot(rd_t *r, tok_t *t)
{
    int i;
    for (i = 0; i < r->nc; i++)
        if (tk_is(r, r->ctok[i], t))
            return i;
    return -1;
}
static int outer_has(rd_t *r, tok_t *t)             /* (a name of a function around this one, any level out) */
{
    scope_t *k;
    int i;
    for (k = (scope_t *)r->up; k && k->infun; k = k->up) {
        for (i = 0; i < k->nl; i++)
            if (nm_is(r, k->n[i], t))
                return 1;
        for (i = 0; i < k->nc; i++)
            if (tk_is(r, k->ctok[i], t))
                return 1;
    }
    return 0;
}
static int capture(rd_t *r, tok_t *t)               /* (0.2.33, the audit A4: a name from around this function: its place in
                                                     * the list made with it; -1 not one) */
{
    int c;
    if (!r->infun)
        return -1;
    if ((c = cslot(r, t)) >= 0)
        return c;
    if (!outer_has(r, t))
        return -1;
    if (r->nc >= DJ_MAXL) {
        fail(r, "TOO MANY NAMES", t->pos);
        return -1;
    }
    r->ctok[r->nc] = (int16_t)(t - r->tk);
    return r->nc++;
}
static int envslot(rd_t *r)                         /* (the local that list comes in: the one after its parameters) */
{
    return r->es < 0 ? 0 : r->es;                   /* (none while its parameters are read: a default's first reading,
                                                     * its code dropped, read again after) */
}
static void env_here(rd_t *r)                       /* (its parameters read: that local kept for it, in every function) */
{
    if (r->nl >= DJ_MAXL) {
        fail(r, "TOO MANY NAMES", cur(r)->pos);
        return;
    }
    r->lname[r->nl][0] = '#';                       /* (no name in the code is this) */
    r->lname[r->nl][1] = 0;
    r->es = r->nl++;
}
static void emitk(rd_t *r, float n);
static void emit_cget(rd_t *r, int c, int set)     /* (its copy read: GL es, K c, IDX; written: v GL es SWAP K c SWAP
                                                     * SETIDX) */
{
    int es = envslot(r);
    emit(r, O_GL);
    emit(r, es);
    if (set)
        emit(r, O_SWAP);
    emitk(r, (float)c);
    if (set)
        emit(r, O_SWAP);
    emit(r, set ? O_SETIDX : O_IDX);
    r->kat = r->gat = r->lat = r->sgat = r->slat = r->pwat = -1;
}
static void fail_nm(rd_t *r, const char *m, tok_t *t)   /* (0.2.33: m then the name, as UNKNOWN: says) */
{
    int i = 0, k;
    if (r->bad)
        return;
    fail(r, m, t->pos);
    if (!r->err || r->errn < 24)
        return;
    for (k = 0; m[k] && i < r->errn - 1; k++)
        r->err[i++] = m[k];
    for (k = 0; k < t->len && k < 12 && i < r->errn - 1; k++) {
        char ch = r->src[t->pos + k];
        r->err[i++] = ch >= 'a' && ch <= 'z' ? (char)(ch - 32) : ch;
    }
    r->err[i] = 0;
}
static int dj_box[16], dj_nbox, dj_boxretry;       /* (0.2.33: let / var / const names two functions share (one changes
                                                    * it, the other uses it): read again as song variables, shared, as
                                                    * before 0.2.33 (right while one call of their maker is live)) */
static int boxed(tok_t *t)
{
    int i;
    for (i = 0; i < dj_nbox; i++)
        if (dj_box[i] == t->pos)
            return 1;
    return 0;
}
static void decl_local(rd_t *r, tok_t *n)           /* (a let / var / const in a function: its own name, unless shared) */
{
    int l;
    if (!r->infun || boxed(n))
        return;
    l = lslot(r, n, 1);
    if (!r->bad)
        r->ldecl[l] = n->pos;
}
static void shared(rd_t *r, tok_t *t)               /* (a name two functions share: read again with it a song variable;
                                                    * a parameter: refused) */
{
    int l = lslot(r, t, 0), pos = -1, i;
    if (l >= 0)
        pos = r->ldecl[l];
    else {
        scope_t *k;
        for (k = (scope_t *)r->up; k && k->infun && pos < 0; k = k->up)
            for (i = 0; i < k->nl; i++)
                if (nm_is(r, k->n[i], t)) {
                    pos = k->ldecl[i];
                    break;
                }
    }
    if (pos >= 0 && dj_nbox < 16 && !r->bad) {
        dj_box[dj_nbox++] = pos;
        dj_boxretry = 1;
    }
    fail_nm(r, "SHARED BY FUNCTIONS: ", t);
}
static void box_params(rd_t *r, int np)            /* (0.2.33: a parameter two functions share: copied to its song
                                                    * variable as the function starts, its name that from then on) */
{
    int q, k;
    for (q = 0; q < np && q < DJ_MAXL; q++)
        if (r->ldecl[q] >= 0)
            for (k = 0; k < dj_nbox; k++)
                if (dj_box[k] == r->ldecl[q]) {
                    tok_t *t;
                    int g, j;
                    for (j = 0; j < r->nt && r->tk[j].pos != r->ldecl[q]; j++)
                        ;
                    t = &r->tk[j < r->nt ? j : 0];
                    g = gslot(r, t);
                    r->gst[g >> 3] |= (uint8_t)(1u << (g & 7));
                    emit(r, O_GL);
                    emit(r, q);
                    emit(r, O_SGP);
                    emit16(r, g);
                    r->lname[q][0] = '#';           /* (the local no longer found by its name) */
                    r->kat = r->gat = r->sgat = r->slat = r->lat = -1;
                    break;
                }
}
static void scope_in(rd_t *r, scope_t *k)           /* a function's body begins: its outer names kept */
{
    int i, j;
    k->up = (scope_t *)r->up;
    k->nl = r->nl;
    k->nc = r->nc;
    k->es = r->es;
    k->infun = r->infun;
    k->inparams = r->inparams;
    k->lcap = r->lcap;
    k->lwr = r->lwr;
    k->ccap = r->ccap;
    k->cwr = r->cwr;
    k->cwself = r->cwself;
    for (i = 0; i < DJ_MAXL; i++) {
        for (j = 0; j <= DJ_NAMEL; j++)
            k->n[i][j] = r->lname[i][j];
        k->ctok[i] = r->ctok[i];
        k->ldecl[i] = r->ldecl[i];
    }
    r->up = k;
    r->nl = r->nc = 0;
    r->es = -1;
    r->infun = 1;
    r->inparams = 0;
    r->lcap = r->lwr = r->ccap = r->cwr = r->cwself = 0;
}
static void load_name(rd_t *r, tok_t *t);
static void scope_out(rd_t *r, scope_t *k, int fidx)   /* its body done: the outer names back; 0.2.33, the audit A4: the
                                                    * names it uses from around it copied into a list made with it, each
                                                    * function its own (was one hidden variable a name: two made by one
                                                    * maker shared it); one changed after it is made, or one it changes
                                                    * used after, is refused (the browser shares those) */
{
    int16_t ct[DJ_MAXL];
    int nc = r->nc, i, j;
    uint16_t w = r->cwself;
    (void)fidx;
    for (i = 0; i < nc; i++)
        ct[i] = r->ctok[i];
    r->up = k->up;
    r->nl = k->nl;
    r->nc = k->nc;
    r->es = k->es;
    r->infun = k->infun;
    r->inparams = k->inparams;
    r->lcap = k->lcap;
    r->lwr = k->lwr;
    r->ccap = k->ccap;
    r->cwr = k->cwr;
    r->cwself = k->cwself;
    for (i = 0; i < DJ_MAXL; i++) {
        for (j = 0; j <= DJ_NAMEL; j++)
            r->lname[i][j] = k->n[i][j];
        r->ctok[i] = k->ctok[i];
        r->ldecl[i] = k->ldecl[i];
    }
    if (nc) {
        for (i = 0; i < nc; i++)
            load_name(r, &r->tk[ct[i]]);
        for (i = 0; i < nc; i++) {
            tok_t *t = &r->tk[ct[i]];
            int l = lslot(r, t, 0);
            if (l >= 0) {
                r->lcap |= (uint16_t)(1u << l);
                if (w >> i & 1u)
                    r->lwr |= (uint16_t)(1u << l);
            } else if ((l = cslot(r, t)) >= 0) {
                r->ccap |= (uint16_t)(1u << l);
                if (w >> i & 1u)
                    r->cwr |= (uint16_t)(1u << l);
            }
        }
        emit(r, O_NEWA);
        emit(r, nc);
        emit(r, O_CLOS);
    }
    r->kat = r->gat = r->sgat = r->slat = r->lat = r->pwat = -1;
    r->tgt = (int)r->d->ncode;
}
static int pslot(rd_t *r, tok_t *t)                 /* (0.2.26: an object value's name: its place, 0 .. 15) */
{
    dj_t *d = r->d;
    int i, j, s0 = t->pos + (t->t == T_STR ? 1 : 0), l = t->t == T_STR ? t->len - 2 : t->len;
    if (l > 7)
        l = 7;
    for (i = 0; i < d->npn; i++) {
        for (j = 0; j < l && d->pname[i][j] == r->src[s0 + j]; j++)
            ;
        if (j == l && !d->pname[i][l]) {
            tok_t *u = &r->tk[r->ptok[i]];         /* (0.2.33, the audit A17: alphabet, alphabetical: the same first 7
                                                     * letters, kept as one: refused) */
            int ul = u->t == T_STR ? u->len - 2 : u->len, u0 = u->pos + (u->t == T_STR ? 1 : 0),
                tl = t->t == T_STR ? t->len - 2 : t->len, k;
            for (k = 0; k < tl && k < ul && r->src[u0 + k] == r->src[s0 + k]; k++)
                ;
            if (k != tl || k != ul)
                fail_nm(r, "SAME FIRST 7 LETTERS: ", t);
            return i;
        }
    }
    if (d->npn >= 16) {
        fail(r, "TOO MANY NAMES", t->pos);
        return 0;
    }
    for (j = 0; j < l; j++)
        d->pname[d->npn][j] = r->src[s0 + j];
    d->pname[d->npn][l] = 0;
    r->ptok[d->npn] = (int16_t)(t - r->tk);
    return d->npn++;
}
static int gexists(rd_t *r, tok_t *t)
{
    dj_t *d = r->d;
    int i, l = t->len > DJ_NAMEL ? DJ_NAMEL : t->len;
    for (i = 0; i < d->ng; i++) {
        int j;
        for (j = 0; j < l && d->gname[i][j] == r->src[t->pos + j]; j++)
            ;
        if (j == l && !d->gname[i][l])
            return 1;
    }
    return 0;
}
static int bi_id(rd_t *r, tok_t *t)
{
    int i;
    for (i = 0; i < BI_N; i++)
        if (ideq(r, t, BI_NAME[i]))
            return i;
    if (ideq(r, t, "int"))
        return BI_TRUNC;                            /* (the composer's int = Math.trunc) */
    return -1;
}
static int mk_id(rd_t *r, tok_t *t)
{
    int i;
    for (i = 0; i < (int)(sizeof MK / sizeof *MK); i++)
        if (ideq(r, t, MK[i].n))
            return i;
    return -1;
}

static void expr(rd_t *r);
static void assign(rd_t *r);
static void stmt(rd_t *r);
/* a name read: its slot as a place to load / store (kind 0 global, 1 local, 2 a constant / built-in: no store) */
static void load_name(rd_t *r, tok_t *t)
{
    int l = lslot(r, t, 0), b, m;
    if (l >= 0) {
        if (r->lwr >> l & 1u) {                    /* (0.2.33, the audit A4: changed by a function made in this one) */
            shared(r, t);
            return;
        }
        r->lat = (int)r->d->ncode;
        emit(r, O_GL);
        emit(r, l);
        return;
    }
    if ((l = capture(r, t)) >= 0) {                /* (0.2.33, the audit A4: a name from around it: its own copy) */
        if (r->cwr >> l & 1u) {
            shared(r, t);
            return;
        }
        emit_cget(r, l, 0);
        return;
    }
    if (ideq(r, t, "t") || gexists(r, t)) {
        int g = gslot(r, t);
        r->gat = (int)r->d->ncode;
        emit(r, O_GG);
        emit16(r, g);
        return;
    }
    if (ideq(r, t, "Math")) {
        emit(r, O_MATH);
        return;
    }
    if ((m = mk_id(r, t)) >= 0) {
        emitk(r, MK[m].v);
        return;
    }
    if ((b = bi_id(r, t)) >= 0) {
        emit(r, O_BI);
        emit(r, b);
        return;
    }
    if (ideq(r, t, "undefined") || ideq(r, t, "null")) {
        emit(r, O_UND);
        return;
    }
    if (ideq(r, t, "true")) {
        emitk(r, 1.0f);
        return;
    }
    if (ideq(r, t, "false")) {
        emitk(r, 0.0f);
        return;
    }
    if (ideq(r, t, "NaN")) {
        emitk(r, 0.0f / 0.0f);
        return;
    }
    if (ideq(r, t, "Infinity")) {
        emitk(r, 1.0f / 0.0f);
        return;
    }
    {
        int g = gslot(r, t);
        r->gat = (int)r->d->ncode;
        emit(r, O_GG);
        emit16(r, g);
    }
}
static void store_name(rd_t *r, tok_t *t)
{
    int l;
    r->side++;
    l = lslot(r, t, 0);
    if (l >= 0) {
        if ((r->lwr | (r->instep ? 0u : r->lcap)) >> l & 1u) {   /* (0.2.33, the audit A4: copied by a function made
                                                     * before (a for's step: each turn its own in the browser too)) */
            shared(r, t);
            return;
        }
        r->slat = (int)r->d->ncode;
        emit(r, O_SL);
        emit(r, l);
    } else if ((l = capture(r, t)) >= 0) {
        if ((r->cwr | r->ccap) >> l & 1u) {
            shared(r, t);
            return;
        }
        r->cwself |= (uint16_t)(1u << l);
        emit_cget(r, l, 1);
    } else {
        int g = gslot(r, t);
        r->gst[g >> 3] |= (uint8_t)(1u << (g & 7));
        r->sgat = (int)r->d->ncode;
        emit(r, O_SG);
        emit16(r, g);
    }
}
static void emit_pop(rd_t *r)                       /* (0.1.97: a store then a pop: the store pops) */
{
    dj_t *d = r->d;
    int n = (int)d->ncode, at = r->incat;
    r->incat = -1;
    if (at >= 0 && r->tgt <= at && d->code[at] == O_GG && ((n == at + 11 && d->code[at + 3] == O_DUP &&
        d->code[at + 4] == O_K && d->code[at + 8] == O_SGP && d->code[at + 9] == d->code[at + 1] &&
        d->code[at + 10] == d->code[at + 2]) || (n == at + 10 && d->code[at + 3] == O_K && d->code[at + 7] == O_SG &&
        d->code[at + 8] == d->code[at + 1] && d->code[at + 9] == d->code[at + 2]))) {
        int inc = d->code[n == at + 11 ? at + 7 : at + 6] == O_ADD, g = d->code[at + 1] | d->code[at + 2] << 8;
        d->ncode = (uint32_t)at;                    /* (0.2.11: x++ / x-- / ++x / --x, its value not wanted: one step) */
        r->kat = r->gat = r->sgat = -1;
        emit(r, O_GINC);
        emit16(r, g);
        emit16(r, konst(r, inc ? 1.0f : -1.0f));
        return;
    }
    if (r->sgat >= 0 && r->sgat == n - 3 && r->tgt <= r->sgat && d->code[r->sgat] == O_SG) {
        d->code[r->sgat] = O_SGP;
        r->sgat = -1;
        return;
    }
    if (r->slat >= 0 && r->slat == n - 2 && r->tgt <= r->slat && d->code[r->slat] == O_SL) {
        d->code[r->slat] = O_SLP;
        r->slat = -1;
        return;
    }
    emit(r, O_POP);
}
/* an arrow function's body after "=>" (params already in lname): a { block } or an expression */
static void fun_body(rd_t *r, int fidx, int np)
{
    dj_t *d = r->d;
    if (accept(r, "{")) {
        while (!r->bad && !isop(cur(r), "}") && cur(r)->t != T_EOF)
            stmt(r);
        expect(r, "}");
        emit(r, O_UND);
        emit(r, O_RET);
    } else {
        assign(r);
        emit(r, O_RET);
    }
    d->f[fidx].np = (uint8_t)np;
    d->f[fidx].nl = (uint8_t)r->nl;
}
static void arrow(rd_t *r)                          /* at the params: "x =>" or "( a, b ) =>" */
{
    dj_t *d = r->d;
    scope_t keep;
    int np = 0, fidx, jat, dfl[DJ_MAXL], q;
    if (d->nf >= DJ_MAXF) {
        fail(r, "TOO MANY FUNCTIONS", cur(r)->pos);
        return;
    }
    fidx = d->nf++;
    scope_in(r, &keep);
    for (q = 0; q < DJ_MAXL; q++)
        dfl[q] = -1;
    if (cur(r)->t == T_ID) {
        r->ldecl[lslot(r, cur(r), 1)] = cur(r)->pos;
        r->i++;
        np = 1;
    } else {
        expect(r, "(");
        r->inparams = 1;
        while (!r->bad && !isop(cur(r), ")")) {
            if (cur(r)->t != T_ID) {
                fail(r, "A NAME WANTED AT", cur(r)->pos);
                break;
            }
            r->ldecl[lslot(r, cur(r), 1)] = cur(r)->pos;
            r->i++;
            np++;
            if (accept(r, "=")) {                   /* (a default: 0.2.26, its place kept: set when the function
                                                     * starts, where the argument is undefined (UWA's v = 12288)) */
                int d0 = d->ncode;
                if (np <= DJ_MAXL)
                    dfl[np - 1] = r->i;
                assign(r);
                d->ncode = (uint32_t)d0;
            }
            if (!accept(r, ","))
                break;
        }
        r->inparams = 0;
        expect(r, ")");
    }
    expect(r, "=>");
    if (((scope_t *)r->up)->infun)
        env_here(r);                                /* (only a function inside a function has names from around it) */
    emit(r, O_FUN);
    emit16(r, fidx);
    emit(r, O_JMP);
    jat = (int)d->ncode;
    emit16(r, 0);
    d->f[fidx].code = (uint16_t)d->ncode;
    for (q = 0; q < np && q < DJ_MAXL; q++)        /* (0.2.26: p = p ?? its default, at the start) */
        if (dfl[q] >= 0) {
            int back = r->i;
            r->i = dfl[q];
            r->tgt = (int)d->ncode;
            emit(r, O_GL);
            emit(r, q);
            assign(r);
            emit(r, O_NUL);
            emit(r, O_SLP);
            emit(r, q);
            r->kat = r->gat = r->sgat = r->slat = r->lat = -1;
            r->i = back;
        }
    box_params(r, np);
    fun_body(r, fidx, np);
    {
        int off = (int)d->ncode - (jat + 2);
        d->code[jat] = (uint8_t)(off & 255);
        d->code[jat + 1] = (uint8_t)((off >> 8) & 255);
    }
    scope_out(r, &keep, fidx);
}
static int is_arrow(rd_t *r)                        /* at "(": a ( ... ) => ahead? */
{
    int k = 0, depth = 0;
    for (;;) {
        tok_t *t = peekt(r, k);
        if (t->t == T_EOF)
            return 0;
        if (isop(t, "(") || isop(t, "[") || isop(t, "{"))
            depth++;
        else if (isop(t, ")") || isop(t, "]") || isop(t, "}")) {
            if (--depth == 0)
                return isop(peekt(r, k + 1), "=>");
        }
        k++;
    }
}
static void patch(rd_t *r, int at);
static void str_const(rd_t *r, tok_t *t)
{
    dj_t *d = r->d;
    int i, n = t->len - 2;
    uint32_t at;
    if (d->ncode + (uint32_t)n + 4u > d->cap) {
        fail(r, "TOO BIG", t->pos);
        return;
    }
    emit(r, O_STR);
    at = d->ncode;
    emit16(r, 0);
    emit(r, O_JMP);
    emit16(r, 0);                                   /* (its length after the escapes: below) */
    {
        uint32_t s = d->ncode, jat = s - 2u;
        for (i = 0; i < n; i++) {
            char c = r->src[t->pos + 1 + i];
            if (c == '\\' && i + 1 < n) {
                c = r->src[t->pos + 2 + i];
                i++;
                if ((c == 'x' && i + 2 < n) || (c == 'u' && i + 4 < n)) {   /* \xHH, \uHHHH (past 255: ?) */
                    int k, v = 0, nd = c == 'x' ? 2 : 4;
                    for (k = 0; k < nd; k++) {
                        char h = r->src[t->pos + 2 + i + k];
                        v = v * 16 + (h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 :
                                      h >= 'A' && h <= 'F' ? h - 'A' + 10 : 0);
                    }
                    i += nd;
                    c = (char)(v > 255 ? '?' : v);
                } else
                    c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == '0' ? 0 : c;
            }
            emit(r, c);
        }
        emit(r, 0);
        d->code[at] = (uint8_t)(s & 255);
        d->code[at + 1] = (uint8_t)(s >> 8);
        patch(r, (int)jat);                         /* (0.1.95: was n + 1, wrong with \n \x..: a jump into the text) */
    }
}
static int const_array(rd_t *r)                     /* at "[": all numbers (or holes, or such lists): made once */
{
    int k = 1, depth = 1;
    for (;;) {
        tok_t *t = peekt(r, k);
        if (t->t == T_EOF)
            return 0;
        if (isop(t, "["))
            depth++;
        else if (isop(t, "]")) {
            if (--depth == 0)
                return 1;
        } else if (!(t->t == T_NUM || isop(t, ",") || (isop(t, "-") && peekt(r, k + 1)->t == T_NUM)))
            return 0;
        k++;
    }
}
DJ_IN uint32_t arr_alloc(dj_t *d, uint32_t *top, uint32_t limit, int n)
{
    uint32_t at = (*top + 3u) & ~3u, need = (uint32_t)sizeof(darr) + (uint32_t)(n > 0 ? n - 1 : 0) * sizeof(dv);
    if (at + need > limit) {
        d->why = 1;
        return 0;
    }
    *top = at + need;
    ((darr *)(d->base + at))->len = (uint16_t)n;
    ((darr *)(d->base + at))->cap = (uint16_t)n;
    return at;
}
static uint32_t read_const_array(rd_t *r)            /* at "[" (const_array said so): the list, made now (counted
                                                    * first, made in place: no list on the stack) */
{
    dj_t *d = r->d;
    int n = 0, i = 0, k = 1, depth = 1, any = 0;
    uint32_t at;
    for (;;) {                                      /* its elements: a comma each at its own depth, and the last */
        tok_t *t = peekt(r, k++);
        if (t->t == T_EOF)
            break;
        if (isop(t, "["))
            depth++;
        else if (isop(t, "]")) {
            if (--depth == 0)
                break;
        } else if (depth == 1 && isop(t, ",")) {
            n++;
            any = 0;
            continue;
        }
        if (depth >= 1)
            any = 1;
    }
    n += any;
    at = arr_alloc(d, &d->heap0, d->heapend, n);
    if (!at && n) {
        fail(r, "TOO BIG", cur(r)->pos);
        return 0;
    }
    expect(r, "[");
    while (!r->bad && !isop(cur(r), "]") && i < n) {
        dv v = und();
        if (isop(cur(r), ",")) {                    /* a hole: undefined */
            r->i++;
            ((darr *)(d->base + at))->e[i++] = v;
            continue;
        }
        if (isop(cur(r), "[")) {
            uint32_t sub = read_const_array(r);
            v.k = K_ARR;
            v.r = (uint16_t)sub;
        } else {
            int neg = accept(r, "-");
            v.n = neg ? -tk_num(r, cur(r)) : tk_num(r, cur(r));
            r->i++;
        }
        ((darr *)(d->base + at))->e[i++] = v;
        if (!accept(r, ","))
            break;
    }
    expect(r, "]");
    return at;
}
/* [e0, e1, ...][i] (0.1.96): the items as blocks, a table to them, the index, then O_SEL runs block i alone (GRANDDAD
 * made its 64 items a sample for one). If an item changes something (a = ..., a call) all run in order, as the browser */
static int sel_list(rd_t *r, int paren)          /* (0.2.11 paren: ([ ... ])[i], the list in brackets) */
{
    dj_t *d = r->d;
    int k = 1, depth = 1, n = 1, empty = 1, i, tab, skip, side0;
    for (;;) {                                      /* (the list's end, its items; then "[" after it, not "] =") */
        tok_t *t = peekt(r, k);
        if (t->t == T_EOF)
            return 0;
        if (isop(t, "(") || isop(t, "[") || isop(t, "{"))
            depth++;
        else if (isop(t, ")") || isop(t, "]") || isop(t, "}")) {
            if (--depth == 0)
                break;
        } else if (depth == 1 && isop(t, ","))
            n++;
        else if (depth == 1 && isop(t, "..."))
            return 0;                               /* (0.2.33: a spread in it: as a list, below) */
        if (depth >= 1 && !(depth == 1 && isop(t, ",")))
            empty = 0;
        k++;
    }
    if (empty || n > 255 || (paren && !isop(peekt(r, k + 1), ")")) || !isop(peekt(r, k + 1 + paren), "["))
        return 0;
    for (i = 1; i < k; i++) {                       /* (an item that changes something: the plain list, at once) */
        static const char *const SE[] = {"=", "+=", "-=", "*=", "/=", "%=", "**=", "<<=", ">>=", ">>>=", "&=", "|=",
                                          "^=", "++", "--"};
        tok_t *t = peekt(r, i), *pv = peekt(r, i - 1);
        int j;
        for (j = 0; j < (int)(sizeof SE / sizeof *SE); j++)
            if (isop(t, SE[j]))
                return 0;
        if (isop(t, "(") && (isop(pv, ")") || isop(pv, "]") || (pv->t == T_ID && bi_id(r, pv) < 0)))
            return 0;                               /* (a call of the song's own function) */
    }
    {
        int j = k + 2 + paren, dp = 1;
        for (;; j++) {
            tok_t *t = peekt(r, j);
            if (t->t == T_EOF)
                return 0;
            if (isop(t, "(") || isop(t, "[") || isop(t, "{"))
                dp++;
            else if ((isop(t, ")") || isop(t, "]") || isop(t, "}")) && --dp == 0)
                break;
        }
        if ((isop(peekt(r, j + 1), "=") && !isop(peekt(r, j + 2), "=")) || isop(peekt(r, j + 1), "++") ||
            isop(peekt(r, j + 1), "--"))
            return 0;
        {
            static const char *const CA[] = {"+=", "-=", "*=", "/=", "%=", "**=", "<<=", ">>=", ">>>=", "&=", "|=", "^="};
            for (i = 0; i < (int)(sizeof CA / sizeof *CA); i++)
                if (isop(peekt(r, j + 1), CA[i]))
                    return 0;
        }
    }
    r->i++;                                         /* "[" */
    emit(r, O_JMP);
    skip = (int)d->ncode;
    emit16(r, 0);
    tab = (int)d->ncode;
    for (i = 0; i < n; i++)
        emit16(r, 0);
    side0 = r->side;
    for (i = 0; i < n && !r->bad; i++) {
        int at = (int)d->ncode;
        d->code[tab + 2 * i] = (uint8_t)(at & 255);
        d->code[tab + 2 * i + 1] = (uint8_t)(at >> 8);
        r->tgt = at;
        r->kat = r->gat = r->pwat = -1;
        if (isop(cur(r), ",") || isop(cur(r), "]"))
            emit(r, O_UND);
        else
            assign(r);
        emit(r, O_SELRET);
        if (i < n - 1 && !accept(r, ","))
            fail(r, "A , WANTED AT", cur(r)->pos);
    }
    accept(r, ",");
    expect(r, "]");
    if (paren)
        expect(r, ")");
    patch(r, skip);
    if (r->side == side0) {                         /* (nothing changed by them: only the one asked for) */
        expect(r, "[");
        expr(r);
        expect(r, "]");
        emit(r, O_SEL);
        emit(r, n);
        emit16(r, tab);
    } else {                                        /* (all, in order, then the list as before) */
        for (i = 0; i < n; i++) {
            emit(r, O_SEL1);
            emit(r, i);
            emit16(r, tab);
        }
        emit(r, O_NEWA);
        emit(r, n);
    }
    return 1;
}
static int spread_len(rd_t *r, int k)              /* (the tokens of one item from k: to the , or ] at its depth) */
{
    int n = 0, depth = 0;
    for (;; n++) {
        tok_t *t = peekt(r, k + n);
        if (t->t == T_EOF)
            return n;
        if (isop(t, "(") || isop(t, "[") || isop(t, "{"))
            depth++;
        else if (isop(t, ")") || isop(t, "]") || isop(t, "}")) {
            if (--depth < 0)
                return n;
        } else if (!depth && isop(t, ","))
            return n;
    }
}
static int has_spread(rd_t *r)                      /* (at "[": a ... at its depth) */
{
    int k = 1, depth = 1;
    for (;; k++) {
        tok_t *t = peekt(r, k);
        if (t->t == T_EOF)
            return 0;
        if (isop(t, "(") || isop(t, "[") || isop(t, "{"))
            depth++;
        else if (isop(t, ")") || isop(t, "]") || isop(t, "}")) {
            if (--depth == 0)
                return 0;
        } else if (depth == 1 && isop(t, "..."))
            return 1;
    }
}
/* (0.2.87, the user's FM1 crashed twice on 0.2.85 reading a song: the main stack ran out in the reader, each ( ... )
 * level a few hundred bytes. The reader stops with TOO DEEP before the stack's end (on the FM1: 2 KB above it; else
 * 48 KB from where it started), and function's scope copy left primary's frame (360 B a level, now its own) */
static uintptr_t dj_floor;
#if defined(PLAT_HOST) && !defined(__EMSCRIPTEN__)
uintptr_t dj_stk_top, dj_stk_lo;                   /* (host tests: the reader's deepest stack, hook song_stk) */
#endif
#if !defined(PLAT_HOST)
extern char _ustack_lo[], _ustack_top[];
#endif
static void dj_floor_set(void)
{
    volatile char here;
    uintptr_t sp = (uintptr_t)&here;
#if !defined(PLAT_HOST)
    if (sp > (uintptr_t)_ustack_lo && sp <= (uintptr_t)_ustack_top) {
        dj_floor = (uintptr_t)_ustack_lo + 2048u;
        return;
    }
#endif
#if defined(PLAT_HOST) && !defined(__EMSCRIPTEN__)
    dj_stk_top = dj_stk_lo = sp;
#endif
    dj_floor = sp > 49152u ? sp - 49152u : 0;
}
static __attribute__((noinline)) int too_deep(rd_t *r)
{
    volatile char here;
#if defined(PLAT_HOST) && !defined(__EMSCRIPTEN__)
    if ((uintptr_t)&here < dj_stk_lo)
        dj_stk_lo = (uintptr_t)&here;
#endif
    if ((uintptr_t)&here < dj_floor) {
        fail(r, "TOO DEEP", cur(r)->pos);
        return 1;
    }
    return 0;
}
static __attribute__((noinline)) void fun_expr(rd_t *r, tok_t *t)   /* function (a, b) { ... } (primary's, at
                                                     * "function") */
{
    dj_t *d = r->d;
    scope_t keep;
    int np = 0, fidx, jat;
    r->i++;
    if (cur(r)->t == T_ID)
        r->i++;
    if (d->nf >= DJ_MAXF) {
        fail(r, "TOO MANY FUNCTIONS", t->pos);
        return;
    }
    fidx = d->nf++;
    scope_in(r, &keep);
    expect(r, "(");
    while (!r->bad && cur(r)->t == T_ID) {
        r->ldecl[lslot(r, cur(r), 1)] = cur(r)->pos;
        r->i++;
        np++;
        if (!accept(r, ","))
            break;
    }
    expect(r, ")");
    if (keep.infun)
        env_here(r);
    emit(r, O_FUN);
    emit16(r, fidx);
    emit(r, O_JMP);
    jat = (int)d->ncode;
    emit16(r, 0);
    d->f[fidx].code = (uint16_t)d->ncode;
    if (!isop(cur(r), "{"))
        fail(r, "A { WANTED AT", cur(r)->pos);
    box_params(r, np);
    fun_body(r, fidx, np);
    {
        int off = (int)d->ncode - (jat + 2);
        d->code[jat] = (uint8_t)(off & 255);
        d->code[jat + 1] = (uint8_t)((off >> 8) & 255);
    }
    scope_out(r, &keep, fidx);
}
static void primary(rd_t *r)
{
    tok_t *t = cur(r);
    if (r->bad || too_deep(r))
        return;
    if (t->t == T_NUM) {
        r->i++;
        emitk(r, tk_num(r, t));
        {                                           /* (its log2 read again from the text: 8e106) */
            int l;
            float l2;
            rdnum(r->src + t->pos, &l, &l2);
            r->kl2 = l2;
        }
    } else if (t->t == T_STR) {
        r->i++;
        str_const(r, t);
    } else if (t->t == T_ID) {
        if (isop(peekt(r, 1), "=>")) {
            arrow(r);
            return;
        }
        if (ideq(r, t, "function")) {               /* function (a, b) { ... }: as an arrow */
            fun_expr(r, t);
            return;
        }
        r->i++;
        load_name(r, t);
    } else if (isop(t, "(")) {
        if (is_arrow(r)) {
            arrow(r);
            return;
        }
        r->i++;
        if (isop(cur(r), "[") && !const_array(r) && sel_list(r, 1))
            return;                                 /* (0.2.11: ([a, b])[i]: as [a, b][i], only item i made) */
        expr(r);
        expect(r, ")");
    } else if (isop(t, "[")) {
        if (const_array(r)) {
            uint32_t at = read_const_array(r);
            emit(r, O_ARRK);
            emit16(r, (int)at);
        } else if (sel_list(r, 0)) {
            ;                                       /* (0.1.96: [ ... ][i] read as one) */
        } else if (isop(peekt(r, 1), "...") && isop(peekt(r, 2 + spread_len(r, 2)), "]")) {   /* (0.2.26: [...list]: the
                                                     * list (its values as they are)) */
            r->i += 2;
            assign(r);
            expect(r, "]");
        } else if (has_spread(r)) {                 /* (0.2.33, the audit A22: [a, ...b, c]: [a].concat(b, [c])) */
            int n = 0, na = 0;
            r->i++;
            while (!r->bad && !isop(cur(r), "]") && !isop(cur(r), "...")) {
                if (isop(cur(r), ","))
                    emit(r, O_UND);
                else
                    assign(r);
                n++;
                if (!accept(r, ","))
                    break;
            }
            emit(r, O_NEWA);
            emit(r, n);
            emit(r, O_MEM);
            emit(r, 60 + M_CONCAT);
            while (!r->bad && !isop(cur(r), "]")) {
                if (accept(r, "...")) {
                    assign(r);
                    na++;
                    if (!accept(r, ","))
                        break;
                    continue;
                }
                n = 0;
                while (!r->bad && !isop(cur(r), "]") && !isop(cur(r), "...")) {
                    if (isop(cur(r), ","))
                        emit(r, O_UND);
                    else
                        assign(r);
                    n++;
                    if (!accept(r, ","))
                        break;
                }
                emit(r, O_NEWA);
                emit(r, n);
                na++;
                if (!isop(cur(r), "...") && !isop(cur(r), "]"))
                    break;
            }
            expect(r, "]");
            emit(r, O_CALL);
            emit(r, na);
            r->side++;
            r->kat = r->gat = r->sgat = r->slat = r->lat = -1;
        } else {
            int n = 0;
            r->i++;
            while (!r->bad && !isop(cur(r), "]")) {
                if (isop(cur(r), ","))
                    emit(r, O_UND);
                else
                    assign(r);
                n++;
                if (!accept(r, ","))
                    break;
            }
            expect(r, "]");
            emit(r, O_NEWA);
            emit(r, n);
        }
    } else if (isop(t, "{")) {                      /* (0.2.26: an object: {t: 300, m: 1}; {length: n} reads as n,
                                                     * for Array.from) */
        r->i++;
        if (ideq(r, cur(r), "length") && isop(peekt(r, 1), ":")) {
            r->i += 2;
            assign(r);
            expect(r, "}");
            return;
        }
        emit(r, O_NEWO);
        while (!r->bad && !isop(cur(r), "}")) {
            tok_t *k = cur(r);
            if (k->t != T_ID && k->t != T_STR) {
                fail(r, "UNEXPECTED AT", k->pos);
                return;
            }
            r->i++;
            expect(r, ":");
            emit(r, O_DUP);
            {
                int ps = pslot(r, k);
                r->pdef |= (uint16_t)(1u << (ps & 15));
                emitk(r, (float)ps);
            }
            assign(r);
            emit(r, O_SETIDX);
            emit(r, O_POP);
            r->kat = r->gat = r->sgat = r->slat = r->lat = -1;
            if (!accept(r, ","))
                break;
        }
        expect(r, "}");
    } else {
        fail(r, "UNEXPECTED AT", t->pos);
    }
}
static const struct { const char *o; int op; } ASG[] = {{"+=", O_ADD}, {"-=", O_SUB}, {"*=", O_MUL}, {"/=", O_DIV},
    {"%=", O_MOD}, {"**=", O_POW}, {"&=", O_AND}, {"|=", O_OR}, {"^=", O_XOR}, {"<<=", O_SHL}, {">>=", O_SHR},
    {">>>=", O_USHR}, {"?\?=", O_NUL}};
/* calls, [index], .name: places to store into for assignment (returns 1 a name, 2 an index: its parts on the stack) */
static int postfix(rd_t *r, tok_t **name)
{
    int place = 0, want = r->wantmem;
    tok_t *t = cur(r);
    *name = 0;
    r->wantmem = 0;                                 /* (0.2.33, the audit A22: ++a[i]: the last [i] / .name left as a place) */
    if (t->t == T_ID && !isop(peekt(r, 1), "=>") && !ideq(r, t, "function")) {
        *name = t;
        place = 1;
    }
    primary(r);
    if (*name && isop(cur(r), "(") && r->gat >= 0 && r->gat == (int)r->d->ncode - 3 && r->d->code[r->gat] == O_GG &&
        r->ncall < 24) {                            /* (0.2.25: a song variable called: checked when all is read) */
        r->callg[r->ncall] = (int16_t)(r->d->code[r->gat + 1] | r->d->code[r->gat + 2] << 8);
        r->callp[r->ncall++] = (int16_t)(*name)->pos;
    }
    for (;;) {
        if (r->bad)
            return 0;
        if (isop(cur(r), "(")) {
            int n = 0;
            r->i++;
            while (!r->bad && !isop(cur(r), ")")) {
                assign(r);
                n++;
                if (!accept(r, ","))
                    break;
            }
            expect(r, ")");
            emit(r, O_CALL);
            emit(r, n);
            r->side++;
            place = 0;
        } else if (isop(cur(r), "[")) {
            r->i++;
            expr(r);
            expect(r, "]");
            if ((isop(cur(r), "=") && !isop(peekt(r, 1), "=")) ||
                (want && !isop(cur(r), "[") && !isop(cur(r), ".") && !isop(cur(r), "("))) {
                place = 2;                          /* (a[i] = v: the list and the index stay) */
                return place;
            }
            if (isop(cur(r), "++") || isop(cur(r), "--"))
                return isop(cur(r), "++") ? 90 : 91;   /* (0.2.26: a[i]++: (a[i] += 1) - 1) */
            {
                int q;
                for (q = 0; q < (int)(sizeof ASG / sizeof *ASG); q++)
                    if (isop(cur(r), ASG[q].o))
                        return 3 + q;               /* (0.2.24: a[i] op= v: 3 + its ASG entry) */
            }
            {
                dj_t *d = r->d;
                int n = (int)d->ncode;
                if (r->lat >= 0 && r->lat == n - 5 && r->gat == n - 3 && r->tgt <= r->lat && d->code[r->lat] == O_GL &&
                    d->code[r->gat] == O_GG && d->code[r->gat + 2] == 0) {   /* (0.2.11: ar[i]: GL GG IDX as one) */
                    int l = d->code[r->lat + 1], g = d->code[r->gat + 1];
                    d->ncode = (uint32_t)r->lat;
                    r->lat = r->gat = r->kat = -1;
                    emit(r, O_IDXLG);
                    emit(r, l);
                    emit(r, g);
                    place = 0;
                    continue;
                }
            }
            emit(r, O_IDX);
            place = 0;
        } else if (isop(cur(r), ".")) {
            tok_t *m;
            int i, id = -1;
            r->i++;
            m = cur(r);
            if (m->t != T_ID) {
                fail(r, "A NAME WANTED AT", m->pos);
                return 0;
            }
            r->i++;
            if (ideq(r, m, "length"))
                id = 100;
            for (i = 0; i < BI_N && id < 0; i++)
                if (ideq(r, m, BI_NAME[i]))
                    id = 1 + i;
            for (i = 0; i < (int)(sizeof MK / sizeof *MK) && id < 0; i++)
                if (ideq(r, m, MK[i].n))
                    id = 40 + i;
            for (i = 0; i < M_N && id < 0; i++)
                if (ideq(r, m, M_NAME[i]))
                    id = 60 + i;
            if (id < 0) {                           /* (0.2.26: an object's value by name: as [its place]) */
                int q, ps = pslot(r, m);
                emitk(r, (float)ps);
                if (isop(cur(r), "=") && !isop(peekt(r, 1), "=")) {
                    r->pdef |= (uint16_t)(1u << (ps & 15));
                    return 2;
                }
                if (want && !isop(cur(r), "[") && !isop(cur(r), ".") && !isop(cur(r), "("))
                    return 2;
                if (isop(cur(r), "++") || isop(cur(r), "--"))
                    return isop(cur(r), "++") ? 90 : 91;
                for (q = 0; q < (int)(sizeof ASG / sizeof *ASG); q++)
                    if (isop(cur(r), ASG[q].o)) {
                        r->pdef |= (uint16_t)(1u << (ps & 15));
                        return 3 + q;
                    }
                if (isop(cur(r), "(") && r->nmcall < 16)   /* (0.2.33, the audit A14: o.f() / a list's .pop(): checked
                                                     * when all is read) */
                    r->mtok[r->nmcall++] = (int16_t)(m - r->tk);
                emit(r, O_IDX);
                place = 0;
                continue;
            }
            emit(r, O_MEM);
            emit(r, id);
            place = 0;
        } else
            return place;
    }
}
static void unary(rd_t *r)
{
    tok_t *t = cur(r), *nm;
    if (isop(t, "!") || isop(t, "~") || isop(t, "-") || isop(t, "+")) {
        int o = isop(t, "!") ? O_NOT : isop(t, "~") ? O_BNOT : isop(t, "-") ? O_NEG : O_POS;
        r->i++;
        unary(r);
        emit(r, o);
        return;
    }
    if (isop(t, "++") || isop(t, "--")) {           /* ++x */
        int inc = isop(t, "++");
        r->i++;
        nm = cur(r);
        if (nm->t == T_ID && (isop(peekt(r, 1), "[") || isop(peekt(r, 1), "."))) {   /* (0.2.33, the audit A22: ++a[i],
                                                     * --o.n: a[i] += 1, its new value) */
            tok_t *nm2;
            r->wantmem = 1;
            if (postfix(r, &nm2) != 2) {
                fail(r, "A NAME WANTED AT", nm->pos);
                return;
            }
            emit(r, O_DUP2);
            emit(r, O_IDX);
            emitk(r, 1.0f);
            emit(r, inc ? O_ADD : O_SUB);
            emit(r, O_SETIDX);
            r->side++;
            r->kat = r->gat = r->sgat = r->slat = r->lat = -1;
            return;
        }
        if (nm->t != T_ID) {
            fail(r, "A NAME WANTED AT", nm->pos);
            return;
        }
        r->i++;
        {
            int at = (int)r->d->ncode;
            load_name(r, nm);
            emitk(r, 1.0f);
            emit(r, inc ? O_ADD : O_SUB);
            store_name(r, nm);
            r->incat = at;                          /* (0.2.11: a statement of its own: emit_pop makes it O_GINC) */
        }
        return;
    }
    if (ideq(r, t, "typeof")) {                     /* (0.2.26: its type's name: undefined number string function
                                                     * object; was undefined always) */
        static const char *const TN[5] = {"undefined", "number", "string", "function", "object"};
        int q, at[5];
        tok_t *tt;
        r->i++;
        tt = cur(r);
        if (tt->t == T_ID && !isop(peekt(r, 1), "(") && !isop(peekt(r, 1), "[") && !isop(peekt(r, 1), ".") &&
            lslot(r, tt, 0) < 0 && !(r->infun && (cslot(r, tt) >= 0 || outer_has(r, tt))) && bi_id(r, tt) < 0 &&
            mk_id(r, tt) < 0 && !ideq(r, tt, "Math") && !ideq(r, tt, "undefined") && !ideq(r, tt, "null") &&
            !ideq(r, tt, "true") && !ideq(r, tt, "false") && !ideq(r, tt, "NaN") && !ideq(r, tt, "Infinity")) {
            int g = gslot(r, tt);                   /* (0.2.33, the audit A22: typeof zz == 'function' ? zz(t) : t: a
                                                     * guarded call is not an unknown function) */
            r->gst[g >> 3] |= (uint8_t)(1u << (g & 7));
        }
        unary(r);
        emit(r, O_JMP);                             /* (the five names in the code, jumped over) */
        {
            int j = (int)r->d->ncode, k;
            emit16(r, 0);
            for (q = 0; q < 5; q++) {
                at[q] = (int)r->d->ncode;
                for (k = 0; TN[q][k]; k++)
                    emit(r, TN[q][k]);
                emit(r, 0);
            }
            patch(r, j);
        }
        emit(r, O_TYPEOF);
        for (q = 0; q < 5; q++)
            emit16(r, (int)((r->d->code + at[q]) - r->d->base));
        r->kat = r->gat = r->sgat = r->slat = r->lat = -1;
        return;
    }
    if (ideq(r, t, "void")) {
        r->i++;
        unary(r);
        emit_pop(r);
        emit(r, O_UND);
        return;
    }
    {
        int place = postfix(r, &nm);
        if (place == 1 && (isop(cur(r), "++") || isop(cur(r), "--"))) {   /* x++: the old value */
            int inc = isop(cur(r), "++"), at = r->gat >= 0 && r->gat == (int)r->d->ncode - 3 ? r->gat : -1;
            r->i++;
            emit(r, O_DUP);
            emitk(r, 1.0f);
            emit(r, inc ? O_ADD : O_SUB);
            store_name(r, nm);
            emit_pop(r);
            r->incat = at;                          /* (0.2.11: checked by emit_pop: GG DUP K op SGP) */
        }
        if (place == 2) {                           /* a[i] = v as an expression of its own */
            r->i++;
            assign(r);
            emit(r, O_SETIDX);
            r->side++;
        }
        if (place == 90 || place == 91) {          /* (0.2.26: a[i]++ / a[i]--: the old value) */
            r->i++;
            emit(r, O_DUP2);
            emit(r, O_IDX);
            emitk(r, 1.0f);
            emit(r, place == 90 ? O_ADD : O_SUB);
            emit(r, O_SETIDX);
            emitk(r, 1.0f);
            emit(r, place == 90 ? O_SUB : O_ADD);
            r->side++;
            r->kat = r->gat = r->sgat = r->slat = r->lat = -1;
        } else if (place >= 3) {                    /* (0.2.24: a[i] op= v: a[i] = a[i] op v, the list and index read
                                                     * once: u[0] += 1 in DO MY BEAT BRO, f[i] ??= 0) */
            r->i++;
            emit(r, O_DUP2);
            emit(r, O_IDX);
            assign(r);
            emit(r, ASG[place - 3].op);
            emit(r, O_SETIDX);
            r->side++;
        }
    }
}
static void emit_bin(rd_t *r, int op)              /* a binary operator, joined to a number / variable before it */
{
    dj_t *d = r->d;
    int n = (int)d->ncode;
    if (op == O_DIV && r->kat >= 0 && r->kat == n - 3 && r->kl2 > 100.0f && r->pwat >= 0 && r->pwat == r->kat - 3 &&
        r->tgt <= r->pwat && d->code[r->kat] == O_K) {   /* x ** k / 8e106: in logs (both past the float's range) */
        int at = r->pwat, kl = konst(r, r->kl2), pop = d->code[at];
        uint8_t b1 = d->code[at + 1], b2 = d->code[at + 2];
        d->ncode = (uint32_t)at;
        r->kat = r->gat = r->pwat = -1;
        if (pop == O_GK(O_POW) && kl < 256) {
            emit(r, O_POWDIVG);
            emit(r, b1);
            emit(r, b2);
            emit(r, kl);
            return;
        }
        if (pop == O_XK(O_POW)) {
            emit(r, O_POWDIVX);
            emit(r, b1);
            emit(r, b2);
            emit16(r, kl);
            return;
        }
        d->ncode = (uint32_t)n;                     /* (not one: as it was) */
    }
    if (r->kat >= 0 && r->kat == n - 3 && r->tgt <= r->kat && d->code[r->kat] == O_K) {
        int k = d->code[r->kat + 1];
        if (r->gat >= 0 && r->gat == r->kat - 3 && r->tgt <= r->gat && d->code[r->gat] == O_GG &&
            d->code[r->gat + 2] == 0 && d->code[r->kat + 2] == 0) {   /* GG g K k op: one, g and k a byte each */
            int g = d->code[r->gat + 1];
            d->ncode = (uint32_t)r->gat;
            r->kat = r->gat = -1;
            r->pwat = op == O_POW ? (int)d->ncode : -1;
            r->gkat = (int)d->ncode;                /* (0.2.11: a loop's test: O_JGK) */
            emit(r, O_GK(op));
            emit(r, g);
            emit(r, k);
            return;
        }
        if (r->lat >= 0 && r->lat == r->kat - 2 && r->tgt <= r->lat && d->code[r->lat] == O_GL &&
            d->code[r->kat + 2] == 0 && op != O_POW && op != O_EQ && op != O_NE) {   /* (0.2.11: GL l K k op: one) */
            int l = d->code[r->lat + 1];
            d->ncode = (uint32_t)r->lat;
            r->kat = r->gat = r->lat = r->pwat = -1;
            emit(r, O_LK);
            emit(r, op);
            emit(r, l);
            emit(r, k);
            return;
        }
        {
            int k2 = d->code[r->kat + 2];
            d->ncode = (uint32_t)r->kat;
            r->kat = r->gat = -1;
            r->pwat = op == O_POW ? (int)d->ncode : -1;
            emit(r, O_XK(op));
            emit(r, k);
            emit(r, k2);
            return;
        }
    }
    if (r->gat >= 0 && r->gat == n - 3 && r->tgt <= r->gat && d->code[r->gat] == O_GG && d->code[r->gat + 2] == 0) {
        int g = d->code[r->gat + 1];
        d->ncode = (uint32_t)r->gat;
        r->kat = r->gat = -1;
        emit(r, O_XG(op));
        emit(r, g);
        return;
    }
    if (r->lat >= 0 && r->lat == n - 2 && r->tgt <= r->lat && d->code[r->lat] == O_GL && op != O_POW && op != O_EQ &&
        op != O_NE) {                               /* (0.2.11: x op a local: one) */
        int l = d->code[r->lat + 1];
        if (r->kat >= 0 && r->kat == r->lat - 3 && r->tgt <= r->kat && d->code[r->kat] == O_K &&
            d->code[r->kat + 2] == 0) {             /* (K k GL l op: "3 + y", as O_LK with the two swapped) */
            int k = d->code[r->kat + 1];
            d->ncode = (uint32_t)r->kat;
            r->kat = r->gat = r->lat = r->pwat = -1;
            emit(r, O_LK);
            emit(r, op | 0x80);
            emit(r, l);
            emit(r, k);
            return;
        }
        d->ncode = (uint32_t)r->lat;
        r->kat = r->gat = r->lat = r->pwat = -1;
        r->xlat = (int)d->ncode;                    /* (if (x <= l): O_JZCL) */
        emit(r, O_XL);
        emit(r, op);
        emit(r, l);
        return;
    }
    r->cmpat = (int)d->ncode;                      /* (0.2.11: if (x <= y): O_JZC) */
    emit(r, op);
}
static int is_cmp(int op) { return op >= O_LT && op <= O_GE; }
static void emit_jz(rd_t *r)                        /* (0.2.11: an if's / a ?'s jump: one step with its compare) */
{
    dj_t *d = r->d;
    int n = (int)d->ncode;
    if (r->cmpat >= 0 && r->cmpat == n - 1 && r->tgt <= r->cmpat && is_cmp(d->code[r->cmpat])) {
        int op = d->code[r->cmpat];
        d->ncode = (uint32_t)r->cmpat;
        r->cmpat = r->kat = r->gat = r->lat = -1;
        emit(r, O_JZC);
        emit(r, op - O_LT);
        return;
    }
    if (r->xlat >= 0 && r->xlat == n - 3 && r->tgt <= r->xlat && d->code[r->xlat] == O_XL &&
        is_cmp(d->code[r->xlat + 1])) {             /* (x <= a local) */
        int op = d->code[r->xlat + 1], l = d->code[r->xlat + 2];
        d->ncode = (uint32_t)r->xlat;
        r->xlat = r->kat = r->gat = r->lat = -1;
        emit(r, O_JZCL);
        emit(r, l);
        emit(r, op - O_LT);
        return;
    }
    emit(r, O_JZ);
}
static void emit_jnz(rd_t *r, int body)             /* (a loop's jump back: "i >= 0" with it, one step) */
{
    dj_t *d = r->d;
    int n = (int)d->ncode, at = r->gkat;
    if (at >= 0 && at == n - 3 && r->tgt <= at && d->code[at] >= O_GK(O_LT) && d->code[at] <= O_GK(O_GE)) {
        int op = d->code[at] - O_GK(O_ADD) + O_ADD;
        uint8_t g = d->code[at + 1], k = d->code[at + 2];
        d->ncode = (uint32_t)at;
        r->gkat = r->kat = r->gat = -1;
        emit(r, O_JGK);
        emit(r, g);
        emit(r, k);
        emit(r, op - O_LT);
    } else
        emit(r, O_JNZ);
    emit16(r, body - ((int)d->ncode + 2));
}
static void power(rd_t *r)
{
    unary(r);
    if (accept(r, "**")) {
        power(r);                                   /* (right to left) */
        emit_bin(r, O_POW);
    }
}
/* the binary operators, one function by precedence climbing (0.1.91: a function a level used 3x the stack, and
 * SONG 3's nesting crashed the FM1): 1 || ??, 2 &&, 3 |, 4 ^, 5 &, 6 == !=, 7 < > <= >=, 8 << >> >>>, 9 + -, 10 * / % */
static const struct { const char *o; int op, lv; } BIN[] = {
    {"*", O_MUL, 10}, {"/", O_DIV, 10}, {"%", O_MOD, 10}, {"+", O_ADD, 9}, {"-", O_SUB, 9}, {"<<", O_SHL, 8},
    {">>", O_SHR, 8}, {">>>", O_USHR, 8}, {"<", O_LT, 7}, {">", O_GT, 7}, {"<=", O_LE, 7}, {">=", O_GE, 7},
    {"==", O_EQ, 6}, {"!=", O_NE, 6}, {"===", O_EQ, 6}, {"!==", O_NE, 6}, {"&", O_AND, 5}, {"^", O_XOR, 4},
    {"|", O_OR, 3}, {"&&", O_JZK, 2}, {"||", O_JNZK, 1}, {"??", O_NUL, 1}};   /* (0.2.24: ?? its own: 0 kept) */
static int bin_at(rd_t *r)                          /* the operator here: its BIN index, -1 none */
{
    int i;
    tok_t *t = cur(r);
    if (t->t != T_OP)
        return -1;
    for (i = 0; i < (int)(sizeof BIN / sizeof *BIN); i++)
        if (t->op == op_id(BIN[i].o))
            return i;
    return -1;
}
static void binary(rd_t *r, int minlv)
{
    power(r);
    for (;;) {
        int h = bin_at(r), lv;
        if (h < 0 || r->bad || (lv = BIN[h].lv) < minlv)
            return;
        r->i++;
        if (BIN[h].op == O_JZK || BIN[h].op == O_JNZK) {   /* && || ??: the right side only if needed */
            int at;
            emit(r, BIN[h].op);
            at = (int)r->d->ncode;
            emit16(r, 0);
            binary(r, lv + 1);
            r->tgt = (int)r->d->ncode;
            {
                int off = (int)r->d->ncode - (at + 2);
                r->d->code[at] = (uint8_t)(off & 255);
                r->d->code[at + 1] = (uint8_t)((off >> 8) & 255);
            }
        } else if (BIN[h].op == O_NUL) {          /* (0.2.24: ??: not joined to what is before it) */
            binary(r, lv + 1);
            emit(r, O_NUL);
        } else {
            binary(r, lv + 1);
            emit_bin(r, BIN[h].op);
        }
    }
}
static void patch(rd_t *r, int at)
{
    int off = (int)r->d->ncode - (at + 2);
    r->tgt = (int)r->d->ncode;
    r->d->code[at] = (uint8_t)(off & 255);
    r->d->code[at + 1] = (uint8_t)((off >> 8) & 255);
}
static void cond(rd_t *r)
{
    binary(r, 1);
    if (accept(r, "?")) {
        int j1, j2;
        emit_jz(r);
        j1 = (int)r->d->ncode;
        emit16(r, 0);
        assign(r);
        expect(r, ":");
        emit(r, O_JMP);
        j2 = (int)r->d->ncode;
        emit16(r, 0);
        patch(r, j1);
        assign(r);
        patch(r, j2);
    }
}
static void assign(rd_t *r)
{
    tok_t *t = cur(r);
    int i;
    if (r->bad)
        return;
    if (t->t == T_ID && isop(peekt(r, 1), "=") ) {  /* name = ... */
        r->i += 2;
        assign(r);
        store_name(r, t);
        return;
    }
    if (t->t == T_ID)
        for (i = 0; i < (int)(sizeof ASG / sizeof *ASG); i++)
            if (isop(peekt(r, 1), ASG[i].o)) {     /* name op= ... */
                r->i += 2;
                if ((ASG[i].op == O_ADD || ASG[i].op == O_SUB) && lslot(r, t, 0) < 0 &&
                    !(r->infun && (cslot(r, t) >= 0 || outer_has(r, t))) &&
                    (ideq(r, t, "t") || gexists(r, t) || bi_id(r, t) < 0)) {   /* (0.2.33: not a name from around a
                                                     * function: c += 1 in a funcbeat's function wrote a variable c) */   /* (a variable: O_GADD) */
                    int g = gslot(r, t);
                    r->gst[g >> 3] |= (uint8_t)(1u << (g & 7));
                    assign(r);
                    emit(r, ASG[i].op == O_ADD ? O_GADD : O_GSUB);
                    emit16(r, g);
                    r->side++;
                    if (g)
                        r->d->stateful = 1;         /* (t += ...: t is new each sample) */
                    return;
                }
                load_name(r, t);
                assign(r);
                emit(r, ASG[i].op);
                store_name(r, t);
                return;
            }
    cond(r);
}
static void expr(rd_t *r)                            /* a, b, c: the last one's value */
{
    assign(r);
    while (!r->bad && isop(cur(r), ",")) {
        r->i++;
        emit_pop(r);
        assign(r);
    }
}
static void block_or_stmt(rd_t *r)
{
    if (accept(r, "{")) {
        while (!r->bad && !isop(cur(r), "}") && cur(r)->t != T_EOF)
            stmt(r);
        expect(r, "}");
    } else
        stmt(r);
}
static int skip_to(rd_t *r, int k, const char *close)   /* (the token index of close at this depth from k; -1) */
{
    int depth = 0;
    for (;; k++) {
        tok_t *t = &r->tk[k];
        if (t->t == T_EOF || k >= r->nt) {
            fail(r, "NOT CLOSED AT", t->pos);
            return -1;
        }
        if (depth == 0 && isop(t, close))
            return k;
        if (isop(t, "(") || isop(t, "[") || isop(t, "{"))
            depth++;
        else if (isop(t, ")") || isop(t, "]") || isop(t, "}"))
            depth--;
    }
}
static void stmt(rd_t *r)
{
    tok_t *t = cur(r);
    if (r->bad || too_deep(r))
        return;
    if (accept(r, ";"))
        return;
    if (ideq(r, t, "throw")) {                      /* (0.1.95: the sample an error, as the browser) */
        r->i++;
        expr(r);
        emit(r, O_THROW);
        accept(r, ";");
        return;
    }
    if (ideq(r, t, "return")) {
        r->i++;
        if (isop(cur(r), ";") || isop(cur(r), "}"))
            emit(r, O_UND);
        else
            expr(r);
        emit(r, O_RET);
        accept(r, ";");
        return;
    }
    if (ideq(r, t, "function") && peekt(r, 1)->t == T_ID && isop(peekt(r, 2), "(")) {   /* (0.2.33, the audit A22:
                                                     * function g(x) {...}: g = that function; used after it, not before) */
        tok_t *n = peekt(r, 1);
        decl_local(r, n);
        primary(r);
        store_name(r, n);
        emit_pop(r);
        accept(r, ";");
        return;
    }
    if (ideq(r, t, "var") || ideq(r, t, "let") || ideq(r, t, "const")) {
        r->i++;
        do {
            tok_t *n = cur(r);
            if (n->t != T_ID) {
                fail(r, "A NAME WANTED AT", n->pos);
                return;
            }
            r->i++;
            decl_local(r, n);
            if (accept(r, "=")) {
                assign(r);
                store_name(r, n);
                emit_pop(r);
            }
        } while (accept(r, ","));
        accept(r, ";");
        return;
    }
    if (ideq(r, t, "if")) {
        int j1, j2;
        r->i++;
        expect(r, "(");
        expr(r);
        expect(r, ")");
        emit_jz(r);
        j1 = (int)r->d->ncode;
        emit16(r, 0);
        block_or_stmt(r);
        if (ideq(r, cur(r), "else")) {
            r->i++;
            emit(r, O_JMP);
            j2 = (int)r->d->ncode;
            emit16(r, 0);
            patch(r, j1);
            block_or_stmt(r);
            patch(r, j2);
        } else
            patch(r, j1);
        return;
    }
    if (ideq(r, t, "while")) {                      /* (0.1.97: JMP test; body; test; JNZ body: one jump a turn) */
        int ci, bi, end, body, j1;
        r->i++;
        expect(r, "(");
        ci = r->i;
        bi = skip_to(r, ci, ")");
        if (bi < 0)
            return;
        emit(r, O_JMP);
        j1 = (int)r->d->ncode;
        emit16(r, 0);
        body = r->tgt = (int)r->d->ncode;
        r->i = bi + 1;
        block_or_stmt(r);
        end = r->i;
        patch(r, j1);
        r->i = ci;
        expr(r);
        emit_jnz(r, body);
        r->i = end;
        return;
    }
    if (ideq(r, t, "for")) {                        /* for (init; cond; step) body */
        int top, j1, stepat, bodyj;
        r->i++;
        expect(r, "(");
        {                                           /* (0.2.26: for (x of list) body: the list and the place on the
                                                     * stack while it runs) */
            int dcl = ideq(r, cur(r), "var") || ideq(r, cur(r), "let") || ideq(r, cur(r), "const"), ni = r->i + dcl;
            if (ni + 1 < r->nt && r->tk[ni].t == T_ID && ideq(r, &r->tk[ni + 1], "of")) {
                tok_t *nm = &r->tk[ni];
                int test, jend;
                if (dcl)
                    decl_local(r, nm);
                r->i = ni + 2;
                expr(r);
                expect(r, ")");
                emitk(r, 0.0f);
                r->tgt = test = (int)r->d->ncode;
                emit(r, O_DUP2);
                emit(r, O_SWAP);
                emit(r, O_MEM);
                emit(r, 100);
                emit(r, O_LT);
                emit(r, O_JZ);
                jend = (int)r->d->ncode;
                emit16(r, 0);
                emit(r, O_DUP2);
                emit(r, O_IDX);
                r->kat = r->gat = r->lat = -1;
                store_name(r, nm);
                emit_pop(r);
                block_or_stmt(r);
                r->tgt = (int)r->d->ncode;
                emitk(r, 1.0f);
                emit(r, O_ADD);
                emit(r, O_JMP);
                emit16(r, test - ((int)r->d->ncode + 2));
                patch(r, jend);
                emit(r, O_POP);
                emit(r, O_POP);
                r->kat = r->gat = r->sgat = r->slat = r->lat = -1;
                return;
            }
        }
        if (ideq(r, cur(r), "var") || ideq(r, cur(r), "let") || ideq(r, cur(r), "const"))
            stmt(r);
        else {
            if (!isop(cur(r), ";")) {
                expr(r);
                emit_pop(r);
            }
            expect(r, ";");
        }
        {                                           /* (0.1.97: JMP test; body; step; test; JNZ body: the test and
                                                     * the step read again after the body, from their tokens) */
            int ci = r->i, si, bi, end, body;
            si = skip_to(r, ci, ";");
            bi = si < 0 ? -1 : skip_to(r, si + 1, ")");
            if (bi < 0)
                return;
            (void)top; (void)j1; (void)stepat;
            emit(r, O_JMP);
            bodyj = (int)r->d->ncode;
            emit16(r, 0);
            body = r->tgt = (int)r->d->ncode;
            r->i = bi + 1;
            block_or_stmt(r);
            end = r->i;
            r->tgt = (int)r->d->ncode;
            r->i = si + 1;
            if (!isop(cur(r), ")")) {
                int was = r->instep;
                r->instep = 1;
                expr(r);
                emit_pop(r);
                r->instep = was;
            }
            patch(r, bodyj);
            r->i = ci;
            if (!isop(cur(r), ";"))
                expr(r);
            else
                emitk(r, 1.0f);
            emit_jnz(r, body);
            r->i = end;
        }
        return;
    }
    expr(r);
    emit_pop(r);
    accept(r, ";");
}

static DJ_RAM int call_value(dj_t *d, dv fn, dv *args, int n, dv *out);
DJ_COLD dv k_fnkeep(dj_t *d, dv fn, dv old);
static int fb_setup(dj_t *d)                        /* (0.2.24: a funcbeat's setup run once: the function it gives back
                                                    * kept in its variable) */
{
    dv fn, out;
    fn.k = K_FUN;
    fn.r = (uint16_t)d->fbf;
    fn.n = 0.0f;
    fn.x = 0;
    d->heap = (d->heap0 + 3u) & ~3u;
    d->sp = 0;
    d->depth = 0;
    d->g[0] = num(0.0f);
    {
        int (*volatile cv)(dj_t *, dv, dv *, int, dv *) = call_value;   /* (through a pointer: from the flash to the RAM
                                                    * code is past a direct call's reach on the FM1) */
        if (!cv(d, fn, d->st, 0, &out) || out.k != K_FUN)
            return 0;
    }
    if (out.x) {                                    /* (0.2.33, the audit A4: its names from the setup, kept with it) */
        out = k_fnkeep(d, out, num(0.0f));
        if (out.k != K_FUN)
            return 0;
    }
    d->g[d->fbg] = out;
    return 1;
}
static int top_return(rd_t *r)                     /* (0.2.33, the audit A1: a return at the top, setup lines before it
                                                    * (const f = 440; return t => ...): a funcbeat; was only return first) */
{
    int k, depth = 0;
    for (k = 0; k < r->nt && r->tk[k].t != T_EOF; k++) {
        tok_t *t = &r->tk[k];
        if (isop(t, "(") || isop(t, "[") || isop(t, "{"))
            depth++;
        else if (isop(t, ")") || isop(t, "]") || isop(t, "}"))
            depth--;
        else if (!depth && ideq(r, t, "return"))
            return 1;
    }
    return 0;
}
static int dj_compile1(const char *src, void *mem, uint32_t size, char *err, int errn, int tight);
int dj_compile(const char *src, void *mem, uint32_t size, char *err, int errn)   /* (0.2.26: first with the code's room
                                                     * as its text needs, the rest the lists'; past it, a third) */
{
    int k, rc = -1;
    dj_nbox = 0;
    dj_floor_set();                                 /* (0.2.87: where TOO DEEP stops the reader) */
    for (k = 0; k < 9; k++) {                       /* (0.2.33: again with each name two functions share a song variable) */
        dj_codefull = 0;
        dj_boxretry = 0;
        rc = dj_compile1(src, mem, size, err, errn, 1);
        if (rc && dj_codefull) {
            dj_boxretry = 0;
            rc = dj_compile1(src, mem, size, err, errn, 0);
        }
        if (!rc || !dj_boxretry)
            break;
    }
    return rc ? -1 : 0;
}
static int dj_compile1(const char *src, void *mem, uint32_t size, char *err, int errn, int tight)
{
    dj_t *d = (dj_t *)mem;
    rd_t r;
    uint32_t top, codecap, tokroom;
    if (err && errn)
        err[0] = 0;
    if (size > 65532u)
        size = 65532u;                              /* (lists are found by 16-bit offsets) */
    if (size < sizeof(dj_t) + 8192u) {
        if (err && errn > 12) {
            const char *m = "NO ROOM";
            int i = 0;
            while (m[i]) {
                err[i] = m[i];
                i++;
            }
            err[i] = 0;
        }
        return -1;
    }
    {
        uint8_t *p = (uint8_t *)mem;
        uint32_t i;
        for (i = 0; i < sizeof(dj_t); i++)
            p[i] = 0;
    }
    d->magic = 0;
    d->size = size;
    top = ((uint32_t)sizeof(dj_t) + 15u) & ~15u;
    codecap = (size - top) / 3u;                    /* a third the code (and its strings), then the numbers, the lists */
    if (tight) {
        uint32_t L = 0;
        while (src[L])
            L++;
        if (4u * L + 1536u < codecap)
            codecap = 4u * L + 1536u;
    }
    d->base = (uint8_t *)mem;                      /* (before any list is made: they count from it) */
    d->code = (uint8_t *)mem + top;
    d->cap = codecap > 65000u ? 65000u : codecap;
    top += codecap;
    top = (top + 3u) & ~3u;
    d->kon = (float *)((uint8_t *)mem + top);
    d->capk = 512;
    top += 512u * 4u;
    d->heap0 = top;                                 /* the code's own lists from here, the scratch heap after them */
    tokroom = ((size - top) / 2u) & ~7u;            /* (the tokens, while reading, in the top half: gone after) */
    d->heapend = (size - tokroom) & ~7u;           /* (0.1.95: on a word boundary: the FM1 faults on a crooked one) */
    tokroom = size - d->heapend;
    r.d = d;
    r.src = src;
    r.tk = (tok_t *)((uint8_t *)mem + d->heapend);
    r.i = 0;
    r.nl = 0;
    r.infun = 0;
    r.up = 0;
    r.nc = 0;
    r.es = -1;
    r.inparams = r.instep = r.wantmem = 0;
    r.pdef = 0;
    r.nmcall = 0;
    r.lcap = r.lwr = r.ccap = r.cwr = r.cwself = 0;
    r.ncall = 0;
    {
        int q;
        for (q = 0; q < (DJ_MAXG + 7) / 8; q++)
            r.gst[q] = 0;
    }
    r.kat = r.gat = r.pwat = r.sgat = r.slat = -1;
    r.lat = r.incat = r.gkat = r.cmpat = r.xlat = -1;
    r.kl2 = -1000.0f;
    r.tgt = 0;
    r.err = err;
    r.errn = errn;
    r.bad = 0;
    d->ng = 0;
    d->stateful = 0;
    r.side = 0;
    gslot(&r, &(tok_t){T_ID, 0, 0, 0});            /* (slot 0: "t", set below) */
    d->gname[0][0] = 't';
    d->gname[0][1] = 0;
    if (!lex(&r, tokroom))
        return -1;
    r.i = 0;
    /* the whole is "return 0, <code>": an expression, a list of them (",") or, with ";", statements whose last is
     * the value */
    d->fbf = d->fbg = d->fbk = -1;
    if (top_return(&r)) {                          /* (0.2.24: funcbeat: the code is a function's body that gives
                                                    * back the song's function; each sample calls it with (t in
                                                    * seconds, the rate): dollchan's Funcbeat) */
        int gF = d->ng < DJ_MAXG ? d->ng++ : 0, fidx;
        d->gname[gF][0] = '$'; d->gname[gF][1] = 'f'; d->gname[gF][2] = 'b'; d->gname[gF][3] = 0;
        d->g[gF] = num(0.0f / 0.0f);
        if (d->nf >= DJ_MAXF || d->nk + 2 > d->capk) {
            fail(&r, "NO ROOM", 0);
            return -1;
        }
        d->fbk = (int16_t)d->nk;
        d->kon[d->nk++] = 1.0f / 8000.0f;          /* (dj_rate sets them: never shared with the song's own numbers) */
        d->kon[d->nk++] = 8000.0f;
        emit(&r, O_GG); emit16(&r, gF);
        emit(&r, O_GG); emit16(&r, 0);
        emit(&r, O_K); emit16(&r, d->fbk);
        emit(&r, O_MUL);
        emit(&r, O_K); emit16(&r, d->fbk + 1);
        emit(&r, O_CALL); emit(&r, 2);
        emit(&r, O_RET);
        fidx = d->nf++;
        r.nl = 0;
        r.infun = 1;
        r.tgt = (int)d->ncode;
        d->f[fidx].code = (uint16_t)d->ncode;
        while (!r.bad && cur(&r)->t != T_EOF) {
            int at = r.i;
            stmt(&r);
            if (r.i == at)
                break;
        }
        emit(&r, O_UND);
        emit(&r, O_RET);
        d->f[fidx].np = 0;
        d->f[fidx].nl = (uint8_t)r.nl;
        d->fbf = (int16_t)fidx;
        d->fbg = (int16_t)gF;
        if (r.bad)
            return -1;
        goto done;
    }
    emit(&r, O_UND);
    while (!r.bad && cur(&r)->t != T_EOF) {
        int at = r.i;
        emit(&r, O_POP);
        if (ideq(&r, cur(&r), "var") || ideq(&r, cur(&r), "let") || ideq(&r, cur(&r), "const") ||
            ideq(&r, cur(&r), "if") || ideq(&r, cur(&r), "for") || ideq(&r, cur(&r), "while") ||
            (ideq(&r, cur(&r), "function") && peekt(&r, 1)->t == T_ID)) {
            stmt(&r);
            emit(&r, O_UND);
        } else {
            expr(&r);
            if (!accept(&r, ";") && cur(&r)->t != T_EOF && !r.bad)
                fail(&r, "UNEXPECTED AT", cur(&r)->pos);
        }
        if (r.i == at)
            break;
    }
    emit(&r, O_RET);
    if (r.bad)
        return -1;
done:
    {                                               /* (0.2.25: a call of a variable never given a value anywhere:
                                                     * "UNKNOWN: Array()" now, not silence every sample) */
        int q;
        for (q = 0; q < r.ncall; q++) {
            int g = r.callg[q];
            if (g > 0 && g < d->ng && d->gname[g][0] != '$' && !(r.gst[g >> 3] >> (g & 7) & 1u)) {
                int i = 0, k;
                const char *h = "UNKNOWN: ";
                dj_errat = r.callp[q];
                if (err && errn > 24) {
                    for (k = 0; h[k]; k++)
                        err[i++] = h[k];
                    for (k = 0; d->gname[g][k] && i < errn - 3; k++)
                        err[i++] = d->gname[g][k] >= 'a' && d->gname[g][k] <= 'z' ? (char)(d->gname[g][k] - 32) :
                                   d->gname[g][k];
                    err[i++] = '(';
                    err[i++] = ')';
                    err[i] = 0;
                }
                return -1;
            }
        }
        for (q = 0; q < r.nmcall; q++) {           /* (0.2.33, the audit A14: a.pop(), Math.imul(): a name no object was
                                                     * given: UNKNOWN: .POP() now, not at the first sample) */
            tok_t *m = &r.tk[r.mtok[q]];
            int ps, j;
            for (ps = 0; ps < d->npn; ps++) {
                for (j = 0; j < 7 && j < m->len && d->pname[ps][j] == src[m->pos + j]; j++)
                    ;
                if ((j == m->len || j == 7) && !d->pname[ps][j])
                    break;
            }
            if (ps < d->npn && (r.pdef >> ps & 1u))
                continue;
            dj_errat = m->pos;
            if (err && errn > 24) {
                int i = 0, k;
                const char *h = "UNKNOWN: .";
                for (k = 0; h[k]; k++)
                    err[i++] = h[k];
                for (k = 0; k < m->len && i < errn - 3; k++)
                    err[i++] = src[m->pos + k] >= 'a' && src[m->pos + k] <= 'z' ? (char)(src[m->pos + k] - 32) :
                               src[m->pos + k];
                err[i++] = '(';
                err[i++] = ')';
                err[i] = 0;
            }
            return -1;
        }
    }
    d->heapend = size;                              /* (the tokens' room: the scratch heap's now) */
    d->kbot = size;
    d->kept = 0;
    d->kgc = 0;
    d->heap = d->heap0;
    d->rng = 0x9E3779B9u;
    d->magic = DJ_MAGIC;
    d->base = (uint8_t *)mem;
    {
        int i;
        for (i = 0; i < 8; i++)
            d->mx[i] = d->my[i] = 0.0f / 0.0f;
        for (i = 0; i < DJ_MAXG; i++)
            d->gc[i] = 0.0f;
        for (i = 0; i < 16; i++)
            d->px[i] = d->py[i] = 0.0f / 0.0f;
    }
    if (d->fbf >= 0 && !fb_setup(d)) {
        d->magic = 0;
        if (err && errn > 24) {
            const char *m = "FUNCBEAT: NO FUNCTION";
            int i = 0;
            while (m[i]) {
                err[i] = m[i];
                i++;
            }
            err[i] = 0;
        }
        return -1;
    }
    return 0;
}
int dj_why(void *mem) { dj_t *d = (dj_t *)mem; int w = d->magic == DJ_MAGIC ? d->why : 0; d->why = 0; return w; }
int dj_mem(void *mem, int *room)                    /* (0.2.26, the user: the kept lists' bytes now; room: all a song's
                                                     * lists may have) */
{
    dj_t *d = (dj_t *)mem;
    if (d->magic != DJ_MAGIC) {
        *room = 0;
        return 0;
    }
    *room = (int)(d->heapend - d->heap0);
    if (!d->kept && !d->kenv)
        return 0;
    {                                               /* (0.2.33, the audit A19: was all of it, cleared lists too: live at
                                                     * the last cleanup, and one asked for when more is in use now) */
        int used = (int)(d->heapend - d->kbot), live = d->klive ? (d->klive - 1) * 4 : used;
        if (used > live + 1024)
            d->kgc = 1;
        return live < used ? live : used;
    }
}
void dj_shrink(void *mem, uint32_t size)            /* (0.2.26: a song without kept lists back to size: the room above it
                                                     * the second core's copy) */
{
    dj_t *d = (dj_t *)mem;
    if (d->magic != DJ_MAGIC || d->kept || size < d->heap0 + 1024u || size > d->heapend)
        return;
    d->heapend = size;
    d->kbot = size;
    d->kenv = 0;
    if (d->fbf >= 0)
        fb_setup(d);                                /* (0.2.33: a funcbeat's function's kept names made again below the
                                                     * new top: called right after dj_reset, nothing else is kept) */
}
int dj_room(void *mem) { dj_t *d = (dj_t *)mem; return d->magic == DJ_MAGIC ? (int)(d->heapend - d->heap0) : 0; }
int dj_is_func(void *mem) { return ((dj_t *)mem)->magic == DJ_MAGIC && ((dj_t *)mem)->fbf >= 0; }
void dj_rate(void *mem, float rate)                 /* (0.2.24: a funcbeat's rate: its t is in seconds) */
{
    dj_t *d = (dj_t *)mem;
    if (d->magic != DJ_MAGIC || d->fbk < 0 || !(rate > 0.0f))
        return;
    d->kon[d->fbk] = 1.0f / rate;
    d->kon[d->fbk + 1] = rate;
}
void dj_reset(void *mem)
{
    dj_t *d = (dj_t *)mem;
    int i;
    if (d->magic != DJ_MAGIC)
        return;
    for (i = 0; i < d->ng; i++)
        d->g[i] = und();
    d->kbot = d->heapend;                           /* (0.2.26: the kept lists gone with the variables) */
    d->kept = 0;
    d->kenv = 0;
    d->klive = 0;
    d->kgc = 0;
    for (i = 0; i < 8; i++)
        d->mx[i] = d->my[i] = 0.0f / 0.0f;       /* (nothing remembered: NaN equals nothing) */
    for (i = 0; i < DJ_MAXG; i++)
        d->gc[i] = 0.0f;
    for (i = 0; i < 16; i++)
        d->px[i] = d->py[i] = 0.0f / 0.0f;
    if (d->fbf >= 0)
        fb_setup(d);                                /* (0.2.24: a funcbeat's function made again) */
}

/* ---- running ---- */
#define DJ_ISSTR(v) ((v).k == K_STR || (v).k == K_CH)
DJ_COLD int fmt_num(float v, char *b)               /* a number as text (integers exact; else 6 decimals at most) */
{
    int n = 0, i, j;
    uint32_t ip;
    if (v != v) {
        const char *w = is_und(v) ? "undefined" : "NaN";   /* (0.2.33, the audit A16) */
        for (n = 0; w[n]; n++)
            b[n] = w[n];
        return n;
    }
    if (v < 0.0f) {
        b[n++] = '-';
        v = -v;
    }
    if (v > 4e9f) {                                /* (huge: Infinity, or its digits roughly) */
        const char *w = v > 3e38f ? "Infinity" : "1e+10";
        for (i = 0; w[i]; i++)
            b[n++] = w[i];
        return n;
    }
    ip = (uint32_t)v;
    v -= (float)ip;
    {
        char tmp[12];
        j = 0;
        do {
            tmp[j++] = (char)('0' + ip % 10u);
            ip /= 10u;
        } while (ip);
        while (j)
            b[n++] = tmp[--j];
    }
    if (v > 0.0f) {
        int last;
        b[n++] = '.';
        last = n;
        for (i = 0; i < 6; i++) {
            int dg;
            v *= 10.0f;
            dg = (int)v;
            v -= (float)dg;
            b[n++] = (char)('0' + dg);
            if (dg)
                last = n;
        }
        n = last;
        if (b[n - 1] == '.')
            n--;
    }
    return n;
}
static DJ_RAM int str_of(const dj_t *d, dv v, char *buf, const char **out)   /* a value as text: its length */
{
    int n = 0;
    if (v.k == K_STR) {
        *out = sptr(d, v);
        while ((*out)[n])
            n++;
        return n;
    }
    *out = buf;
    if (v.k == K_CH) {
        buf[0] = (char)(int)v.n;
        return 1;
    }
    if (v.k == K_NUM)
        return PLAT_FAR(fmt_num)(v.n, buf);
    return 0;
}
static DJ_RAM int str_of(const dj_t *d, dv v, char *buf, const char **out);
DJ_COLD int add_any(dj_t *d, dv a, dv b, dv *z)    /* + with a string: the two joined (in the scratch heap) */
{
    char ba[24], bb[24];
    const char *sa, *sb;
    int na = PLAT_FAR(str_of)(d, a, ba, &sa), nb = PLAT_FAR(str_of)(d, b, bb, &sb), i;
    uint32_t at = d->heap;
    char *o;
    if (at + (uint32_t)na + (uint32_t)nb + 1u > d->kbot || at > 65535u)
        return 0;
    o = (char *)d->base + at;
    for (i = 0; i < na; i++)
        o[i] = sa[i];
    for (i = 0; i < nb; i++)
        o[na + i] = sb[i];
    o[na + nb] = 0;
    d->heap = (at + (uint32_t)na + (uint32_t)nb + 4u) & ~3u;
    z->k = K_STR;
    z->r = (uint16_t)at;
    z->n = 0.0f;
    z->x = 0;
    return 1;
}
static DJ_RAM int eq_any(const dj_t *d, dv a, dv b)   /* == (strings by their text) */
{
    if (DJ_ISSTR(a) && DJ_ISSTR(b)) {
        char ba[2], bb[2];
        const char *sa, *sb;
        int na = str_of(d, a, ba, &sa), nb = str_of(d, b, bb, &sb), i;
        if (na != nb)
            return 0;
        for (i = 0; i < na; i++)
            if (sa[i] != sb[i])
                return 0;
        return 1;
    }
    if (a.k != K_NUM && a.k == b.k)
        return a.r == b.r && a.x == b.x;            /* (the same list / function) */
    return tonum(d, a) == tonum(d, b);
}
static DJ_RAM float parse_int(dj_t *d, const dv *a, int n)   /* parseInt(text, radix) */
{
    char buf[24];
    const char *s;
    int len = n > 0 ? str_of(d, a[0], buf, &s) : 0, i = 0, neg = 0, radix = n > 1 ? dj_i32(tonum(d, a[1])) : 0,
        any = 0;
    float v = 0.0f;
    if (n < 1)
        return 0.0f / 0.0f;
    while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r' || (uint8_t)s[i] == 0xA0))
        i++;
    if (i < len && (s[i] == '+' || s[i] == '-'))
        neg = s[i++] == '-';
    if ((radix == 0 || radix == 16) && i + 1 < len && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
        i += 2;
        radix = 16;
    }
    if (radix == 0)
        radix = 10;
    if (radix < 2 || radix > 36)
        return 0.0f / 0.0f;
    for (; i < len; i++) {
        char c = s[i];
        int dg = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : c >= 'A' && c <= 'Z' ?
                 c - 'A' + 10 : 99;
        if (dg >= radix)
            break;
        v = v * (float)radix + (float)dg;
        any = 1;
    }
    if (!any)
        return 0.0f / 0.0f;
    return neg ? -v : v;
}
static DJ_RAM float powdiv(float x, float e, float lc)   /* x ** e / 2 ** lc, in logs (O_POWDIV) */
{
    float ax = fm_fabsf(x), lg, z;
    int neg = 0;
    if (x != x || e != e)
        return 0.0f / 0.0f;
    if (x < 0.0f) {
        if (trf(e) != e)
            return 0.0f / 0.0f;
        neg = fmodj(e, 2.0f) != 0.0f;
    }
    if (ax == 0.0f)
        return e > 0.0f ? 0.0f : 1.0f / 0.0f;
    lg = e * fm_log2f(ax) - lc;
    z = lg < -126.0f ? 0.0f : lg > 127.0f ? 1.0f / 0.0f : fm_exp2f(lg);
    return neg ? -z : z;
}
DJ_COLD float bi_rare(int id, float x, float y)     /* (0.2.26: the Math functions songs seldom use, in the flash) */
{
    switch (id) {
    case BI_ATAN2: {
        float r;
        if (x == 0.0f && y == 0.0f)
            return 0.0f;
        if (fm_fabsf(y) > fm_fabsf(x)) {
            r = PLAT_FAR(atanj)(x / y);
            return y > 0.0f ? r : x >= 0.0f ? r + 3.14159265f : r - 3.14159265f;
        }
        r = 1.57079633f - PLAT_FAR(atanj)(y / x);
        return x > 0.0f ? r : r - 3.14159265f;
    }
    case BI_ASIN: return x < -1.0f || x > 1.0f ? 0.0f / 0.0f : PLAT_FAR(atanj)(x / fm_sqrtf(1.0f - x * x + 1e-12f));
    case BI_ACOS: return x < -1.0f || x > 1.0f ? 0.0f / 0.0f :
                         1.57079633f - PLAT_FAR(atanj)(x / fm_sqrtf(1.0f - x * x + 1e-12f));
    case BI_SINH: { float e = fm_expf(x); return 0.5f * (e - 1.0f / e); }
    case BI_COSH: { float e = fm_expf(x); return 0.5f * (e + 1.0f / e); }
    case BI_ATANH: return x <= -1.0f || x >= 1.0f ? (x == 1.0f ? 1.0f / 0.0f : x == -1.0f ? -1.0f / 0.0f : 0.0f / 0.0f) :
                          0.5f * fm_logf((1.0f + x) / (1.0f - x));
    case BI_ASINH: return x < 0.0f ? -fm_logf(-x + fm_sqrtf(x * x + 1.0f)) : fm_logf(x + fm_sqrtf(x * x + 1.0f));
    case BI_ACOSH: return x < 1.0f ? 0.0f / 0.0f : fm_logf(x + fm_sqrtf(x * x - 1.0f));
    case BI_CBRT: return x == 0.0f ? 0.0f : x < 0.0f ? -PLAT_FAR(powj)(-x, 1.0f / 3.0f) : PLAT_FAR(powj)(x, 1.0f / 3.0f);
    case BI_EXPM1: return fm_expf(x) - 1.0f;
    case BI_LOG1P: return x < -1.0f ? 0.0f / 0.0f : fm_logf(1.0f + x);
    case BI_LOG2: return x < 0.0f ? 0.0f / 0.0f : x == 0.0f ? -1.0f / 0.0f : fm_log2f(x);
    case BI_LOG10: return x < 0.0f ? 0.0f / 0.0f : x == 0.0f ? -1.0f / 0.0f : fm_log2f(x) * 0.30103f;
    default: return x;                              /* (FROUND) */
    }
}
static DJ_RAM float bi_call(dj_t *d, int id, const dv *a, int n)
{
#ifdef DJ_PROF
    dj_bicnt[id]++;
#endif
    float x = n > 0 ? tonum(d, a[0]) : 0.0f / 0.0f, y = n > 1 ? tonum(d, a[1]) : 0.0f / 0.0f;
    int i;
    if (id == BI_ISNAN)
        return x == x ? 0.0f : 1.0f;
    if (!(x == x) && id != BI_RANDOM && id != BI_MIN && id != BI_MAX)
        return x;                                   /* (0.2.24: NaN in, NaN out, as the browser: the fast helpers gave
                                                     * numbers (tanh of NaN): a silent voice sounded) */
    switch (id) {
    case BI_SIN: case BI_COS: case BI_TAN:
        if (!(x == x) || x > 3e38f || x < -3e38f)
            return 0.0f / 0.0f;
        if (x >= 3e7f || x <= -3e7f) {              /* (0.1.95: past the float's turns: the browser's sin of a huge
                                                     * number is noise; an angle from the number's bits, the same
                                                     * spread: sin(t**3) in c0d3r4v3) */
            union { float f; uint32_t u; } b;
            b.f = x;
            b.u *= 2654435761u;
            x = (float)(b.u >> 8) * (6.28318531f / 16777216.0f);
        }
        return id == BI_SIN ? fm_sinf(x) : id == BI_COS ? fm_cosf(x) : fm_tanf(x);
    case BI_ATAN: return atanj(x);
    case BI_TANH: return fm_tanhf(x);
    case BI_SQRT: return x < 0.0f ? 0.0f / 0.0f : fm_sqrtf(x);
    case BI_ABS: return fm_fabsf(x);
    case BI_FLOOR: return fm_floorf(x);
    case BI_CEIL: return -fm_floorf(-x);
    case BI_ROUND: return fm_floorf(x + 0.5f);
    case BI_TRUNC: return trf(x);
    case BI_SIGN: return x > 0.0f ? 1.0f : x < 0.0f ? -1.0f : x;
    case BI_MIN: case BI_MAX: {
        float m = id == BI_MIN ? 1.0f / 0.0f : -1.0f / 0.0f;
        for (i = 0; i < n; i++) {
            float v = tonum(d, a[i]);
            if (!(v == v))
                return v;
            m = id == BI_MIN ? (v < m ? v : m) : (v > m ? v : m);
        }
        return m;
    }
    case BI_POW: return powj(x, y);
    case BI_EXP: return fm_expf(x);
    case BI_LOG: return x < 0.0f ? 0.0f / 0.0f : x == 0.0f ? -1.0f / 0.0f : fm_logf(x);
    case BI_HYPOT: {
        float s = 0.0f;
        for (i = 0; i < n; i++) {
            float v = tonum(d, a[i]);
            s += v * v;
        }
        return fm_sqrtf(s);
    }
    case BI_RANDOM:
        if (d->testing)
            return 0.5f;
        d->rng = d->rng * 1664525u + 1013904223u;
        return (float)(d->rng >> 8) * (1.0f / 16777216.0f);
    case BI_ATAN2: case BI_ASIN: case BI_ACOS: case BI_SINH: case BI_COSH: case BI_ATANH: case BI_ASINH: case BI_ACOSH:
    case BI_CBRT: case BI_EXPM1: case BI_LOG1P: case BI_LOG2: case BI_LOG10: case BI_FROUND:
        return PLAT_FAR(bi_rare)(id, x, y);
    default: return 0.0f / 0.0f;
    }
}
static DJ_RAM int run(dj_t *d, uint32_t pc, dv *loc, dv *out);
DJ_COLD int k_array(dj_t *d, dv *args, int n, dv *out);
DJ_COLD int k_method(dj_t *d, dv fn, dv *args, int n, dv *out);
static DJ_RAM int call_value(dj_t *d, dv fn, dv *args, int n, dv *out)
{
    if (fn.k == K_BI && fn.r == BI_ARRAY)          /* (0.2.26: Array(n): dollj_kept.inc) */
        return PLAT_FAR(k_array)(d, args, n, out);
    if (fn.k == K_METH && (fn.x & 0xC0))           /* (a kept list's methods; shift, sort; Array.from) */
        return PLAT_FAR(k_method)(d, fn, args, n, out);
    if (fn.k == K_BI) {
        *out = num(fn.r == BI_PARSEINT ? parse_int(d, args, n) : bi_call(d, fn.r, args, n));
        return 1;
    }
    if (fn.k == K_METH && fn.x == M_CCA) {         /* (0.1.95: text.charCodeAt(i)) */
        float fi = n > 0 ? tonum(d, args[0]) : 0.0f;
        int i = fi == fi && fi > -1.0f ? (int)trf(fi) : fi == fi ? -1 : 0;
        if (fn.n >= 0.0f)                           /* (one character: its code in n) */
            *out = num(i == 0 ? fn.n : 0.0f / 0.0f);
        else {
            const char *s = (const char *)d->base + fn.r;
            int L = 0;
            while (s[L])
                L++;
            *out = num(i >= 0 && i < L ? (float)(uint8_t)s[i] : 0.0f / 0.0f);
        }
        return 1;
    }
    if (fn.k == K_FUN) {                            /* (0.2.33: its own names on the value stack, not the C stack: a list
                                                     * changed finds them (k_rebind); the second core's stack spared) */
        dfun *f = &d->f[fn.r];
        int i, sp0 = d->sp;
        dv *loc = d->st + sp0;
        if (d->depth >= DJ_DEPTH || sp0 + f->nl + 16 > DJ_STACK) {
            d->why = 4;                             /* (0.2.33, the audit A11: too deep, said) */
            return 0;
        }
        for (i = 0; i < f->nl; i++)
            loc[i] = i < n && i < f->np ? args[i] : und();
        if (fn.x) {                                 /* (0.2.33, the audit A4: its names from around it) */
            loc[f->np].k = K_ARR;
            loc[f->np].r = (uint16_t)fn.n;
        }
        d->sp = sp0 + f->nl;
        d->depth++;
        i = run(d, f->code, loc, out);
        d->depth--;
        d->sp = sp0;
        return i;
    }
    if (fn.k == K_METH) {                           /* a list's forEach / map / reduce (0.2.33: fill, push in the flash) */
        darr *a = (darr *)(d->base + fn.r);
        int i, len = a->len;
        if (n < 1)
            return 0;
        if (fn.x == M_REDUCE) {
            dv acc = n > 1 ? args[1] : (len ? a->e[0] : num(0.0f / 0.0f));
            for (i = n > 1 ? 0 : 1; i < len; i++) {
                dv ar[3];
                ar[0] = acc;
                ar[1] = a->e[i];
                ar[2] = num((float)i);
                if (!call_value(d, args[0], ar, 3, &acc))
                    return 0;
            }
            *out = acc;
            return 1;
        }
        {
            uint32_t m = 0;
            if (fn.x == M_MAP) {
                m = arr_alloc(d, &d->heap, d->kbot, len);
                if (!m)
                    return 0;
            }
            for (i = 0; i < len; i++) {
                dv ar[2], res;
                ar[0] = a->e[i];
                ar[1] = num((float)i);
                if (!call_value(d, args[0], ar, 2, &res))
                    return 0;
                if (m)
                    ((darr *)(d->base + m))->e[i] = res;
            }
            if (m) {
                out->k = K_ARR;
                out->r = (uint16_t)m;
                out->n = 0.0f;
            } else
                *out = und();
            return 1;
        }
    }
    d->why = 2;
    return 0;                                       /* (not a function: the browser's error, silence) */
}
#include "dollj_kept.inc"
/* the operators on two numbers (always inlined: one copy for each place, the switch folded away) */
static inline __attribute__((always_inline)) float bin_num(int op, float x, float y)
{
    switch (op) {
    case O_ADD: return x + y;
    case O_SUB: return x - y;
    case O_MUL: return x * y;
    case O_DIV: return x / y;
    case O_MOD: return fmodj(x, y);
    case O_POW: return powj(x, y);
    case O_AND: return (float)(dj_i32(x) & dj_i32(y));
    case O_OR: return (float)(dj_i32(x) | dj_i32(y));
    case O_XOR: return (float)(dj_i32(x) ^ dj_i32(y));
    case O_SHL: return (float)(int32_t)((uint32_t)dj_i32(x) << (dj_i32(y) & 31));
    case O_SHR: return (float)(dj_i32(x) >> (dj_i32(y) & 31));
    case O_USHR: return (float)((uint32_t)dj_i32(x) >> (dj_i32(y) & 31));
    case O_LT: return x < y ? 1.0f : 0.0f;
    case O_GT: return x > y ? 1.0f : 0.0f;
    case O_LE: return x <= y ? 1.0f : 0.0f;
    case O_GE: return x >= y ? 1.0f : 0.0f;
    case O_EQ: return x == y ? 1.0f : 0.0f;
    default: return !(x == y) ? 1.0f : 0.0f;
    }
}
static DJ_RAM float pow_memo(dj_t *d, uint32_t pc, float x, float y)   /* (a power, remembered by its two numbers:
                                                    * 0.1.97, was by place) */
{
    union { float f; uint32_t u; } bx, by;
    uint32_t h;
    (void)pc;
    bx.f = x;
    by.f = y;
    h = (by.u * 2654435761u ^ bx.u * 40503u) >> 28;
    if (d->px[h] == x && d->py[h] == y)
        return d->pr[h];
    d->px[h] = x;
    d->py[h] = y;
    return d->pr[h] = powj(x, y);
}
#define NUMOF(v) ((v).k == K_NUM ? (v).n : tonum_s(d, (v)))
#define SYNC() (d->sp = (int)(sp - d->st))
#define PUSHN(z) do { if (sp >= top) return 0; sp->n = (z); sp->k = K_NUM; sp++; } while (0)
#define PUSHV(v) do { if (sp >= top) return 0; *sp++ = (v); } while (0)
/* one case for each operator (a plain one, one joined to a number, one to a variable and a number) */
#define BIN3(OP) \
    case OP: { \
        if (OP == O_ADD && (DJ_ISSTR(sp[-1]) || DJ_ISSTR(sp[-2]))) { \
            dv z; \
            if (!PLAT_FAR(add_any)(d, sp[-2], sp[-1], &z)) \
                return 0; \
            sp--; \
            sp[-1] = z; \
            break; \
        } \
        { \
        float y = NUMOF(sp[-1]), x = NUMOF(sp[-2]); \
        sp--; \
        sp[-1].n = OP == O_POW ? pow_memo(d, pc, x, y) : bin_num(OP, x, y); \
        sp[-1].k = K_NUM; \
        } \
    } break; \
    case O_XK(OP): { \
        float y = kon[c[pc] | c[pc + 1] << 8], x; \
        if (OP == O_ADD && DJ_ISSTR(sp[-1])) { \
            dv z; \
            pc += 2; \
            if (!PLAT_FAR(add_any)(d, sp[-1], num(y), &z)) \
                return 0; \
            sp[-1] = z; \
            break; \
        } \
        x = NUMOF(sp[-1]); \
        pc += 2; \
        sp[-1].n = OP == O_POW ? pow_memo(d, pc, x, y) : bin_num(OP, x, y); \
        sp[-1].k = K_NUM; \
    } break; \
    case O_GK(OP): { \
        const dv *gv = &d->g[c[pc]]; \
        float y = kon[c[pc + 1]], x; \
        if (OP == O_ADD && DJ_ISSTR(*gv)) { \
            dv z; \
            pc += 2; \
            if (sp >= top || !PLAT_FAR(add_any)(d, *gv, num(y), &z)) \
                return 0; \
            *sp++ = z; \
            break; \
        } \
        x = NUMOF(*gv); \
        pc += 2; \
        if (sp >= top) \
            return 0; \
        sp->n = OP == O_POW ? pow_memo(d, pc, x, y) : bin_num(OP, x, y); \
        sp->k = K_NUM; \
        sp++; \
    } break; \
    case O_XG(OP): { \
        float y, x; \
        if (OP == O_ADD && (DJ_ISSTR(sp[-1]) || DJ_ISSTR(d->g[c[pc]]))) { \
            dv z; \
            if (!PLAT_FAR(add_any)(d, sp[-1], d->g[c[pc]], &z)) \
                return 0; \
            pc++; \
            sp[-1] = z; \
            break; \
        } \
        y = NUMOF(d->g[c[pc]]); \
        x = NUMOF(sp[-1]); \
        pc++; \
        sp[-1].n = OP == O_POW ? pow_memo(d, pc, x, y) : bin_num(OP, x, y); \
        sp[-1].k = K_NUM; \
    } break;
static DJ_RAM float bi_fast(dj_t *d, int id, const dv *a, int n, uint32_t pc)   /* (a Math call: sin / cos remembered) */
{
    if (id == BI_PARSEINT)
        return parse_int(d, (dv *)a, n);
    if (id == BI_POW && n >= 2 && a[0].k == K_NUM && a[1].k == K_NUM)   /* (pow(2, n / 12): remembered) */
        return pow_memo(d, pc, a[0].n, a[1].n);
    if ((id == BI_SIN || id == BI_COS) && n >= 1 && a[0].k == K_NUM) {
        int m = 4 + (int)(pc & 3u);
        float x = a[0].n;
        if (d->mx[m] == x && d->my[m] == (float)id)
            return d->mr[m];
        d->mx[m] = x;
        d->my[m] = (float)id;
        return d->mr[m] = bi_call(d, id, a, n);
    }
    return bi_call(d, id, a, n);
}
#define DJ_FRAMES 24                               /* (0.1.97: the song's own functions called inside this loop) */
static DJ_RAM int run(dj_t *d, uint32_t pc, dv *loc, dv *out)
{
    const uint8_t *c = d->code;
    const float *kon = d->kon;
    dv *sp = d->st + d->sp, *const top = d->st + DJ_STACK, *const base0 = sp, *base = sp;
    struct { uint32_t pc; dv *loc, *base; } fr[DJ_FRAMES];   /* (a call's way back: no C call, no C stack each) */
    int nf = 0;
    uint32_t lb = d->g[0].n == 0.0f ? 65536u : 8192u;   /* (0.2.16, the audit H1: a loop that never ends hung the FM1:
                                                     * at most this many turns back a sample, then the sample fails;
                                                     * 0.2.33, the audit A23: 8x at t = 0, a table made once) */
    for (;;) {
        int op = c[pc++];
        dv a, b;
#ifdef DJ_PROF
        dj_prof[op]++;
        dj_pair[dj_lastop][op]++;
        dj_lastop = op;
#endif
    redo:
        switch (op) {
        case O_K: PUSHN(kon[c[pc] | c[pc + 1] << 8]); pc += 2; break;
        case O_UND: PUSHN(und_f()); break;
        case O_STR:                                 /* (0.1.95: a string's offset from the engine's start) */
            a.k = K_STR;
            a.r = (uint16_t)((uint32_t)(c - d->base) + (uint32_t)(c[pc] | c[pc + 1] << 8));
            a.n = 0.0f;
            a.x = 0;
            pc += 2;
            PUSHV(a);
            break;
        case O_ARRK: a.k = K_ARR; a.r = (uint16_t)(c[pc] | c[pc + 1] << 8); a.n = 0.0f; a.x = 0; pc += 2; PUSHV(a); break;
        case O_GG: PUSHV(d->g[c[pc] | c[pc + 1] << 8]); pc += 2; break;
        case O_SG: case O_SGP: {                    /* (O_SGP: the value not wanted after) */
            int gi = c[pc] | c[pc + 1] << 8;
            a = sp[-1];
            if (a.k == K_ARR ? a.r >= d->heap0 || d->g[gi].k == K_KARR : a.k == K_KARR || (a.k == K_FUN && a.x) ||
                (a.k == K_STR && a.r >= d->heap0 && a.r < d->kbot)) {
                SYNC();                             /* (0.2.26: a list made this sample, kept; the code's own list
                                                     * again, its copy filled again; 0.2.33 a kept list held twice, a
                                                     * function's names kept: dollj_kept.inc k_store) */
                if (!PLAT_FAR(k_store)(d, sp - 1, gi))
                    return 0;
            }
            d->g[gi] = sp[-1];
            d->gc[gi] = 0.0f;                       /* (a new value: no running total's low bits) */
            pc += 2;
            if (op == O_SGP)
                sp--;
        } break;
        case O_GADD: case O_GSUB: {                 /* (0.1.95: g += v, the total kept exact) */
            int gi = c[pc] | c[pc + 1] << 8;
            dv *g = &d->g[gi], y = sp[-1];
            pc += 2;
            if (g->k == K_NUM && y.k == K_NUM) {
                float yy = op == O_GSUB ? -y.n : y.n, yc = yy - d->gc[gi], s0 = g->n, sum = s0 + yc,
                      nc = (sum - s0) - yc;
                d->gc[gi] = nc == nc && nc - nc == 0.0f ? nc : 0.0f;
                g->n = sum;
            } else {
                dv z;
                if (op == O_GADD && (DJ_ISSTR(*g) || DJ_ISSTR(y))) {
                    if (!PLAT_FAR(add_any)(d, *g, y, &z))
                        return 0;
                } else {
                    float p = NUMOF(*g), q = NUMOF(y);
                    z = num(op == O_GADD ? p + q : p - q);
                }
                *g = z;
                d->gc[gi] = 0.0f;
            }
            sp[-1] = *g;
        } break;
        case O_POWDIVG: {
            float x = NUMOF(d->g[c[pc]]), e = kon[c[pc + 1]], lc = kon[c[pc + 2]];
            pc += 3;
            PUSHN(powdiv(x, e, lc));
        } break;
        case O_POWDIVX: {
            float e = kon[c[pc] | c[pc + 1] << 8], lc = kon[c[pc + 2] | c[pc + 3] << 8];
            pc += 4;
            sp[-1].n = powdiv(NUMOF(sp[-1]), e, lc);
            sp[-1].k = K_NUM;
        } break;
        case O_THROW:
            return 0;
        case O_SEL: {                               /* (pop the index; run its block, back after) */
            int n = c[pc], tb = c[pc + 1] | c[pc + 2] << 8;
            float fi = NUMOF(sp[-1]);
            int i = (int)fi;
            pc += 3;
            if (fi == (float)i && i >= 0 && i < n) {
                sp[-1].n = (float)pc;               /* (where to come back: the index's place) */
                sp[-1].k = K_NUM;
                pc = (uint32_t)(c[tb + 2 * i] | c[tb + 2 * i + 1] << 8);
            } else {
                sp[-1].n = und_f();
                sp[-1].k = K_NUM;
            }
        } break;
        case O_SEL1: {
            int i = c[pc], tb = c[pc + 1] | c[pc + 2] << 8;
            pc += 3;
            PUSHN((float)pc);
            pc = (uint32_t)(c[tb + 2 * i] | c[tb + 2 * i + 1] << 8);
        } break;
        case O_JNZ: {
            int16_t off = (int16_t)(c[pc] | c[pc + 1] << 8);
            a = *--sp;
            pc += 2;
            if (a.k == K_NUM ? a.n != 0.0f && a.n == a.n : truthy(d, a)) {
                pc += (uint32_t)off;
                if (off < 0 && !--lb && (d->why = 3))
                    return 0;
            }
        } break;
        case O_SLP: loc[c[pc++]] = *--sp; break;
        case O_SELRET:
            a = sp[-1];
            pc = (uint32_t)sp[-2].n;
            sp--;
            sp[-1] = a;
            break;
        case O_GL: PUSHV(loc[c[pc]]); pc++; break;
        case O_SL: loc[c[pc++]] = sp[-1]; break;
        case O_BI: a.k = K_BI; a.r = c[pc++]; a.n = 0.0f; a.x = 0; PUSHV(a); break;
        case O_MATH: a.k = K_MATH; a.r = 0; a.n = 0.0f; a.x = 0; PUSHV(a); break;
        case O_POP: sp--; break;
        case O_DUP: a = sp[-1]; PUSHV(a); break;
        case O_DUP2: if (sp + 2 > top) return 0; sp[0] = sp[-2]; sp[1] = sp[-1]; sp += 2; break;
        case O_SWAP: a = sp[-1]; sp[-1] = sp[-2]; sp[-2] = a; break;
        case O_TYPEOF: {                            /* (0.2.26: typeof: undefined (NaN too), number, string, function,
                                                     * object (a list)) */
            int q = sp[-1].k == K_NUM ? !is_und(sp[-1].n) : DJ_ISSTR(sp[-1]) ? 2 :
                    (sp[-1].k == K_FUN || sp[-1].k == K_BI || sp[-1].k == K_METH) ? 3 : 4;
            sp[-1].k = K_STR;
            sp[-1].r = (uint16_t)(c[pc + 2 * q] | c[pc + 2 * q + 1] << 8);
            sp[-1].n = 0.0f;
            sp[-1].x = 0;
            pc += 10;
        } break;
        case O_NEWO: {                              /* (0.2.26: {a: 1, ...}: its values set after, by name's place) */
            uint32_t at = arr_alloc(d, &d->heap, d->kbot, 16);
            int q;
            if (!at)
                return 0;
            for (q = 0; q < 16; q++)                /* (0.2.33: its places not given undefined, not what was there) */
                ((darr *)(d->base + at))->e[q] = und();
            ((darr *)(d->base + at))->len = 0;
            a.k = K_ARR;
            a.r = (uint16_t)at;
            a.n = 0.0f;
            a.x = 0;
            PUSHV(a);
        } break;
        case O_NUL: b = *--sp; if (sp[-1].k == K_NUM && is_und(sp[-1].n)) sp[-1] = b; break;   /* (0.2.33: undefined only,
                                                     * not 0 / 0: the audit A16) */
        BIN3(O_ADD) BIN3(O_SUB) BIN3(O_MUL) BIN3(O_DIV) BIN3(O_MOD) BIN3(O_POW)
        BIN3(O_AND) BIN3(O_OR) BIN3(O_XOR) BIN3(O_SHL) BIN3(O_SHR) BIN3(O_USHR)
        BIN3(O_LT) BIN3(O_GT) BIN3(O_LE) BIN3(O_GE)
        case O_EQ: case O_NE: {
            int z;
            b = sp[-1];
            a = sp[-2];
            sp--;
            if (a.k == K_NUM && b.k == K_NUM)
                z = a.n == b.n || (is_und(a.n) && is_und(b.n));   /* (0.2.33, the audit A16: undefined == undefined) */
            else
                z = eq_any(d, a, b);                /* (strings by their text, lists by which) */
            if (op == O_NE)
                z = !z;
            sp[-1].n = z ? 1.0f : 0.0f;
            sp[-1].k = K_NUM;
        } break;
        case O_XK(O_EQ): case O_XK(O_NE): {
            float y = kon[c[pc] | c[pc + 1] << 8], x = NUMOF(sp[-1]);
            pc += 2;
            sp[-1].n = (x == y) == (op == O_XK(O_EQ)) ? 1.0f : 0.0f;
            sp[-1].k = K_NUM;
        } break;
        case O_XG(O_EQ): case O_XG(O_NE): {        /* (x == a variable: as O_EQ, the same list too) */
            int z;
            b = d->g[c[pc++]];
            a = sp[-1];
            if (a.k == K_NUM && b.k == K_NUM)
                z = a.n == b.n || (is_und(a.n) && is_und(b.n));
            else
                z = eq_any(d, a, b);
            if (op == O_XG(O_NE))
                z = !z;
            sp[-1].n = z ? 1.0f : 0.0f;
            sp[-1].k = K_NUM;
        } break;
        case O_GK(O_EQ): case O_GK(O_NE): {
            float y = kon[c[pc + 1]], x = NUMOF(d->g[c[pc]]);
            pc += 2;
            PUSHN((x == y) == (op == O_GK(O_EQ)) ? 1.0f : 0.0f);
        } break;
        case O_NEG: a = sp[-1]; sp[-1].n = -NUMOF(a); sp[-1].k = K_NUM; break;
        case O_POS: a = sp[-1]; sp[-1].n = NUMOF(a); sp[-1].k = K_NUM; break;
        case O_NOT: a = sp[-1]; sp[-1].n = truthy(d, a) ? 0.0f : 1.0f; sp[-1].k = K_NUM; break;
        case O_BNOT: a = sp[-1]; sp[-1].n = (float)~dj_i32(NUMOF(a)); sp[-1].k = K_NUM; break;
        case O_JMP: {
            int16_t off = (int16_t)(c[pc] | c[pc + 1] << 8);
            pc += 2 + (uint32_t)off;
            if (off < 0 && !--lb && (d->why = 3))
                return 0;
        } break;
        case O_JZ: {
            int16_t off = (int16_t)(c[pc] | c[pc + 1] << 8);
            a = *--sp;
            pc += 2;
            if (!truthy(d, a))
                pc += (uint32_t)off;
        } break;
        case O_JZK: case O_JNZK: {                  /* && ||: the value stays when it decides */
            int16_t off = (int16_t)(c[pc] | c[pc + 1] << 8);
            int t = truthy(d, sp[-1]);
            pc += 2;
            if ((op == O_JZK) ? !t : t)
                pc += (uint32_t)off;
            else
                sp--;
        } break;
        case O_GINC: {                              /* (0.2.11: i++ as a statement) */
            int gi = c[pc] | c[pc + 1] << 8;
            float y = kon[c[pc + 2] | c[pc + 3] << 8];
            pc += 4;
            d->g[gi] = num(NUMOF(d->g[gi]) + y);
            d->gc[gi] = 0.0f;
        } break;
        case O_LK: case O_XL: {                     /* (0.2.11: a local op a number, a value op a local: the two values
                                                     * pushed here, then the plain operator's own case runs, no copy of
                                                     * it: the RAM code's room) */
            int bo = c[pc] & 0x7F, sw = c[pc] & 0x80;
            if (sp + 2 > top)
                return 0;
            if (op == O_LK) {
                a = loc[c[pc + 1]];
                b = num(kon[c[pc + 2]]);
                pc += 3;
                *sp++ = sw ? b : a;                 /* (0x80: the number first, "3 + y") */
                *sp++ = sw ? a : b;
            } else {
                *sp++ = loc[c[pc + 1]];
                pc += 2;
            }
            op = bo;
            goto redo;
        }
        case O_JGK: case O_JZC: case O_JZCL: {      /* (0.2.11: a compare and its jump: g cmp k jumps if true, x cmp y
                                                     * if false) */
            float x, y;
            int cm, z;
            int16_t off;
            if (op == O_JGK) {
                x = NUMOF(d->g[c[pc]]);
                y = kon[c[pc + 1]];
                pc += 2;
            } else if (op == O_JZCL) {
                y = NUMOF(loc[c[pc]]);
                x = NUMOF(sp[-1]);
                sp--;
                pc++;
            } else {
                y = NUMOF(sp[-1]);
                x = NUMOF(sp[-2]);
                sp -= 2;
            }
            cm = c[pc];
            off = (int16_t)(c[pc + 1] | c[pc + 2] << 8);
            pc += 3;
            z = cm == 0 ? x < y : cm == 1 ? x > y : cm == 2 ? x <= y : x >= y;
            if (op == O_JGK ? z : !z) {
                pc += (uint32_t)off;
                if (off < 0 && !--lb && (d->why = 3))                /* (0.2.16, the audit H1: the loop limit here too) */
                    return 0;
            }
        } break;
        case O_IDXLG:                               /* (0.2.11: ar[i], a function's list by a variable) */
            if (sp >= top)
                return 0;
            a = loc[c[pc]];
            b = d->g[c[pc + 1]];
            pc += 2;
            goto idx;
        case O_IDX: {
            float fi;
            int i;
            b = sp[-1];
            a = sp[-2];
            sp -= 2;
        idx:
            if ((b.k == K_CH || b.k == K_STR) && d->npn && (a.k == K_ARR || a.k == K_KARR)) {
                i = PLAT_FAR(k_pkey)(d, b);         /* (0.2.26: an object's value by its name: o["K"]) */
                fi = (float)i;
            } else {
                fi = NUMOF(b);
                i = (int)fi;
            }
            if (a.k == K_KARR) {
                SYNC();
                *sp++ = fi == (float)i ? PLAT_FAR(k_get)(d, a, i) : und();
            } else if (a.k == K_ARR) {
                darr *ar = (darr *)(d->base + a.r);
                if (fi == (float)i && i >= 0 && i < ar->len)
                    *sp++ = ar->e[i];
                else
                    PUSHN(und_f());
            } else if (a.k == K_STR) {
                const char *s = sptr(d, a);
                int L = 0;
                while (s[L])
                    L++;
                if (fi == (float)i && i >= 0 && i < L) {
                    dv ch;
                    ch.k = K_CH;
                    ch.n = (float)(uint8_t)s[i];
                    ch.r = 0;
                    ch.x = 0;
                    *sp++ = ch;
                } else
                    PUSHN(und_f());
            } else
                PUSHN(und_f());
        } break;
        case O_SETIDX: {
            dv v = sp[-1];
            int i;
            b = sp[-2];
            a = sp[-3];
            sp -= 3;
            i = (b.k == K_CH || b.k == K_STR) && d->npn ? PLAT_FAR(k_pkey)(d, b) : (int)NUMOF(b);
            if (a.k == K_ARR && a.r >= d->heap0 && a.r < d->kbot && i >= 0 && i < ((darr *)(d->base + a.r))->cap) {
                darr *ar = (darr *)(d->base + a.r);     /* (a list made while running, in its room) */
                ar->e[i] = v;
                if (i >= ar->len)
                    ar->len = (uint16_t)(i + 1);
            } else if (a.k == K_KARR) {             /* (0.2.26: a kept list) */
                SYNC();
                if (!PLAT_FAR(k_set)(d, a, i, v))
                    return 0;
            } else if (a.k == K_ARR) {              /* (the code's own list: a copy (0.2.33: for its holders on the
                                                     * stack too, the audit A7: the list holding it copied); 0.2.33 a
                                                     * list made while running past its room: it grows; a function's
                                                     * kept names: dollj_kept.inc k_aset) */
                SYNC();
                if (!PLAT_FAR(k_aset)(d, a, i, v))
                    return 0;
            }
            *sp++ = v;
        } break;
        case O_MEM: {
            int id = c[pc++];
            a = *--sp;
            if (id == 100) {                        /* .length */
                if (a.k == K_ARR)
                    PUSHN((float)((darr *)(d->base + a.r))->len);
                else if (a.k == K_KARR)
                    PUSHN((float)PLAT_FAR(k_len)(d, a));
                else if (a.k == K_STR) {
                    const char *s = sptr(d, a);
                    int L = 0;
                    while (s[L])
                        L++;
                    PUSHN((float)L);
                } else
                    PUSHN(a.k == K_CH ? 1.0f : und_f());
            } else if (a.k == K_MATH && id >= 1 && id <= BI_N) {
                b.k = K_BI;
                b.r = (uint16_t)(id - 1);
                b.n = 0.0f;
                b.x = 0;
                *sp++ = b;
            } else if (a.k == K_MATH && id >= 40 && id < 40 + (int)(sizeof MK / sizeof *MK)) {
                PUSHN(MK[id - 40].v);
            } else if (DJ_ISSTR(a) && id == 60 + M_CCA) {   /* (text.charCodeAt) */
                b.k = K_METH;
                b.r = a.k == K_STR ? a.r : 0;
                b.x = M_CCA;
                b.n = a.k == K_CH ? a.n : -1.0f;
                *sp++ = b;
            } else if ((a.k == K_ARR || a.k == K_KARR) && id >= 60 && id < 60 + M_N && id != 60 + M_CCA &&
                       id != 60 + M_FROM) {
                b.k = K_METH;
                b.r = a.r;
                b.x = (uint8_t)((id - 60) | (a.k == K_KARR ? 0x80 : id - 60 >= M_FILL ? 0x40 : 0));   /* (0.2.26;
                                                     * 0.2.33 fill, push too: the audit A2) */
                b.n = 0.0f;
                *sp++ = b;
            } else if (a.k == K_BI && a.r == BI_ARRAY && id == 60 + M_FROM) {   /* (Array.from) */
                b.k = K_METH;
                b.r = 0;
                b.x = M_FROM | 0x40;
                b.n = 0.0f;
                *sp++ = b;
            } else
                PUSHN(und_f());
        } break;
        case O_CALL: {
            int n = c[pc++];
            dv res, fn = sp[-1 - n];
            if (fn.k == K_BI && fn.r != BI_ARRAY) {   /* (Math: straight here) */
                float z = bi_fast(d, fn.r, sp - n, n, pc);
                sp -= n;
                sp[-1].n = z;
                sp[-1].k = K_NUM;
                break;
            }
            if (fn.k == K_FUN && nf < DJ_FRAMES) { /* (0.1.97: the song's own function: its arguments are its first
                                                     * names, in place; the rest undefined; on with its code) */
                const dfun *f = &d->f[fn.r];
                dv *locs = sp - n;
                int i, nl = f->nl, np = f->np;
                if (locs + nl + 16 > top) {
                    d->why = 4;                     /* (0.2.33, the audit A11: too deep, said) */
                    return 0;
                }
                for (i = n < np ? n : np; i < nl; i++) {
                    locs[i].n = und_f();
                    locs[i].k = K_NUM;
                }
                if (fn.x) {                         /* (0.2.33, the audit A4: its names from around it) */
                    locs[np].k = K_ARR;
                    locs[np].r = (uint16_t)fn.n;
                }
                fr[nf].pc = pc;
                fr[nf].loc = loc;
                fr[nf].base = base;
                nf++;
                loc = locs;
                base = sp = locs + nl;
                pc = f->code;
                break;
            }
            SYNC();
            if (!call_value(d, fn, sp - n, n, &res))
                return 0;
            sp -= n + 1;
            *sp++ = res;
        } break;
        case O_FUN: a.k = K_FUN; a.r = (uint16_t)(c[pc] | c[pc + 1] << 8); a.n = 0.0f; a.x = 0; pc += 2; PUSHV(a); break;
        case O_CLOS: sp--; sp[-1].x = 1; sp[-1].n = (float)sp[0].r; break;   /* (0.2.33: the function, its names' list) */
        case O_NEWA: {
            int n = c[pc++], i;
            uint32_t at = arr_alloc(d, &d->heap, d->kbot, n);
            if (!at)
                return 0;
            for (i = n - 1; i >= 0; i--)
                ((darr *)(d->base + at))->e[i] = *--sp;
            a.k = K_ARR;
            a.r = (uint16_t)at;
            a.n = 0.0f;
            a.x = 0;
            *sp++ = a;
        } break;
        case O_RET:
            a = sp > base ? sp[-1] : und();
            if (nf) {                               /* (back from the song's own function: its value for the call) */
                nf--;
                sp = loc;                           /* (the function's place below its arguments) */
                sp[-1] = a;
                pc = fr[nf].pc;
                loc = fr[nf].loc;
                base = fr[nf].base;
                break;
            }
            *out = a;
            d->sp = (int)(base0 - d->st);
            return 1;
        default:
            return 0;
        }
    }
}
DJ_RAM int dj_eval(void *mem, float t, float *l, float *r)
{
    dj_t *d = (dj_t *)mem;
    dv out;
    *l = *r = 0.0f / 0.0f;
    if (d->magic != DJ_MAGIC)
        return 0;
    d->g[0] = num(t);
    d->heap = (d->heap0 + 3u) & ~3u;
    if (d->kgc)                                     /* (0.2.26: the kept heap cleaned up between samples) */
        PLAT_FAR(k_gc)(d);
    d->sp = 0;
    d->depth = 0;
    d->why = 0;                                     /* (0.2.33, the audit A12: a reason left from a sample that went on) */
    if (!run(d, 0, d->g, &out)) {
        int w = d->why;                             /* (0.2.25: why, for the caller: -1 no room, -2 not a function, -3 a
                                                     * loop without end; 0 other) */
        d->why = 0;
        return -w;
    }
    if (out.k == K_ARR) {
        darr *a = (darr *)(d->base + out.r);
        *l = a->len > 0 ? tonum(d, a->e[0]) : 0.0f / 0.0f;
        *r = a->len > 1 ? tonum(d, a->e[1]) : *l;
        return 2;
    }
    if (out.k == K_KARR)                            /* (0.2.33, the audit A3: [L, R] held in a song variable) */
        return PLAT_FAR(k_pair)(d, out, l, r);
    *l = *r = tonum(d, out);
    return 1;
}
