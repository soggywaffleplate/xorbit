/* XORBIT: the bytebeat sound engine (e8eng.h). Ported from a JavaScript reference engine (e8Parse, e8Fn, e8Table,
 * e8Fx, class Bit8); tests/e8table_check compared every table with it byte for byte. Compiled at -O2 (fm1.toml o2). */
#include "e8eng.h"
#include "e8fx_tables.h"
#if defined(__GNUC__) && !defined(PLAT_HOST) && !defined(E8_NO_SPARE)
#define E8_SPARE __attribute__((section(".spare")))   /* (the device: NOINIT's spare room, outside the SRAM budget) */
#else
#define E8_SPARE
#endif

/* ------------------------------------------------------------------ the reader (e8Parse) --- */
typedef struct {
    const char *s;
    int len, i, err, depth, maxd;
    e8_prog_t *p;
} rd_t;

static void emit(rd_t *r, int op, int32_t k)
{
    if (r->p->n >= E8_RPN_MAX) {
        if (r->err < 0)
            r->err = r->i;
        return;
    }
    r->p->op[r->p->n] = (uint8_t)op;
    r->p->k[r->p->n] = k;
    r->p->n++;
    r->depth += (op == E8O_T || op == E8O_K) ? 1 : -1;
    if (r->depth > r->maxd)
        r->maxd = r->depth;
}
static void ws(rd_t *r)
{
    while (r->i < r->len && r->s[r->i] == ' ')
        r->i++;
}
static char at(const rd_t *r, int i) { return i >= 0 && i < r->len ? r->s[i] : 0; }
/* the sign o here (after spaces)? A one-letter < or > is not the first of << or >> */
static int sign(rd_t *r, const char *o)
{
    int n = o[1] ? 2 : 1, j;
    ws(r);
    for (j = 0; j < n; j++)
        if (at(r, r->i + j) != o[j])
            return 0;
    if (n == 1 && (o[0] == '<' || o[0] == '>') && at(r, r->i + 1) == o[0])
        return 0;
    r->i += n;
    return 1;
}
typedef void (*rd_fn)(rd_t *);
static rd_fn rd_top;                          /* the whole expression: inside ( ) (the new reader's or the old one's) */
static void rd_prim(rd_t *r)
{
    char ch;
    ws(r);
    ch = at(r, r->i);
    if (ch == 't' || ch == 'T') {
        r->i++;
        emit(r, E8O_T, 0);
        return;
    }
    if (ch >= '0' && ch <= '9') {
        uint64_t v = 0;                       /* (JS: grows while under 2^40, then BigInt.asIntN(32)) */
        while (at(r, r->i) >= '0' && at(r, r->i) <= '9') {
            if (v < (1ull << 40))
                v = v * 10u + (uint64_t)(at(r, r->i) - '0');
            r->i++;
        }
        emit(r, E8O_K, (int32_t)(uint32_t)v);
        return;
    }
    if (ch == '(') {
        r->i++;
        rd_top(r);
        ws(r);
        if (r->err >= 0)
            return;
        if (at(r, r->i) != ')') {
            r->err = r->i;
            return;
        }
        r->i++;
        return;
    }
    r->err = r->i;
}
/* one level: next (sign next)*, left to right */
static void level(rd_t *r, rd_fn next, const char *const *ops, const uint8_t *code, int nops)
{
    next(r);
    for (;;) {
        int k, hit = -1;
        if (r->err >= 0)
            return;
        for (k = 0; k < nops; k++)
            if (sign(r, ops[k])) {
                hit = k;
                break;
            }
        if (hit < 0)
            return;
        next(r);
        emit(r, code[hit], 0);
    }
}
static const char *const SH_O[] = {"<<", ">>"}, *const MUL_O[] = {"*", "/", "%"}, *const ADD_O[] = {"+", "-"},
                  *const LT_O[] = {"<"}, *const AO_O[] = {"&", "|"}, *const AND_O[] = {"&"}, *const OR_O[] = {"|"},
                  *const XOR_O[] = {"^"};
static const uint8_t SH_C[] = {E8O_SHL, E8O_SHR}, MUL_C[] = {E8O_MUL, E8O_DIV, E8O_MOD}, ADD_C[] = {E8O_ADD, E8O_SUB},
                     LT_C[] = {E8O_LT}, AO_C[] = {E8O_AND, E8O_OR}, AND_C[] = {E8O_AND}, OR_C[] = {E8O_OR},
                     XOR_C[] = {E8O_XOR};

/* The reader (1.0: C's and JavaScript's order, as dollchan and every bytebeat formula online). Loosest first:
 * |, ^, &, <, << >>, + -, * / %, then a minus (or plus) in front, then t, a number, ( ) */
static void rd_un(rd_t *r)
{
    char ch;
    ws(r);
    ch = at(r, r->i);
    if (ch == '+') {
        r->i++;
        rd_un(r);
        return;
    }
    if (ch == '-') {                          /* -x as 0 - x; -5 as the number -5 */
        int n0 = r->p->n;
        r->i++;
        emit(r, E8O_K, 0);
        rd_un(r);
        if (r->err >= 0)
            return;
        emit(r, E8O_SUB, 0);
        if (r->p->n == n0 + 3 && r->p->op[n0 + 1] == E8O_K) {
            r->p->k[n0] = (int32_t)(0u - (uint32_t)r->p->k[n0 + 1]);
            r->p->n = n0 + 1;
            r->depth -= 1;
        }
        return;
    }
    rd_prim(r);
}
static void rd_mul(rd_t *r) { level(r, rd_un, MUL_O, MUL_C, 3); }
static void rd_add(rd_t *r) { level(r, rd_mul, ADD_O, ADD_C, 2); }
static void rd_sh(rd_t *r) { level(r, rd_add, SH_O, SH_C, 2); }
static void rd_lt(rd_t *r) { level(r, rd_sh, LT_O, LT_C, 1); }
static void rd_and(rd_t *r) { level(r, rd_lt, AND_O, AND_C, 1); }
static void rd_xor(rd_t *r) { level(r, rd_and, XOR_O, XOR_C, 1); }
static void rd_or(rd_t *r) { level(r, rd_xor, OR_O, OR_C, 1); }

/* The old reader (before 1.0), kept to read codes saved before: tightest first << >>, * / %, + -, <, & | (one level,
 * left to right), ^; no minus in front */
static void ro_sh(rd_t *r) { level(r, rd_prim, SH_O, SH_C, 2); }
static void ro_mul(rd_t *r) { level(r, ro_sh, MUL_O, MUL_C, 3); }
static void ro_add(rd_t *r) { level(r, ro_mul, ADD_O, ADD_C, 2); }
static void ro_lt(rd_t *r) { level(r, ro_add, LT_O, LT_C, 1); }
static void ro_ao(rd_t *r) { level(r, ro_lt, AO_O, AO_C, 2); }
static void ro_or(rd_t *r) { level(r, ro_ao, XOR_O, XOR_C, 1); }

static int parse_with(const char *s, e8_prog_t *p, rd_fn top)
{
    rd_t r;
    int n = 0;
    while (s && s[n])
        n++;
    r.s = s ? s : "";
    r.len = n;
    r.i = 0;
    r.err = -1;
    r.depth = r.maxd = 0;
    r.p = p;
    p->n = 0;
    rd_top = top;
    top(&r);
    ws(&r);
    if (r.err < 0 && r.i < r.len)
        r.err = r.i;
    if (r.err < 0 && r.maxd > E8_DEPTH_MAX)
        r.err = r.len;
    return r.err;
}
int e8_parse(const char *s, e8_prog_t *p) { return parse_with(s, p, rd_or); }
int e8_parse_old(const char *s, e8_prog_t *p) { return parse_with(s, p, ro_or); }

/* ------------------------------------------------------------------ a code saved before 1.0, in the new order --- */
static int prec(uint8_t o)
{
    switch (o) {
    case E8O_OR: return 1;
    case E8O_XOR: return 2;
    case E8O_AND: return 3;
    case E8O_LT: return 4;
    case E8O_SHL: case E8O_SHR: return 5;
    case E8O_ADD: case E8O_SUB: return 6;
    case E8O_MUL: case E8O_DIV: case E8O_MOD: return 7;
    default: return 9;                        /* t, a number */
    }
}
typedef struct {
    const e8_prog_t *p;
    int16_t l[E8_RPN_MAX], r[E8_RPN_MAX];
    char *o;
    int n, max;
} pr_t;
static void pr_ch(pr_t *w, char c)
{
    if (w->n < w->max - 1)
        w->o[w->n] = c;
    w->n++;
}
static void pr_node(pr_t *w, int i, int need)  /* node i, in brackets if it binds looser than need */
{
    uint8_t o = w->p->op[i];
    int pc = prec(o), br = pc < need;
    if (br)
        pr_ch(w, '(');
    if (o == E8O_T)
        pr_ch(w, 't');
    else if (o == E8O_K) {
        char d[12];
        int k = 0;
        uint32_t v = (uint32_t)w->p->k[i];     /* (the digits as written: a number past 2^31 reads back the same) */
        do {
            d[k++] = (char)('0' + v % 10u);
            v /= 10u;
        } while (v);
        while (k)
            pr_ch(w, d[--k]);
    } else {
        static const char SG[] = "??+-*/%<><&|^";
        pr_node(w, w->l[i], pc);
        if (o == E8O_SHL || o == E8O_SHR) {
            pr_ch(w, SG[o]);
            pr_ch(w, SG[o]);
        } else
            pr_ch(w, SG[o]);
        pr_node(w, w->r[i], pc + 1);           /* (left to right: an equal sign on the right keeps its brackets) */
    }
    if (br)
        pr_ch(w, ')');
}
static int same_prog(const e8_prog_t *a, const e8_prog_t *b)
{
    int i;
    if (a->n != b->n)
        return 0;
    for (i = 0; i < a->n; i++)
        if (a->op[i] != b->op[i] || ((a->op[i] == E8O_K) && a->k[i] != b->k[i]))
            return 0;
    return 1;
}
#define E8_BW 2048                          /* the blocks' stack, words (8 KB) */
static union {                              /* (the fast path's blocks; the converter's scratch between its jobs: both
                                             * the main loop's, never at once; the device: NOINIT's spare room) */
    int32_t b[E8_BW];
    struct {
        e8_prog_t po, pn;
        pr_t w;
    } c;
} e8u E8_SPARE;
#define bst e8u.b
int e8_convert_old(const char *old, char *out, int max)
{
    e8_prog_t *pp = &e8u.c.po, *pq = &e8u.c.pn;
    pr_t *wp = &e8u.c.w;
#define po (*pp)
#define pn (*pq)
#define w (*wp)
    int16_t st[E8_DEPTH_MAX + 2];
    int i, sp = 0, k;
    for (k = 0; old[k] && k < max - 1; k++)
        out[k] = old[k];
    out[k] = 0;
    if (e8_parse_old(old, &po) >= 0)
        return -1;                            /* (it never read: left as it is) */
    if (e8_parse(old, &pn) < 0 && same_prog(&po, &pn))
        return 0;                             /* (it reads the same both ways: kept as written) */
    w.p = &po;
    for (i = 0; i < po.n; i++) {
        if (po.op[i] == E8O_T || po.op[i] == E8O_K) {
            st[sp++] = (int16_t)i;
            continue;
        }
        w.r[i] = st[--sp];
        w.l[i] = st[sp - 1];
        st[sp - 1] = (int16_t)i;
    }
    w.o = out;
    w.n = 0;
    w.max = max;
    pr_node(&w, po.n - 1, 0);
    if (w.n >= max) {
        for (k = 0; old[k] && k < max - 1; k++)
            out[k] = old[k];
        out[k] = 0;
        return -2;                            /* (too long with its brackets: left as it is) */
    }
    out[w.n] = 0;
    if (e8_parse(out, &pn) >= 0 || !same_prog(&po, &pn))
        return -3;                            /* (cannot happen: checked) */
    return 1;
#undef po
#undef pn
#undef w
}

/* ------------------------------------------------------------------ running it (e8Fn) --- */
int32_t e8_eval(const e8_prog_t *p, int32_t t)
{
    int32_t st[E8_DEPTH_MAX + 2];
    int sp = 0, i;
    for (i = 0; i < p->n; i++) {
        int32_t a, b;
        uint8_t o = p->op[i];
        if (o == E8O_T) {
            st[sp++] = t;
            continue;
        }
        if (o == E8O_K) {
            st[sp++] = p->k[i];
            continue;
        }
        b = st[--sp];
        a = st[sp - 1];
        switch (o) {
        case E8O_ADD: a = (int32_t)((uint32_t)a + (uint32_t)b); break;
        case E8O_SUB: a = (int32_t)((uint32_t)a - (uint32_t)b); break;
        case E8O_MUL: a = (int32_t)((uint32_t)a * (uint32_t)b); break;
        case E8O_DIV: a = b == 0 ? 0 : b == -1 ? (int32_t)(0u - (uint32_t)a) : a / b; break;
        case E8O_MOD: a = (b == 0 || b == -1) ? 0 : a % b; break;
        case E8O_SHL: a = (int32_t)((uint32_t)a << (b & 31)); break;
        case E8O_SHR: a = a >> (b & 31); break;
        case E8O_LT: a = a < b ? 1 : 0; break;
        case E8O_AND: a &= b; break;
        case E8O_OR: a |= b; break;
        default: a ^= b; break;
        }
        st[sp - 1] = a;
    }
    return sp ? st[0] : 0;
}

/* ------------------------------------------------------------------ the fast path: many t at once --- */
/* The table maker runs the formula over a block of t op by op (one dispatch an op, not one a byte, and a number or t
 * just before a sign fused into it): many times e8_eval's speed on the FM-1, the same bytes (tests/run_tables.sh).
 * Made again at each e8_job_step (a few hundred steps at most), so jobs and e8_fill may take turns */
static int32_t brow[256] E8_SPARE;          /* a row's t */
enum { BX_T, BX_K, BX_OP, BX_OPT, BX_OPK };
typedef struct {
    uint8_t kind, op;
    int32_t k;
} bx_t;
static bx_t bx[E8_RPN_MAX];
static int bx_n;

static int bx_make(const e8_prog_t *p)     /* the block width (a power of two, 256 at most), 0 = the slow path */
{
    int i, sp = 0, maxd = 1, w = 256;
    bx_n = 0;
    for (i = 0; i < p->n; i++) {
        uint8_t o = p->op[i];
        bx_t *x = &bx[bx_n++];
        x->op = o;
        x->k = p->k[i];
        if (o == E8O_T || o == E8O_K) {
            if (i + 1 < p->n && p->op[i + 1] > E8O_K && sp >= 1) {   /* fused into the next sign */
                x->kind = o == E8O_T ? BX_OPT : BX_OPK;
                x->op = p->op[++i];
                continue;
            }
            x->kind = o == E8O_T ? BX_T : BX_K;
            if (++sp > maxd)
                maxd = sp;
            continue;
        }
        if (sp < 2)
            return 0;
        x->kind = BX_OP;
        sp--;
    }
    if (sp < 1)
        return 0;
    while (w > 1 && w * maxd > E8_BW)
        w >>= 1;
    return w;
}

static void bx_arr(uint8_t op, int32_t *a, const int32_t *b, int w)
{
    int k;
    switch (op) {
    case E8O_ADD: for (k = 0; k < w; k++) a[k] = (int32_t)((uint32_t)a[k] + (uint32_t)b[k]); break;
    case E8O_SUB: for (k = 0; k < w; k++) a[k] = (int32_t)((uint32_t)a[k] - (uint32_t)b[k]); break;
    case E8O_MUL: for (k = 0; k < w; k++) a[k] = (int32_t)((uint32_t)a[k] * (uint32_t)b[k]); break;
    case E8O_DIV:
        for (k = 0; k < w; k++)
            a[k] = b[k] == 0 ? 0 : b[k] == -1 ? (int32_t)(0u - (uint32_t)a[k]) : a[k] / b[k];
        break;
    case E8O_MOD: for (k = 0; k < w; k++) a[k] = (b[k] == 0 || b[k] == -1) ? 0 : a[k] % b[k]; break;
    case E8O_SHL: for (k = 0; k < w; k++) a[k] = (int32_t)((uint32_t)a[k] << (b[k] & 31)); break;
    case E8O_SHR: for (k = 0; k < w; k++) a[k] = a[k] >> (b[k] & 31); break;
    case E8O_LT: for (k = 0; k < w; k++) a[k] = a[k] < b[k] ? 1 : 0; break;
    case E8O_AND: for (k = 0; k < w; k++) a[k] &= b[k]; break;
    case E8O_OR: for (k = 0; k < w; k++) a[k] |= b[k]; break;
    default: for (k = 0; k < w; k++) a[k] ^= b[k]; break;
    }
}
static void bx_con(uint8_t op, int32_t *a, int32_t c, int w)
{
    int k;
    switch (op) {
    case E8O_ADD: for (k = 0; k < w; k++) a[k] = (int32_t)((uint32_t)a[k] + (uint32_t)c); break;
    case E8O_SUB: for (k = 0; k < w; k++) a[k] = (int32_t)((uint32_t)a[k] - (uint32_t)c); break;
    case E8O_MUL: for (k = 0; k < w; k++) a[k] = (int32_t)((uint32_t)a[k] * (uint32_t)c); break;
    case E8O_DIV:
        if (c == 0)
            for (k = 0; k < w; k++) a[k] = 0;
        else if (c == -1)
            for (k = 0; k < w; k++) a[k] = (int32_t)(0u - (uint32_t)a[k]);
        else
            for (k = 0; k < w; k++) a[k] /= c;
        break;
    case E8O_MOD:
        if (c == 0 || c == -1)
            for (k = 0; k < w; k++) a[k] = 0;
        else
            for (k = 0; k < w; k++) a[k] %= c;
        break;
    case E8O_SHL: c &= 31; for (k = 0; k < w; k++) a[k] = (int32_t)((uint32_t)a[k] << c); break;
    case E8O_SHR: c &= 31; for (k = 0; k < w; k++) a[k] >>= c; break;
    case E8O_LT: for (k = 0; k < w; k++) a[k] = a[k] < c ? 1 : 0; break;
    case E8O_AND: for (k = 0; k < w; k++) a[k] &= c; break;
    case E8O_OR: for (k = 0; k < w; k++) a[k] |= c; break;
    default: for (k = 0; k < w; k++) a[k] ^= c; break;
    }
}
static void bx_run(const int32_t *tv, int w)   /* the formula at w values of t: bst[0 .. w-1] */
{
    int i, k, sp = 0;
    for (i = 0; i < bx_n; i++) {
        const bx_t *x = &bx[i];
        int32_t *a = bst + sp * w, *top = bst + (sp > 1 ? sp - 1 : 0) * w;   /* (bx_make: sp >= 1 at a sign) */
        switch (x->kind) {
        case BX_T:
            for (k = 0; k < w; k++) a[k] = tv[k];
            sp++;
            break;
        case BX_K:
            for (k = 0; k < w; k++) a[k] = x->k;
            sp++;
            break;
        case BX_OP:
            sp--;
            bx_arr(x->op, bst + (sp > 1 ? sp - 1 : 0) * w, top, w);
            break;
        case BX_OPT:
            bx_arr(x->op, top, tv, w);
            break;
        default:
            bx_con(x->op, top, x->k, w);
            break;
        }
    }
}

void e8_eval_list(const e8_prog_t *p, const int32_t *t, uint8_t *out, int n)
{
    int w = bx_make(p), i = 0, k;
    if (w)
        for (; i + w <= n; i += w) {
            bx_run(t + i, w);
            for (k = 0; k < w; k++)
                out[i + k] = (uint8_t)bst[k];
        }
    for (; i < n; i++)
        out[i] = (uint8_t)e8_eval(p, t[i]);
}
void e8_eval_bytes(const e8_prog_t *p, int32_t t0, int32_t step, uint8_t *out, int n)
{
    int w = bx_make(p), i = 0, k;
    if (w)
        for (; i + w <= n; i += w) {
            for (k = 0; k < w; k++)
                brow[k] = (int32_t)((uint32_t)t0 + (uint32_t)step * (uint32_t)(i + k));
            bx_run(brow, w);
            for (k = 0; k < w; k++)
                out[i + k] = (uint8_t)bst[k];
        }
    for (; i < n; i++)
        out[i] = (uint8_t)e8_eval(p, (int32_t)((uint32_t)t0 + (uint32_t)step * (uint32_t)i));
}

/* ------------------------------------------------------------------ the table, SPEED / TONE (e8Table + e8Fx) --- */
/* stage 0: each byte (SPEED's cycle, CRUSH's hold), then CRUSH's bits; stage 1: SOFT's running mean (wrapping) */
typedef struct {
    uint8_t ring[34];
    int pos, sum;
} soft_t;
static soft_t soft_st;   /* (one job at a time: the main loop's) */

void e8_job_start(e8_job_t *j, const e8_prog_t *p, uint8_t *tab, int spd, int tone)
{
    j->p = p;
    j->tab = tab;
    j->spd = spd >= 0 && spd < E8_SPD_N ? spd : E8_SPD_1;
    j->tone = tone < E8_TONE_MIN ? E8_TONE_MIN : tone > E8_TONE_MAX ? E8_TONE_MAX : tone;
    j->stage = 0;
    j->i = 0;
}

int e8_job_step(e8_job_t *j, uint32_t n)
{
    const uint8_t *cyc = E8_SPD_CYC[j->spd];
    uint32_t ti = (uint32_t)(j->tone + 100), hold = E8_TONE_HOLD[ti], bits = E8_TONE_BITS[ti], soft = E8_TONE_SOFT[ti];
    uint8_t mask = (uint8_t)((0xFFu << (8u - bits)) & 0xFFu);
    uint32_t end;
    if (j->stage == 0) {
        int w = (j->i & 255u) ? 0 : bx_make(j->p);
        end = j->i + n > 65536u ? 65536u : j->i + n;
        if (w)                                     /* whole rows, a block at a time */
            for (end = (end + 255u) & ~255u; j->i < end; j->i += 256u) {
                uint32_t hi = (uint32_t)cyc[j->i >> 8] << 8, k, k0;
                for (k = 0; k < 256u; k++)
                    brow[k] = (int32_t)((k - k % hold) | hi);
                for (k0 = 0; k0 < 256u; k0 += (uint32_t)w) {
                    uint8_t *o = j->tab + j->i + k0;
                    bx_run(brow + k0, w);
                    for (k = 0; k < (uint32_t)w; k++)
                        o[k] = (uint8_t)((uint32_t)(bst[k] - 0x80) & mask);
                }
            }
        for (; j->i < end; j->i++) {
            uint32_t i = j->i, ph = i & 255u;
            ph -= ph % hold;
            j->tab[i] = (uint8_t)((uint32_t)(e8_eval(j->p, (int32_t)(ph | (uint32_t)cyc[i >> 8] << 8)) - 0x80) & mask);
        }
        if (j->i < 65536u)
            return 0;
        if (soft <= 1u)
            return 1;
        {   /* SOFT: the window is the last `soft` bytes before each one, wrapping (the table's end starts it) */
            uint32_t k;
            soft_st.sum = 0;
            for (k = 0; k < soft; k++) {
                soft_st.ring[k] = j->tab[65536u - soft + k];
                soft_st.sum += soft_st.ring[k];
            }
            soft_st.pos = 0;
        }
        j->stage = 1;
        j->i = 0;
        return 0;
    }
    end = j->i + n * 2u > 65536u ? 65536u : j->i + n * 2u;
    for (; j->i < end; j->i++) {
        uint8_t cur = j->tab[j->i];
        soft_st.sum += (int)cur - (int)soft_st.ring[soft_st.pos];
        soft_st.ring[soft_st.pos] = cur;
        if (++soft_st.pos == (int)soft)
            soft_st.pos = 0;
        j->tab[j->i] = (uint8_t)((uint32_t)soft_st.sum / soft);
    }
    return j->i >= 65536u;
}

void e8_fill(const e8_prog_t *p, uint8_t *tab, int spd, int tone)
{
    e8_job_t j;
    e8_job_start(&j, p, tab, spd, tone);
    while (!e8_job_step(&j, 65536u))
        ;
}

/* ------------------------------------------------------------------ the voice (Bit8) --- */
void e8_voice_note(e8_voice_t *v, float hz, int legato, uint32_t glide_frames)
{
    int g;
    if (legato && glide_frames) {
        float cur = v->gn ? v->f0 + (v->f1 - v->f0) * ((float)v->gi / (float)v->gn) : v->f1;
        v->f0 = cur;
        v->f1 = hz;
        v->gn = glide_frames;
        v->gi = 0;
    } else {
        v->f0 = v->f1 = hz;
        v->gn = 0;
        if (!legato) {
            v->ph = 0;                       /* a new note starts t at 0: its rhythm from the top */
            v->racc = 0;
            if (!(v->sync && v->sync_free))
                v->rp = 0;                   /* (TIME: SYNC under the sequencer keeps its own place) */
            v->shi = (uint8_t)(v->rp >> 24);   /* (0.2.77: SYNC's row heard from the note's start) */
        }
    }
    if (!legato || !v->on)
        for (g = 0; g < 2; g++)
            v->stage[g] = 1;                 /* attack from where the level is (no click) */
    v->on = 1;
}
void e8_voice_off(e8_voice_t *v)
{
    if (v->oneshot && v->on)
        return;                              /* (1.1: a drum plays to its end: e8_voice_render stops it) */
    v->on = 0;
    v->stage[0] = v->stage[1] = 4;
}
void e8_voice_kill(e8_voice_t *v)
{
    v->on = 0;
    v->stage[0] = v->stage[1] = 0;
    v->eg[0] = v->eg[1] = 0;
}

static float env_step(e8_voice_t *v, int g, float rate)
{
    const e8_adsr_t *e = &v->env[g];
    float s = (float)e->s * 0.01f, lv = v->eg[g];
    switch (v->stage[g]) {
    case 1:
        if (!e->a_ms)
            lv = 1.0f;
        else
            lv += 1000.0f / ((float)e->a_ms * rate);
        if (lv >= 1.0f) {
            lv = 1.0f;
            v->stage[g] = 2;
        }
        break;
    case 2:
        if (!e->d_ms || lv <= s)
            lv = s;
        else
            lv -= 1000.0f / ((float)e->d_ms * rate);
        if (lv <= s) {
            lv = s;
            v->stage[g] = 3;
        }
        break;
    case 3:
        lv = s;
        break;
    case 4:
        if (!e->r_ms)
            lv = 0.0f;
        else
            lv -= 1000.0f / ((float)e->r_ms * rate);
        if (lv <= 0.0f) {
            lv = 0.0f;
            v->stage[g] = 0;
        }
        break;
    default:
        lv = 0.0f;
        break;
    }
    v->eg[g] = lv;
    return lv;
}

void e8_voice_render(e8_voice_t *v, float *out, uint32_t n, float rate)
{
    const uint8_t *A = v->tab[0], *B = v->tab[1];
    float mx = v->mix < 0.0f ? 0.0f : v->mix > 1.0f ? 1.0f : v->mix, lv = v->level;
    int32_t c0, gA = (int32_t)((1.0f - mx) * 32767.0f + 0.5f), gB = (int32_t)(mx * 32767.0f + 0.5f);
    float R0 = 0.995f, x1 = v->x1, y1 = v->y1, f;
    uint32_t i, step, ph = v->ph, j0 = ph >> 16, rp = v->rp, j = j0, shi = v->shi;
    int live = v->stage[0] || v->stage[1];
    int sk = v->skip == 0 ? 1 : v->skip, split = v->sync || sk != 1 || v->slow || v->loop;
    uint32_t lmask = v->loop ? (1u << v->loop) - 1u : 0u, ls = v->lstart, racc = v->racc, keep = 100u - v->slow;
    int32_t tst = (int32_t)v->tstep * sk * (int32_t)keep / 100;   /* (tstep < 2^15: no overflow) */
    float lpa = v->lp_a, lpy = v->lp_y, dk = v->dk, dt = v->duck;
    uint32_t cm = v->crush ? (0xFFu << v->crush) & 0xFFu : 0xFFu;   /* (CRUSH: the bits kept) */
    if (v->lwas && !v->loop)                       /* (0.2.98, the user: after STUTTER / REPEAT it skipped to where it
                                                    * would have been: on from the place heard) */
        rp = ((uint32_t)(v->idx >> 8) << 24) | (rp & 0x00FFFFFFu);
    v->lwas = v->loop;
    if (!live && x1 == 0.0f && y1 == 0.0f) {
        if (split) {                               /* (TIME: SYNC keeps time in silence; the place shown is the rhythm's) */
            uint32_t hi;
            if (v->sync)
                rp += (uint32_t)(tst * (int32_t)n);
            hi = rp >> 24;
            if (lmask)
                hi = (ls + ((hi - ls) & lmask)) & 255u;
            v->rp = rp;
            v->idx = (uint16_t)(hi << 8 | (ph >> 16 & 255u));
        }
        return;
    }
    if (!split && v->was_split)                 /* (TIME off again: t goes on from where the rhythm was) */
        ph = (ph & 0x00FFFFFFu) | (rp & 0xFF000000u);
    v->was_split = (uint8_t)split;
    f = v->gn ? v->f0 + (v->f1 - v->f0) * ((float)v->gi / (float)v->gn) : v->f1;
    if (v->bend > 0.0f)
        f *= v->bend;                           /* (pitch bend) */
    if (v->sync)
        f *= 0.125f;                            /* (0.2.77, the user: SYNC too high, it hurt: its rows go by at the
                                                    * code's own speed (120 BPM = 32 a second, the code at 8 kHz 31), but
                                                    * each was played at the key's pitch, 3 octaves over the code's own: the
                                                    * code sped up into a squeal. 3 octaves down: middle C plays it at about
                                                    * its own speed (8.4 kHz), the keys in tune with KEYS) */
    if (v->gn) {
        v->gi += n;
        if (v->gi >= v->gn)
            v->gn = 0;
    }
    step = (uint32_t)(int32_t)(16777216.0f / rate * f);
    c0 = 0;                                      /* (0.2.72: 1 where a drum ended in this sample) */
    for (i = 0; i < n; i++) {
        float x = 0.0f, y;
        if (live && A && B) {
            float ea = env_step(v, 0, rate), eb = env_step(v, 1, rate);
            if (!split) {
                j = ph >> 16;
            } else {                               /* TIME: the rhythm's cycle, the note's place in it */
                uint32_t hi = v->sync ? shi : rp >> 24;   /* (0.2.77, the user: SYNC glitchy: the row moved on in the
                                                    * middle of a cycle, 32 times a second, each a click; now only
                                                    * where a cycle starts, as KEYS moves on) */
                if (lmask)
                    hi = (ls + ((hi - ls) & lmask)) & 255u;
                j = hi << 8 | (ph >> 16 & 255u);
            }
            x = ((float)(((int32_t)(A[j] & cm) * gA) >> 15) * ea + (float)(((int32_t)(B[j] & cm) * gB) >> 15) * eb) * lv;
            if (!(i & 1u)) {                       /* (0.3.07: kept for the LED meter, every 2nd) */
                v->cap[0][v->capi] = A[j];
                v->cap[1][v->capi] = B[j];
                v->capi = (uint8_t)((v->capi + 1u) & 127u);
            }
            if (split) {
                uint32_t w = ph >> 24;
                ph += step;
                if (v->sync) {
                    rp += (uint32_t)tst;
                    if ((ph >> 24) != w)
                        shi = rp >> 24;            /* (a new cycle: the rhythm's row now) */
                } else {
                    for (w = ((ph >> 24) - w) & 255u; w; w--) {   /* each cycle played: RATE's share of a step */
                        racc += keep;
                        while (racc >= 100u) {
                            racc -= 100u;
                            rp += (uint32_t)sk << 24;
                        }
                    }
                }
            } else {
                uint32_t p0 = ph;
                ph += step;
                if (v->oneshot && ph < p0) {       /* (1.1: a drum: t past the table's end: it is over) */
                    c0 = 1;
                    v->on = 0;
                    v->stage[0] = v->stage[1] = 0;
                    v->eg[0] = v->eg[1] = 0.0f;
                    ph = 0;
                }
            }
            live = v->stage[0] || v->stage[1];
        } else if (split && v->sync) {
            rp += (uint32_t)tst;                   /* (SYNC: on time while the note has ended) */
        }
        if (lpa > 0.0f) {                          /* FILTER */
            lpy += lpa * (x - lpy);
            x = lpy;
        }
        y = x - x1 + R0 * y1;
        x1 = x;
        y1 = y;
        if (c0) {                                  /* (0.2.72, the user: a click a moment after each drum: its silence
                                                    * (the code at 0) is the table's middle, a level the DC filter had
                                                    * taken out; its drop to nothing where the voice stopped came through
                                                    * as a click. Ended: the filters start from nothing, no step) */
            x1 = 0.0f;
            lpy = 0.0f;
            c0 = 0;
        }
        if (dk != dt || dk > 0.0f) {              /* (CHOP / DROP: ducked, smoothly; 0: untouched) */
            dk += (dt - dk) * 0.004f;
            if (dk < 0.0005f && dt == 0.0f)
                dk = 0.0f;
            y *= 1.0f - dk;
        }
        out[i] += y;
    }
    v->dk = dk;
    v->cyc += ((ph >> 24) - (j0 >> 8)) & 255u;
    v->idx = (uint16_t)j;
    if (split) {                                   /* (the place shown: the rhythm's, the loop in it) */
        uint32_t hi = rp >> 24;
        if (lmask)
            hi = (ls + ((hi - ls) & lmask)) & 255u;
        v->idx = (uint16_t)(hi << 8 | (ph >> 16 & 255u));
    }
    if (!split)
        rp = ph;                                   /* (TIME off: the rhythm where t is, for when it comes on) */
    else if (!v->sync)
        rp &= 0xFF000000u;
    v->rp = rp;
    v->racc = (uint16_t)racc;
    v->shi = (uint8_t)shi;
    v->lp_y = lpa > 0.0f ? lpy : 0.0f;
    v->ph = ph;
    v->x1 = x1;
    v->y1 = y1;
    if (!live && (y1 < 0.0f ? -y1 : y1) < 1e-5f) {
        v->x1 = 0.0f;
        v->y1 = 0.0f;
    }
}
