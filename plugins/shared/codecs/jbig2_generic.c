/* Generic regions and their refinement: pictures coded pixel by pixel, each
 * predicted from its neighbours. */
#include "jbig2.h"

/* The context is a sliding window: a bit field for each row, all moving left
 * together. Adaptive pixels sit at their nominal place inside the window
 * unless the file moves them, which costs a lookup each. */
typedef struct Template {
    u32 keep;       /* bits that survive the shift */
    int s1, ahead1; /* row above: bit where pixels enter, how far ahead of x */
    int s2, ahead2; /* two rows above */
    int nat, at_bit[4];
    signed char nominal[8];
    u32 typical; /* context of the "same as the row above" flag */
} Template;

static const Template templates[4] = {
    {0xF7EE, 4, 3, 11, 2, 4, {4, 10, 11, 15}, {3, -1, -3, -1, 2, -2, -2, -2}, 0x9B25},
    {0x1DF6, 3, 3, 9, 2, 1, {3, 0, 0, 0}, {3, -1, 0, 0, 0, 0, 0, 0}, 0x0795},
    {0x037A, 2, 2, 7, 1, 1, {2, 0, 0, 0}, {2, -1, 0, 0, 0, 0, 0, 0}, 0x00E5},
    {0x03EE, 4, 2, 0, 0, 1, {4, 0, 0, 0}, {2, -1, 0, 0, 0, 0, 0, 0}, 0x0195},
};

#define PAD 8

Bm *jb_generic(Jb *j, Mq *m, MqCtx *cx, i64 w64, i64 h64, int template, int tpgd, const signed char *at, const Bm *skip) {
    const Template *t = &templates[template & 3];
    Bm *b = bm_new(j, w64, h64);
    if (!b) return NULL;
    int w = b->w, moved[4], nmoved = 0, same = 0;
    u32 fixed = ~0u;
    for (int i = 0; i < t->nat; i++)
        if (at[i * 2] != t->nominal[i * 2] || at[i * 2 + 1] != t->nominal[i * 2 + 1]) {
            moved[nmoved++] = i;
            fixed &= ~(1u << t->at_bit[i]);
        }
    size_t pitch = (size_t)w + PAD * 2;
    u8 *work = k_alloc(pitch * 4);
    u8 *cur = work + PAD, *up1 = cur + pitch, *up2 = up1 + pitch, *none = up2 + pitch;
    for (int y = 0; y < b->h && !mq_eof(m); y++) {
        if (tpgd) same ^= mq_decode(m, &cx[t->typical]);
        if (same) {
            memcpy(cur, up1, (size_t)w);
        } else {
            /* q1 and q2 point at the pixels that enter the window next;
             * template 3 looks at one row only. */
            const u8 *q1 = up1 + 1 + t->ahead1, *q2 = (template == 3 ? none : up2) + 1 + t->ahead2;
            u32 c = 0;
            for (int x = -4; x < 0; x++) c = (c << 1 & t->keep) | (u32)q1[x] << t->s1 | (u32)q2[x] << t->s2;
            for (int x = 0; x < w; x++) {
                int bit = 0;
                if (!skip || !bm_get(skip, x, y)) {
                    u32 k = c;
                    if (nmoved) {
                        k &= fixed;
                        for (int i = 0; i < nmoved; i++) {
                            int ax = x + at[moved[i] * 2], ay = at[moved[i] * 2 + 1];
                            int v = ay ? bm_get(b, ax, y + ay) : ax >= 0 && ax < x ? cur[ax] : 0;
                            k |= (u32)v << t->at_bit[moved[i]];
                        }
                    }
                    bit = mq_decode(m, &cx[k]);
                }
                cur[x] = (u8)bit;
                c = (c << 1 & t->keep) | (u32)bit | (u32)q1[x] << t->s1 | (u32)q2[x] << t->s2;
            }
        }
        bm_pack(b, y, cur);
        u8 *r = up2;
        up2 = up1, up1 = cur, cur = r;
    }
    k_free(work);
    return b;
}

Bm *jb_refine(Jb *j, Mq *m, MqCtx *cx, i64 w64, i64 h64, int template, const Bm *ref, i64 dx64, i64 dy64, int tpgr,
              const signed char *at) {
    Bm *b = bm_new(j, w64, h64);
    if (!b) return NULL;
    int w = b->w, same = 0;
    /* Beyond this nothing of the reference is in sight anyway. */
    int dx = (int)K_CLAMP(dx64, -(1 << 25), 1 << 25), dy = (int)K_CLAMP(dy64, -(1 << 25), 1 << 25);
    size_t pitch = (size_t)w + PAD * 2;
    u8 *work = k_alloc(pitch * 5);
    u8 *cur = work + PAD, *up = cur + pitch, *r0 = up + pitch, *r1 = r0 + pitch, *r2 = r1 + pitch;
    bm_unpack(ref, -dx - PAD, -dy - 1, (int)pitch, r0 - PAD);
    bm_unpack(ref, -dx - PAD, -dy, (int)pitch, r1 - PAD);
    for (int y = 0; y < b->h && !mq_eof(m); y++) {
        bm_unpack(ref, -dx - PAD, y - dy + 1, (int)pitch, r2 - PAD);
        if (tpgr) same ^= mq_decode(m, &cx[template ? 0x80 : 0x100]);
        for (int x = 0; x < w; x++) {
            if (same) { /* flat surroundings predict the pixel */
                int sum = r0[x - 1] + r0[x] + r0[x + 1] + r1[x - 1] + r1[x] + r1[x + 1] + r2[x - 1] + r2[x] + r2[x + 1];
                if (sum == 0 || sum == 9) {
                    cur[x] = sum != 0;
                    continue;
                }
            }
            u32 c = (x ? cur[x - 1] : 0u) | (u32)up[x + 1] << 1 | (u32)up[x] << 2;
            if (template) {
                c |= (u32)up[x - 1] << 3 | (u32)r2[x + 1] << 4 | (u32)r2[x] << 5 | (u32)r1[x + 1] << 6 | (u32)r1[x] << 7 |
                     (u32)r1[x - 1] << 8 | (u32)r0[x] << 9;
            } else {
                int ax = x + at[0], ay = at[1];
                int v = ay ? bm_get(b, ax, y + ay) : ax >= 0 && ax < x ? cur[ax] : 0;
                c |= (u32)v << 3 | (u32)r2[x + 1] << 4 | (u32)r2[x] << 5 | (u32)r2[x - 1] << 6 | (u32)r1[x + 1] << 7 |
                     (u32)r1[x] << 8 | (u32)r1[x - 1] << 9 | (u32)r0[x + 1] << 10 | (u32)r0[x] << 11 |
                     (u32)bm_get(ref, x - dx + at[2], y - dy + at[3]) << 12;
            }
            cur[x] = (u8)mq_decode(m, &cx[c]);
        }
        bm_pack(b, y, cur);
        u8 *t = up;
        up = cur, cur = t;
        t = r0, r0 = r1, r1 = r2, r2 = t;
    }
    k_free(work);
    return b;
}
