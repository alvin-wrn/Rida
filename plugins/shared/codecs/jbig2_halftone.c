/* Halftones: a grid of patterns chosen by a gray-scale picture. */
#include "jbig2.h"

PatternDict *jb_pattern_dict(Jb *j, const u8 *d, size_t n) {
    if (n < 7) return NULL;
    int mmr = d[0] & 1, template = d[0] >> 1 & 3, w = d[1], h = d[2];
    u32 last = k_be32(d + 3);
    if (!w || !h || last > 1 << 20) return NULL;
    d += 7, n -= 7;
    int count = (int)last + 1;
    /* All the patterns side by side, coded as one picture. */
    Bm *all;
    if (mmr) {
        if (!(all = bm_new(j, (i64)count * w, h))) return NULL;
        codec_mmr_region(d, n, all->w, all->h, all->d, (size_t)all->stride);
    } else {
        signed char at[8] = {(signed char)-w, 0, -3, -1, 2, -2, -2, -2};
        MqCtx *cx = jb_alloc(j, GENERIC_CONTEXTS);
        Mq m;
        if (!cx) return NULL;
        mq_init(&m, d, n);
        if (!(all = jb_generic(j, &m, cx, (i64)count * w, h, template, 0, at, NULL))) return NULL;
    }
    PatternDict *p = jb_alloc(j, sizeof(*p));
    if (!p || !(p->pat = jb_alloc(j, (size_t)count * sizeof(*p->pat)))) return NULL;
    for (int i = 0; i < count; i++) {
        if (!(p->pat[i] = bm_new(j, w, h))) return NULL;
        bm_compose(p->pat[i], all, -(i64)i * w, 0, OP_REPLACE);
    }
    p->n = count;
    return p;
}

Bm *jb_halftone_region(Jb *j, const u8 *d, size_t n, i64 w, i64 h, const PatternDict *p) {
    if (n < 21 || !p->n) return NULL;
    int flags = d[0], mmr = flags & 1, template = flags >> 1 & 3, use_skip = flags >> 3 & 1, op = flags >> 4 & 7;
    i64 gw = k_be32(d + 1), gh = k_be32(d + 5), gx = (i32)k_be32(d + 9), gy = (i32)k_be32(d + 13);
    i64 rx = k_be16(d + 17), ry = k_be16(d + 19);
    d += 21, n -= 21;
    Bm *out = bm_new(j, w, h);
    if (!out || gw > 1 << 20 || gh > 1 << 20 || gw * gh > 1 << 26) return NULL;
    if (flags >> 7) bm_fill(out, 1);
    int pw = p->pat[0]->w, ph = p->pat[0]->h, planes = jb_log2_ceil((u32)p->n);
    if (planes < 1 && p->n == 1) planes = 0;
#define GRID_X(m, c) ((gx + (m) * ry + (c) * rx) >> 8)
#define GRID_Y(m, c) ((gy + (m) * rx - (c) * ry) >> 8)
    Bm *skip = NULL;
    if (use_skip) { /* cells that fall outside are not even coded */
        if (!(skip = bm_new(j, gw, gh))) return NULL;
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++) {
                i64 px = GRID_X((i64)y, (i64)x), py = GRID_Y((i64)y, (i64)x);
                if (px + pw <= 0 || px >= w || py + ph <= 0 || py >= h)
                    skip->d[(size_t)y * (size_t)skip->stride + (size_t)(x >> 3)] |= (u8)(0x80 >> (x & 7));
            }
    }
    u32 *gray = jb_alloc(j, (size_t)(gw * gh + 1) * sizeof(u32));
    MqCtx *cx = jb_alloc(j, GENERIC_CONTEXTS);
    if (!gray || !cx) return NULL;
    signed char at[8] = {template <= 1 ? 3 : 2, -1, -3, -1, 2, -2, -2, -2};
    Mq m;
    if (!mmr) mq_init(&m, d, n);
    Bm *above = NULL;
    for (int k = planes - 1; k >= 0; k--) { /* Gray coded bit planes, the high ones first */
        Bm *b;
        if (mmr) {
            if (!(b = bm_new(j, gw, gh))) return NULL;
            size_t used = codec_mmr_region(d, n, b->w, b->h, b->d, (size_t)b->stride);
            d += used, n -= used;
        } else if (!(b = jb_generic(j, &m, cx, gw, gh, template, 0, at, skip))) return NULL;
        if (above) bm_compose(b, above, 0, 0, OP_XOR);
        for (int y = 0; y < b->h; y++)
            for (int x = 0; x < b->w; x++) gray[(size_t)y * (size_t)b->w + (size_t)x] |= (u32)bm_get(b, x, y) << k;
        above = b;
    }
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            u32 g = gray[(size_t)y * (size_t)gw + (size_t)x];
            bm_compose(out, p->pat[K_MIN(g, (u32)p->n - 1)], GRID_X((i64)y, (i64)x), GRID_Y((i64)y, (i64)x), op);
        }
    return out;
}
