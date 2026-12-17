/* XORBIT: the two pictures (vis.h). Compiled at -O2 (fm1.toml o2). The recipe is the design's (
 * "Colour image"), in single-precision float and integer maths. */
#include "vis.h"
#include "fastmath.h"
#include "e8plus.h"   /* (e8_fp: listening to a formula, as the dice do) */

#define RGB565(r, g, b) ((uint16_t)((((uint32_t)(r) >> 3) << 11) | (((uint32_t)(g) >> 2) << 5) | ((uint32_t)(b) >> 3)))
uint16_t VIS_SOUND_PAL[256];
const char *const VIS_MAP_NAME[VM_N] = {"RAW", "SQUARE", "DROP", "RING", "HYP", "MUL", "XOR", "SWIRL", "HYP2", "MUL2", "RING2", "POLAR"};

static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }

/* the sound picture's colours: ramps from black, 5 stops each (ICE is the first look, still the default; a settings
 * page will pick one: the user's ask) */
const char *const VIS_PAL_NAME[VIS_NPAL] = {"ICE", "AMBER", "CRT", "PINK", "FIRE", "MONO"};
static const float PALS[VIS_NPAL][5][3] = {
    {{0, 0, 0}, {8, 34, 46}, {24, 118, 150}, {120, 222, 255}, {240, 252, 255}},
    {{0, 0, 0}, {40, 16, 0}, {150, 70, 0}, {255, 170, 40}, {255, 240, 200}},
    {{0, 0, 0}, {0, 34, 8}, {10, 120, 40}, {80, 230, 110}, {220, 255, 220}},
    {{0, 0, 0}, {40, 6, 28}, {140, 30, 100}, {236, 96, 176}, {255, 225, 245}},
    {{0, 0, 0}, {60, 0, 0}, {200, 40, 0}, {255, 160, 0}, {255, 255, 200}},
    {{0, 0, 0}, {30, 30, 30}, {100, 100, 100}, {190, 190, 190}, {255, 255, 255}}};
void vis_palette_into(int which, uint16_t *out)
{
    const float(*S)[3] = PALS[which < 0 || which >= VIS_NPAL ? 0 : which];
    int v;
    for (v = 0; v < 256; v++) {
        float x = (float)v / 255.0f, u, w;
        x += 0.35f * x * (1.0f - x);            /* (0.1.42: the low half lifted: thin, quiet parts were near black) */
        u = x * 4.0f;
        int k = (int)u;
        if (k > 3)
            k = 3;
        w = u - (float)k;
        out[v] = RGB565(S[k][0] + (S[k + 1][0] - S[k][0]) * w, S[k][1] + (S[k + 1][1] - S[k][1]) * w,
                        S[k][2] + (S[k + 1][2] - S[k][2]) * w);
    }
}
/* a ramp in the shape of the palettes above, made from one colour (r, g, b at its 3/4 point): black, a dark tint, a mid
 * tint, the colour, near white in its hue (0.1.42: B's picture in each theme, from the theme's B colour) */
void vis_palette_rgb(int r, int g, int b, uint16_t *out)
{
    float S[5][3];
    int v, n;
    for (n = 0; n < 3; n++) {
        float c = (float)(n == 0 ? r : n == 1 ? g : b);
        S[0][n] = 0.0f;
        S[1][n] = c * 0.17f;
        S[2][n] = c * 0.58f;
        S[3][n] = c;
        S[4][n] = c + (255.0f - c) * 0.3f;      /* (0.1.67: was 0.8: hard-edged sounds sit at the top, and B came
                                                 * out near white in every theme) */
    }
    for (v = 0; v < 256; v++) {
        float x = (float)v / 255.0f, u, w;
        x += 0.35f * x * (1.0f - x);            /* (0.1.42: the low half lifted: thin, quiet parts were near black) */
        u = x * 4.0f;
        int k = (int)u;
        if (k > 3)
            k = 3;
        w = u - (float)k;
        out[v] = RGB565(S[k][0] + (S[k + 1][0] - S[k][0]) * w, S[k][1] + (S[k + 1][1] - S[k][1]) * w,
                        S[k][2] + (S[k + 1][2] - S[k][2]) * w);
    }
}
void vis_init(void) { vis_palette_into(0, VIS_SOUND_PAL); }

void vis_range(const uint8_t *tab, uint8_t *lo, uint8_t *hi)
{
    uint32_t i, mn = 255, mx = 0;
    for (i = 0; i < 65536u; i += 3) {
        uint32_t a = (tab[i] + 0x80u) & 255u;
        mn = a < mn ? a : mn;
        mx = a > mx ? a : mx;
    }
    *lo = (uint8_t)mn;
    *hi = (uint8_t)mx;
}
void vis_column(uint8_t *col, const uint8_t *A, const uint8_t *B, int32_t gA, int32_t gB, uint32_t cyc, const uint8_t *rng)
{
    uint32_t y, base = (cyc & 255u) << 8;
    int32_t sa = rng[1] > rng[0] ? rng[1] - rng[0] : 1, sb = rng[3] > rng[2] ? rng[3] - rng[2] : 1;
    for (y = 0; y < VIS_W; y++) {
        uint32_t t = base | ((VIS_W - 1u - y) * 256u / VIS_W);   /* low t at the bottom */
        /* the bytes as the voice reads them (stored v - 0x80), back to the formula's value & 255, stretched */
        int32_t a = (int32_t)((A[t] + 0x80u) & 255u), b = (int32_t)((B[t] + 0x80u) & 255u);
        a = (a - rng[0]) * 255 / sa;
        b = (b - rng[2]) * 255 / sb;
        a = a < 0 ? 0 : a > 255 ? 255 : a;
        b = b < 0 ? 0 : b > 255 ? 255 : b;
        col[y] = (uint8_t)((a * gA + b * gB) >> 15);
    }
}

/* ------------------------------------------------------------------ the maps: pixel (x, y) -> t --- */
static float atan2_(float y, float x)   /* ~0.005 rad: plenty for a picture */
{
    float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, a, s, r;
    if (ax < 1e-6f && ay < 1e-6f)
        return 0.0f;
    a = (ax < ay ? ax : ay) / (ax > ay ? ax : ay);
    s = a * a;
    r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax)
        r = 1.57079637f - r;
    if (x < 0)
        r = 3.14159274f - r;
    if (y < 0)
        r = -r;
    return r;
}
static int32_t map_t(int m, int x, int y)
{
    int32_t a = x - 120, b = y - 120;
    switch (m) {
    case VM_SQUARE: return (a < 0 ? -a : a) > (b < 0 ? -b : b) ? (a < 0 ? -a : a) * 4 : (b < 0 ? -b : b) * 4;
    case VM_DROP: {
        float u = (float)a / 120.0f, v = (float)b / 120.0f;
        return (int32_t)(fm_sqrtf(fm_sqrtf(u * u * u * u + v * v * v * v)) * 1024.0f);
    }
    case VM_RING: return (a * a + b * b) >> 1;
    case VM_HYP: return a * b;
    case VM_MUL: return x * y;
    case VM_XOR: return (x ^ y) << 3;
    case VM_SWIRL: {
        int32_t ang = ((int32_t)(atan2_((float)b, (float)a) / 6.2831853f * 64.0f + 64.0f)) & 63;
        int32_t rad = (int32_t)(fm_sqrtf((float)(a * a + b * b)) / 2.0f);
        return ang << 6 | (rad > 63 ? 63 : rad);
    }
    case VM_HYP2: return (a * b) >> 3;
    case VM_MUL2: return (x * y) >> 3;
    case VM_RING2: return (a * a + b * b) >> 4;
    case VM_POLAR: {
        int32_t ang = ((int32_t)(atan2_((float)b, (float)a) / 6.2831853f * 256.0f + 256.0f)) & 255;
        int32_t rad = (int32_t)(fm_sqrtf((float)(a * a + b * b)) * 2.0f);
        return ang << 8 | (rad > 255 ? 255 : rad);
    }
    default: return y << 8 | x;              /* (1.1: the audit #22 asked to mask x; that broke PRISM's picked look (black boxes): kept) */
    }
}

/* the geometry: fold, turn, zoom, move, then the map */
static int32_t geo_t(const vis_recipe_t *r, int m, int x, int y)
{
    float dx = (float)(x - 120), dy = (float)(y - 120), rx, ry;
    if (r->fold >= 1)
        dx = dx < 0 ? -dx : dx;
    if (r->fold >= 2)
        dy = dy < 0 ? -dy : dy;
    if (r->fold >= 3 && dy > dx) {
        float t = dx;
        dx = dy;
        dy = t;
    }
    rx = (dx * r->rc - dy * r->rs) * r->zoom;
    ry = (dx * r->rs + dy * r->rc) * r->zoom;
    return map_t(m, (int)rx + 120 + r->ox, (int)ry + 120 + r->oy);
}
int32_t vis_map_r(const vis_recipe_t *r, int x, int y) { return geo_t(r, r->map, x, y); }

/* how much shape a map gives this formula: the spread of values, punished when it is grainy */
static float score(const vis_recipe_t *r, const e8_prog_t *p, int m, int *lo, int *sp)
{
    uint8_t *v = (uint8_t *)e8_scratch32;   /* (1.1: the shared scratch; 60 x 60, was its own) */
    int x, y, k = 0, mn = 255, mx = 0, i, h[8] = {0};
    float mad = 0.0f, ent = 0.0f;
    int32_t tv[60];
    for (y = 0; y < 60; y++) {
        for (x = 0; x < 60; x++)
            tv[x] = geo_t(r, m, x * 4, y * 4);
        e8_eval_list(p, tv, v + y * 60, 60);   /* (a row at once: the fast path) */
    }
    for (y = 0; y < 60; y++)
        for (x = 0; x < 60; x++) {
            int q = v[k++];
            if (q < mn)
                mn = q;
            if (q > mx)
                mx = q;
        }
    *lo = mn;
    *sp = mx - mn;
    if (mx - mn < 2) {
        *sp = 1;
        return -1.0f;
    }
    for (i = 0; i < k; i++) {
        h[(v[i] - mn) * 8 / (mx - mn + 1)]++;
        if (i % 60) {
            int d = v[i] - v[i - 1];
            mad += (float)(d < 0 ? -d : d) / (float)(mx - mn);
        }
    }
    mad /= (float)k;
    for (i = 0; i < 8; i++)
        if (h[i]) {
            float q = (float)h[i] / (float)k;
            ent -= q * fm_log2f(q);
        }
    return ent * (1.0f - clampf((mad - 0.1f) * 4.0f, 0.0f, 1.0f));
}

static void hsv(float h, float s, float v, uint16_t *out)
{
    float f, p, q, t, r, g, b;
    int i;
    h = h - (float)(int)h;
    if (h < 0)
        h += 1.0f;
    h *= 6.0f;
    i = (int)h;
    f = h - (float)i;
    p = v * (1 - s);
    q = v * (1 - s * f);
    t = v * (1 - s * (1 - f));
    switch (i) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
    *out = RGB565(r * 255.0f, g * 255.0f, b * 255.0f);
}

#define rv ((uint8_t *)e8_scratch32)   /* (1.1: the shared scratch, e8plus.h; was its own 8 KB) */
/* how the sound behaves: rough (harsh inside a note cycle), evolve (how much the pattern changes from cycle to
 * cycle), the spread of values; and from them the complexity cx and the tier */
typedef struct { float pr, ev, ent, cx; int kinds, tier; } feat_t;
static void features(const e8_prog_t *p, feat_t *o)
{
    static const int LAG[4] = {128, 512, 2048, 3968}, L[12] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2000};
    int i, k, h16[16] = {0}, mad = 0;
    uint8_t seen[256];
    float mean = 0, vr = 0, ac4 = 0, best_ac = 0;
    o->pr = o->ent = 0;
    o->kinds = 0;
    for (i = 0; i < 256; i++)
        seen[i] = 0;
    e8_eval_bytes(p, 0, 2, rv, 8192);
    for (i = 0; i < 8192; i++) {
        mean += rv[i];
        h16[rv[i] >> 4]++;
        if (!seen[rv[i]]) {
            seen[rv[i]] = 1;
            o->kinds++;
        }
        if (i) {
            int d = rv[i] - rv[i - 1];
            mad += d < 0 ? -d : d;
        }
        if (i > 1) {
            int d2 = rv[i] - 2 * rv[i - 1] + rv[i - 2];
            o->pr += (float)(d2 < 0 ? -d2 : d2);
        }
    }
    mean /= 8192.0f;
    o->pr /= 8190.0f * 255.0f;
    for (i = 0; i < 16; i++)
        if (h16[i]) {
            float q = (float)h16[i] / 8192.0f;
            o->ent -= q * fm_log2f(q);
        }
    o->ent /= 4.0f;
    for (i = 0; i < 4096; i++)
        vr += ((float)rv[i] - mean) * ((float)rv[i] - mean);
    for (k = 0; k < 4; k++) {
        float c = 0;
        for (i = 0; i < 4096; i++)
            c += ((float)rv[i] - mean) * ((float)rv[i + LAG[k]] - mean);
        ac4 += vr > 1.0f ? c / vr : 1.0f;
    }
    for (k = 3; k < 12; k++) {   /* noise: nothing repeats from 8 samples up */
        float c = 0, a;
        for (i = 0; i < 4096; i++)
            c += ((float)rv[i] - mean) * ((float)rv[i + L[k]] - mean);
        a = vr > 1.0f ? c / vr : 0.0f;
        if (a > best_ac)
            best_ac = a;
    }
    o->ev = 1.0f - ac4 / 4.0f;
    o->cx = 0.5f * clampf(o->pr * 4.0f, 0, 1) + 0.7f * (o->ev > 0 ? o->ev : 0) + 0.1f * o->ent - (o->kinds <= 4 ? 0.2f : 0.0f);
    o->tier = (best_ac < 0.2f && (float)mad / 8191.0f / 128.0f > 0.3f) ? 4 : o->cx < 0.35f ? 0 : o->cx < 0.6f ? 1 : o->cx < 0.8f ? 2 : 3;
}

/* the geometry from a seed: turn, zoom, place, fold */
static void geometry(vis_recipe_t *r, uint32_t look, int nudge_only)
{
    static const float C16[16] = {1.0f, 0.9239f, 0.7071f, 0.3827f, 0.0f, -0.3827f, -0.7071f, -0.9239f,
                                  -1.0f, -0.9239f, -0.7071f, -0.3827f, 0.0f, 0.3827f, 0.7071f, 0.9239f};
    static const float Z[6] = {0.6f, 0.8f, 1.0f, 1.0f, 1.3f, 1.7f};
    static const int F[6] = {0, 0, 1, 2, 3, 3};
    uint32_t s = look * 2654435761u + 0x9E3779B9u;
    int a = (int)(s >> 4 & 15u);
    r->rc = C16[a];
    r->rs = C16[(a + 12) & 15];
    r->zoom = Z[(s >> 8) % 6u];
    if (nudge_only)                                   /* (a bigger change: turned and zoomed, the rest kept) */
        return;
    r->fold = F[(s >> 12) % 6u];
    r->ox = (int)((s >> 16) % 81u) - 40;
    r->oy = (int)((s >> 24) % 81u) - 40;
}

/* the pattern: every map in the pool its tier allows, scored on this formula; among the ones near the best, the
 * look's seed picks (so sounds of a kind do not all get the same one) */
static void pick_map(vis_recipe_t *r, const feat_t *F, uint32_t look)
{
    static const int POOL[5][8] = {{VM_SQUARE, VM_DROP, VM_RING, VM_XOR, VM_RAW, -1},
                                   {VM_RING, VM_SQUARE, VM_DROP, VM_XOR, VM_MUL, VM_RAW, -1},
                                   {VM_HYP, VM_XOR, VM_MUL, VM_RING, VM_DROP, VM_POLAR, VM_SWIRL, -1},
                                   {VM_SWIRL, VM_HYP2, VM_MUL2, VM_RING2, VM_POLAR, VM_HYP, VM_XOR, -1},
                                   {VM_RAW, VM_XOR, -1}};
    float sc[8], best = -2.0f;
    int lo[8], sp[8], n = 0, k, ok[8], nok = 0, pick;
    for (k = 0; k < 8 && POOL[F->tier][k] >= 0; k++, n++) {
        sc[k] = score(r, &r->prog, POOL[F->tier][k], &lo[k], &sp[k]);
        if (sc[k] > best)
            best = sc[k];
    }
    for (k = 0; k < n; k++)
        if (sc[k] >= best * 0.6f && sc[k] > 0.0f)
            ok[nok++] = k;
    if (!nok) {
        for (k = 0; k < n; k++)
            if (sc[k] == best)
                ok[nok++] = k;
    }
    pick = ok[(look >> 9) % (uint32_t)nok];
    r->map = POOL[F->tier][pick];
    r->lo = lo[pick];
    r->sp = sp[pick];
}

/* the colours: a family the tier allows, picked by the look's seed: one colour or black / white for simple sounds,
 * ramps (blue, cyan, heat), CGA's eight, the hue wheel for the wildest, blends of 1-3 hues from the sound's timbre */
enum { PF_HUE, PF_MONO2, PF_BLUE, PF_CYAN, PF_HEAT, PF_CGA, PF_WHEEL, PF_DUO, PF_SUNSET, PF_MINT, PF_ROSE, PF_RAINBOW,
       PF_ICE, PF_AQUA, PF_NEON, PF_ACID, PF_GOLD, PF_BERRY, PF_ROYAL, PF_FIRE, PF_PHOS, PF_OCEAN, PF_NIGHT, PF_CHIP, PF_QUAD };
/* (0.3.63, the user: presets looked alike, "make shit more unique": 13 own looks, a family each no other uses) */
static const uint8_t PF_OWN[11][5][4] = {
    {{0, 0, 0, 0}, {80, 0, 40, 90}, {160, 40, 160, 220}, {220, 170, 240, 255}, {255, 255, 255, 255}},     /* ICE */
    {{0, 0, 0, 0}, {90, 0, 60, 80}, {170, 0, 200, 190}, {230, 140, 255, 220}, {255, 230, 255, 250}},      /* AQUA */
    {{0, 0, 0, 0}, {70, 40, 0, 60}, {140, 255, 0, 200}, {200, 0, 255, 120}, {255, 230, 255, 230}},        /* NEON */
    {{0, 0, 0, 0}, {80, 30, 60, 0}, {160, 140, 220, 0}, {220, 230, 255, 60}, {255, 255, 255, 200}},       /* ACID */
    {{0, 0, 0, 0}, {80, 70, 40, 0}, {160, 200, 140, 20}, {220, 255, 220, 100}, {255, 255, 250, 220}},     /* GOLD */
    {{0, 0, 0, 0}, {80, 20, 0, 80}, {160, 70, 40, 200}, {220, 170, 110, 255}, {255, 240, 210, 255}},      /* BERRY */
    {{0, 0, 0, 0}, {90, 0, 10, 90}, {170, 20, 60, 220}, {225, 255, 190, 40}, {255, 255, 240, 160}},       /* ROYAL */
    {{0, 0, 0, 0}, {80, 120, 0, 0}, {160, 255, 60, 0}, {220, 255, 170, 20}, {255, 255, 250, 180}},        /* FIRE */
    {{0, 0, 0, 0}, {90, 0, 50, 0}, {170, 20, 200, 40}, {230, 120, 255, 120}, {255, 220, 255, 220}},       /* PHOS */
    {{0, 0, 0, 0}, {80, 0, 40, 70}, {150, 0, 150, 160}, {210, 255, 130, 100}, {255, 255, 220, 200}},      /* OCEAN */
    {{0, 0, 0, 0}, {100, 20, 0, 50}, {190, 60, 20, 120}, {235, 120, 60, 200}, {255, 255, 220, 120}}};     /* NIGHT */
int vis_force_map = -1, vis_force_pal = -1;       /* (0.3.63: a preset's own shape / family; -1 none) */
/* (1.1, the user: too many pictures came out blue and yellow: IMAGE 6-9 are four more families, whatever the tier:
 * SUNSET (purple, magenta, orange, gold), MINT (teal to mint white), ROSE (violet to pink white), RAINBOW (the whole
 * wheel, full colour); the presets that were blue / yellow start on one (app.c LIB_PAL), the rest are as they were) */
static const uint8_t PF_STOPS[3][5][4] = {
    {{0, 0, 0, 0}, {77, 90, 0, 110}, {140, 230, 30, 110}, {204, 255, 130, 20}, {255, 255, 230, 120}},
    {{0, 0, 0, 0}, {90, 0, 70, 70}, {180, 40, 210, 160}, {255, 220, 255, 240}, {255, 220, 255, 240}},
    {{0, 0, 0, 0}, {90, 70, 0, 90}, {180, 230, 40, 170}, {255, 255, 210, 240}, {255, 255, 210, 240}}};
static uint16_t pf_stops(const uint8_t st[5][4], int i)   /* (i 0-255 along the stops: at, r, g, b) */
{
    int k = 0;
    while (k < 3 && i > st[k + 1][0])
        k++;
    {
        int a = st[k][0], b = st[k + 1][0], w = b > a ? (i - a) * 256 / (b - a) : 0;
        if (w < 0)
            w = 0;
        if (w > 256)
            w = 256;
        return RGB565((st[k][1] * (256 - w) + st[k + 1][1] * w) >> 8, (st[k][2] * (256 - w) + st[k + 1][2] * w) >> 8,
                      (st[k][3] * (256 - w) + st[k + 1][3] * w) >> 8);
    }
}
int vis_wide, vis_pure;
static void build_palette(vis_recipe_t *r, const feat_t *F, uint32_t look, int pal_shift)
{
    static const int FAM[5][4] = {{PF_MONO2, PF_BLUE, PF_CYAN, PF_HUE}, {PF_CYAN, PF_BLUE, PF_HEAT, PF_HUE},
                                  {PF_HEAT, PF_HUE, PF_CGA, PF_DUO}, {PF_WHEEL, PF_CGA, PF_HUE, PF_HEAT},
                                  {PF_MONO2, PF_MONO2, PF_BLUE, PF_MONO2}};
    static const uint8_t CGA[8][3] = {{0, 0, 0}, {255, 0, 0}, {0, 255, 0}, {255, 255, 0},
                                      {0, 0, 255}, {255, 0, 255}, {0, 255, 255}, {255, 255, 255}};
    /* (0.2.77, the user: the colour image looked the same for every sound: for a code that is no preset's (typed,
     * RANDOM, a new shape) nearly every family was blue (BLUE, CYAN, HEAT = blue to yellow) and the hue started at
     * blue. Such a code on AUTO now picks from more families by its look, its hue anywhere on the wheel; the presets'
     * shapes keep the old choice, so their pictures stay as picked) */
    static const int WIDE[5][6] = {{PF_HUE, PF_DUO, PF_SUNSET, PF_MINT, PF_ROSE, PF_HUE},
                                   {PF_HUE, PF_DUO, PF_WHEEL, PF_SUNSET, PF_MINT, PF_ROSE},
                                   {PF_HUE, PF_DUO, PF_WHEEL, PF_CGA, PF_SUNSET, PF_ROSE},
                                   {PF_WHEEL, PF_CGA, PF_HUE, PF_DUO, PF_RAINBOW, PF_MINT},
                                   {PF_MONO2, PF_HUE, PF_DUO, PF_ROSE, PF_HUE, PF_SUNSET}};
    int wide = vis_wide && pal_shift == 0;
    int fam = pal_shift >= 6 ? PF_SUNSET + (pal_shift - 6) % 4 :
              wide ? WIDE[F->tier][(look >> 5) % 6u] : FAM[F->tier][((look >> 5) + (uint32_t)pal_shift) % 4u], i;
    if (vis_force_pal >= 0 && pal_shift == 0)
        fam = vis_force_pal;                   /* (0.3.63: the preset's own; IMAGE turned: the user's pick wins) */
    int hues = F->tier <= 1 ? 1 : F->tier == 2 ? 2 : 3;
    float h0 = wide ? (float)((look >> 11) & 1023u) / 1024.0f :
               0.66f - 0.55f * clampf(F->pr * 5.0f, 0, 1) + (float)((int)(look % 7u) - 3) * 0.015f +
               (float)pal_shift * 0.17f,
          dh = 0.08f + 0.18f * (F->ev > 0 ? F->ev : 0);
    for (i = 0; i < 256; i++) {
        float u = (float)i / 255.0f;
        switch (fam) {
        case PF_MONO2: r->pal[i] = i < 128 ? RGB565(60, 60, 60) : RGB565(255, 255, 255); break;
        case PF_BLUE: r->pal[i] = RGB565(0, 0, 255.0f * u); break;
        case PF_CYAN:
            r->pal[i] = u < 0.5f ? RGB565(0, u * 2 * 120, u * 2 * 255) : RGB565(0, 120 + (u - 0.5f) * 2 * 135, 255);
            break;
        case PF_HEAT:
            r->pal[i] = u < 0.5f ? RGB565(0, u * 2 * 90, 90 + u * 2 * 165)
                                 : RGB565((u - 0.5f) * 2 * 255, 90 + (u - 0.5f) * 2 * 165, 255 - (u - 0.5f) * 2 * 200);
            break;
        case PF_CGA: r->pal[i] = RGB565(CGA[i >> 5][0], CGA[i >> 5][1], CGA[i >> 5][2]); break;
        case PF_SUNSET: case PF_MINT: case PF_ROSE: r->pal[i] = pf_stops(PF_STOPS[fam - PF_SUNSET], i); break;
        case PF_ICE: case PF_AQUA: case PF_NEON: case PF_ACID: case PF_GOLD: case PF_BERRY: case PF_ROYAL: case PF_FIRE:
        case PF_PHOS: case PF_OCEAN: case PF_NIGHT: r->pal[i] = pf_stops(PF_OWN[fam - PF_ICE], i); break;
        case PF_CHIP: {                        /* (4 bright chip colours, hard steps, each a little ramp) */
            static const uint8_t CC[4][3] = {{40, 20, 90}, {255, 40, 170}, {0, 220, 255}, {255, 230, 0}};
            int bnd = i >> 6, k = 140 + (i & 63) * 115 / 63;
            r->pal[i] = RGB565(CC[bnd][0] * k / 255, CC[bnd][1] * k / 255, CC[bnd][2] * k / 255);
        } break;
        case PF_QUAD: {                        /* (4 hues, one per voice) */
            static const float QH[4] = {0.0f, 0.22f, 0.55f, 0.8f};
            hsv(QH[i >> 6], 0.85f, 0.25f + 0.75f * (float)(i & 63) / 63.0f, &r->pal[i]);
        } break;
        case PF_RAINBOW: hsv(h0 + u, 1.0f, 0.2f + 0.8f * clampf(u * 4.0f, 0, 1), &r->pal[i]); break;
        case PF_WHEEL: hsv(h0 + u, 0.9f, 0.35f + 0.65f * clampf(u * 3.0f, 0, 1), &r->pal[i]); break;
        case PF_DUO:
            if (u < 0.5f)
                hsv(h0, 0.8f, u * 2.0f, &r->pal[i]);
            else
                hsv(h0 + 0.5f, 0.8f, 0.3f + (u - 0.5f) * 1.4f, &r->pal[i]);
            break;
        default: {
            float q = u * (float)hues, w, ha;
            int j = (int)q;
            if (j > hues - 1)
                j = hues - 1;
            w = q - (float)j;
            ha = h0 + (float)j * dh;
            hsv(ha + dh * w, 0.8f, 0.12f + 0.88f * fm_powf(u > 0 ? u : 1e-6f, 0.8f), &r->pal[i]);
        } break;
        }
    }
}

static void motion(vis_recipe_t *r, const feat_t *F)   /* the colours flow one way through the pattern, always (0.1.55,
                                                        * the user: back and forth looked wrong); simple and steady
                                                        * sounds slowly, evolving ones faster */
{
    r->breathe = 0;
    r->speed16 = (F->tier == 0 || F->ev < 0.55f) ? 6 : (int)(4.0f + 16.0f * clampf((F->ev - 0.5f) * 2.0f, 0, 1));
}

static uint32_t text_hash(const char *f)
{
    uint32_t h = 2166136261u;
    while (*f)
        h = (h ^ (uint8_t)*f++) * 16777619u;
    return h;
}

/* a sound of a few values only (a square wave, t&128): its picture would be two flat colours; the lowest bit of t
 * that changes its value says how wide its bands are, and each band gets shaded by the bits below it (the intro
 * mosaic's depth). 0 = a sound with values enough, or one that changes on every t */
static int shade_bit(const e8_prog_t *p)
{
    uint8_t seen[256];
    int kinds = 0, i, b;
    for (i = 0; i < 256; i++)
        seen[i] = 0;
    for (i = 0; i < 2048; i++) {
        static int32_t tv[256];
        static uint8_t vv[256];
        int v;
        if (!(i & 255)) {                     /* (256 at a time: the fast path) */
            int k;
            for (k = 0; k < 256; k++)
                tv[k] = (int32_t)(((uint32_t)(i + k) * 1021u) & 65535u);
            e8_eval_list(p, tv, vv, 256);
        }
        v = vv[i & 255];
        if (!seen[v]) {
            seen[v] = 1;
            kinds++;
        }
    }
    if (kinds > 4)
        return 0;
    for (b = 0; b < 16; b++)
        for (i = 0; i < 64; i++) {
            int32_t t = (int32_t)(((uint32_t)i * 1031u) & 65535u);
            if ((e8_eval(p, t) & 255) != (e8_eval(p, t ^ (1 << b)) & 255))
                return b;
        }
    return 0;
}

void vis_recipe(vis_recipe_t *r, const char *f, int pal_shift, uint32_t seed, int keep)
{
    e8_prog_t *pr = &e8_tmp[1];                   /* (0.3.21: the shared second program: e8_fp below takes the first) */
    e8_fp_t fp;
    feat_t F;
    float d = 1.0f;
    uint32_t look;
    if (e8_parse(f, pr) >= 0)
        return;
    e8_fp(f, &fp);
    if (keep && r->ok && r->seed == seed && r->pal_shift != pal_shift) {   /* another palette: only the colours */
        int lo, sp;
        r->prog = *pr;
        r->shade_b = shade_bit(pr);
        features(&r->prog, &F);
        build_palette(r, &F, r->look, pal_shift);
        r->pal_shift = pal_shift;
        score(r, &r->prog, r->map, &lo, &sp);
        r->lo = lo;
        r->sp = sp;
        r->change = 1;
        return;
    }
    if (keep && r->ok && r->seed == seed && r->pal_shift == pal_shift)
        d = 0.0f;                              /* (0.3.10, the user: editing felt like flipping through preset pictures:
                                                * the same sound edited keeps its pattern, colours and view; the picture
                                                * is the code at each point, so it morphs with every change. A new
                                                * picture only for a new sound: a load, RANDOM, NEW (a new seed)) */
    r->prog = *pr;
    r->shade_b = shade_bit(pr);
    if (d < 0.12f) {                           /* a small change: the same picture, its shape follows the formula */
        int lo, sp;
        score(r, &r->prog, r->map, &lo, &sp);
        r->lo = lo;
        r->sp = sp;
        r->change = 0;
        return;
    }
    features(&r->prog, &F);
    r->cx = F.cx;
    if (d < 0.35f) {                           /* a bigger change: the same pattern, new colours, turned and zoomed */
        int lo, sp;
        look = r->look ^ (text_hash(f) & 0xFFFFu);
        geometry(r, look, 1);
        build_palette(r, &F, look, pal_shift);
        motion(r, &F);
        score(r, &r->prog, r->map, &lo, &sp);
        r->lo = lo;
        r->sp = sp;
        r->change = 1;
        return;
    }
    /* a whole new sound (or a new one from the library, RANDOM, a save): an entirely new picture, the new reference */
    look = r->ok && r->seed == seed ? seed ^ text_hash(f) * 2654435761u : seed;
    r->seed = seed;
    r->look = look;
    r->pal_shift = pal_shift;
    r->anchor = fp;
    r->tier = F.tier;
    geometry(r, look, 0);
    pick_map(r, &F, look);
    if (vis_force_map >= 0 && vis_force_map < VM_N)
        r->map = vis_force_map;                /* (0.3.63: the preset's own shape) */
    if (vis_pure) {                            /* (0.3.10, the user: PURE CODE: t across and down the screen, as
                                                * dollchan draws it: the shapes are the code's own, no layout) */
        int lo, sp;
        r->map = VM_RAW;
        r->rc = 1.0f;
        r->rs = 0.0f;
        r->zoom = 1.0f;
        r->fold = 0;
        r->ox = r->oy = 0;
        score(r, &r->prog, r->map, &lo, &sp);
        r->lo = lo;
        r->sp = sp;
    }
    build_palette(r, &F, look, pal_shift);
    motion(r, &F);
    r->change = 2;
    r->ok = 1;
}

void vis_image_rows(const vis_recipe_t *r, uint8_t *img, int y0, int n)
{
    int x, y;
    static int32_t tv[VIS_W];                 /* (static: off the main loop's stack) */
    static uint8_t row[VIS_W];
    for (y = y0; y < y0 + n && y < VIS_W; y++) {
        for (x = 0; x < VIS_W; x++)
            tv[x] = geo_t(r, r->map, x, y);
        e8_eval_list(&r->prog, tv, row, VIS_W);   /* (a row at once: the fast path) */
        for (x = 0; x < VIS_W; x++) {
            int32_t t = tv[x];
            int v = row[x];
            v = (v - r->lo) * 255 / r->sp;
            v = v < 0 ? 0 : v > 255 ? 255 : v;
            if (r->shade_b) {                 /* (few values: the place inside its band shades it) */
                uint32_t u = (uint32_t)t, b = (uint32_t)r->shade_b,
                         sh = b <= 8u ? (u & ((1u << b) - 1u)) << (8u - b) : (u >> (b - 8u)) & 255u;
                v = (v >> 1) + (int)(sh >> 1);
            }
            img[y * VIS_W + x] = (uint8_t)v;
        }
    }
}

void vis_image_third(const vis_recipe_t *r, uint8_t *img, int y0, int n)   /* (0.1.83: the A / B dissolve's second
                                                                           * picture, every 3rd pixel of every 3rd row) */
{
    int x, y, h = VIS_W / 3;
    static int32_t tv[VIS_W / 3];
    static uint8_t row[VIS_W / 3];
    for (y = y0; y < y0 + n && y < h; y++) {
        for (x = 0; x < h; x++)
            tv[x] = geo_t(r, r->map, x * 3 + 1, y * 3 + 1);
        e8_eval_list(&r->prog, tv, row, h);
        for (x = 0; x < h; x++) {
            int32_t t = tv[x];
            int v = row[x];
            v = (v - r->lo) * 255 / r->sp;
            v = v < 0 ? 0 : v > 255 ? 255 : v;
            if (r->shade_b) {
                uint32_t u = (uint32_t)t, b = (uint32_t)r->shade_b,
                         sh = b <= 8u ? (u & ((1u << b) - 1u)) << (8u - b) : (u >> (b - 8u)) & 255u;
                v = (v >> 1) + (int)(sh >> 1);
            }
            img[y * h + x] = (uint8_t)v;
        }
    }
}

int vis_phase(const vis_recipe_t *r, uint32_t cyc)
{
    if (r->breathe) {   /* a slow breath, tied to the rhythm: one in ~1024 note cycles (~4 s at C4) */
        float s = fm_sinf((float)(cyc & 1023u) * (6.2831853f / 1024.0f));
        return (int)((float)r->speed16 * s);
    }
    return (int)((cyc * (uint32_t)r->speed16) >> 4);   /* flow */
}
