/* Shadings 4 to 7: triangle meshes and curved patches (ISO 32000-1, 8.7.4.5). */
#include "interp.h"

#include <math.h>

typedef struct Mesh {
    Interp *in;
    const ShadeColors *colors;
    KMat m;
    u32 *px;
    KRect area;
    /* bit reader */
    const u8 *data;
    size_t nbits, at;
    int bits_coord, bits_comp, bits_flag, comps;
    float decode[4 + MAX_COMPS * 2];
} Mesh;

/* ---- triangles ----------------------------------------------------------- */

static u32 pack(const Mesh *m, const float *c) {
    if (m->colors->lut) {
        float t = (c[0] - m->colors->t0) / (m->colors->t1 - m->colors->t0);
        return m->colors->lut[t > 0 ? (int)(K_MIN(t, 1.0f) * 255 + 0.5f) : 0];
    }
    u32 out = 0xFF;
    for (int i = 0; i < 3; i++) out = out << 8 | (u32)K_CLAMP(c[i] + 0.5f, 0.0f, 255.0f);
    return out;
}

/* Fills every pixel whose centre is inside, edges included so that neighbours
 * leave no cracks. Colours are at most three interpolated values. */
static void triangle(Mesh *m, const MeshVertex *a, const MeshVertex *b, const MeshVertex *c) {
    float y0 = K_MIN(a->y, K_MIN(b->y, c->y)), y1 = K_MAX(a->y, K_MAX(b->y, c->y));
    float det = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
    if (!(fabsf(det) > 1e-9f) || !(y1 >= (float)m->area.y0) || !(y0 <= (float)m->area.y1)) return;
    int top = K_MAX((int)floorf(K_MAX(y0, -1e8f) - 0.5f), m->area.y0), bottom = K_MIN((int)ceilf(K_MIN(y1, 1e8f) + 0.5f), m->area.y1);
    int width = m->area.x1 - m->area.x0, n = m->colors->lut ? 1 : 3;
    const MeshVertex *v[4] = {a, b, c, a};
    for (int y = top; y < bottom; y++) {
        float cy = K_CLAMP((float)y + 0.5f, y0, y1), x0 = 1e30f, x1 = -1e30f;
        if (fabsf(cy - ((float)y + 0.5f)) > 0.51f) continue;
        for (int i = 0; i < 3; i++) {
            const MeshVertex *p = v[i], *q = v[i + 1];
            if ((cy < p->y && cy < q->y) || (cy > p->y && cy > q->y)) continue;
            float x = p->y == q->y ? p->x : p->x + (cy - p->y) / (q->y - p->y) * (q->x - p->x);
            x0 = K_MIN(x0, p->y == q->y ? K_MIN(p->x, q->x) : x);
            x1 = K_MAX(x1, p->y == q->y ? K_MAX(p->x, q->x) : x);
        }
        if (x1 < (float)m->area.x0 || x0 > (float)m->area.x1) continue;
        int left = K_MAX((int)floorf(K_MAX(x0, -1e8f)), m->area.x0), right = K_MIN((int)ceilf(K_MIN(x1, 1e8f)), m->area.x1);
        u32 *row = m->px + (size_t)(y - m->area.y0) * (size_t)width - m->area.x0;
        for (int x = left; x < right; x++) {
            float cx = K_CLAMP((float)x + 0.5f, x0, x1), col[3];
            float wb = ((cx - a->x) * (c->y - a->y) - (c->x - a->x) * (cy - a->y)) / det;
            float wc = ((b->x - a->x) * (cy - a->y) - (cx - a->x) * (b->y - a->y)) / det;
            for (int i = 0; i < n; i++) col[i] = a->c[i] + wb * (b->c[i] - a->c[i]) + wc * (c->c[i] - a->c[i]);
            row[x] = pack(m, col);
        }
    }
    interp_spend(m->in, (double)(bottom - top) * 16);
}

/* ---- reading ------------------------------------------------------------- */

static u32 bits(Mesh *m, int n) {
    u64 v = 0;
    for (int k = 0; k < n;) {
        size_t byte = m->at >> 3;
        int have = 8 - (int)(m->at & 7), take = K_MIN(have, n - k);
        u32 b = m->at < m->nbits ? m->data[byte] : 0;
        v = v << take | (b >> (have - take) & ((1u << take) - 1));
        k += take;
        m->at += (size_t)take;
    }
    return (u32)v;
}

static int more(const Mesh *m) { return m->at < m->nbits && !m->in->stop; }
static void align(Mesh *m) { m->at = (m->at + 7) & ~(size_t)7; }

static float scaled(Mesh *m, int n, const float *range) {
    double top = n == 32 ? 4294967295.0 : (double)((1u << n) - 1);
    return range[0] + (float)(bits(m, n) / top) * (range[1] - range[0]);
}

static KPt point(Mesh *m) {
    float x = scaled(m, m->bits_coord, m->decode), y = scaled(m, m->bits_coord, m->decode + 2);
    return k_mat_apply(m->m, x, y);
}

/* Colours are interpolated as parameters of the function, or as RGB. */
static void color(Mesh *m, float *c) {
    float v[MAX_COMPS];
    for (int i = 0; i < m->comps; i++) v[i] = scaled(m, m->bits_comp, m->decode + 4 + i * 2);
    if (m->colors->lut) {
        c[0] = v[0];
        return;
    }
    u32 rgb = shade_color(m->colors, v);
    c[0] = (float)(rgb >> 16 & 255);
    c[1] = (float)(rgb >> 8 & 255);
    c[2] = (float)(rgb & 255);
}

static MeshVertex vertex(Mesh *m) {
    MeshVertex v;
    memset(&v, 0, sizeof(v));
    KPt p = point(m);
    v.x = p.x;
    v.y = p.y;
    color(m, v.c);
    return v;
}

static void free_form(Mesh *m) {
    MeshVertex t[3];
    int have = 0;
    memset(t, 0, sizeof(t));
    while (more(m)) {
        u32 flag = bits(m, m->bits_flag) & 3;
        MeshVertex v = vertex(m);
        align(m);
        if (have < 3 || !flag) { /* a new triangle: its three vertices all come */
            if (have >= 3) have = 0;
            t[have++] = v;
            if (have < 3) continue;
        } else {
            if (flag == 1) t[0] = t[1];
            t[1] = t[2];
            t[2] = v;
        }
        triangle(m, &t[0], &t[1], &t[2]);
    }
}

static void lattice(Mesh *m, int columns) {
    if (columns < 2 || columns > 65536) return;
    MeshVertex *a = k_alloc((size_t)columns * sizeof(*a)), *b = k_alloc((size_t)columns * sizeof(*b));
    for (int row = 0; more(m); row++) {
        for (int i = 0; i < columns; i++) {
            b[i] = vertex(m);
            align(m);
        }
        if (m->at > m->nbits) break; /* an incomplete row */
        for (int i = 0; row && i + 1 < columns; i++) {
            triangle(m, &a[i], &a[i + 1], &b[i]);
            triangle(m, &a[i + 1], &b[i + 1], &b[i]);
        }
        MeshVertex *t = a;
        a = b;
        b = t;
    }
    k_free(a);
    k_free(b);
}

/* ---- patches ------------------------------------------------------------- */

typedef struct Patch {
    KPt p[4][4];   /* p[column][row] in the numbering of the standard */
    float c[4][3]; /* at p00, p03, p33, p30 */
} Patch;

/* The order in which control points are stored: around the edge, then inside. */
static const u8 order[16][2] = {{0, 0}, {0, 1}, {0, 2}, {0, 3}, {1, 3}, {2, 3}, {3, 3}, {3, 2},
                                {3, 1}, {3, 0}, {2, 0}, {1, 0}, {1, 1}, {1, 2}, {2, 2}, {2, 1}};

/* Inner control points that make a tensor patch equal to a Coons patch. */
static float inner(float corner, float e1, float e2, float c1, float c2, float o1, float o2, float far_corner) {
    return (-4 * corner + 6 * (e1 + e2) - 2 * (c1 + c2) + 3 * (o1 + o2) - far_corner) / 9;
}

static void coons(Patch *q) {
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 2; j++) {
            int x = i * 3, y = j * 3, ox = 3 - x, oy = 3 - y; /* nearest corner and the opposite one */
            int ix = i + 1, iy = j + 1;
            KPt *r = &q->p[ix][iy], (*p)[4] = q->p;
            r->x = inner(p[x][y].x, p[x][iy].x, p[ix][y].x, p[x][oy].x, p[ox][y].x, p[ox][iy].x, p[ix][oy].x, p[ox][oy].x);
            r->y = inner(p[x][y].y, p[x][iy].y, p[ix][y].y, p[x][oy].y, p[ox][y].y, p[ox][iy].y, p[ix][oy].y, p[ox][oy].y);
        }
    }
}

static void bernstein(float t, float w[4]) {
    float u = 1 - t;
    w[0] = u * u * u;
    w[1] = 3 * u * u * t;
    w[2] = 3 * u * t * t;
    w[3] = t * t * t;
}

static void draw_patch(Mesh *m, const Patch *q) {
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < 16; i++) {
        KPt p = q->p[i / 4][i % 4];
        x0 = K_MIN(x0, p.x), x1 = K_MAX(x1, p.x), y0 = K_MIN(y0, p.y), y1 = K_MAX(y1, p.y);
    }
    if (!(x1 >= (float)m->area.x0 && x0 <= (float)m->area.x1 && y1 >= (float)m->area.y0 && y0 <= (float)m->area.y1)) return;
    int n = (int)K_CLAMP(sqrtf(K_MAX(x1 - x0, y1 - y0)) * 1.2f, 2.0f, 40.0f);
    MeshVertex rows[2][41];
    memset(rows, 0, sizeof(rows));
    for (int i = 0; i <= n; i++) {
        float u = (float)i / (float)n, wu[4];
        MeshVertex *cur = rows[i & 1], *prev = rows[!(i & 1)];
        bernstein(u, wu);
        for (int j = 0; j <= n; j++) {
            float v = (float)j / (float)n, wv[4];
            bernstein(v, wv);
            cur[j].x = cur[j].y = 0;
            for (int a = 0; a < 4; a++)
                for (int b = 0; b < 4; b++) {
                    cur[j].x += wu[a] * wv[b] * q->p[a][b].x;
                    cur[j].y += wu[a] * wv[b] * q->p[a][b].y;
                }
            for (int k = 0; k < 3; k++)
                cur[j].c[k] = (1 - u) * ((1 - v) * q->c[0][k] + v * q->c[1][k]) + u * ((1 - v) * q->c[3][k] + v * q->c[2][k]);
        }
        for (int j = 0; i && j < n; j++) {
            triangle(m, &prev[j], &prev[j + 1], &cur[j]);
            triangle(m, &prev[j + 1], &cur[j + 1], &cur[j]);
        }
    }
}

static void patches(Mesh *m, int tensor) {
    Patch q, old;
    memset(&q, 0, sizeof(q));
    for (int first = 1; more(m); first = 0) {
        u32 flag = bits(m, m->bits_flag) & 3;
        int from = 0, cfrom = 0;
        if (first && flag) return; /* continues a patch that is not there */
        old = q;
        if (flag) {
            /* the first side is the one shared with the patch before */
            int start = (int)flag * 3;
            for (int i = 0; i < 4; i++) {
                const u8 *o = order[(start + i) % 12];
                q.p[0][i] = old.p[o[0]][o[1]];
            }
            memcpy(q.c[0], old.c[flag], sizeof(q.c[0]));
            memcpy(q.c[1], old.c[(flag + 1) & 3], sizeof(q.c[1]));
            from = 4;
            cfrom = 2;
        }
        for (int i = from; i < (tensor ? 16 : 12); i++) q.p[order[i][0]][order[i][1]] = point(m);
        for (int i = cfrom; i < 4; i++) {
            float c[MAX_COMPS] = {0};
            color(m, c);
            memcpy(q.c[i], c, sizeof(q.c[i]));
        }
        align(m);
        if (m->at > m->nbits) return;
        if (!tensor) coons(&q);
        draw_patch(m, &q);
    }
}

void mesh_draw(Interp *in, const Obj *o, int type, KMat ctm, const ShadeColors *colors, u32 *px, KRect area) {
    Doc *d = in->d;
    Mesh m;
    memset(&m, 0, sizeof(m));
    m.in = in;
    m.colors = colors;
    m.m = ctm;
    m.px = px;
    m.area = area;
    m.bits_coord = (int)get_int(d, o, "BitsPerCoordinate", 0);
    m.bits_comp = (int)get_int(d, o, "BitsPerComponent", 0);
    m.bits_flag = (int)get_int(d, o, "BitsPerFlag", 8);
    m.comps = colors->nfuncs ? 1 : colors->cs->n;
    int need = 4 + m.comps * 2;
    if (m.bits_coord < 1 || m.bits_coord > 32 || m.bits_comp < 1 || m.bits_comp > 16 || m.bits_flag < 1 || m.bits_flag > 32) return;
    if (get_floats(d, get(d, o, "Decode"), m.decode, need) < need) return;
    KBuf b = {0};
    stream_decode(d, o, &b, (size_t)1 << 28, NULL, NULL);
    m.data = b.data;
    m.nbits = b.len * 8;
    if (type == 4) free_form(&m);
    else if (type == 5) lattice(&m, (int)K_CLAMP(get_int(d, o, "VerticesPerRow", 0), 0, 100000));
    else patches(&m, type == 7);
    k_buf_free(&b);
}
