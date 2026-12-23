/* The MATH table: distances, large variants of glyphs and how to build even larger ones. */
#include "sfnt.h"

static int covered(KTable t, size_t at, int g) {
    int fmt = k_t16(t, at), n = k_t16(t, at + 2);
    for (int lo = 0, hi = n - 1; lo <= hi;) {
        int mid = (lo + hi) / 2;
        size_t r = at + 4 + (size_t)mid * (fmt == 1 ? 2 : 6);
        int a = k_t16(t, r), b = fmt == 1 ? a : k_t16(t, r + 2);
        if (g < a) hi = mid - 1;
        else if (g > b) lo = mid + 1;
        else return fmt == 1 ? mid : k_t16(t, r + 4) + g - a;
    }
    return -1;
}

static float units(const KFont *f, int v) { return f->sfnt->units > 0 ? (float)v / (float)f->sfnt->units : 0; }

int k_font_math_const(const KFont *f, KMathConst id, float *v) {
    KTable t = f->sfnt ? f->sfnt->math : (KTable){NULL, 0};
    size_t at = (size_t)k_t16(t, 4);
    if (!at) return 0;
    if (id <= K_MATH_SCRIPT_SCRIPT_SCALE || id == K_MATH_ROOT_RAISE) *v = (float)k_ts16(t, at + (id == K_MATH_ROOT_RAISE ? 212 : (size_t)id * 2)) / 100;
    else if (id <= K_MATH_DISPLAY_OPERATOR) *v = units(f, k_t16(t, at + (size_t)id * 2));
    else *v = units(f, k_ts16(t, at + 8 + ((size_t)id - 4) * 4));
    return 1;
}

float k_font_math_italic(const KFont *f, int glyph) {
    KTable t = f->sfnt ? f->sfnt->math : (KTable){NULL, 0};
    size_t info = (size_t)k_t16(t, 6), at = info ? (size_t)k_t16(t, info) : 0;
    if (!at) return 0;
    at += info;
    int i = covered(t, at + (size_t)k_t16(t, at), glyph);
    return i < 0 || i >= k_t16(t, at + 2) ? 0 : units(f, k_ts16(t, at + 4 + (size_t)i * 4));
}

int k_font_math_accent(const KFont *f, int glyph, float *x) {
    KTable t = f->sfnt ? f->sfnt->math : (KTable){NULL, 0};
    size_t info = (size_t)k_t16(t, 6), at = info ? (size_t)k_t16(t, info + 2) : 0;
    if (!at) return 0;
    at += info;
    int i = covered(t, at + (size_t)k_t16(t, at), glyph);
    if (i < 0 || i >= k_t16(t, at + 2)) return 0;
    *x = units(f, k_ts16(t, at + 4 + (size_t)i * 4));
    return 1;
}

int k_font_math_size(const KFont *f, int glyph, int vertical, float want, KMathPart *out, int cap, float *size) {
    KTable t = f->sfnt ? f->sfnt->math : (KTable){NULL, 0};
    size_t v = (size_t)k_t16(t, 8), cov = v ? (size_t)k_t16(t, v + (vertical ? 2 : 4)) : 0;
    int i = cov ? covered(t, v + cov, glyph) : -1, last = 0;
    if (i < 0 || i >= k_t16(t, v + (vertical ? 6 : 8)) || cap < 1) return 0;
    size_t at = v + (size_t)k_t16(t, v + 10 + (size_t)(i + (vertical ? 0 : k_t16(t, v + 6))) * 2);
    for (int k = 0, n = k_t16(t, at + 2); k < n; k++) {
        last = k_t16(t, at + 4 + (size_t)k * 4);
        *size = units(f, k_t16(t, at + 6 + (size_t)k * 4));
        if (*size >= want) break;
    }
    out[0] = (KMathPart){last ? last : glyph, 0};
    if (last && *size >= want) return 1;
    size_t as = (size_t)k_t16(t, at);
    int parts = as ? k_t16(t, at + as + 4) : 0, extenders = 0;
    if (!parts || parts > 32) return last ? 1 : 0;
    as += at + 6;
    float overlap = units(f, k_t16(t, v)), fixed = 0, more = 0;
    for (int k = 0; k < parts; k++) {
        float full = units(f, k_t16(t, as + (size_t)k * 10 + 6));
        if (k_t16(t, as + (size_t)k * 10 + 8) & 1) more += full - overlap, extenders++;
        else fixed += full - overlap;
    }
    int times = extenders && more > 0 ? (int)K_CLAMP((want - fixed - overlap) / more + 0.999f, 0, (float)cap) : 0, n = 0;
    while (times > 0 && parts - extenders + times * extenders > cap) times--;
    n = parts - extenders + times * extenders;
    if (n < 1 || n > cap) return last ? 1 : 0;
    float whole = fixed + more * (float)times + overlap, pull = n > 1 && whole > want ? (whole - want) / (float)(n - 1) : 0, pos = 0;
    int k = 0, before = 0;
    for (int p = 0; p < parts; p++) {
        size_t r = as + (size_t)p * 10;
        float full = units(f, k_t16(t, r + 6));
        for (int c = k_t16(t, r + 8) & 1 ? times : 1; c > 0; c--) {
            if (k) { /* joints may slide as far as both ends allow */
                float room = units(f, K_MIN(before, k_t16(t, r + 2)));
                pos -= K_CLAMP(overlap + pull, overlap, K_MAX(room, overlap));
            }
            out[k++] = (KMathPart){k_t16(t, r), pos};
            pos += full;
            before = k_t16(t, r + 4);
        }
    }
    *size = pos;
    return k;
}

int k_font_bounds(const KFont *f, int glyph, float box[4]) {
    KPath p = {0};
    int ok = k_font_outline(f, glyph, &p) && k_path_bounds(&p, box);
    k_path_free(&p);
    return ok;
}
