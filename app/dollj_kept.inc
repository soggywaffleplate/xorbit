/* dollj_kept.inc (0.2.26, the user: songs that keep big lists from sample to sample: echoes, delay lines, queues):
 * KEPT LISTS, included by dollj.c. A list given to a song variable (or into a kept list), and every Array(n) past 64,
 * lives in the kept heap: the top of the song's room, growing down (the scratch heap grows up from below it and starts
 * again each sample). A kept list is a header and its values just below it, the last value lowest: so a list that
 * grows (at the kept heap's bottom) grows in place. Values outside its WINDOW read as its fill value (Array(16384)
 * .fill(0) used at a few places costs a few bytes; a delay line's window grows as it is written); the window is a ring,
 * so shift / push run without moving anything. Big all-number lists keep their values as half floats (2 bytes); the
 * others as floats with lists, functions and strings in their NaN bits (4 bytes). All of it in the flash, called from
 * the RAM code through PLAT_FAR (fm1.toml ram_code_allow). */
typedef struct {
    uint16_t len, cap, head, w0;   /* the list's length; its window's room, the ring's first, the window's first index */
    uint16_t n;                    /* the values in the window (from w0) */
    uint16_t src;                  /* the code's own list it was copied from (written to: k_cow), 0 none */
    uint16_t bsz4;                 /* the whole block's bytes / 4 (the header at its top, the values below) */
    uint16_t fwd;                  /* (the cleanup: where it goes) */
    uint8_t ty;                    /* KT_F16, KT_F32, KT_FWD (moved: head is where to) */
    uint8_t mark;                  /* (the cleanup: still used) */
    uint16_t fl;                   /* (0.2.33: KF_SHARED held by two (never refilled in place), KF_F32 no half floats) */
    float dflt;                    /* the value outside the window */
} karr;
#define KF_SHARED 1                /* (the audit A6: a list made again each sample refilled in place changed the copies) */
#define KF_F32 2                   /* (A10: a value a half float loses: full floats from then on) */
#define KT_F16 0
#define KT_F32 1
#define KT_FWD 2
#define KT_STR 4                   /* (0.2.33, the audit A18: a string made in a sample, kept: its text at the block's
                                    * bottom, the header right after it) */
#define KT_ENV 3                   /* (0.2.33, the audit A4: a function's names from around it: a list as the scratch heap's
                                    * (darr) at the block's bottom, the header at its top) */
#define K_BIG 256                  /* (past this, an all-number list keeps half floats) */
#define KBOX 0x7FA00000u           /* (a list, function, string in a float's NaN: 0x7FA00000 | kind << 16 | r) */

static int k_strlen(const char *s) { int n = 0; while (s[n]) n++; return n; }   /* (no libc on the FM1) */
DJ_COLD dv k_fnkeep(dj_t *d, dv fn, dv old);
static dv k_strkeep(dj_t *d, dv v);
DJ_COLD dv k_own(dj_t *d, dv a);
static int k_sgrow(dj_t *d, dv *self, int need);
DJ_COLD int k_recopy(dj_t *d, dv old, dv a);
DJ_COLD float kt_num(const dj_t *d, dv v) { return v.k == K_NUM ? v.n : PLAT_FAR(tonum_s)(d, v); }
static karr *k_hdr(const dj_t *d, uint16_t r)        /* (moved ones followed) */
{
    karr *h = (karr *)(d->base + r);
    int k = 0;
    while (h->ty == KT_FWD && k++ < 8)
        h = (karr *)(d->base + h->head);
    return h;
}
static uint16_t h16(float f)                         /* float -> half (round to nearest, NaN kept) */
{
    union { float f; uint32_t u; } b;
    uint32_t s, e, m;
    b.f = f;
    s = (b.u >> 16) & 0x8000u;
    e = (b.u >> 23) & 0xFFu;
    m = b.u & 0x7FFFFFu;
    if (e == 0xFFu)
        return (uint16_t)(b.u == DJ_UNDB ? 0x7D00u : s | 0x7C00u | (m ? 0x200u : 0u));   /* (0.2.33: undefined its own) */
    if (e > 142u)
        return (uint16_t)(s | 0x7C00u);              /* (past 65504: infinity) */
    if (e < 113u) {                                  /* (small: a subnormal half, or 0) */
        if (e < 103u)
            return (uint16_t)s;
        m |= 0x800000u;
        return (uint16_t)(s | ((m >> (126u - e)) + ((m >> (125u - e)) & 1u)));
    }
    return (uint16_t)(s | (((e - 112u) << 10) + (m >> 13) + ((m >> 12) & 1u)));
}
static float f16(uint16_t h)
{
    union { float f; uint32_t u; } b;
    uint32_t s = (uint32_t)(h & 0x8000u) << 16, e = (h >> 10) & 31u, m = h & 0x3FFu;
    if (e == 31u)
        b.u = h == 0x7D00u ? DJ_UNDB : s | 0x7F800000u | (m << 13);
    else if (e)
        b.u = s | ((e + 112u) << 23) | (m << 13);
    else if (m) {                                    /* (a subnormal half: a normal float) */
        e = 113u;
        while (!(m & 0x400u)) {
            m <<= 1;
            e--;
        }
        b.u = s | (e << 23) | ((m & 0x3FFu) << 13);
    } else
        b.u = s;
    return b.f;
}
static int k_f16ok(float x)                          /* (0.2.33, the audit A10: a half float keeps x: integers exactly (to
                                                     * 2048, or 8192 ...), any value to 65504 (fractions lose digits, as a
                                                     * sound's levels may)) */
{
    float a = x < 0.0f ? -x : x;
    if (!(a > 2048.0f) || a > 3e38f)
        return 1;
    if (a > 65504.0f)
        return 0;
    return a != (float)(int32_t)a || f16(h16(x)) == x;
}
static uint32_t k_box(dv v)
{
    union { float f; uint32_t u; } b;
    if (v.k == K_FUN && v.x)                         /* (0.2.33: a function with its kept names: its number, their place) */
        return KBOX | 0x100000u | (uint32_t)(v.r & 63u) << 14 | ((uint32_t)v.n >> 2 & 0x3FFFu);
    if (v.k == K_NUM) {
        b.f = v.n;
        return v.n == v.n || b.u == DJ_UNDB ? b.u : 0x7FC00000u;
    }
    return KBOX | (uint32_t)(v.k & 31u) << 16 | (uint32_t)(v.k == K_CH ? (uint16_t)v.n : v.r);
}
static dv k_unbox(uint32_t u)
{
    union { float f; uint32_t u; } b;
    dv v;
    if ((u & 0xFFE00000u) == KBOX) {
        if (u & 0x100000u) {
            v.k = K_FUN;
            v.r = (uint16_t)(u >> 14 & 63u);
            v.x = 1;
            v.n = (float)((u & 0x3FFFu) << 2);
            return v;
        }
        v.k = (uint8_t)(u >> 16 & 31u);
        v.r = (uint16_t)u;
        v.n = v.k == K_CH ? (float)(u & 0xFFFFu) : 0.0f;
        v.x = 0;
        if (v.k == K_CH)
            v.r = 0;
        return v;
    }
    b.u = u;
    v.n = b.f;
    v.k = K_NUM;
    v.r = 0;
    v.x = 0;
    return v;
}
static uint8_t *k_slot(karr *h, int s)               /* (a window place: below the header, the first highest) */
{
    return (uint8_t *)h - (uint32_t)(s + 1) * (h->ty == KT_F16 ? 2u : 4u);
}
static dv k_rd(karr *h, int s)
{
    if (h->ty == KT_F16) {
        uint16_t q;
        uint8_t *p = k_slot(h, s);
        q = (uint16_t)(p[0] | p[1] << 8);
        dv v;
        v.n = f16(q);
        v.k = K_NUM;
        v.r = 0;
        v.x = 0;
        return v;
    }
    {
        uint8_t *p = k_slot(h, s);
        return k_unbox((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
    }
}
static void k_wr(karr *h, int s, dv v)
{
    uint8_t *p = k_slot(h, s);
    if (h->ty == KT_F16) {
        uint16_t q = h16(v.n);
        p[0] = (uint8_t)q;
        p[1] = (uint8_t)(q >> 8);
    } else {
        uint32_t u = k_box(v);
        p[0] = (uint8_t)u;
        p[1] = (uint8_t)(u >> 8);
        p[2] = (uint8_t)(u >> 16);
        p[3] = (uint8_t)(u >> 24);
    }
}
static uint32_t k_alloc(dj_t *d, uint32_t bytes)      /* (from the kept heap's bottom; 0: no room) */
{
    uint32_t nb;
    bytes = (bytes + 3u) & ~3u;
    if (d->kbot < bytes || (nb = d->kbot - bytes) < ((d->heap + 3u) & ~3u) + 64u) {
        d->why = 1;
        d->kgc = 1;                                  /* (the next sample cleans up first) */
        return 0;
    }
    d->kbot = nb;
    d->kept = 1;
    if (nb - d->heap < 2048u)
        d->kgc = 1;
    return nb;
}
static uint16_t k_new(dj_t *d, int len, int ty, float dflt, int cap)   /* a kept list: its header's place, 0 none */
{
    uint32_t esz = ty == KT_F16 ? 2u : 4u, bytes = ((uint32_t)sizeof(karr) + (uint32_t)cap * esz + 3u) & ~3u,
             at = k_alloc(d, bytes);
    karr *h;
    if (!at)
        return 0;
    h = (karr *)(d->base + at + bytes - sizeof(karr));   /* (at the block's very top: the values below it, the rounding
                                                     * at its bottom: the cleanup walks blocks by their tops) */
    h->bsz4 = (uint16_t)(bytes / 4u);
    h->src = 0;
    h->fwd = 0;
    h->mark = 0;
    h->len = (uint16_t)len;
    h->cap = (uint16_t)cap;
    h->head = 0;
    h->w0 = 0;
    h->n = 0;
    h->ty = (uint8_t)ty;
    h->fl = 0;
    h->dflt = dflt;
    return (uint16_t)(at + bytes - sizeof(karr));
}
static int k_room(dj_t *d, uint16_t r, int need, int ty)   /* its window's room to need (and its kind to ty): in place
                                                     * when its values are the kept heap's bottom, else moved */
{
    karr *h = k_hdr(d, r), *nh;
    uint32_t esz = h->ty == KT_F16 ? 2u : 4u,
             bottom = (uint32_t)((uint8_t *)h - d->base) + (uint32_t)sizeof(karr) - (uint32_t)h->bsz4 * 4u;   /* (its
                                                     * block's start) */
    int newcap = h->cap ? h->cap : 8, i;
    uint16_t nr;
    while (newcap < need)
        newcap *= 2;
    if (newcap > h->len && h->len > need)
        newcap = h->len;                             /* (a list of a set length: no room past it; one that grows by its
                                                     * end doubles) */
    if (need > 65535)
        return 0;
    if (ty == h->ty && bottom == d->kbot) {          /* (the lowest: it grows down in place) */
        uint32_t add = (uint32_t)(newcap - h->cap) * esz;
        if (!(h->head && h->n && h->head + h->n > h->cap && newcap - h->cap < h->head)) {
            int oc = h->cap, k;
            uint32_t was = d->kbot;
            if (!k_alloc(d, add))
                return 0;
            h->bsz4 = (uint16_t)(h->bsz4 + (was - d->kbot) / 4u);
            h->cap = (uint16_t)newcap;
            if (h->head && h->n && h->head + h->n > oc)   /* (a ring that wraps: its start (places 0 ..) after
                                                     * the old end, so it runs on in order) */
                for (k = 0; k < h->head + h->n - oc; k++)
                    k_wr(h, oc + k, k_rd(h, k));
            return 1;
        }
    }
    nr = k_new(d, h->len, ty, h->dflt, newcap);       /* (moved: copied, the old header says where to) */
    if (!nr)
        return 0;
    h = k_hdr(d, r);
    nh = (karr *)(d->base + nr);
    for (i = 0; i < h->n; i++)
        k_wr(nh, i, k_rd(h, (h->head + i) % h->cap));
    nh->w0 = h->w0;
    nh->n = h->n;
    nh->head = 0;
    h->ty = KT_FWD;
    h->head = nr;
    d->kgc = 1;                                      /* (its old place: cleaned up before the next sample) */
    return 1;
}
DJ_COLD dv k_get(dj_t *d, dv a, int i)
{
    karr *h = k_hdr(d, a.r);
    if (i < 0 || i >= h->len)
        return und();
    if (i < h->w0 || i >= h->w0 + h->n)
        return num(h->dflt);
    return k_rd(h, (h->head + i - h->w0) % h->cap);
}
DJ_COLD int k_len(dj_t *d, dv a) { return k_hdr(d, a.r)->len; }
DJ_COLD dv k_promote(dj_t *d, dv v, dv old);
static int k_put(dj_t *d, uint16_t r, int i, dv v)   /* list r, value i = v (it grows past its end, as the browser) */
{
    karr *h = k_hdr(d, r);
    int ty = h->ty;
    if (i < 0)
        return 1;                                    /* (0.2.33, the audit A11: a[-1] = v is a name in the browser, not a
                                                     * value: the list as it was, the sample goes on) */
    if (i > 65000) {
        d->why = 1;
        return 0;
    }
    if (v.k == K_KARR)
        k_hdr(d, v.r)->fl |= KF_SHARED;             /* (0.2.33, the audit A6: a list held here too: never refilled in place) */
    if (v.k == K_FUN && v.x && (uint32_t)v.n < d->kbot)
        v = k_fnkeep(d, v, num(0.0f));               /* (0.2.33, the audit A4: a function and its own names, kept) */
    if (v.k == K_ARR && v.r < d->kbot)
        v = k_promote(d, v, num(0.0f));               /* (a list made this sample kept with it; 0.2.31: the code's own
                                                     * list too ([0,0] written in it): its own copy, as each [0,0] is a new
                                                     * list in the browser; SPARTA's Z[h] = [0, 0], then Z[h][j] = d) */
    if (v.k == K_STR && v.r >= d->heap0 && v.r < d->kbot)
        v = k_strkeep(d, v);                         /* (a string made this sample: kept with it; was NaN: the audit A18) */
    h = k_hdr(d, r);
    if (v.k != K_NUM && ty == KT_F16)
        ty = KT_F32;
    if (ty == KT_F16 && !k_f16ok(v.n)) {            /* (0.2.33, the audit A10: 3505 or 70000 in half floats: full floats
                                                     * from now on, if there is room, else TOO BIG) */
        ty = KT_F32;
        h->fl |= KF_F32;
    }
    if (ty == KT_F32 && v.k == K_NUM && h->n >= K_BIG && !(h->fl & KF_F32) && k_f16ok(v.n) &&
        (i < h->w0 || i >= h->w0 + h->n)) {   /* (growing past
                                                     * K_BIG, all numbers: half floats from now; 0.2.31: >=, a window
                                                     * growing in steps of 4 passed it) */
        int k, all = 1;
        for (k = 0; k < h->n && all; k++) {
            dv e = k_rd(h, (h->head + k) % h->cap);
            if (e.k != K_NUM || !k_f16ok(e.n))
                all = 0;
        }
        if (all) {
            ty = KT_F16;
            if (h->len > K_BIG && !h->src) {         /* (0.2.31: a big list of a set length (a delay line): all its
                                                     * room now, in half floats, if there is room: it never moves) */
                uint32_t need = (uint32_t)h->len * 2u + 1024u;
                if (d->kbot > need && d->kbot - need > ((d->heap + 3u) & ~3u) + 2048u && k_room(d, r, h->len, ty))
                    h = k_hdr(d, r);
                h = k_hdr(d, r);
            }
        }
#if defined(PLAT_HOST) && defined(DJ_KDEBUG)
        fprintf(stderr, "k_put: n %d all %d -> ty %d\n", h->n, all, ty);
#endif
    }
    if (i >= h->len)
        h->len = (uint16_t)(i + 1);
    if (!h->n) {                                      /* (the first value: its window there) */
        if (!h->cap && h->len > K_BIG && !h->src && ty == KT_F16) {   /* (0.2.27: a big list of a set length (a delay
                                                     * line): all its room (0.2.31: once it is half floats, above)
                                                     * now, if there is room for it: it never moves) */
            uint32_t was = d->kbot, need = (uint32_t)h->len * (ty == KT_F16 ? 2u : 4u) + 1024u;
            (void)was;
            if (d->kbot > need && d->kbot - need > ((d->heap + 3u) & ~3u) + 2048u)
                k_room(d, r, h->len, ty);
            h = k_hdr(d, r);
        }
        if (!h->cap || ty != h->ty)
            if (!k_room(d, r, 1, ty))
                return 0;
        h = k_hdr(d, r);
        h->w0 = (uint16_t)i;
        h->head = 0;
        h->n = 1;
        k_wr(h, 0, v);
        return 1;
    }
    if (i >= h->w0 && i < h->w0 + h->n) {            /* (in its window) */
        if (ty != h->ty) {
            if (!k_room(d, r, h->n, ty))
                return 0;
            h = k_hdr(d, r);
        }
        k_wr(h, (h->head + i - h->w0) % h->cap, v);
        return 1;
    }
    {                                                 /* (outside: the window grows to it, the fill value between) */
        int lo = i < h->w0 ? i : h->w0, hi = i >= h->w0 + h->n ? i + 1 : h->w0 + h->n, need = hi - lo, k;
        dv fv = num(h->dflt);
        if (need > h->cap || ty != h->ty) {
            if (!k_room(d, r, need, ty))
                return 0;
            h = k_hdr(d, r);
        }
        while (h->w0 > lo) {                          /* (to the front: the ring's first one back) */
            h->head = (uint16_t)((h->head + h->cap - 1) % h->cap);
            h->w0--;
            h->n++;
            k_wr(h, h->head, fv);
        }
        for (k = h->w0 + h->n; k < hi; k++) {        /* (to the end) */
            k_wr(h, (h->head + h->n) % h->cap, fv);
            h->n++;
        }
        k_wr(h, (h->head + i - h->w0) % h->cap, v);
        return 1;
    }
}
DJ_COLD int k_set(dj_t *d, dv a, int i, dv v) { d->kept = 1; return k_put(d, a.r, i, v); }   /* (0.2.33: written: the
                                                     * song keeps state) */
static int k_mkout(dj_t *d, int len, dv *out)       /* (0.2.33, the audit A12: a list a method makes: past 1024 values a kept
                                                     * one (4 or 2 bytes a value, not 8 in the scratch heap); 0 no room) */
{
    out->n = 0.0f;
    out->x = 0;
    if (len > 1024) {                                /* (a kept list: the song keeps lists, one core, every sample: the
                                                     * second core's room could not hold it) */
        uint16_t r = k_new(d, len, KT_F32, und_f(), 0);
        out->k = K_KARR;
        out->r = r;
        return r != 0;
    }
    out->k = K_ARR;
    out->r = (uint16_t)arr_alloc(d, &d->heap, d->kbot, len);
    return out->r != 0;
}
static int k_outset(dj_t *d, dv *out, int i, dv v)
{
    if (out->k == K_ARR) {
        ((darr *)(d->base + out->r))->e[i] = v;
        return 1;
    }
    return k_put(d, out->r, i, v);
}
static int k_same(dj_t *d, dv old, uint16_t ar)     /* (0.2.33: kept list old already holds list ar's values: made again
                                                     * the same (UWA's DA = {l: .05, d: .1} each sample) it stays, though
                                                     * held twice) */
{
    darr *a = (darr *)(d->base + ar);
    int i;
    if (k_hdr(d, old.r)->len != a->len)
        return 0;
    for (i = 0; i < a->len; i++) {
        dv e = k_get(d, old, i), x = ((darr *)(d->base + ar))->e[i];
        if (e.k != x.k || (x.k == K_NUM ? !(e.n == x.n || (e.n != e.n && x.n != x.n)) :
                           x.k == K_ARR || e.r != x.r || e.n != x.n || x.k == K_STR || x.k == K_FUN))
            return 0;
    }
    return 1;
}
DJ_COLD dv k_promote(dj_t *d, dv v, dv old)          /* a list made this sample, kept (a song variable takes it): into
                                                     * the one it held when the same size, else a new kept list */
{
    darr *a = (darr *)(d->base + v.r);
    int n = a->len, cap = a->cap > n ? a->cap : n, i, nums = 1;
    uint16_t r;
    dv out;
    for (i = 0; i < n; i++)
        if (a->e[i].k != K_NUM || !k_f16ok(a->e[i].n))
            nums = 0;
    if (old.k == K_KARR && (k_hdr(d, old.r)->fl & KF_SHARED) && k_same(d, old, v.r))
        return old;
    if (old.k == K_KARR && k_hdr(d, old.r)->cap >= n && k_hdr(d, old.r)->ty != KT_F16 &&
        !(k_hdr(d, old.r)->fl & KF_SHARED)) {   /* (room for it: refilled;
                                                     * UWA's D = {K: ...} each sample, two more values after) */
        karr *h = k_hdr(d, old.r);
        h->len = (uint16_t)n;
        h->w0 = 0;
        h->head = 0;
        h->n = 0;
        r = old.r;
    } else {
        r = k_new(d, n, nums && n > K_BIG ? KT_F16 : KT_F32, 0.0f / 0.0f, cap);
        if (!r)
            return num(0.0f / 0.0f);
    }
    for (i = 0; i < n; i++)
        if (!k_put(d, r, i, ((darr *)(d->base + v.r))->e[i]))
            return num(0.0f / 0.0f);                 /* (0.2.33, the audit A12: no room: the sample fails, TOO BIG) */
    out.k = K_KARR;
    out.r = r;
    out.n = 0.0f;
    out.x = 0;
    return out;
}
DJ_COLD int k_array(dj_t *d, dv *args, int n, dv *out)   /* Array(n): small, a scratch list; big, a kept one, empty */
{
    float fn = n > 0 ? kt_num(d, args[0]) : 0.0f;
    int len = fn == fn && fn >= 0.0f && fn < 65000.0f ? (int)fn : 0, i;
    if (n > 1) {                                     /* (Array(a, b, ...): those values) */
        uint32_t at = arr_alloc(d, &d->heap, d->kbot, n);
        if (!at)
            return 0;
        for (i = 0; i < n; i++)
            ((darr *)(d->base + at))->e[i] = args[i];
        out->k = K_ARR;
        out->r = (uint16_t)at;
        out->n = 0.0f;
        out->x = 0;
        return 1;
    }
    if (len <= 64) {
        uint32_t at = arr_alloc(d, &d->heap, d->kbot, len);
        if (!at)
            return 0;
        for (i = 0; i < len; i++)
            ((darr *)(d->base + at))->e[i] = und();
        out->k = K_ARR;
        out->r = (uint16_t)at;
    } else {
        uint16_t r = k_new(d, len, KT_F32, und_f(), 0);   /* (0.2.31: full floats while its window is small;
                                                     * half floats only once it grows past K_BIG (k_put): YOU SPIN ME
                                                     * keeps phases in a few places of Array(16384), half floats broke
                                                     * them) */
        if (!r)
            return 0;
        out->k = K_KARR;
        out->r = r;
    }
    out->n = 0.0f;
    out->x = 0;
    return 1;
}
DJ_COLD int k_pkey(const dj_t *d, dv key)            /* (an object's value by its name: o["K"]) its place, -1 none */
{
    char b[8];
    int L = 0, i, j;
    if (key.k == K_CH) {
        b[0] = (char)key.n;
        L = 1;
    } else {
        const char *s = (const char *)d->base + key.r;
        while (s[L] && L < 7) {
            b[L] = s[L];
            L++;
        }
        if (s[L])
            return -1;
    }
    for (i = 0; i < d->npn; i++) {
        for (j = 0; j < L && d->pname[i][j] == b[j]; j++)
            ;
        if (j == L && !d->pname[i][L])
            return i;
    }
    return -1;
}
static int k_txtcmp(dj_t *d, dv x, dv y)           /* (0.2.33, the audit A9: sort's order without a function: by text) */
{
    char bx[24], by[24];
    const char *sx, *sy;
    int nx = PLAT_FAR(str_of)(d, x, bx, &sx), ny = PLAT_FAR(str_of)(d, y, by, &sy), i;
    for (i = 0; i < nx && i < ny; i++)
        if (sx[i] != sy[i])
            return (int)(uint8_t)sx[i] - (int)(uint8_t)sy[i];
    return nx - ny;
}
/* methods: on a kept list (fn.x | 0x80): fill push shift sort forEach map reduce; shift and sort on a scratch list
 * (| 0x40); Array.from */
DJ_COLD int k_method(dj_t *d, dv fn, dv *args, int n, dv *out)
{
    int m = fn.x & 0x3F, kept = fn.x & 0x80, i, len;
    dv self;
    self.k = kept ? K_KARR : K_ARR;
    self.r = fn.r;
    self.n = 0.0f;
    self.x = 0;
    if (m == M_FROM) {                               /* Array.from(n, f) ({length: n} reads as n), (text, f), (list, f) */
        dv src = n > 0 ? args[0] : num(0.0f), res;
        uint32_t at;
        len = src.k == K_NUM ? (src.n == src.n && src.n > 0.0f ? (int)src.n : 0) :
              src.k == K_ARR ? ((darr *)(d->base + src.r))->len : src.k == K_KARR ? k_hdr(d, src.r)->len :
              src.k == K_STR ? k_strlen((const char *)d->base + src.r) : src.k == K_CH ? 1 : 0;
        if (len > 65000)
            len = 65000;                             /* (0.2.33, the audit A12: was cut at 4096) */
        if (!k_mkout(d, len, &res))
            return 0;
        at = res.k == K_ARR ? res.r : 0;
        *out = res;
        for (i = 0; i < len; i++) {
            dv e = src.k == K_ARR ? ((darr *)(d->base + src.r))->e[i] : src.k == K_KARR ? k_get(d, src, i) :
                   und();
            if (src.k == K_STR || src.k == K_CH) {
                e.k = K_CH;
                e.n = src.k == K_CH ? src.n : (float)(uint8_t)((const char *)d->base + src.r)[i];
                e.r = 0;
                e.x = 0;
            }
            if (n > 1) {
                dv ar[2];
                ar[0] = e;
                ar[1] = num((float)i);
                if (!PLAT_FAR(call_value)(d, args[1], ar, 2, &res))
                    return 0;
                e = res;
            }
            if (!k_outset(d, out, i, e))
                return 0;
        }
        (void)at;
        return 1;
    }
    if (m == M_CONCAT) {                             /* (0.2.33: a.concat(b, ...): b's values if a list, else b; [a, ...b]) */
        int tot = kept ? k_hdr(d, fn.r)->len : ((darr *)(d->base + fn.r))->len, k = 0, j;
        dv res;
        for (i = 0; i < n; i++)
            tot += args[i].k == K_ARR ? ((darr *)(d->base + args[i].r))->len : args[i].k == K_KARR ?
                   k_hdr(d, args[i].r)->len : 1;
        if (tot > 65000 || !k_mkout(d, tot, &res))
            return 0;
        for (i = -1; i < n; i++) {
            dv a = i < 0 ? self : args[i];
            int L = a.k == K_ARR ? ((darr *)(d->base + a.r))->len : a.k == K_KARR ? k_hdr(d, a.r)->len : -1;
            if (L < 0) {
                if (!k_outset(d, &res, k++, a))
                    return 0;
                continue;
            }
            for (j = 0; j < L; j++)
                if (!k_outset(d, &res, k++, a.k == K_ARR ? ((darr *)(d->base + a.r))->e[j] : k_get(d, a, j)))
                    return 0;
        }
        *out = res;
        return 1;
    }
    if (m == M_KEYS || m == M_FILTER) {             /* (0.2.26: list.keys(): 0 .. n-1; list.filter(f): the values f
                                                     * keeps) */
        int nn = kept ? k_hdr(d, fn.r)->len : ((darr *)(d->base + fn.r))->len, k = 0;
        uint32_t at = arr_alloc(d, &d->heap, d->kbot, nn);
        dv res;
        if (!at)
            return 0;
        for (i = 0; i < nn; i++) {
            dv e = kept ? k_get(d, self, i) : ((darr *)(d->base + fn.r))->e[i];
            if (m == M_KEYS)
                e = num((float)i);
            else {
                dv ar[2];
                int keep;
                ar[0] = e;
                ar[1] = num((float)i);
                if (n < 1 || !PLAT_FAR(call_value)(d, args[0], ar, 2, &res))
                    return 0;
                keep = res.k == K_NUM ? res.n != 0.0f && res.n == res.n :
                       res.k == K_STR ? ((const char *)d->base + res.r)[0] != 0 : 1;
                if (!keep)
                    continue;
            }
            ((darr *)(d->base + at))->e[k++] = e;
        }
        ((darr *)(d->base + at))->len = (uint16_t)k;
        out->k = K_ARR;
        out->r = (uint16_t)at;
        out->n = 0.0f;
        out->x = 0;
        return 1;
    }
    if (!kept) {                                     /* (a scratch list: fill, push, shift, sort; 0.2.33 the code's own
                                                     * list: a copy first, for all that hold it (the audit A2 A8 A9)) */
        darr *a;
        if (fn.r < d->heap0) {
            dv o = k_own(d, self);
            if (o.k == K_NUM)
                return 0;
            fn.r = o.r;
            fn.x = (uint8_t)(m | (o.k == K_KARR ? 0x80 : 0x40));
            return k_method(d, fn, args, n, out);
        }
        a = (darr *)(d->base + fn.r);
        if (m == M_FILL) {
            for (i = 0; i < a->len; i++)
                a->e[i] = n > 0 ? args[0] : und();
            *out = self;
            return 1;
        }
        if (m == M_PUSH) {                           /* (0.2.33, the audit A2: past its room it moves to a bigger one) */
            for (i = 0; i < n; i++) {
                if (!k_sgrow(d, &self, ((darr *)(d->base + self.r))->len + 1))
                    return 0;
                a = (darr *)(d->base + self.r);
                a->e[a->len++] = args[i];
            }
            *out = num((float)((darr *)(d->base + self.r))->len);
            return 1;
        }
        if (m == M_SHIFT) {
            *out = a->len ? a->e[0] : und();
            for (i = 1; i < a->len; i++)
                a->e[i - 1] = a->e[i];
            if (a->len)
                a->len--;
            return 1;
        }
        if (m == M_SORT) {                           /* (0.2.33, the audit A9: in place, as the browser; without a
                                                     * function by the values' text) */
            uint32_t at = arr_alloc(d, &d->heap, d->kbot, a->len);
            darr *b;
            if (!at)
                return 0;
            a = (darr *)(d->base + fn.r);
            b = (darr *)(d->base + at);
            for (i = 0; i < a->len; i++) {           /* (binary insertion, as V8 does short lists) */
                dv x = ((darr *)(d->base + fn.r))->e[i], res, ar[2];
                int lo = 0, hi = i, j;
                while (lo < hi) {
                    int mid = (lo + hi) >> 1;
                    float c;
                    if (n > 0) {
                        ar[0] = x;
                        ar[1] = b->e[mid];
                        if (!PLAT_FAR(call_value)(d, args[0], ar, 2, &res))
                            return 0;
                        c = kt_num(d, res);
                    } else
                        c = (float)k_txtcmp(d, x, b->e[mid]);
                    if (c < 0.0f)
                        hi = mid;
                    else
                        lo = mid + 1;
                }
                for (j = i; j > lo; j--)
                    b->e[j] = b->e[j - 1];
                b->e[lo] = x;
            }
            a = (darr *)(d->base + fn.r);
            for (i = 0; i < a->len; i++)
                a->e[i] = b->e[i];
            *out = self;
            return 1;
        }
        return 0;
    }
    len = k_hdr(d, fn.r)->len;
    switch (m) {
    case M_FILL: {
        karr *h = k_hdr(d, fn.r);
        d->kept = 1;
        dv v = n > 0 ? args[0] : und();
        if (v.k == K_NUM) {
            h->dflt = v.n;
            h->n = 0;
            h->w0 = 0;
            h->head = 0;
        } else
            for (i = 0; i < len; i++)
                if (!k_put(d, fn.r, i, v))
                    return 0;
        *out = self;
        return 1;
    }
    case M_PUSH:
        d->kept = 1;
        for (i = 0; i < n; i++)
            if (!k_put(d, fn.r, k_hdr(d, fn.r)->len, args[i]))
                return 0;
        *out = num((float)k_hdr(d, fn.r)->len);
        return 1;
    case M_SHIFT: {
        karr *h = k_hdr(d, fn.r);
        d->kept = 1;
        if (!h->len) {
            *out = und();
            return 1;
        }
        if (h->w0 > 0 || !h->n) {                    /* (the first is outside the window: the fill value) */
            *out = num(h->dflt);
            if (h->w0)
                h->w0--;
        } else {
            *out = k_rd(h, h->head);
            h->head = (uint16_t)((h->head + 1) % h->cap);
            h->n--;
        }
        h->len--;
        return 1;
    }
    case M_FOREACH: case M_MAP: case M_REDUCE: {
        dv acc = n > 1 ? args[1] : (len ? k_get(d, self, 0) : num(0.0f / 0.0f)), res;
        uint32_t at = 0;
        if (n < 1)
            return 0;
        dv mo;
        if (m == M_MAP && !k_mkout(d, len, &mo))
            return 0;
        for (i = m == M_REDUCE && n < 2 ? 1 : 0; i < len; i++) {
            dv ar[3];
            int k = 0;
            if (m == M_REDUCE)
                ar[k++] = acc;
            ar[k++] = k_get(d, self, i);
            ar[k++] = num((float)i);
            if (!PLAT_FAR(call_value)(d, args[0], ar, k, &res))
                return 0;
            if (m == M_REDUCE)
                acc = res;
            else if (m == M_MAP && !k_outset(d, &mo, i, res))
                return 0;
        }
        (void)at;
        if (m == M_REDUCE)
            *out = acc;
        else if (m == M_MAP)
            *out = mo;
        else
            *out = und();
        return 1;
    }
    case M_SORT: {                                   /* (a kept list sorted: into a scratch copy, then back) */
        uint32_t at = arr_alloc(d, &d->heap, d->kbot, len);
        d->kept = 1;
        dv cp, res2;
        if (!at)
            return 0;
        for (i = 0; i < len; i++)
            ((darr *)(d->base + at))->e[i] = k_get(d, self, i);
        ((darr *)(d->base + at))->len = (uint16_t)len;
        cp.k = K_METH;
        cp.r = (uint16_t)at;
        cp.x = M_SORT | 0x40;
        cp.n = 0.0f;
        if (!k_method(d, cp, args, n, &res2))
            return 0;
        for (i = 0; i < len; i++)
            k_put(d, fn.r, i, ((darr *)(d->base + res2.r))->e[i]);
        *out = self;
        return 1;
    }
    default:
        return 0;
    }
}

/* the code's own lists (written once, shared): written to, a song variable gets its own kept copy (k_cow); given the
 * same list again (a = [0, 0] each sample) its copy is filled again from it (k_recopy), as the browser makes it anew */
static uint16_t k_fromconst(dj_t *d, dv a)
{
    darr *c = (darr *)(d->base + a.r);
    int n = c->len, i, nums = 1;
    uint16_t r;
    for (i = 0; i < n; i++)
        if (c->e[i].k != K_NUM || !k_f16ok(c->e[i].n))
            nums = 0;
    r = k_new(d, n, nums && n > K_BIG ? KT_F16 : KT_F32, 0.0f / 0.0f, n);
    if (!r)
        return 0;
    for (i = 0; i < n; i++)
        if (!k_put(d, r, i, ((darr *)(d->base + a.r))->e[i]))
            return 0;
    k_hdr(d, r)->src = a.r;
    return r;
}
static uint32_t k_envhdr(const dj_t *d, uint32_t e) { return e + 4u + 8u * ((darr *)(d->base + e))->cap; }
static uint32_t k_strsz(const dj_t *d, uint32_t r) { return ((uint32_t)k_strlen((const char *)d->base + r) + 4u) & ~3u; }
static dv k_strkeep(dj_t *d, dv v)                  /* (0.2.33, the audit A18) a string made this sample, kept: its text
                                                     * into the kept heap; no room: NaN (why 1) */
{
    uint32_t sz = k_strsz(d, v.r), bytes = sz + (uint32_t)sizeof(karr), at, i;
    int was = d->kept;
    karr *h;
    at = k_alloc(d, bytes);
    d->kept = (uint8_t)was;
    if (!at)
        return num(0.0f / 0.0f);
    d->kenv = 1;
    {
        uint32_t L = (uint32_t)k_strlen((const char *)d->base + v.r);
        for (i = 0; i < sz; i++)
            d->base[at + i] = i < L ? d->base[v.r + i] : 0;
    }
    h = (karr *)(d->base + at + sz);
    h->bsz4 = (uint16_t)(bytes / 4u);
    h->ty = KT_STR;
    h->mark = 0;
    h->fl = 0;
    h->len = h->cap = h->n = h->head = h->w0 = h->src = h->fwd = 0;
    h->dflt = 0.0f;
    v.r = (uint16_t)at;
    return v;
}
static dv k_keepv(dj_t *d, dv v)                     /* (0.2.33: a value going into a kept place: what would die with the
                                                     * sample kept with it; no room: a number (why 1)) */
{
    if (v.k == K_ARR && v.r >= d->heap0 && v.r < d->kbot)
        return k_promote(d, v, num(0.0f));
    if (v.k == K_FUN && v.x && (uint32_t)v.n < d->kbot)
        return k_fnkeep(d, v, num(0.0f));
    if (v.k == K_KARR)
        k_hdr(d, v.r)->fl |= KF_SHARED;
    if (v.k == K_STR && v.r >= d->heap0 && v.r < d->kbot)
        return k_strkeep(d, v);
    return v;
}
DJ_COLD dv k_fnkeep(dj_t *d, dv fn, dv old)         /* (0.2.33, the audit A4) a function made this sample, kept (a song
                                                     * variable, a kept list): its names from around it into the kept heap */
{
    int n = ((darr *)(d->base + (uint32_t)fn.n))->len, cap = n ? n : 1, i, was = d->kept;
    uint32_t bytes = 4u + 8u * (uint32_t)cap + (uint32_t)sizeof(karr), at = k_alloc(d, bytes);
    karr *h;
    (void)old;
    d->kept = (uint8_t)was;                          /* (names kept are not lists kept: the song may still skip, split) */
    if (!at)
        return num(0.0f / 0.0f);
    d->kenv = 1;
    h = (karr *)(d->base + at + bytes - sizeof(karr));
    h->bsz4 = (uint16_t)(bytes / 4u);
    h->ty = KT_ENV;
    h->mark = 0;
    h->fl = 0;
    h->len = (uint16_t)n;
    h->cap = (uint16_t)cap;
    h->n = h->head = h->w0 = h->src = h->fwd = 0;
    h->dflt = 0.0f;
    ((darr *)(d->base + at))->len = (uint16_t)n;
    ((darr *)(d->base + at))->cap = (uint16_t)cap;
    for (i = 0; i < n; i++) {
        dv v = ((darr *)(d->base + (uint32_t)fn.n))->e[i], k = k_keepv(d, v);
        if (k.k == K_NUM && v.k != K_NUM && v.k != K_STR)
            return num(0.0f / 0.0f);
        ((darr *)(d->base + at))->e[i] = k;
    }
    fn.n = (float)at;
    return fn;
}
static karr *k_at(dj_t *d, uint32_t end);
static int k_rebind(dj_t *d, dv from, dv to, int only)   /* (0.2.33) every hold of the list from made to (only: just
                                                     * say where it is held: 2 a song variable or a kept function's names,
                                                     * 1 the stack, 0 nowhere): the song's variables, the values on the
                                                     * stack (a function's own names among them) and in the lists there,
                                                     * the kept functions' names */
{
    int i, j, w = 0;
    uint32_t end;
    for (i = 0; i < d->ng; i++)
        if (d->g[i].k == from.k && d->g[i].r == from.r) {
            w = 2;
            if (!only)
                d->g[i] = to;
        }
    for (end = d->heapend; end > d->kbot && k_at(d, end)->bsz4; end -= (uint32_t)k_at(d, end)->bsz4 * 4u)
        if (k_at(d, end)->ty == KT_ENV) {
            karr *h = k_at(d, end);
            darr *e = (darr *)((uint8_t *)h - 8u * h->cap - 4u);
            for (j = 0; j < e->len; j++)
                if (e->e[j].k == from.k && e->e[j].r == from.r) {
                    w = 2;
                    if (!only)
                        e->e[j] = to;
                }
        }
    for (i = 0; i < d->sp && i < DJ_STACK; i++) {
        dv *v = &d->st[i];
        if (v->k == from.k && v->r == from.r) {
            if (!w)
                w = 1;
            if (!only)
                *v = to;
        } else if (v->k == K_ARR && v->r >= d->heap0 && (v->r < d->kbot || v->r != from.r)) {   /* (a list made this
                                                     * sample, or a function's names: one level in) */
            darr *e = (darr *)(d->base + v->r);
            for (j = 0; j < e->len; j++)
                if (e->e[j].k == from.k && e->e[j].r == from.r) {
                    if (!w)
                        w = 1;
                    if (!only)
                        e->e[j] = to;
                }
        }
    }
    return w;
}
static uint32_t k_sdeep(dj_t *d, uint16_t r, int depth)   /* (a scratch copy of the code's own list r, the lists in it too) */
{
    int n = ((darr *)(d->base + r))->len, i;
    uint32_t at = arr_alloc(d, &d->heap, d->kbot, n);
    if (!at)
        return 0;
    for (i = 0; i < n; i++) {
        dv e = ((darr *)(d->base + r))->e[i];
        if (e.k == K_ARR && e.r < d->heap0 && depth < 4) {
            uint32_t s = k_sdeep(d, e.r, depth + 1);
            if (!s)
                return 0;
            e.r = (uint16_t)s;
        }
        ((darr *)(d->base + at))->e[i] = e;
    }
    return at;
}
DJ_COLD dv k_own(dj_t *d, dv a)                     /* (0.2.33, the audit A2 A7 A8: the code's own list a, about to change:
                                                     * a copy for all that hold it, the lists in it copied too: kept when a
                                                     * song variable holds it, else a scratch one (a function's own list)) */
{
    dv out;
    int kept = k_rebind(d, a, a, 1) == 2;
    out.n = 0.0f;
    out.x = 0;
    if (kept) {
        out.k = K_KARR;
        out.r = k_fromconst(d, a);
    } else {
        out.k = K_ARR;
        out.r = (uint16_t)k_sdeep(d, a.r, 0);
    }
    if (!out.r)
        return num(0.0f / 0.0f);
    k_rebind(d, a, out, 0);
    return out;
}
static int k_find(dj_t *d, uint16_t in, uint16_t want, uint16_t *path, int depth)   /* (the code's own list in holds
                                                     * want: the places down to it; 0 not) */
{
    darr *c = (darr *)(d->base + in);
    int j, k;
    for (j = 0; j < c->len; j++)
        if (c->e[j].k == K_ARR && c->e[j].r < d->heap0) {
            path[depth] = (uint16_t)j;
            if (c->e[j].r == want)
                return depth + 1;
            if (depth < 3 && (k = k_find(d, c->e[j].r, want, path, depth + 1)) > 0)
                return k;
        }
    return 0;
}
static int k_sgrow(dj_t *d, dv *self, int need)    /* (0.2.33, the audit A2: a scratch list with room for need: moved to a
                                                     * bigger place when full, its holders told) */
{
    darr *a = (darr *)(d->base + self->r), *b;
    int cap = a->cap < 4 ? 8 : 2 * a->cap, i, len = a->len;
    uint32_t at;
    dv nv;
    if (need <= a->cap)
        return 1;
    if (need > 4096) {
        d->why = 1;
        return 0;
    }
    if (cap < need)
        cap = need;
    at = arr_alloc(d, &d->heap, d->kbot, cap);
    if (!at)
        return 0;
    a = (darr *)(d->base + self->r);
    b = (darr *)(d->base + at);
    for (i = 0; i < len; i++)
        b->e[i] = a->e[i];
    b->len = (uint16_t)len;
    nv = *self;
    nv.r = (uint16_t)at;
    k_rebind(d, *self, nv, 0);
    *self = nv;
    return 1;
}
DJ_COLD int k_cow(dj_t *d, dv a, int i, dv v)        /* a[i] = v on the code's own list a */
{
    dv o = a;
    int g;
    if (a.r < d->heap0 && !k_rebind(d, a, a, 1)) {   /* (0.2.33, the audit A7: held by none: a list inside a list
                                                     * written in the code (M[1][0] = v): the outer one copied, then its [1]) */
        uint16_t path[4];
        int np = 0, k;
        dv root = num(0.0f);
        for (g = 0; g < d->ng + d->sp && g - d->ng < DJ_STACK && !np; g++) {
            dv e = g < d->ng ? d->g[g] : d->st[g - d->ng];
            if (e.k == K_ARR && e.r < d->heap0 && (np = k_find(d, e.r, a.r, path, 0)) > 0)
                root = e;
        }
        if (np > 0) {
            o = k_own(d, root);
            for (k = 0; k < np && o.k != K_NUM; k++)
                o = o.k == K_KARR ? k_get(d, o, path[k]) : ((darr *)(d->base + o.r))->e[path[k]];
        }
    }
    if (o.k == K_ARR && o.r < d->heap0)
        o = k_own(d, o);
    if (o.k == K_KARR)
        return k_put(d, o.r, i, v);
    if (o.k != K_ARR)
        return 0;
    if (i < 0)
        return 1;
    if (!k_sgrow(d, &o, i + 1))
        return 0;
    {
        darr *s = (darr *)(d->base + o.r);
        while (s->len < i)
            s->e[s->len++] = und();
        s->e[i] = v;
        if (i >= s->len)
            s->len = (uint16_t)(i + 1);
    }
    return 1;
}
DJ_COLD int k_aset(dj_t *d, dv a, int i, dv v)      /* (0.2.33) a[i] = v the RAM code leaves: the code's own list (a copy),
                                                     * a scratch list past its room (it grows, as the browser's), a function's
                                                     * kept names */
{
    if (a.r < d->kbot)
        return k_cow(d, a, i, v);
    {
        dv k = k_keepv(d, v);
        if (k.k == K_NUM && v.k != K_NUM && v.k != K_STR)
            return 0;
        if (i >= 0 && i < ((darr *)(d->base + a.r))->cap)
            ((darr *)(d->base + a.r))->e[i] = k;
    }
    d->kept = 1;                                     /* (a kept function's own name written: the song keeps state, never
                                                     * skipped or split: a funcbeat's c++) */
    return 1;
}
DJ_COLD int k_store(dj_t *d, dv *v, int gi)         /* (0.2.33) a song variable given a list or a function: kept as the
                                                     * browser keeps it */
{
    dv old = d->g[gi];
    if (v->k == K_ARR && v->r >= d->heap0) {        /* (a list made this sample: kept with it; no room: TOO BIG) */
        *v = k_promote(d, *v, old);
        return v->k == K_KARR;
    }
    if (v->k == K_ARR) {                             /* (the code's own list again: its copy, filled again) */
        if (old.k == K_KARR && k_recopy(d, old, *v))
            *v = old;
        return 1;
    }
    if (v->k == K_KARR) {                            /* (the audit A6: now held twice: never refilled in place) */
        if (!(old.k == K_KARR && k_hdr(d, old.r) == k_hdr(d, v->r)))
            k_hdr(d, v->r)->fl |= KF_SHARED;
        return 1;
    }
    if (v->k == K_FUN && v->x && (uint32_t)v->n < d->kbot) {
        *v = k_fnkeep(d, *v, old);
        return v->k == K_FUN;
    }
    if (v->k == K_STR && v->r >= d->heap0 && v->r < d->kbot) {   /* (the audit A18: was read from the scratch heap the
                                                     * next sample, written over) */
        *v = k_strkeep(d, *v);
        return v->k == K_STR;
    }
    return 1;
}
DJ_COLD int k_pair(dj_t *d, dv a, float *l, float *r)   /* (0.2.33, the audit A3: [L, R] held in a song variable) */
{
    int n = k_len(d, a);
    *l = n > 0 ? kt_num(d, k_get(d, a, 0)) : 0.0f / 0.0f;
    *r = n > 1 ? kt_num(d, k_get(d, a, 1)) : *l;
    return 2;
}
DJ_COLD int k_recopy(dj_t *d, dv old, dv a)         /* (1: old, a copy of a, filled from it again; 0: not one) */
{
    karr *h = k_hdr(d, old.r);
    darr *c = (darr *)(d->base + a.r);
    int i;
    if (h->src != a.r)
        return 0;
    if (h->fl & KF_SHARED)
        return k_same(d, old, a.r);                                    /* (0.2.33: a length changed by push is fine (a = [] each sample, then
                                                     * pushes); one held twice is made anew (the audit A6)) */
    h->len = c->len;
    h->n = 0;
    h->w0 = 0;
    h->head = 0;
    for (i = 0; i < c->len; i++)
        if (!k_put(d, old.r, i, ((darr *)(d->base + a.r))->e[i]))
            return 0;
    return 1;
}
/* the cleanup (between samples, when room runs short): the kept lists no song variable reaches are dropped, the rest
 * slid up together, every reference to them made new */
static karr *k_at(dj_t *d, uint32_t end) { return (karr *)(d->base + end - sizeof(karr)); }
static void k_mark(dj_t *d, uint16_t r, int depth);
static void k_markv(dj_t *d, dv e, int depth)
{
    if (e.k == K_KARR)
        k_mark(d, e.r, depth + 1);
    else if (e.k == K_FUN && e.x && (uint32_t)e.n >= d->kbot)
        k_mark(d, (uint16_t)k_envhdr(d, (uint32_t)e.n), depth + 1);
    else if (e.k == K_STR && e.r >= d->kbot)
        k_mark(d, (uint16_t)(e.r + k_strsz(d, e.r)), depth + 1);
}
static dv k_moved(dj_t *d, dv e);
static void k_mark(dj_t *d, uint16_t r, int depth)
{
    karr *h = (karr *)(d->base + r);
    int i;
    while (h->ty == KT_FWD) {
        h->mark = 1;
        h = (karr *)(d->base + h->head);
    }
    if (h->mark || depth > 8)
        return;
    h->mark = 1;
    if (h->ty == KT_F32)
        for (i = 0; i < h->n; i++) {                 /* (0.2.33, the audit A5: the window's values from the ring's first,
                                                     * not places 0 .. n-1: a shifted queue's lists were dropped) */
            k_markv(d, k_rd(h, (h->head + i) % h->cap), depth);
        }
    else if (h->ty == KT_ENV)
        for (i = 0; i < h->len; i++)
            k_markv(d, ((darr *)((uint8_t *)h - 8u * h->cap - 4u))->e[i], depth);
}
static uint16_t k_where(dj_t *d, uint16_t r)        /* (a reference after the cleanup) */
{
    karr *h = (karr *)(d->base + r);
    int k = 0;
    while (h->ty == KT_FWD && k++ < 8)
        h = (karr *)(d->base + h->head);
    return h->fwd;
}
static dv k_moved(dj_t *d, dv e)                     /* (a reference to a kept list / names, after the cleanup) */
{
    if (e.k == K_KARR)
        e.r = k_where(d, e.r);
    else if (e.k == K_FUN && e.x && (uint32_t)e.n >= d->kbot) {
        uint32_t c = ((darr *)(d->base + (uint32_t)e.n))->cap;
        e.n = (float)((uint32_t)k_where(d, (uint16_t)k_envhdr(d, (uint32_t)e.n)) - 8u * c - 4u);
    } else if (e.k == K_STR && e.r >= d->kbot) {
        uint32_t z = k_strsz(d, e.r);
        e.r = (uint16_t)(k_where(d, (uint16_t)(e.r + z)) - z);
    }
    return e;
}
DJ_COLD void k_gc(dj_t *d)
{
    uint32_t end = d->heapend, top = d->heapend;
    int g, i;
    d->kgc = 0;
    if (!d->kept && !d->kenv)
        return;
    for (end = d->heapend; end > d->kbot; end -= (uint32_t)k_at(d, end)->bsz4 * 4u)
        if (!k_at(d, end)->bsz4)
            return;                                  /* (never: a broken block, no cleanup) */
        else
            k_at(d, end)->mark = 0;
    for (g = 0; g < d->ng; g++)
        k_markv(d, d->g[g], -1);
    for (end = d->heapend; end > d->kbot; end -= (uint32_t)k_at(d, end)->bsz4 * 4u) {   /* (where each goes) */
        karr *h = k_at(d, end);
        if (h->mark && h->ty != KT_FWD) {
            h->fwd = (uint16_t)(top - sizeof(karr));
            top -= (uint32_t)h->bsz4 * 4u;
        }
    }
    for (g = 0; g < d->ng; g++)                      /* (the references: the song's variables, inside the lists) */
        d->g[g] = k_moved(d, d->g[g]);
    for (end = d->heapend; end > d->kbot; end -= (uint32_t)k_at(d, end)->bsz4 * 4u) {
        karr *h = k_at(d, end);
        if (h->mark && h->ty == KT_F32)
            for (i = 0; i < h->n; i++) {
                int s = (h->head + i) % h->cap;
                dv e = k_rd(h, s);
                if (e.k == K_KARR || (e.k == K_FUN && e.x) || e.k == K_STR)
                    k_wr(h, s, k_moved(d, e));
            }
        else if (h->mark && h->ty == KT_ENV)
            for (i = 0; i < h->len; i++) {
                dv *e = &((darr *)((uint8_t *)h - 8u * h->cap - 4u))->e[i];
                *e = k_moved(d, *e);
            }
    }
    top = d->heapend;
    end = d->heapend;
    while (end > d->kbot) {                          /* (slid up, the highest first: each moves up or stays) */
        karr *h = k_at(d, end);
        uint32_t sz = (uint32_t)h->bsz4 * 4u, from = end - sz;
        if (h->mark && h->ty != KT_FWD) {
            uint32_t to = top - sz, k;
            if (to != from)
                for (k = sz; k > 0; k--)
                    d->base[to + k - 1] = d->base[from + k - 1];
            k_at(d, top)->mark = 0;
            top = to;
        }
        end = from;
    }
    d->kbot = top;
    d->klive = (uint16_t)((d->heapend - top) / 4u + 1u);   /* (0.2.33, the audit A19: what is really used, for MEM) */
}
