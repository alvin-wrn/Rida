/* Values of shapes, filters and border images. */
#include "web/css/css.h"

/* ---- shapes: clip-path, shape-outside ----------------------------------------- */

static void *keep(CssCtx *cx, const void *v, size_t n) { return n ? memcpy(k_arena_alloc(cx->arena, n), v, n) : NULL; }

/* One to four lengths, spread over the four sides. */
static int sides(CssCtx *cx, const CssTok *t, int n, int flags, CssLen v[4]) {
    int k = 0, i = 0;
    while (i < n && k < 4) {
        int u = css_length(cx, t + i, n - i, flags, &v[k]);
        if (!u) break;
        i += u;
        k++;
    }
    if (k == 1) v[1] = v[0];
    if (k && k < 3) v[2] = v[0];
    if (k && k < 4) v[3] = v[1];
    return i;
}

static int corners(CssCtx *cx, const CssTok *t, int n, CssPair r[4]) {
    CssLen a[2][4];
    int i = sides(cx, t, n, LEN_PCT | LEN_POSITIVE, a[0]);
    if (!i) return 0;
    memcpy(a[1], a[0], sizeof(a[1]));
    if (i < n && t[i].type == T_DELIM && t[i].ch == '/') {
        int u = sides(cx, t + i + 1, n - i - 1, LEN_PCT | LEN_POSITIVE, a[1]);
        if (!u) return 0;
        i += 1 + u;
    }
    for (int k = 0; k < 4; k++) r[k].v[0] = a[0][k], r[k].v[1] = a[1][k];
    return i;
}

static int polygon(CssCtx *cx, const CssTok *t, int n, CssShape *s) {
    CssLen *v = NULL;
    int nv = 0, cap = 0, i = 0;
    if (css_is(t, "evenodd") || css_is(t, "nonzero")) {
        s->evenodd = (u8)css_is(t, "evenodd");
        i = 2;
    }
    while (i < n) {
        CssLen p[2];
        int e = css_comma(t, n, i), a = css_length(cx, t + i, e - i, LEN_PCT, &p[0]);
        int b = a ? css_length(cx, t + i + a, e - i - a, LEN_PCT, &p[1]) : 0;
        if (!b || i + a + b != e) break;
        K_PUSH(v, nv, cap, p[0]);
        K_PUSH(v, nv, cap, p[1]);
        i = e + 1;
    }
    s->pts = keep(cx, v, (size_t)nv * sizeof(*v));
    s->n = nv / 2;
    k_free(v);
    return i > n && s->n > 0;
}

static int function(CssCtx *cx, const CssTok *f, const CssTok *t, int n, CssShape *s) {
    static const CssLen half = {0, 0.5f, NULL, L_LEN};
    int i = 0;
    if (css_func(f, "inset") || css_func(f, "rect") || css_func(f, "xywh")) {
        s->kind = css_func(f, "inset") ? SHAPE_INSET : css_func(f, "rect") ? SHAPE_RECT : SHAPE_XYWH;
        i = sides(cx, t, n, LEN_PCT | (s->kind == SHAPE_RECT ? LEN_AUTO : 0), s->v);
        if (i && i < n && css_is(&t[i], "round")) {
            int u = corners(cx, t + i + 1, n - i - 1, s->radius);
            if (!u) return 0;
            s->round = 1;
            i += 1 + u;
        }
        return i && i == n;
    }
    if (css_func(f, "circle") || css_func(f, "ellipse")) {
        s->kind = css_func(f, "circle") ? SHAPE_CIRCLE : SHAPE_ELLIPSE;
        s->v[2] = s->v[3] = half;
        for (int k = 0; k < 2; k++) {
            CssLen *r = &s->v[k];
            r->kind = L_AUTO; /* closest-side */
            if (i >= n || css_is(&t[i], "at")) continue;
            if (css_is(&t[i], "closest-side")) i++;
            else if (css_is(&t[i], "farthest-side")) r->kind = L_NONE, i++;
            else {
                int u = css_length(cx, t + i, n - i, LEN_PCT | LEN_POSITIVE, r);
                if (!u) return 0;
                i += u;
            }
            if (s->kind == SHAPE_CIRCLE) break;
        }
        if (i < n && css_is(&t[i], "at")) {
            int u = css_position(cx, t + i + 1, n - i - 1, &s->v[2]);
            if (!u) return 0;
            i += 1 + u;
        }
        return i == n;
    }
    if (css_func(f, "polygon")) {
        s->kind = SHAPE_POLYGON;
        return n > 0 && polygon(cx, t, n, s);
    }
    if (css_func(f, "path")) {
        s->kind = SHAPE_PATH;
        if (n == 3) s->evenodd = (u8)css_is(t, "evenodd");
        if ((n != 1 && n != 3) || t[n - 1].type != T_STRING) return 0;
        s->url = t[n - 1].s;
        return 1;
    }
    return 0;
}

/* arg: 1 when pictures are shapes too */
int css_shape(CssCtx *cx, const CssTok *t, int n, const void *arg, void *out) {
    static const char *const boxes[] = {"margin-box", "border-box", "padding-box", "content-box", "fill-box", "stroke-box", "view-box", NULL};
    CssShape s;
    memset(&s, 0, sizeof(s));
    s.box = arg ? REF_MARGIN : REF_BORDER;
    if (css_is(t, "none")) return 1;
    for (int i = 0, had = 0; i < n;) {
        int e = css_skip(t, n, i), k = css_keyword(&t[i], boxes);
        if (k >= 0) {
            s.box = (u8)k;
            if (!s.kind) s.kind = SHAPE_BOX;
        } else if (had++) {
            return 0;
        } else if (arg && css_is_image(&t[i])) {
            CssImage im;
            if (css_image(cx, t + i, e - i, &im) != e - i) return 0;
            s.kind = SHAPE_IMAGE;
            s.image = keep(cx, &im, sizeof(im));
        } else if (t[i].type == T_URL) {
            s.kind = SHAPE_URL;
            s.url = t[i].s;
        } else if (t[i].type != T_FUNC || !function(cx, &t[i], t + i + 1, e - i - 2, &s)) {
            return 0;
        }
        i = e;
    }
    *(const CssShape **)out = keep(cx, &s, sizeof(s));
    return n;
}

/* ---- filters ---------------------------------------------------------------------- */

int css_filter(CssCtx *cx, const CssTok *t, int n, const void *arg, void *out) {
    static const char *const names[] = {"url", "blur", "brightness", "contrast", "drop-shadow", "grayscale", "hue-rotate", "invert",
                                        "opacity", "saturate", "sepia", NULL};
    CssFilter v[16];
    int k = 0;
    CssList *l = out;
    (void)arg;
    if (css_is(t, "none")) return 1;
    memset(v, 0, sizeof(v));
    for (int i = 0; i < n; k++) {
        int e = css_skip(t, n, i), m = e - i - 2;
        const CssTok *a = t + i + 1;
        if (k == K_COUNT(v)) return 0;
        CssFilter *f = &v[k];
        if (t[i].type == T_URL) {
            f->url = t[i].s;
            i = e;
            continue;
        }
        if (t[i].type != T_FUNC) return 0;
        for (int j = 1; names[j] && !f->op; j++)
            if (!k_stricmp(names[j], t[i].s)) f->op = (u8)j;
        CssLen len;
        f->v = f->op == FILTER_BLUR || f->op == FILTER_HUE ? 0 : 1;
        if (!f->op) return 0;
        if (f->op == FILTER_SHADOW) {
            f->color.current = 1;
            float d[3] = {0, 0, 0};
            int got = 0;
            for (int j = 0; j < m;) {
                int u = got < 3 ? css_length(cx, a + j, m - j, 0, &len) : 0;
                if (u) d[got++] = len.v;
                else u = css_color(cx, a + j, m - j, &f->color);
                if (!u) return 0;
                j += u;
            }
            if (got < 2) return 0;
            f->x = d[0];
            f->y = d[1];
            f->v = K_CLAMP(d[2], 0, 200);
        } else if (m > 0) {
            int u = f->op == FILTER_BLUR ? css_length(cx, a, m, LEN_POSITIVE, &len) : f->op == FILTER_HUE ? css_angle_calc(cx, a, m, &f->v) : 0;
            if (u && f->op == FILTER_BLUR) f->v = K_MIN(len.v, 200);
            if (f->op != FILTER_BLUR && f->op != FILTER_HUE) {
                if (a->type == T_PERCENT) f->v = a->num / 100, u = 1;
                else u = css_number(cx, a, m, &f->v);
                if (f->v < 0) return 0;
            }
            if (u != m) return 0;
        }
        i = e;
    }
    l->v = keep(cx, v, (size_t)k * sizeof(*v));
    l->n = k;
    return n;
}

/* ---- border-image ------------------------------------------------------------------------ */

/* arg: 0 slice, 1 width, 2 outset. Bare numbers are kept as L_FR. */
int css_border_sides(CssCtx *cx, const CssTok *t, int n, const void *arg, void *out) {
    CssSides s;
    int kind = (int)(size_t)arg, k = 0;
    memset(&s, 0, sizeof(s));
    for (int i = 0; i < n;) {
        float v;
        int u = 0;
        if (!kind && !s.fill && css_is(&t[i], "fill")) {
            s.fill = 1;
            i++;
            continue;
        }
        if (k == 4) return 0;
        if ((u = css_number(cx, t + i, n - i, &v)) != 0) {
            if (v < 0) return 0;
            s.v[k].v = v;
            s.v[k].kind = L_FR;
        } else {
            u = css_length(cx, t + i, n - i, (kind < 2 ? LEN_PCT : 0) | (kind == 1 ? LEN_AUTO : 0) | LEN_POSITIVE, &s.v[k]);
        }
        if (!u) return 0;
        k++;
        i += u;
    }
    if (!k) return 0;
    if (k == 1) s.v[1] = s.v[0];
    if (k < 3) s.v[2] = s.v[0];
    if (k < 4) s.v[3] = s.v[1];
    *(const CssSides **)out = keep(cx, &s, sizeof(s));
    return n;
}
