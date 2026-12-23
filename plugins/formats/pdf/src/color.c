/* Colour spaces (ISO 32000-1, 8.6), converted straight to sRGB. */
#include "color.h"

#include <math.h>

typedef struct Loaded {
    KArena arena;
    const ColorSpace *cs;
} Loaded;

static const ColorSpace gray = {CS_GRAY, 1, NULL, NULL, 0, NULL, 0, {0, 0, 0}, {0, 0, 0, 0}};
static const ColorSpace rgb = {CS_RGB, 3, NULL, NULL, 0, NULL, 0, {0, 0, 0}, {0, 0, 0, 0}};
static const ColorSpace cmyk = {CS_CMYK, 4, NULL, NULL, 0, NULL, 0, {0, 0, 0}, {0, 0, 0, 0}};
static const ColorSpace pattern = {CS_PATTERN, 0, NULL, NULL, 0, NULL, 0, {0, 0, 0}, {0, 0, 0, 0}};

const ColorSpace *cs_device(int n) { return n == 1 ? &gray : n == 4 ? &cmyk : &rgb; }
const ColorSpace *cs_pattern(void) { return &pattern; }

static const ColorSpace *by_name(const char *s) {
    static const struct { const char *name; const ColorSpace *cs; } names[] = {
        {"DeviceGray", &gray}, {"G", &gray}, {"CalGray", &gray}, {"DeviceRGB", &rgb}, {"RGB", &rgb}, {"CalRGB", &rgb},
        {"DeviceCMYK", &cmyk}, {"CMYK", &cmyk}, {"CalCMYK", &cmyk}, {"Pattern", &pattern}};
    for (int i = 0; i < K_COUNT(names); i++)
        if (!strcmp(names[i].name, s)) return names[i].cs;
    return NULL;
}

static const ColorSpace *load(Doc *d, KArena *a, const Obj *res, const Obj *o, int depth) {
    if (depth > 8) return &gray;
    if (o->type == O_NAME) {
        const ColorSpace *cs = by_name(o->u.s);
        if (cs) return cs;
        const Obj *def = get(d, get(d, res, "ColorSpace"), o->u.s);
        return def->type == O_NULL || def == o ? &gray : load(d, a, res, def, depth + 1);
    }
    if (o->type != O_ARRAY || !o->n) return &gray;
    const char *family = obj_name(at(d, o, 0));
    const Obj *p1 = at(d, o, 1);
    if (!strcmp(family, "ICCBased")) {
        int n = (int)get_int(d, p1, "N", 0);
        const Obj *alt = get(d, p1, "Alternate");
        if (alt->type == O_ARRAY && obj_is_name(at(d, alt, 0), "Lab")) return load(d, a, res, alt, depth + 1);
        if (n == 1 || n == 3 || n == 4) return cs_device(n);
        return alt->type == O_NULL ? &rgb : load(d, a, res, alt, depth + 1);
    }
    ColorSpace *cs = k_arena_alloc(a, sizeof(*cs));
    if (!strcmp(family, "Lab")) {
        cs->kind = CS_LAB;
        cs->n = 3;
        if (get_floats(d, get(d, p1, "WhitePoint"), cs->white, 3) < 3 || cs->white[0] <= 0 || cs->white[2] <= 0) {
            cs->white[0] = 0.9642f;
            cs->white[1] = 1;
            cs->white[2] = 0.8249f;
        }
        if (get_floats(d, get(d, p1, "Range"), cs->range, 4) < 4) {
            cs->range[0] = cs->range[2] = -100;
            cs->range[1] = cs->range[3] = 100;
        }
        return cs;
    }
    if (!strcmp(family, "Indexed") || !strcmp(family, "I")) {
        cs->kind = CS_INDEXED;
        cs->n = 1;
        cs->base = load(d, a, res, p1, depth + 1);
        if (cs->base->kind == CS_INDEXED || cs->base->kind == CS_PATTERN) return &gray;
        cs->entries = (int)K_CLAMP(obj_int(at(d, o, 2), 255), 0, 255) + 1;
        size_t need = (size_t)cs->entries * (size_t)cs->base->n;
        u8 *t = k_arena_alloc(a, need);
        const Obj *table = at(d, o, 3);
        if (table->type == O_STRING) {
            memcpy(t, table->u.s, K_MIN(need, (size_t)table->n));
        } else if (table->type == O_STREAM) {
            KBuf b = {0};
            stream_decode(d, table, &b, 1 << 20, NULL, NULL);
            if (b.len) memcpy(t, b.data, K_MIN(need, b.len));
            k_buf_free(&b);
        }
        cs->table = t;
        return cs;
    }
    if (!strcmp(family, "Separation") || !strcmp(family, "DeviceN")) {
        cs->kind = CS_TINT;
        cs->n = p1->type == O_ARRAY ? (int)K_CLAMP(p1->n, 1u, (u32)MAX_COMPS) : 1;
        cs->none = obj_is_name(p1, "None");
        cs->base = load(d, a, res, at(d, o, 2), depth + 1);
        cs->tint = func_load(d, a, at(d, o, 3));
        if (cs->base->kind == CS_PATTERN || cs->base->kind == CS_INDEXED) cs->base = &gray;
        if (cs->tint && (func_inputs(cs->tint) != cs->n || func_outputs(cs->tint) < cs->base->n)) cs->tint = NULL;
        return cs;
    }
    if (!strcmp(family, "Pattern")) {
        cs->kind = CS_PATTERN;
        cs->base = o->n > 1 ? load(d, a, res, p1, depth + 1) : NULL;
        if (cs->base && cs->base->kind == CS_PATTERN) cs->base = NULL;
        cs->n = cs->base ? cs->base->n : 0;
        return cs;
    }
    const ColorSpace *simple = by_name(family); /* [/DeviceRGB], [/CalGray <<...>>] */
    return simple ? simple : &gray;
}

const ColorSpace *cs_load(Doc *d, KArena *a, const Obj *res, const Obj *o) { return load(d, a, res, o, 0); }

static void *cache_load(Doc *d, const Obj *key, int variant, void *ctx, size_t *size) {
    (void)variant;
    Loaded *l = k_alloc(sizeof(*l));
    l->cs = load(d, &l->arena, ctx, key, 0);
    *size = sizeof(*l) + l->arena.total;
    return l;
}

static void cache_drop(void *p) {
    Loaded *l = p;
    k_arena_free(&l->arena);
    k_free(l);
}

const ColorSpace *cs_get(Doc *d, const Obj *res, const Obj *o, CacheItem **item) {
    static const CacheOps ops = {cache_load, cache_drop};
    *item = NULL;
    for (int i = 0; o->type == O_NAME && i < 8; i++) {
        const ColorSpace *cs = by_name(o->u.s);
        if (cs) return cs;
        o = get(d, get(d, res, "ColorSpace"), o->u.s);
    }
    if (o->type != O_ARRAY) return &gray;
    return ((Loaded *)cache_get(d, C_COLORSPACE, o, 0, &ops, (void *)(uintptr_t)res, item))->cs;
}

void cs_default_color(const ColorSpace *cs, float *c) {
    for (int i = 0; i < MAX_COMPS; i++) c[i] = cs->kind == CS_TINT ? 1.0f : 0.0f;
    if (cs->kind == CS_CMYK) c[3] = 1;
    if (cs->kind == CS_PATTERN && cs->base) cs_default_color(cs->base, c);
}

void cs_range(const ColorSpace *cs, int i, int bpc, float r[2]) {
    r[0] = 0;
    r[1] = 1;
    if (cs->kind == CS_INDEXED) {
        r[1] = (float)((1 << bpc) - 1);
    } else if (cs->kind == CS_LAB) {
        r[0] = i ? cs->range[i * 2 - 2] : 0;
        r[1] = i ? cs->range[i * 2 - 1] : 100;
    }
}

static u32 byte(float v) { return v > 0 ? v < 1 ? (u32)(v * 255 + 0.5f) : 255 : 0; }

static u32 lerp8(u32 a, u32 b, u32 t) { return a * (256 - t) + b * t; }

/* Mixes the measured colours of the eight solid overprints of a typical offset
 * press, weighted by ink coverage (the Neugebauer model). Black is applied as a
 * plain darkening so that black text stays black, with some dot gain. */
u32 cmyk_rgb(u32 c, u32 m, u32 y, u32 k) {
    static const u8 inks[8][3] = {{255, 255, 255}, {0, 174, 239}, {236, 0, 140}, {46, 49, 146},
                                  {255, 242, 0},   {0, 166, 81},  {237, 28, 36}, {54, 53, 52}};
    u32 light = 255 - k, r = 0;
    light = light * (255 * 100 + 30 * k) / (255 * 100);
    if (!(c | m | y)) return 0xFF000000u | light * 0x010101u;
    c += c >> 7, m += m >> 7, y += y >> 7; /* 0..256 */
    for (int i = 0; i < 3; i++) {
        u32 a = lerp8(inks[0][i], inks[1][i], c), b = lerp8(inks[2][i], inks[3][i], c);
        u32 e = lerp8(inks[4][i], inks[5][i], c), f = lerp8(inks[6][i], inks[7][i], c);
        u32 v = (lerp8(a, b, m) >> 8) * (256 - y) + (lerp8(e, f, m) >> 8) * y;
        r = r << 8 | ((v >> 16) * light + 127) / 255;
    }
    return 0xFF000000u | r;
}

static u32 lab_rgb(const ColorSpace *cs, const float *c) {
    float a = K_CLAMP(c[1], cs->range[0], cs->range[1]), b = K_CLAMP(c[2], cs->range[2], cs->range[3]);
    float fy = (K_CLAMP(c[0], 0.0f, 100.0f) + 16) / 116, v[3] = {fy + a / 500, fy, fy - b / 200};
    /* relative to the white point, then to the D50 white the matrix expects */
    static const float d50[3] = {0.9642f, 1, 0.8249f};
    for (int i = 0; i < 3; i++) v[i] = d50[i] * (v[i] > 6.0f / 29 ? v[i] * v[i] * v[i] : (v[i] - 4.0f / 29) * 108 / 841);
    float l[3] = {3.1339f * v[0] - 1.6169f * v[1] - 0.4906f * v[2], -0.9788f * v[0] + 1.9161f * v[1] + 0.0335f * v[2],
                  0.0719f * v[0] - 0.2290f * v[1] + 1.4052f * v[2]};
    u32 out = 0xFF;
    for (int i = 0; i < 3; i++) {
        float s = l[i] <= 0.0031308f ? 12.92f * l[i] : 1.055f * powf(l[i], 1 / 2.4f) - 0.055f;
        out = out << 8 | byte(s);
    }
    return out;
}

u32 cs_rgb(const ColorSpace *cs, const float *c) {
    float t[MAX_COMPS];
    switch (cs->kind) {
    case CS_GRAY: return 0xFF000000u | byte(c[0]) * 0x010101u;
    case CS_RGB: return 0xFF000000u | byte(c[0]) << 16 | byte(c[1]) << 8 | byte(c[2]);
    case CS_CMYK: return cmyk_rgb(byte(c[0]), byte(c[1]), byte(c[2]), byte(c[3]));
    case CS_LAB: return lab_rgb(cs, c);
    case CS_INDEXED: {
        int i = c[0] > 0 ? (int)K_MIN(c[0] + 0.5f, 255.0f) : 0, n = cs->base->n;
        const u8 *e = cs->table + K_MIN(i, cs->entries - 1) * n;
        for (int k = 0; k < n; k++) {
            float r[2];
            cs_range(cs->base, k, 8, r);
            t[k] = r[0] + (float)e[k] / 255 * (r[1] - r[0]);
        }
        return cs_rgb(cs->base, t);
    }
    case CS_TINT:
        if (!cs->tint) return 0xFF000000u | byte(1 - c[0]) * 0x010101u;
        func_eval(cs->tint, c, t);
        return cs_rgb(cs->base, t);
    case CS_PATTERN: return cs->base ? cs_rgb(cs->base, c) : 0xFF000000u;
    }
    return 0xFF000000u;
}
