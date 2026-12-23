/* The filter that hides the seams between blocks (RFC 6386, section 15). It
 * runs over the finished frame, macroblock by macroblock. */
#include "vp8.h"

#include <stdlib.h>

static u8 clip(int v) { return (u8)K_CLAMP(v, 0, 255); }
static int s8(int v) { return K_CLAMP(v, -128, 127); }

/* `p` is the first pixel after the edge and `s` the step across it. */
static void two(u8 *p, int s, int outer) { /* changes one pixel on each side */
    int a = s8((outer ? s8(p[-2 * s] - p[s]) : 0) + 3 * (p[0] - p[-s]));
    p[-s] = clip(p[-s] + (s8(a + 3) >> 3));
    p[0] = clip(p[0] - (s8(a + 4) >> 3));
}

static void simple_edge(u8 *p, int across, int along, int n, int limit) {
    for (; n--; p += along)
        if (4 * abs(p[-across] - p[0]) + abs(p[-2 * across] - p[across]) <= 2 * limit + 1) two(p, across, 1);
}

/* `big`: an edge between macroblocks, which changes three pixels on each side. */
static void edge(u8 *p, int s, int along, int n, int limit, const KVp8Filter *f, int big) {
    int inner = f->inner_limit;
    for (; n--; p += along) {
        int p3 = p[-4 * s], p2 = p[-3 * s], p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s], q2 = p[2 * s], q3 = p[3 * s];
        if (4 * abs(p0 - q0) + abs(p1 - q1) > 2 * limit + 1 || abs(p3 - p2) > inner || abs(p2 - p1) > inner || abs(p1 - p0) > inner ||
            abs(q3 - q2) > inner || abs(q2 - q1) > inner || abs(q1 - q0) > inner)
            continue;
        if (abs(p1 - p0) > f->hev || abs(q1 - q0) > f->hev) {
            two(p, s, 1);
        } else if (big) {
            int a = s8(3 * (q0 - p0) + s8(p1 - q1)), a1 = (27 * a + 63) >> 7, a2 = (18 * a + 63) >> 7, a3 = (9 * a + 63) >> 7;
            p[-3 * s] = clip(p2 + a3);
            p[-2 * s] = clip(p1 + a2);
            p[-s] = clip(p0 + a1);
            p[0] = clip(q0 - a1);
            p[s] = clip(q1 - a2);
            p[2 * s] = clip(q2 - a3);
        } else {
            int a = (s8(s8(3 * (q0 - p0)) + 4) >> 3) + 1;
            two(p, s, 0);
            p[-2 * s] = clip(p1 + (a >> 1));
            p[s] = clip(q1 - (a >> 1));
        }
    }
}

void k_vp8_filter(const KVp8Frame *f, const KVp8Filter *mb, int simple) {
    for (int my = 0; my < f->mbh; my++) {
        for (int mx = 0; mx < f->mbw; mx++, mb++) {
            if (!mb->level) continue;
            int limit = 2 * mb->level + mb->inner_limit;
            for (int dir = 0; dir < 2; dir++) { /* vertical edges, then horizontal ones */
                for (int k = 0; k < (simple ? 1 : 3); k++) {
                    int size = k ? 8 : 16, stride = f->stride[k], across = dir ? stride : 1, along = dir ? 1 : stride;
                    u8 *p = f->plane[k] + my * size * stride + mx * size;
                    if (dir ? my : mx) {
                        if (simple) simple_edge(p, across, along, size, limit + 4);
                        else edge(p, across, along, size, limit + 4, mb, 1);
                    }
                    for (int i = 4; i < size && mb->inside; i += 4) {
                        if (simple) simple_edge(p + i * across, across, along, size, limit);
                        else edge(p + i * across, across, along, size, limit, mb, 0);
                    }
                }
            }
        }
    }
}
