/*
 * SVG drawing straight from the document tree. Presentation attributes have
 * already become style in the cascade; geometry is read here.
 */
#include "web/svg/draw.h"

#include <math.h>

#define MAX_DEPTH 48       /* nesting, <use> included */
#define MAX_COST 400000    /* elements; <use> can multiply a small file enormously */

/* ---- attributes -------------------------------------------------------------- */

float svg_unit_length(const char *s, const char **end, float basis, float em) {
    static const struct { const char *u; float k; } units[] = {{"px", 1}, {"pt", 4 / 3.0f}, {"pc", 16}, {"mm", 96 / 25.4f}, {"cm", 96 / 2.54f}, {"in", 96}};
    double v = k_strtod(s, end);
    const char *e = *end;
    if (e == s || !(v > -1e7 && v < 1e7)) return 0;
    if (*e == '%') {
        *end = e + 1;
        return (float)v * basis / 100;
    }
    for (int i = 0; i < K_COUNT(units); i++)
        if (!k_strnicmp(e, units[i].u, 2)) return *end = e + 2, (float)v * units[i].k;
    if (!k_strnicmp(e, "rem", 3)) return *end = e + 3, (float)v * 16;
    if (!k_strnicmp(e, "em", 2)) return *end = e + 2, (float)v * em;
    if (!k_strnicmp(e, "ex", 2)) return *end = e + 2, (float)v * em / 2;
    return (float)v;
}

float svg_len(const Svg *s, const WebNode *n, const char *name, float basis, float fallback) {
    const char *v = web_attr(n, name), *e;
    if (!v) return fallback;
    while (*v == ' ') v++;
    float r = svg_unit_length(v, &e, basis, n->style ? n->style->font_size : 16);
    (void)s;
    return e == v ? fallback : r;
}

int svg_numbers(const char *s, float *out, int max) {
    int n = 0;
    while (s && *s && n < max) {
        const char *e;
        while (*s == ' ' || *s == ',' || *s == '\n' || *s == '\t' || *s == '\r') s++;
        double v = k_strtod(s, &e);
        if (e == s) break;
        out[n++] = (float)K_CLAMP(v, -1e8, 1e8);
        s = e;
    }
    return n;
}

int svg_view_box(const WebNode *n, float v[4]) {
    return svg_numbers(web_attr(n, "viewbox"), v, 4) == 4 && v[2] > 0 && v[3] > 0;
}

void web_svg_size(const WebNode *n, float *w, float *h, float *ratio) {
    float v[4];
    const char *a = web_attr(n, "width"), *b = web_attr(n, "height"), *e;
    *w = a && !strchr(a, '%') ? svg_unit_length(a, &e, 0, 16) : 0;
    *h = b && !strchr(b, '%') ? svg_unit_length(b, &e, 0, 16) : 0;
    *w = K_CLAMP(*w, 0, 1e5f);
    *h = K_CLAMP(*h, 0, 1e5f);
    *ratio = *w > 0 && *h > 0 ? *w / *h : svg_view_box(n, v) ? v[2] / v[3] : 0;
    if (*ratio > 0 && *w > 0 && *h <= 0) *h = *w / *ratio;
    if (*ratio > 0 && *h > 0 && *w <= 0) *w = *h * *ratio;
}

int web_svg_view_box(const WebNode *n, float v[4]) { return svg_view_box(n, v); }

void web_svg_extent(const WebNode *n, const float view[2], float size[2]) {
    size[0] = svg_len(NULL, n, "width", view[0], 0);
    size[1] = svg_len(NULL, n, "height", view[1], 0);
}

/* Maps a viewBox onto a viewport of w x h. */
KMat svg_fit(const WebNode *n, const float v[4], float w, float h, int *slice) {
    const char *a = web_attr(n, "preserveaspectratio");
    float sx = w / v[2], sy = h / v[3], ax = 0.5f, ay = 0.5f;
    *slice = 0;
    if (a && strstr(a, "none")) return k_mat(sx, 0, 0, sy, -v[0] * sx, -v[1] * sy);
    if (a) {
        if (strstr(a, "xMin")) ax = 0;
        if (strstr(a, "xMax")) ax = 1;
        if (strstr(a, "YMin")) ay = 0;
        if (strstr(a, "YMax")) ay = 1;
        *slice = strstr(a, "slice") != NULL;
    }
    float k = *slice ? K_MAX(sx, sy) : K_MIN(sx, sy);
    return k_mat(k, 0, 0, k, (w - v[2] * k) * ax - v[0] * k, (h - v[3] * k) * ay - v[1] * k);
}

KMat svg_transform(const char *s) {
    KMat m = k_mat_identity();
    for (int guard = 0; s && *s && guard < 256; guard++) {
        while (*s == ' ' || *s == ',' || *s == '\n' || *s == '\t' || *s == '\r') s++;
        const char *open = strchr(s, '('), *close = open ? strchr(open, ')') : NULL;
        float v[6];
        if (!close) break;
        int n = svg_numbers(open + 1, v, 6);
        KMat t = k_mat_identity();
        if (!strncmp(s, "translate", 9) && n) t = k_mat(1, 0, 0, 1, v[0], n > 1 ? v[1] : 0);
        else if (!strncmp(s, "scale", 5) && n) t = k_mat(v[0], 0, 0, n > 1 ? v[1] : v[0], 0, 0);
        else if (!strncmp(s, "rotate", 6) && n) {
            float a = v[0] * (float)K_PI / 180, c = cosf(a), q = sinf(a);
            t = k_mat(c, q, -q, c, 0, 0);
            if (n >= 3) t = k_mat_mul(k_mat_mul(k_mat(1, 0, 0, 1, -v[1], -v[2]), t), k_mat(1, 0, 0, 1, v[1], v[2]));
        } else if (!strncmp(s, "skewX", 5) && n) t = k_mat(1, 0, tanf(v[0] * (float)K_PI / 180), 1, 0, 0);
        else if (!strncmp(s, "skewY", 5) && n) t = k_mat(1, tanf(v[0] * (float)K_PI / 180), 0, 1, 0, 0);
        else if (!strncmp(s, "matrix", 6) && n == 6) t = k_mat(v[0], v[1], v[2], v[3], v[4], v[5]);
        m = k_mat_mul(t, m);
        s = close + 1;
    }
    return m;
}

const char *svg_href(const WebNode *n) {
    const char *h = web_attr(n, "href");
    return h ? h : web_attr(n, "xlink:href");
}

/* "#id", "url(#id)" or "file#id" inside this document. */
const WebNode *svg_find(const WebDoc *d, const char *ref) {
    const char *id = ref ? strchr(ref, '#') : NULL;
    if (!id) return NULL;
    size_t k = strcspn(++id, ")\"' ");
    for (const WebNode *n = d->root; n; n = web_next_node(n, d->root))
        if (n->name && n->id && strlen(n->id) == k && !strncmp(n->id, id, k)) return n;
    return NULL;
}

/* ---- shapes ----------------------------------------------------------------------- */

int svg_shape(const Svg *s, const WebNode *n, KPath *p) {
    const char *t = n->name;
    float w = s->vw, h = s->vh, diag = sqrtf((w * w + h * h) / 2);
    if (!strcmp(t, "path")) return web_attr(n, "d") && (k_path_svg(p, web_attr(n, "d")), p->nverbs > 0);
    if (!strcmp(t, "rect")) {
        float x = svg_len(s, n, "x", w, 0), y = svg_len(s, n, "y", h, 0), rw = svg_len(s, n, "width", w, 0), rh = svg_len(s, n, "height", h, 0);
        float rx = svg_len(s, n, "rx", w, -1), ry = svg_len(s, n, "ry", h, -1);
        if (rw <= 0 || rh <= 0) return 0;
        if (rx < 0) rx = ry;
        if (ry < 0) ry = rx;
        rx = K_CLAMP(rx, 0, rw / 2);
        ry = K_CLAMP(ry, 0, rh / 2);
        if (rx > 0 && ry > 0) {
            float ax[4] = {rx, rx, rx, rx}, ay[4] = {ry, ry, ry, ry};
            k_path_round_rect(p, x, y, rw, rh, ax, ay);
        } else {
            k_path_rect(p, x, y, rw, rh);
        }
        return 1;
    }
    if (!strcmp(t, "circle") || !strcmp(t, "ellipse")) {
        float r = svg_len(s, n, "r", diag, 0), rx = t[0] == 'c' ? r : svg_len(s, n, "rx", w, 0), ry = t[0] == 'c' ? r : svg_len(s, n, "ry", h, 0);
        if (rx <= 0 || ry <= 0) return 0;
        k_path_ellipse(p, svg_len(s, n, "cx", w, 0), svg_len(s, n, "cy", h, 0), rx, ry);
        return 1;
    }
    if (!strcmp(t, "line")) {
        k_path_move(p, svg_len(s, n, "x1", w, 0), svg_len(s, n, "y1", h, 0));
        k_path_line(p, svg_len(s, n, "x2", w, 0), svg_len(s, n, "y2", h, 0));
        return 1;
    }
    if (!strcmp(t, "polyline") || !strcmp(t, "polygon")) {
        const char *v = web_attr(n, "points"), *e;
        int k = 0;
        while (v && *v) {
            float q[2];
            int i = 0;
            for (; i < 2; i++) {
                while (*v == ' ' || *v == ',' || *v == '\n' || *v == '\t' || *v == '\r') v++;
                q[i] = (float)K_CLAMP(k_strtod(v, &e), -1e8, 1e8);
                if (e == v) break;
                v = e;
            }
            if (i < 2) break;
            if (k++) k_path_line(p, q[0], q[1]);
            else k_path_move(p, q[0], q[1]);
        }
        if (k && t[4] == 'g') k_path_close(p);
        return k > 1;
    }
    return 0;
}

/* ---- what an element covers --------------------------------------------------------------- */

int svg_spend(Painter *p, int units) {
    if (p->budget < 0) return 0;
    if (!p->budget) p->budget = MAX_COST;
    p->budget -= units;
    if (!p->budget) p->budget = -1;
    return p->budget > 0;
}

void svg_bounds(const Svg *s, const WebNode *n, float b[4]) {
    KPath p = {0};
    Svg in = *s;
    in.collect = &p;
    in.black = 0;
    if (n->style && svg_spend(s->p, 1)) svg_contents(&in, n, k_mat_identity());
    if (!k_path_bounds(&p, b)) memset(b, 0, 4 * sizeof(float));
    k_path_free(&p);
}

RectF svg_region(const Svg *s, const WebNode *n, const char *units, RectF box, float x, float y, float w, float h) {
    const char *u = web_attr(n, units);
    if (u && !strcmp(u, "userSpaceOnUse")) {
        RectF r = {svg_len(s, n, "x", s->vw, x * s->vw), svg_len(s, n, "y", s->vh, y * s->vh), svg_len(s, n, "width", s->vw, w * s->vw), svg_len(s, n, "height", s->vh, h * s->vh)};
        return r;
    }
    RectF r = {box.x + svg_len(s, n, "x", 1, x) * box.w, box.y + svg_len(s, n, "y", 1, y) * box.h, svg_len(s, n, "width", 1, w) * box.w, svg_len(s, n, "height", 1, h) * box.h};
    return r;
}

/* From a style sheet. It turns around the corner of the viewport unless told otherwise. */
static KMat svg_css_transform(const Svg *s, const WebNode *n) {
    const Style *st = n->style;
    float b[4] = {0, 0, s->vw, s->vh};
    Box shape;
    if (st->transform_fill_box) svg_bounds(s, n, b);
    memset(&shape, 0, sizeof(shape));
    shape.style = n->style;
    shape.w = b[2] - b[0];
    shape.h = b[3] - b[1];
    KMat m = web_box_transform(&shape);
    CssLen ox = st->transform_origin[0], oy = st->transform_origin[1];
    if (!st->transform_fill_box && ox.pct == 0.5f && oy.pct == 0.5f && ox.v == 0 && oy.v == 0) {
        float x = shape.w / 2, y = shape.h / 2; /* nobody asked for the middle */
        m = k_mat_mul(k_mat_mul(k_mat(1, 0, 0, 1, x, y), m), k_mat(1, 0, 0, 1, -x, -y));
    }
    return k_mat_mul(k_mat_mul(k_mat(1, 0, 0, 1, -b[0], -b[1]), m), k_mat(1, 0, 0, 1, b[0], b[1]));
}

/* ---- elements ---------------------------------------------------------------------------------- */

void svg_children(Svg *s, const WebNode *n, KMat m) {
    for (const WebNode *c = n->first; c; c = c->next)
        if (c->name) svg_element(s, c, m);
}

static void clip_box(Painter *p, KMat m, float x, float y, float w, float h) {
    KPath path = {0};
    k_path_rect(&path, x, y, w, h);
    k_canvas_clip_path(p->c, &path, m, 0);
    k_path_free(&path);
}

/* A picture from a file in the rectangle `r`; no size there means its own. */
void svg_picture(Svg *s, const char *ref, RectF r, const WebNode *n, KMat m) {
    char *url = !k_strnicmp(ref, "data:", 5) ? k_strdup(ref) : web_url_resolve(s->d->url, ref);
    KCanvas *c = s->p->c;
    float iw, ih;
    KImage *own = NULL;
    const WebImage *im = NULL;
    if (s->d->is_image) { /* must not ask the cache for drawings: it could be asking for this one */
        size_t size;
        u8 *data = web_env_load(s->d->env, url, &size);
        own = data ? k_image_decode(data, size) : NULL;
        k_free(data);
        iw = own ? (float)own->w : 0;
        ih = own ? (float)own->h : 0;
    } else {
        im = web_env_image(s->d->env, url);
        iw = im ? im->w : 0;
        ih = im ? im->h : 0;
    }
    k_free(url);
    if (iw > 0 && ih > 0) {
        float v[4] = {0, 0, iw, ih};
        if (r.w <= 0) r.w = r.h > 0 ? r.h * iw / ih : iw;
        if (r.h <= 0) r.h = r.w * ih / iw;
        int slice;
        KMat t = k_mat_mul(k_mat_mul(svg_fit(n, v, r.w, r.h, &slice), k_mat(1, 0, 0, 1, r.x, r.y)), m);
        KClipState save = k_canvas_save(c);
        KImage *px = own ? own : im->raster;
        if (s->collect) {
            KPath p = {0};
            k_path_rect(&p, r.x, r.y, r.w, r.h);
            k_path_append(s->collect, &p, m);
            k_path_free(&p);
        } else {
            if (slice) clip_box(s->p, m, r.x, r.y, r.w, r.h);
            if (px) {
                KMat q = k_mat_mul(k_mat(iw, 0, 0, ih, 0, 0), t);
                if (web_is_straight(q)) { /* whole pixels */
                    float x0 = floorf(q.e + 0.5f), y0 = floorf(q.f + 0.5f), x1 = floorf(q.e + q.a + 0.5f), y1 = floorf(q.f + q.d + 0.5f);
                    if (x1 > x0 && y1 > y0) q = k_mat(x1 - x0, 0, 0, y1 - y0, x0, y0);
                }
                k_canvas_draw_image(c, px, q, 1, K_BLEND_NORMAL);
            } else {
                web_doc_paint(im->svg, c, t, s->p->cancel);
            }
        }
        k_canvas_restore(c, save);
    }
    k_image_free(own);
    if (im) web_env_image_release(s->d->env, im);
}

/* A nested viewport: <svg> or a <symbol> being used. */
static void viewport(Svg *s, const WebNode *n, KMat m, float w, float h, int clip) {
    float v[4], ow = s->vw, oh = s->vh;
    int slice = 0;
    if (w <= 0 || h <= 0) return;
    KClipState save = k_canvas_save(s->p->c);
    if (clip && !s->collect && !(n->style && n->style->overflow_x == OVER_VISIBLE)) clip_box(s->p, m, 0, 0, w, h);
    s->vw = w;
    s->vh = h;
    if (svg_view_box(n, v)) {
        m = k_mat_mul(svg_fit(n, v, w, h, &slice), m);
        s->vw = v[2];
        s->vh = v[3];
    }
    svg_children(s, n, m);
    s->vw = ow;
    s->vh = oh;
    k_canvas_restore(s->p->c, save);
}

/* HTML inside a drawing was laid out with the document. */
static void foreign(Svg *s, const WebNode *n, KMat m) {
    float x = svg_len(s, n, "x", s->vw, 0), y = svg_len(s, n, "y", s->vh, 0), w = svg_len(s, n, "width", s->vw, 0), h = svg_len(s, n, "height", s->vh, 0);
    if (!n->box || w <= 0 || h <= 0 || s->black) return;
    if (s->collect) {
        KPath p = {0};
        k_path_rect(&p, x, y, w, h);
        k_path_append(s->collect, &p, m);
        k_path_free(&p);
        return;
    }
    KMat was = s->p->m;
    KClipState save = k_canvas_save(s->p->c);
    s->p->m = k_mat_mul(k_mat(1, 0, 0, 1, x, y), m);
    if (n->style->overflow_x != OVER_VISIBLE) clip_box(s->p, s->p->m, 0, 0, w, h);
    if (s->d->vertical) s->p->m = k_mat_mul(k_mat(0, 1, -1, 0, w, 0), s->p->m);
    web_painter_update(s->p);
    web_paint_box(s->p, n->box, 0, 0);
    s->p->m = was;
    k_canvas_restore(s->p->c, save);
    web_painter_update(s->p);
}

static int understood(const WebNode *c) {
    const char *lang = web_attr(c, "systemlanguage"), *ext = web_attr(c, "requiredextensions");
    return !(ext && *ext) && (!lang || strstr(lang, "en"));
}

void svg_contents(Svg *s, const WebNode *n, KMat m) {
    const Style *st = n->style;
    const char *t = n->name;
    if (!strcmp(t, "g") || !strcmp(t, "a")) {
        svg_children(s, n, m);
    } else if (!strcmp(t, "switch")) {
        for (const WebNode *c = n->first; c; c = c->next)
            if (c->name && understood(c)) {
                svg_element(s, c, m);
                break;
            }
    } else if (!strcmp(t, "svg")) {
        KMat q = k_mat_mul(k_mat(1, 0, 0, 1, svg_len(s, n, "x", s->vw, 0), svg_len(s, n, "y", s->vh, 0)), m);
        viewport(s, n, q, svg_len(s, n, "width", s->vw, s->vw), svg_len(s, n, "height", s->vh, s->vh), 1);
    } else if (!strcmp(t, "use")) {
        const WebNode *to = svg_find(s->d, svg_href(n));
        KMat q = k_mat_mul(k_mat(1, 0, 0, 1, svg_len(s, n, "x", s->vw, 0), svg_len(s, n, "y", s->vh, 0)), m);
        const Style *use = s->use, *home = s->home;
        if (to && to->parent && to->parent->style) s->use = st, s->home = to->parent->style;
        if (to && (!strcmp(to->name, "symbol") || !strcmp(to->name, "svg")))
            viewport(s, to, q, svg_len(s, n, "width", s->vw, s->vw), svg_len(s, n, "height", s->vh, s->vh), 1);
        else if (to && to->ns == WEB_NS_SVG)
            svg_element(s, to, q);
        s->use = use;
        s->home = home;
    } else if (!strcmp(t, "image")) {
        RectF r = {svg_len(s, n, "x", s->vw, 0), svg_len(s, n, "y", s->vh, 0), svg_len(s, n, "width", s->vw, 0), svg_len(s, n, "height", s->vh, 0)};
        if (st->visibility == VIS_VISIBLE && svg_href(n) && !s->black) svg_picture(s, svg_href(n), r, n, m);
    } else if (!strcmp(t, "text")) {
        svg_text(s, n, m);
    } else if (!strcmp(t, "foreignobject")) {
        foreign(s, n, m);
    } else {
        KPath p = {0};
        if (st->visibility == VIS_VISIBLE && svg_shape(s, n, &p)) {
            svg_draw_path(s, st, &p, m);
            svg_markers(s, n, &p, m);
        }
        k_path_free(&p);
    }
}

void svg_element(Svg *s, const WebNode *n, KMat m) {
    static const char *const never[] = {"defs", "symbol", "clippath", "mask", "lineargradient", "radialgradient", "pattern", "marker",
                                        "title", "desc", "metadata", "style", "script", "filter", "font"};
    const Style *st = n->style;
    Painter *p = s->p;
    if (!st || st->display == DISP_NONE || n->ns != WEB_NS_SVG || p->svg_depth > MAX_DEPTH || p->depth > WEB_MAX_NESTING || !svg_spend(p, 1)) return;
    if (!s->collect && (p->c->clip.x0 >= p->c->clip.x1 || p->c->clip.y0 >= p->c->clip.y1)) return;
    for (int i = 0; i < K_COUNT(never); i++)
        if (!strcmp(n->name, never[i])) return;
    p->svg_depth++;
    m = k_mat_mul(st->transform.n ? svg_css_transform(s, n) : svg_transform(web_attr(n, "transform")), m);
    int effect = !s->collect && web_has_effect(st);
    if (effect && svg_spend(p, 200)) {
        Box shape; /* effects ask a box for its edges: it has none */
        Effect fx;
        KMat was = p->m;
        float b[4], vw = p->vw, vh = p->vh, reach = st->filter.n ? web_filter_reach(st) : 0;
        memset(&shape, 0, sizeof(shape));
        svg_bounds(s, n, b);
        RectF box = {b[0], b[1], b[2] - b[0], b[3] - b[1]}, ink = box;
        float line = st->filter.n ? reach + css_px(st->stroke_width, s->vw) * 2 + box.w * 0.2f + box.h * 0.2f : 1e6f;
        ink.x -= line, ink.y -= line, ink.w += 2 * line, ink.h += 2 * line;
        p->m = m;
        p->vw = s->vw;
        p->vh = s->vh;
        if (web_effect_begin(p, st, box, &shape, web_device_rect(p, ink), &fx)) {
            p->m = was;
            svg_contents(s, n, m);
            p->m = m;
        }
        web_effect_end(p, &fx, box);
        p->vw = vw;
        p->vh = vh;
        p->m = was;
        web_painter_update(p);
    } else {
        svg_contents(s, n, m);
    }
    p->svg_depth--;
}

void web_svg_paint(Painter *p, const WebNode *n, KMat m, float w, float h) {
    Svg s;
    memset(&s, 0, sizeof(s));
    s.p = p;
    s.d = p->d;
    KMat was = p->m;
    p->m = m;
    viewport(&s, n, m, w, h, 0);
    p->m = was;
}

/* Loads the fonts the drawings of a document need: painting may not. */
void web_svg_fonts(WebDoc *d) { svg_shape_text(d); }
