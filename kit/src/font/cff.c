/* Compact Font Format: name- and CID-keyed fonts, Type 2 charstrings. */
#include "sfnt.h"

#include <math.h>

typedef struct Index {
    KTable t;          /* the whole CFF */
    size_t offs, data; /* data = byte before the first object */
    int count, osz;
    size_t end;
} Index;

typedef struct Private {
    Index subrs;
    float default_w, nominal_w;
} Private;

typedef struct Cff {
    KTable t;
    Index chars, gsubrs, strings;
    KMat matrix;
    u16 *charset;   /* glyph -> SID or CID */
    u8 *fdselect;   /* glyph -> font dict, CID fonts */
    Private *priv;
    KMat *fdmat;
    int nfd;
    u16 encoding[256];
} Cff;

static Index read_index(KTable t, size_t at) {
    Index x = {t, 0, 0, 0, 0, 0};
    x.count = k_t16(t, at);
    if (!x.count) {
        x.end = at + 2;
        return x;
    }
    x.osz = at + 2 < t.n ? t.p[at + 2] : 0;
    x.offs = at + 3;
    x.data = x.offs + (size_t)(x.count + 1) * (size_t)x.osz - 1;
    if (x.osz < 1 || x.osz > 4 || x.data >= t.n) {
        x.count = 0;
        x.end = t.n;
        return x;
    }
    size_t last = 0;
    for (int i = 0; i < x.osz; i++) last = last << 8 | t.p[x.offs + (size_t)x.count * (size_t)x.osz + (size_t)i];
    x.end = x.data + last;
    return x;
}

static KTable item(const Index *x, int i) {
    KTable r = {NULL, 0};
    if (i < 0 || i >= x->count) return r;
    size_t o[2] = {0, 0};
    for (int k = 0; k < 2; k++)
        for (int b = 0; b < x->osz; b++) o[k] = o[k] << 8 | x->t.p[x->offs + (size_t)(i + k) * (size_t)x->osz + (size_t)b];
    if (o[0] < 1 || o[1] < o[0] || x->data + o[1] > x->t.n) return r;
    r.p = x->t.p + x->data + o[0];
    r.n = o[1] - o[0];
    return r;
}

/* Finds an operator in a DICT; operands go to v, their number is returned. */
static int dict(KTable d, int op, double *v, int max) {
    double st[48];
    int n = 0;
    for (size_t i = 0; i < d.n;) {
        int b = d.p[i++];
        if (b <= 21) {
            if (b == 12) b = 1200 + (i < d.n ? d.p[i++] : 0);
            if (b == op) {
                for (int k = 0; k < n && k < max; k++) v[k] = st[k];
                return n;
            }
            n = 0;
            continue;
        }
        double x = 0;
        if (b == 28) {
            x = k_ts16(d, i);
            i += 2;
        } else if (b == 29) {
            x = (i32)k_t32(d, i);
            i += 4;
        } else if (b == 30) {
            char s[40];
            int k = 0, stop = 0;
            while (i < d.n && !stop) {
                int c = d.p[i++];
                for (int h = 4; h >= 0 && !stop; h -= 4) {
                    int q = c >> h & 15;
                    if (q == 15 || k > 36) stop = 1;
                    else if (q < 10) s[k++] = (char)('0' + q);
                    else if (q == 10) s[k++] = '.';
                    else if (q == 11) s[k++] = 'E';
                    else if (q == 12) s[k++] = 'E', s[k++] = '-';
                    else if (q == 14) s[k++] = '-';
                }
            }
            s[k] = 0;
            x = k_strtod(s, NULL);
        } else if (b >= 32 && b <= 246) {
            x = b - 139;
        } else if (b >= 247 && b <= 250) {
            x = (b - 247) * 256 + (i < d.n ? d.p[i] : 0) + 108;
            i++;
        } else if (b >= 251 && b <= 254) {
            x = -(b - 251) * 256 - (i < d.n ? d.p[i] : 0) - 108;
            i++;
        } else {
            continue;
        }
        if (n < 48) st[n++] = x;
    }
    return 0;
}

static Private read_private(KTable t, KTable d) {
    Private p;
    double v[2] = {0, 0};
    memset(&p, 0, sizeof(p));
    if (dict(d, 18, v, 2) < 2 || v[0] < 0 || v[1] < 0 || (size_t)(v[0] + v[1]) > t.n) return p;
    KTable q = {t.p + (size_t)v[1], (size_t)v[0]};
    double w = 0;
    if (dict(q, 20, &w, 1)) p.default_w = (float)w;
    w = 0;
    if (dict(q, 21, &w, 1)) p.nominal_w = (float)w;
    if (dict(q, 19, &w, 1) && (size_t)(v[1] + w) < t.n) p.subrs = read_index(t, (size_t)(v[1] + w));
    return p;
}

static KMat font_matrix(KTable d, KMat def) {
    double v[6];
    if (dict(d, 1207, v, 6) < 6) return def;
    return k_mat((float)v[0], (float)v[1], (float)v[2], (float)v[3], (float)v[4], (float)v[5]);
}

/* ---- Type 2 charstrings ---- */

typedef struct Exec {
    const Cff *c;
    const Private *pr;
    KPath *out;
    KMat m;
    float st[64], x, y, width;
    float trans[32];
    int n, stems, have_width, open, depth, done, steps, accent;
} Exec;

static void to(Exec *e, float dx, float dy) {
    e->x += dx;
    e->y += dy;
}

static void move(Exec *e, float dx, float dy) {
    to(e, dx, dy);
    if (!e->out) return;
    if (e->open) k_path_close(e->out);
    KPt p = k_mat_apply(e->m, e->x, e->y);
    k_path_move(e->out, p.x, p.y);
    e->open = 1;
}

static void line(Exec *e, float dx, float dy) {
    to(e, dx, dy);
    if (!e->out) return;
    KPt p = k_mat_apply(e->m, e->x, e->y);
    k_path_line(e->out, p.x, p.y);
}

static void curve(Exec *e, float a, float b, float c, float d, float f, float g) {
    to(e, a, b);
    KPt p = k_mat_apply(e->m, e->x, e->y);
    to(e, c, d);
    KPt q = k_mat_apply(e->m, e->x, e->y);
    to(e, f, g);
    KPt r = k_mat_apply(e->m, e->x, e->y);
    if (e->out) k_path_cubic(e->out, p.x, p.y, q.x, q.y, r.x, r.y);
}

static void take_width(Exec *e, int has) {
    if (e->have_width) return;
    e->have_width = 1;
    e->width = e->pr->default_w;
    if (has && e->n) {
        e->width = e->pr->nominal_w + e->st[0];
        memmove(e->st, e->st + 1, (size_t)--e->n * sizeof(float));
    }
}

static int glyph_for_sid(const Cff *c, int glyphs, int sid) {
    for (int g = 0; g < glyphs; g++)
        if (c->charset[g] == sid) return g;
    return 0;
}

static void run(Exec *e, KTable cs);

static void call(Exec *e, const Index *x) {
    if (!e->n) return;
    int bias = x->count < 1240 ? 107 : x->count < 33900 ? 1131 : 32768;
    KTable s = item(x, (int)e->st[--e->n] + bias);
    if (s.n && e->depth < 11) {
        e->depth++;
        run(e, s);
        e->depth--;
    }
}

static void run(Exec *e, KTable cs) {
    float *s = e->st;
    for (size_t i = 0; i < cs.n && !e->done;) {
        if (++e->steps > 200000) {
            e->done = 1;
            return;
        }
        int b = cs.p[i++], n = e->n, k = 0;
        if (b >= 32 || b == 28) {
            float v;
            if (b == 28) {
                v = (float)k_ts16(cs, i);
                i += 2;
            } else if (b <= 246) {
                v = (float)(b - 139);
            } else if (b <= 250) {
                v = (float)((b - 247) * 256 + (i < cs.n ? cs.p[i] : 0) + 108);
                i++;
            } else if (b <= 254) {
                v = (float)(-(b - 251) * 256 - (i < cs.n ? cs.p[i] : 0) - 108);
                i++;
            } else {
                v = (float)(i32)k_t32(cs, i) / 65536;
                i += 4;
            }
            if (e->n < 64) s[e->n++] = v;
            continue;
        }
        switch (b) {
        case 1: case 3: case 18: case 23: /* stems */
            take_width(e, n & 1);
            e->stems += e->n / 2;
            break;
        case 19: case 20: /* masks, with an implicit vstem */
            take_width(e, n & 1);
            e->stems += e->n / 2;
            i += (size_t)(e->stems + 7) / 8;
            break;
        case 21:
            take_width(e, n > 2);
            if (e->n >= 2) move(e, s[e->n - 2], s[e->n - 1]);
            break;
        case 22:
            take_width(e, n > 1);
            if (e->n) move(e, s[e->n - 1], 0);
            break;
        case 4:
            take_width(e, n > 1);
            if (e->n) move(e, 0, s[e->n - 1]);
            break;
        case 5:
            for (; k + 2 <= n; k += 2) line(e, s[k], s[k + 1]);
            break;
        case 6: case 7:
            for (int h = b == 6; k < n; k++, h = !h) line(e, h ? s[k] : 0, h ? 0 : s[k]);
            break;
        case 8:
            for (; k + 6 <= n; k += 6) curve(e, s[k], s[k + 1], s[k + 2], s[k + 3], s[k + 4], s[k + 5]);
            break;
        case 24:
            for (; k + 8 <= n; k += 6) curve(e, s[k], s[k + 1], s[k + 2], s[k + 3], s[k + 4], s[k + 5]);
            if (k + 2 <= n) line(e, s[k], s[k + 1]);
            break;
        case 25:
            for (; k + 8 <= n; k += 2) line(e, s[k], s[k + 1]);
            if (k + 6 <= n) curve(e, s[k], s[k + 1], s[k + 2], s[k + 3], s[k + 4], s[k + 5]);
            break;
        case 26: {
            float d = 0;
            if (n & 1) d = s[k++];
            for (; k + 4 <= n; k += 4, d = 0) curve(e, d, s[k], s[k + 1], s[k + 2], 0, s[k + 3]);
            break;
        }
        case 27: {
            float d = 0;
            if (n & 1) d = s[k++];
            for (; k + 4 <= n; k += 4, d = 0) curve(e, s[k], d, s[k + 1], s[k + 2], s[k + 3], 0);
            break;
        }
        case 30: case 31:
            for (int h = b == 31; k + 4 <= n; k += 4, h = !h) {
                float last = n - k == 5 ? s[k + 4] : 0;
                if (h) curve(e, s[k], 0, s[k + 1], s[k + 2], last, s[k + 3]);
                else curve(e, 0, s[k], s[k + 1], s[k + 2], s[k + 3], last);
            }
            break;
        case 10: call(e, &e->pr->subrs); continue;
        case 29: call(e, &e->c->gsubrs); continue;
        case 11: return;
        case 14: {
            take_width(e, n == 1 || n == 5);
            if (e->n >= 4 && e->out) { /* seac: accented letter from two others */
                float ax = s[0], ay = s[1];
                int bc = (int)s[2] & 255, ac = (int)s[3] & 255;
                Exec sub = *e;
                sub.n = sub.stems = sub.open = 0;
                sub.x = sub.y = 0;
                sub.have_width = 1;
                if (!e->accent) { /* parts have no parts */
                    sub.accent = 1;
                    sub.depth = 0;
                    run(&sub, item(&e->c->chars, glyph_for_sid(e->c, e->c->chars.count, k_cff_standard_encoding[bc])));
                    if (sub.open) k_path_close(e->out);
                    sub.n = sub.stems = sub.open = sub.done = 0;
                    sub.x = ax;
                    sub.y = ay;
                    run(&sub, item(&e->c->chars, glyph_for_sid(e->c, e->c->chars.count, k_cff_standard_encoding[ac])));
                    if (sub.open) k_path_close(e->out);
                }
            }
            e->done = 1;
            return;
        }
        case 12: {
            int op = i < cs.n ? cs.p[i++] : 0;
            float a = n > 1 ? s[n - 2] : 0, z = n ? s[n - 1] : 0;
            switch (op) {
            case 34:
                if (n >= 7) curve(e, s[0], 0, s[1], s[2], s[3], 0), curve(e, s[4], 0, s[5], -s[2], s[6], 0);
                break;
            case 35:
                if (n >= 12) curve(e, s[0], s[1], s[2], s[3], s[4], s[5]), curve(e, s[6], s[7], s[8], s[9], s[10], s[11]);
                break;
            case 36:
                if (n >= 9) curve(e, s[0], s[1], s[2], s[3], s[4], 0), curve(e, s[5], 0, s[6], s[7], s[8], -(s[1] + s[3] + s[7]));
                break;
            case 37:
                if (n >= 11) {
                    float dx = s[0] + s[2] + s[4] + s[6] + s[8], dy = s[1] + s[3] + s[5] + s[7] + s[9];
                    int h = fabsf(dx) > fabsf(dy);
                    curve(e, s[0], s[1], s[2], s[3], s[4], s[5]);
                    curve(e, s[6], s[7], s[8], s[9], h ? s[10] : -dx, h ? -dy : s[10]);
                }
                break;
            /* arithmetic keeps the stack */
            case 9: if (n) s[n - 1] = fabsf(z); continue;
            case 10: if (n > 1) s[n - 2] = a + z, e->n--; continue;
            case 11: if (n > 1) s[n - 2] = a - z, e->n--; continue;
            case 12: if (n > 1) s[n - 2] = z != 0 ? a / z : 0, e->n--; continue;
            case 14: if (n) s[n - 1] = -z; continue;
            case 18: if (n) e->n--; continue;
            case 20: if (n > 1) { if (z >= 0 && z < 32) e->trans[(int)z] = a; e->n -= 2; } continue;
            case 21: if (n) s[n - 1] = z >= 0 && z < 32 ? e->trans[(int)z] : 0; continue;
            case 24: if (n > 1) s[n - 2] = a * z, e->n--; continue;
            case 26: if (n) s[n - 1] = sqrtf(fabsf(z)); continue;
            case 27: if (n && n < 64) s[e->n++] = z; continue;
            case 28: if (n > 1) s[n - 2] = z, s[n - 1] = a; continue;
            default: break;
            }
            break;
        }
        default: break;
        }
        e->n = 0;
    }
}

static int start(const KFont *f, int g, Exec *e, KPath *out) {
    const Cff *c = f->impl;
    int fd = c->fdselect && g < c->chars.count ? c->fdselect[g] : 0;
    memset(e, 0, sizeof(*e));
    if (fd >= c->nfd) fd = 0;
    e->c = c;
    e->pr = &c->priv[fd];
    e->out = out;
    e->m = c->fdselect ? k_mat_mul(c->fdmat[fd], c->matrix) : c->matrix;
    KTable cs = item(&c->chars, g);
    if (!cs.n) return 0;
    run(e, cs);
    if (out && e->open) k_path_close(out);
    return 1;
}

static int outline(const KFont *f, int g, KPath *out) {
    Exec e;
    int before = out->nverbs;
    return start(f, g, &e, out) && out->nverbs > before;
}

static float advance(const KFont *f, int g) {
    Exec e;
    if (!start(f, g, &e, NULL)) return 0;
    return (e.have_width ? e.width : e.pr->default_w) * e.m.a;
}

static int by_name(const KFont *f, const char *name) {
    const Cff *c = f->impl;
    size_t n = strlen(name);
    if (f->is_cid) return 0;
    for (int g = 0; g < c->chars.count; g++) {
        int sid = c->charset[g];
        if (sid < 391) {
            if (!strcmp(k_cff_standard_string(sid), name)) return g;
        } else {
            KTable s = item(&c->strings, sid - 391);
            if (s.n == n && !memcmp(s.p, name, n)) return g;
        }
    }
    return 0;
}

static int by_cid(const KFont *f, int cid) {
    const Cff *c = f->impl;
    if (!f->is_cid) return cid;
    if (cid < c->chars.count && c->charset[cid] == cid) return cid; /* identity is the usual case */
    for (int g = 0; g < c->chars.count; g++)
        if (c->charset[g] == cid) return g;
    return 0;
}

static int builtin(const KFont *f, int code) { return code >= 0 && code < 256 ? ((Cff *)f->impl)->encoding[code] : 0; }

static int name_of(const KFont *f, int g, char *buf, int size) {
    const Cff *c = f->impl;
    if (f->is_cid || g < 0 || g >= c->chars.count || size < 1) return 0;
    int sid = c->charset[g];
    if (sid < 391) {
        k_strlcpy(buf, k_cff_standard_string(sid), (size_t)size);
        return 1;
    }
    KTable s = item(&c->strings, sid - 391);
    if (!s.n || s.n >= (size_t)size) return 0;
    memcpy(buf, s.p, s.n);
    buf[s.n] = 0;
    return 1;
}

static void cff_free(KFont *f) {
    Cff *c = f->impl;
    k_free(c->charset);
    k_free(c->fdselect);
    k_free(c->priv);
    k_free(c->fdmat);
    k_free(c);
}

static void read_charset(Cff *c, int at, int cid) {
    int n = c->chars.count, g = 1;
    c->charset = k_alloc((size_t)n * sizeof(u16) + 2);
    if (at <= 2) { /* predefined; ISOAdobe is the identity, the expert sets are rare */
        for (; g < n; g++) c->charset[g] = (u16)(cid || g < 229 ? g : 0);
        return;
    }
    size_t o = (size_t)at + 1;
    int fmt = (size_t)at < c->t.n ? c->t.p[at] : 0;
    if (fmt == 0) {
        for (; g < n; g++, o += 2) c->charset[g] = (u16)k_t16(c->t, o);
        return;
    }
    while (g < n && o + 2 < c->t.n) {
        int first = k_t16(c->t, o), left = fmt == 1 ? c->t.p[o + 2] : k_t16(c->t, o + 2);
        o += fmt == 1 ? 3 : 4;
        for (; left >= 0 && g < n; left--) c->charset[g++] = (u16)first++;
    }
}

static void read_encoding(Cff *c, int at) {
    int n = c->chars.count;
    if (at <= 1) {
        for (int i = 0; i < 256; i++)
            if (k_cff_standard_encoding[i]) c->encoding[i] = (u16)glyph_for_sid(c, n, k_cff_standard_encoding[i]);
        return;
    }
    size_t o = (size_t)at;
    if (o + 2 > c->t.n) return;
    int fmt = c->t.p[o], count = c->t.p[o + 1], g = 1;
    o += 2;
    for (int i = 0; i < count && o + 1 < c->t.n; i++) {
        if ((fmt & 127) == 0) {
            c->encoding[c->t.p[o++]] = (u16)(g < n ? g : 0);
            g++;
        } else {
            int first = c->t.p[o], left = c->t.p[o + 1];
            o += 2;
            for (; left >= 0; left--, first++, g++)
                if (first < 256 && g < n) c->encoding[first] = (u16)g;
        }
    }
    if ((fmt & 128) && o < c->t.n) {
        int extra = c->t.p[o++];
        for (; extra-- && o + 2 < c->t.n; o += 3) c->encoding[c->t.p[o]] = (u16)glyph_for_sid(c, n, k_t16(c->t, o + 1));
    }
}

KFont *k_cff_open(KFont *f, const u8 *data, size_t n) {
    if (n < 4) return NULL;
    Cff *c = k_alloc(sizeof(*c));
    c->t.p = data;
    c->t.n = n;
    f->impl = c;
    f->ops.free = cff_free;
    Index names = read_index(c->t, data[2]), tops = read_index(c->t, names.end);
    c->strings = read_index(c->t, tops.end);
    c->gsubrs = read_index(c->t, c->strings.end);
    KTable top = item(&tops, 0);
    double v[6];
    if (!top.n || !dict(top, 17, v, 1)) return NULL;
    c->chars = read_index(c->t, (size_t)v[0]);
    if (!c->chars.count) return NULL;
    f->glyphs = c->chars.count;
    f->is_cid = dict(top, 1230, v, 3) > 0;
    const KMat thousandth = k_mat(0.001f, 0, 0, 0.001f, 0, 0);
    int at = dict(top, 15, v, 1) ? (int)v[0] : 0;
    read_charset(c, at, f->is_cid);
    if (f->is_cid) {
        Index fds = {{NULL, 0}, 0, 0, 0, 0, 0};
        if (dict(top, 1236, v, 1)) fds = read_index(c->t, (size_t)v[0]);
        c->nfd = K_MAX(fds.count, 1);
        c->priv = k_alloc((size_t)c->nfd * sizeof(Private));
        c->fdmat = k_alloc((size_t)c->nfd * sizeof(KMat));
        c->fdselect = k_alloc((size_t)c->chars.count);
        /* the scale may be in the top dict, in each font dict, or in both */
        double mv[6];
        int in_top = dict(top, 1207, mv, 6) == 6;
        c->matrix = in_top ? font_matrix(top, thousandth) : k_mat_identity();
        for (int i = 0; i < c->nfd; i++) {
            KTable d = item(&fds, i);
            c->priv[i] = read_private(c->t, d);
            c->fdmat[i] = font_matrix(d, in_top ? k_mat_identity() : thousandth);
        }
        if (dict(top, 1237, v, 1) && (size_t)v[0] < n) {
            size_t o = (size_t)v[0];
            if (data[o] == 0) {
                for (int g = 0; g < c->chars.count && o + 1 + (size_t)g < n; g++) c->fdselect[g] = data[o + 1 + (size_t)g];
            } else if (data[o] == 3) {
                int nr = k_t16(c->t, o + 1);
                for (int r = 0; r < nr; r++) {
                    size_t q = o + 3 + (size_t)r * 3;
                    int a = k_t16(c->t, q), b = k_t16(c->t, q + 3);
                    for (int g = a; g < b && g < c->chars.count && q + 2 < n; g++) c->fdselect[g] = data[q + 2];
                }
            }
        }
    } else {
        c->matrix = font_matrix(top, thousandth);
        c->nfd = 1;
        c->priv = k_alloc(sizeof(Private));
        c->priv[0] = read_private(c->t, top);
        read_encoding(c, dict(top, 16, v, 1) ? (int)v[0] : 0);
    }
    f->ops.outline = outline;
    f->ops.advance = advance;
    f->ops.by_name = by_name;
    f->ops.by_cid = by_cid;
    f->ops.builtin = builtin;
    f->ops.name = name_of;
    return f;
}
