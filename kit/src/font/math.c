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

/* ---- letters ---- */

u32 k_math_letter(u32 cp, int variant) {
    /* those that had their place before the rest came */
    static const struct { u8 variant, letter; u16 cp; } old[] = {
        {2, 'h', 0x210E}, {5, 'B', 0x212C}, {5, 'E', 0x2130}, {5, 'F', 0x2131}, {5, 'H', 0x210B}, {5, 'I', 0x2110}, {5, 'L', 0x2112}, {5, 'M', 0x2133},
        {5, 'R', 0x211B}, {5, 'e', 0x212F}, {5, 'g', 0x210A}, {5, 'o', 0x2134}, {7, 'C', 0x212D}, {7, 'H', 0x210C}, {7, 'I', 0x2111}, {7, 'R', 0x211C},
        {7, 'Z', 0x2128}, {4, 'C', 0x2102}, {4, 'H', 0x210D}, {4, 'N', 0x2115}, {4, 'P', 0x2119}, {4, 'Q', 0x211A}, {4, 'R', 0x211D}, {4, 'Z', 0x2124}};
    static const u16 latin[] = {0, 0x000, 0x034, 0x068, 0x138, 0x09C, 0x0D0, 0x104, 0x16C, 0x1A0, 0x1D4, 0x208, 0x23C, 0x270};
    static const u16 greek[] = {0, 0x2A8, 0x2E2, 0x31C, 0, 0, 0, 0, 0, 0, 0x356, 0, 0x390, 0};
    static const u16 digits[] = {0, 0x3CE, 0, 0, 0x3D8, 0, 0, 0, 0, 0x3E2, 0x3EC, 0, 0, 0x3F6};
    static const u16 tail[] = {0x2202, 0x3F5, 0x3D1, 0x3F0, 0x3D5, 0x3F1, 0x3D6};
    if (variant <= 0 || variant >= K_COUNT(latin)) return cp;
    for (int i = 0; i < K_COUNT(old); i++)
        if (old[i].variant == variant && old[i].letter == cp) return old[i].cp;
    if (cp >= 'A' && cp <= 'Z') return 0x1D400u + latin[variant] + cp - 'A';
    if (cp >= 'a' && cp <= 'z') return 0x1D400u + latin[variant] + 26 + cp - 'a';
    if (cp >= '0' && cp <= '9') return digits[variant] ? 0x1D400u + digits[variant] + cp - '0' : cp;
    if (!greek[variant]) return cp;
    if (cp >= 0x391 && cp <= 0x3A9) return 0x1D400u + greek[variant] + cp - 0x391;
    if (cp == 0x2207) return 0x1D400u + greek[variant] + 25;
    if (cp >= 0x3B1 && cp <= 0x3C9) return 0x1D400u + greek[variant] + 26 + cp - 0x3B1;
    for (int i = 0; i < K_COUNT(tail); i++)
        if (tail[i] == cp) return 0x1D400u + greek[variant] + 51 + (u32)i;
    return cp;
}
