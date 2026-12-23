/*
 * SVG drawing straight from the document tree. Presentation attributes have
 * already become style in the cascade; geometry is read here.
 */
#include "web/svg/svg.h"
#include "web/paint/paint.h"

#include <math.h>

#define MAX_DEPTH 48       /* nesting, <use> included */
#define MAX_ELEMENTS 400000 /* <use> can multiply a small file enormously */

typedef struct Svg {
    const WebDoc *d;
    const WebNode *root;
    KCanvas *c;
    int depth, budget;
    float vw, vh;          /* size of the nearest viewport, for percentages */
    const Style *use, *home; /* inside a <use>: its style, and that of the place where the target was written */
} Svg;

/* ---- attributes -------------------------------------------------------------- */

static float unit_length(const char *s, const char **end, float basis, float em) {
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

static float len(const Svg *s, const WebNode *n, const char *name, float basis, float fallback) {
    const char *v = web_attr(n, name), *e;
    if (!v) return fallback;
    while (*v == ' ') v++;
    float r = unit_length(v, &e, basis, n->style ? n->style->font_size : 16);
    (void)s;
    return e == v ? fallback : r;
}

static int numbers(const char *s, float *out, int max) {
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

static int view_box(const WebNode *n, float v[4]) {
    return numbers(web_attr(n, "viewbox"), v, 4) == 4 && v[2] > 0 && v[3] > 0;
}

void web_svg_size(const WebNode *n, float *w, float *h, float *ratio) {
    float v[4];
    const char *a = web_attr(n, "width"), *b = web_attr(n, "height"), *e;
    *w = a && !strchr(a, '%') ? unit_length(a, &e, 0, 16) : 0;
    *h = b && !strchr(b, '%') ? unit_length(b, &e, 0, 16) : 0;
    *w = K_CLAMP(*w, 0, 1e5f);
    *h = K_CLAMP(*h, 0, 1e5f);
    *ratio = *w > 0 && *h > 0 ? *w / *h : view_box(n, v) ? v[2] / v[3] : 0;
    if (*ratio > 0 && *w > 0 && *h <= 0) *h = *w / *ratio;
    if (*ratio > 0 && *h > 0 && *w <= 0) *w = *h * *ratio;
}

/* Maps a viewBox onto a viewport of w x h. */
static KMat fit(const WebNode *n, const float v[4], float w, float h, int *slice) {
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

static KMat transform_of(const char *s) {
    KMat m = k_mat_identity();
    for (int guard = 0; s && *s && guard < 256; guard++) {
        while (*s == ' ' || *s == ',' || *s == '\n' || *s == '\t' || *s == '\r') s++;
        const char *open = strchr(s, '('), *close = open ? strchr(open, ')') : NULL;
        float v[6];
        if (!close) break;
        int n = numbers(open + 1, v, 6);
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

static const char *href(const WebNode *n) {
    const char *h = web_attr(n, "href");
    return h ? h : web_attr(n, "xlink:href");
}

/* "#id", "url(#id)" or "file#id" inside this document. */
static const WebNode *find(const Svg *s, const char *ref) {
    const char *id = ref ? strchr(ref, '#') : NULL;
    if (!id) return NULL;
    size_t k = strcspn(++id, ")\"' ");
    for (const WebNode *n = s->d->root; n; n = web_next_node(n, s->d->root))
        if (n->name && n->id && strlen(n->id) == k && !strncmp(n->id, id, k)) return n;
    return NULL;
}

/* ---- shapes ----------------------------------------------------------------------- */

static int shape(const Svg *s, const WebNode *n, KPath *p) {
    const char *t = n->name;
    float w = s->vw, h = s->vh, diag = sqrtf((w * w + h * h) / 2);
    if (!strcmp(t, "path")) return web_attr(n, "d") && (k_path_svg(p, web_attr(n, "d")), p->nverbs > 0);
    if (!strcmp(t, "rect")) {
        float x = len(s, n, "x", w, 0), y = len(s, n, "y", h, 0), rw = len(s, n, "width", w, 0), rh = len(s, n, "height", h, 0);
        float rx = len(s, n, "rx", w, -1), ry = len(s, n, "ry", h, -1);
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
        float r = len(s, n, "r", diag, 0), rx = t[0] == 'c' ? r : len(s, n, "rx", w, 0), ry = t[0] == 'c' ? r : len(s, n, "ry", h, 0);
        if (rx <= 0 || ry <= 0) return 0;
        k_path_ellipse(p, len(s, n, "cx", w, 0), len(s, n, "cy", h, 0), rx, ry);
        return 1;
    }
    if (!strcmp(t, "line")) {
        k_path_move(p, len(s, n, "x1", w, 0), len(s, n, "y1", h, 0));
        k_path_line(p, len(s, n, "x2", w, 0), len(s, n, "y2", h, 0));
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

/* ---- paint servers -------------------------------------------------------------------- */

/* Gradients inherit what they lack from the one they refer to. */
static const char *inherited_attr(const Svg *s, const WebNode *g, const char *name) {
    for (int i = 0; g && i < 8; i++) {
        const char *v = web_attr(g, name);
        if (v) return v;
        g = find(s, href(g));
    }
    return NULL;
}

static float grad_len(const Svg *s, const WebNode *g, const char *name, int box, float basis, float fallback) {
    const char *v = inherited_attr(s, g, name), *e;
    if (!v) return fallback * (box ? 1 : basis);
    float r = unit_length(v, &e, box ? 1 : basis, 16);
    return e == v ? fallback * (box ? 1 : basis) : r;
}

static int gradient(const Svg *s, const WebNode *g, const Style *st, const KPath *p, KMat m, float alpha, KPaint *out) {
    CssStop stops[64];
    int n = 0, linear = !strcmp(g->name, "lineargradient");
    const WebNode *from = g;
    if (!linear && strcmp(g->name, "radialgradient")) return 0;
    for (int hop = 0; from && hop < 8 && !n; hop++) {
        for (const WebNode *c = from->first; c && n < 64; c = c->next) {
            if (!c->name || strcmp(c->name, "stop") || !c->style) continue;
            const char *o = web_attr(c, "offset"), *e = o;
            memset(&stops[n], 0, sizeof(stops[n]));
            float at = o ? (float)k_strtod(o, &e) : 0;
            if (o && *e == '%') at /= 100;
            u32 col = web_color(c->style->stop_color, c->style);
            stops[n].color.v = (col & 0xFFFFFF) | (u32)((float)(col >> 24) * K_CLAMP(c->style->stop_opacity * alpha, 0, 1) + 0.5f) << 24;
            stops[n++].at.pct = K_CLAMP(at, 0, 1);
        }
        from = find(s, href(from));
    }
    if (!n) return 0;
    const char *units = inherited_attr(s, g, "gradientunits"), *spread = inherited_attr(s, g, "spreadmethod");
    int box = !units || strcmp(units, "userSpaceOnUse");
    float b[4];
    KMat local = transform_of(inherited_attr(s, g, "gradienttransform"));
    if (box) {
        if (!k_path_bounds(p, b) || b[2] <= b[0] || b[3] <= b[1]) return 0;
        local = k_mat_mul(local, k_mat(b[2] - b[0], 0, 0, b[3] - b[1], b[0], b[1]));
    }
    CssImage im;
    memset(&im, 0, sizeof(im));
    im.stops = stops;
    im.nstops = n;
    im.repeating = spread && !strcmp(spread, "repeat");
    /* the shared code draws a ramp over the unit square: aim it with the matrix */
    RectF unit = {0, 0, 1, 1};
    if (linear) {
        float x1 = grad_len(s, g, "x1", box, s->vw, 0), y1 = grad_len(s, g, "y1", box, s->vh, 0);
        float x2 = grad_len(s, g, "x2", box, s->vw, 1), y2 = grad_len(s, g, "y2", box, s->vh, 0), dx = x2 - x1, dy = y2 - y1;
        if (dx == 0 && dy == 0) {
            *out = k_solid(stops[n - 1].color.v);
            return 1;
        }
        im.kind = IMG_LINEAR;
        im.angle = 90;
        local = k_mat_mul(k_mat(dx, dy, -dy, dx, x1, y1), local);
    } else {
        float diag = sqrtf((s->vw * s->vw + s->vh * s->vh) / 2);
        float cx = grad_len(s, g, "cx", box, s->vw, 0.5f), cy = grad_len(s, g, "cy", box, s->vh, 0.5f), r = grad_len(s, g, "r", box, diag, 0.5f);
        im.kind = IMG_RADIAL;
        im.extent = EXTENT_SIZE;
        im.circle = 1;
        im.size[0].v = 1;
        r = K_MAX(r, 1e-6f);
        local = k_mat_mul(k_mat(r, 0, 0, r, cx, cy), local);
    }
    return web_gradient_paint(&im, st, unit, k_mat_mul(local, m), out);
}

/* 1 when there is something to paint with. */
static int paint_for(const Svg *s, const CssPaint *p, const Style *st, const KPath *path, KMat m, float alpha, KPaint *out) {
    if (p->none && !p->url) return 0;
    if (p->url) {
        const WebNode *g = find(s, p->url);
        if (g && gradient(s, g, st, path, m, alpha, out)) return 1;
        /* patterns are not supported: the colour given to fall back on, if any */
        if (p->none || (g && strcmp(g->name, "pattern"))) return 0;
    }
    *out = k_solid(web_color(p->color, st));
    out->alpha = K_CLAMP(alpha, 0, 1);
    return out->color >> 24 != 0;
}

static void release(KPaint *p) {
    if (p->shader) web_gradient_free(p);
}

/* Styles were computed where the elements are written. A paint equal to the one inherited there is taken for inherited. */
static int inherited_paint(const CssPaint *a, const CssPaint *b) {
    return a->none == b->none && a->url == b->url && !memcmp(&a->color, &b->color, sizeof(a->color));
}

static void draw_path(const Svg *s, const Style *st, const KPath *p, KMat m) {
    KPaint paint;
    const CssPaint *fill = &st->fill, *stroke = &st->stroke;
    if (s->use && inherited_paint(fill, &s->home->fill)) fill = &s->use->fill;
    if (s->use && inherited_paint(stroke, &s->home->stroke)) stroke = &s->use->stroke;
    if (paint_for(s, fill, st, p, m, st->fill_opacity, &paint)) {
        k_canvas_fill_path(s->c, p, m, st->fill_evenodd, &paint);
        release(&paint);
    }
    float width = css_px(st->stroke_width, sqrtf((s->vw * s->vw + s->vh * s->vh) / 2));
    if (width <= 0 || !paint_for(s, stroke, st, p, m, st->stroke_opacity, &paint)) return;
    float dash[32], sum = 0;
    int nd = K_MIN(st->dash.n, 32);
    for (int i = 0; i < nd; i++) sum += dash[i] = K_MAX(css_px(((const CssLen *)st->dash.v)[i], s->vw), 0);
    KStroke k = {width, st->miter, (KCap)st->line_cap, (KJoin)st->line_join, sum > 0 ? dash : NULL, sum > 0 ? nd : 0, css_px(st->dash_offset, s->vw)};
    k_canvas_stroke_path(s->c, p, m, &k, &paint);
    release(&paint);
}

/* ---- text -------------------------------------------------------------------------------- */

typedef struct TextPen { float x, y; int space; } TextPen;

static float text_width(const Svg *s, const WebNode *n, int *space) {
    float w = 0;
    for (const WebNode *c = n->first; c; c = c->next) {
        if (c->name) {
            if (c->style && c->style->display != DISP_NONE && !web_attr(c, "x")) w += text_width(s, c, space);
            continue;
        }
        const char *p = c->text, *e = p + c->text_len;
        while (p < e) {
            u32 cp = k_utf8_next(&p, e);
            if (cp <= ' ') {
                if (*space) continue;
                cp = ' ';
            }
            *space = cp == ' ';
            int f = web_face_find(s->d, n->style, cp);
            if (f >= 0) w += k_font_advance(s->d->faces[f]->font, k_font_glyph(s->d->faces[f]->font, cp)) * n->style->font_size + css_px(n->style->letter_spacing, 0);
        }
    }
    return w;
}

static void text(Svg *s, const WebNode *n, KMat m, TextPen *pen) {
    const Style *st = n->style;
    float v[1];
    if (!st || st->display == DISP_NONE || s->depth > MAX_DEPTH) return;
    int moved = web_attr(n, "x") || web_attr(n, "y") || !strcmp(n->name, "text");
    if (numbers(web_attr(n, "x"), v, 1)) pen->x = len(s, n, "x", s->vw, 0);
    if (numbers(web_attr(n, "y"), v, 1)) pen->y = len(s, n, "y", s->vh, 0);
    if (numbers(web_attr(n, "dx"), v, 1)) pen->x += len(s, n, "dx", s->vw, 0);
    if (numbers(web_attr(n, "dy"), v, 1)) pen->y += len(s, n, "dy", s->vh, 0);
    if (moved && st->text_anchor) {
        int space = 1;
        pen->x -= text_width(s, n, &space) * (st->text_anchor == 1 ? 0.5f : 1);
    }
    if (moved) pen->space = 1;
    s->depth++;
    KPath path = {0};
    for (const WebNode *c = n->first; c; c = c->next) {
        if (c->name) {
            text(s, c, m, pen);
            continue;
        }
        const char *p = c->text, *e = p + c->text_len;
        while (p < e) {
            u32 cp = k_utf8_next(&p, e);
            if (cp <= ' ') {
                if (pen->space) continue;
                cp = ' ';
            }
            pen->space = cp == ' ';
            int f = web_face_find(s->d, st, cp);
            if (f < 0) continue;
            const Face *face = s->d->faces[f];
            int g = k_font_glyph(face->font, cp);
            KPath one = {0};
            float z = st->font_size;
            if (k_font_outline(face->font, g, &one)) k_path_append(&path, &one, k_mat(z, 0, face->oblique ? z * 0.2f : 0, -z, pen->x, pen->y));
            k_path_free(&one);
            pen->x += k_font_advance(face->font, g) * z + css_px(st->letter_spacing, 0);
        }
    }
    if (path.nverbs && st->visibility == VIS_VISIBLE) draw_path(s, st, &path, m);
    k_path_free(&path);
    s->depth--;
}

/* ---- elements ---------------------------------------------------------------------------------- */

static void element(Svg *s, const WebNode *n, KMat m);

static void children(Svg *s, const WebNode *n, KMat m) {
    for (const WebNode *c = n->first; c; c = c->next)
        if (c->name) element(s, c, m);
}

static void clip_children(const Svg *s, const WebNode *n, KPath *out, KMat m, int depth) {
    for (const WebNode *c = n->first; c && depth < 8; c = c->next) {
        if (!c->name) continue;
        KMat t = k_mat_mul(transform_of(web_attr(c, "transform")), m);
        KPath p = {0};
        const WebNode *target = !strcmp(c->name, "use") ? find(s, href(c)) : NULL;
        if (target) {
            t = k_mat_mul(k_mat(1, 0, 0, 1, len(s, c, "x", s->vw, 0), len(s, c, "y", s->vh, 0)), t);
            t = k_mat_mul(transform_of(web_attr(target, "transform")), t);
        }
        if (shape(s, target ? target : c, &p)) k_path_append(out, &p, t);
        else if (!strcmp(c->name, "g")) clip_children(s, c, out, t, depth + 1);
        k_path_free(&p);
    }
}

static void bounds_of(const Svg *s, const WebNode *n, float b[4], int depth) {
    KPath p = {0};
    clip_children(s, n, &p, k_mat_identity(), depth);
    if (!p.nverbs) shape(s, n, &p);
    if (!k_path_bounds(&p, b)) memset(b, 0, 4 * sizeof(float));
    k_path_free(&p);
}

static void clip_with(Svg *s, const WebNode *n, const char *ref, KMat m) {
    const WebNode *c = find(s, ref);
    if (!c || strcmp(c->name, "clippath")) return;
    const char *units = web_attr(c, "clippathunits");
    KMat t = k_mat_mul(transform_of(web_attr(c, "transform")), m);
    if (units && !strcmp(units, "objectBoundingBox")) {
        float b[4];
        bounds_of(s, n, b, 0);
        t = k_mat_mul(k_mat(b[2] - b[0], 0, 0, b[3] - b[1], b[0], b[1]), t);
    }
    KPath p = {0};
    clip_children(s, c, &p, k_mat_identity(), 0);
    int evenodd = 0;
    for (const WebNode *k = c->first; k; k = k->next) evenodd |= k->style && k->style->clip_evenodd;
    if (p.nverbs) k_canvas_clip_path(s->c, &p, t, evenodd);
    else s->c->clip.x1 = s->c->clip.x0; /* an empty clip hides everything */
    k_path_free(&p);
}

static void image(Svg *s, const WebNode *n, KMat m) {
    const char *ref = href(n);
    if (!ref) return;
    char *url = !k_strnicmp(ref, "data:", 5) ? k_strdup(ref) : web_url_resolve(s->d->url, ref);
    float iw, ih, x = len(s, n, "x", s->vw, 0), y = len(s, n, "y", s->vh, 0);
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
        float w = len(s, n, "width", s->vw, 0), h = len(s, n, "height", s->vh, 0), v[4] = {0, 0, iw, ih};
        if (w <= 0) w = h > 0 ? h * iw / ih : iw;
        if (h <= 0) h = w * ih / iw;
        int slice;
        KMat t = k_mat_mul(k_mat_mul(fit(n, v, w, h, &slice), k_mat(1, 0, 0, 1, x, y)), m);
        KClipState save = k_canvas_save(s->c);
        if (slice) {
            KPath p = {0};
            k_path_rect(&p, x, y, w, h);
            k_canvas_clip_path(s->c, &p, m, 0);
            k_path_free(&p);
        }
        KImage *px = own ? own : im->raster;
        if (px) {
            KMat q = k_mat_mul(k_mat(iw, 0, 0, ih, 0, 0), t);
            if (web_is_straight(q)) { /* whole pixels */
                float x0 = floorf(q.e + 0.5f), y0 = floorf(q.f + 0.5f), x1 = floorf(q.e + q.a + 0.5f), y1 = floorf(q.f + q.d + 0.5f);
                if (x1 > x0 && y1 > y0) q = k_mat(x1 - x0, 0, 0, y1 - y0, x0, y0);
            }
            k_canvas_draw_image(s->c, px, q, 1, K_BLEND_NORMAL);
        } else {
            web_doc_paint(im->svg, s->c, t, NULL);
        }
        k_canvas_restore(s->c, save);
    }
    k_image_free(own);
    if (im) web_env_image_release(s->d->env, im);
}

/* A nested viewport: <svg> or a <symbol> being used. */
static void viewport(Svg *s, const WebNode *n, KMat m, float w, float h, int clip) {
    float v[4], ow = s->vw, oh = s->vh;
    int slice = 0;
    if (w <= 0 || h <= 0) return;
    KClipState save = k_canvas_save(s->c);
    if (clip) {
        KPath p = {0};
        k_path_rect(&p, 0, 0, w, h);
        k_canvas_clip_path(s->c, &p, m, 0);
        k_path_free(&p);
    }
    s->vw = w;
    s->vh = h;
    if (view_box(n, v)) {
        m = k_mat_mul(fit(n, v, w, h, &slice), m);
        s->vw = v[2];
        s->vh = v[3];
    }
    children(s, n, m);
    s->vw = ow;
    s->vh = oh;
    k_canvas_restore(s->c, save);
}

static void element(Svg *s, const WebNode *n, KMat m) {
    static const char *const never[] = {"defs", "symbol", "clippath", "mask", "lineargradient", "radialgradient", "pattern", "marker",
                                        "title", "desc", "metadata", "style", "script", "filter", "font", "foreignobject"};
    const Style *st = n->style;
    if (!st || st->display == DISP_NONE || s->depth > MAX_DEPTH || --s->budget < 0) return;
    if (s->c->clip.x0 >= s->c->clip.x1 || s->c->clip.y0 >= s->c->clip.y1) return;
    for (int i = 0; i < K_COUNT(never); i++)
        if (!strcmp(n->name, never[i])) return;
    s->depth++;
    m = k_mat_mul(transform_of(web_attr(n, "transform")), m);
    KClipState save = k_canvas_save(s->c);
    if (st->clip_path) clip_with(s, n, st->clip_path, m);
    KCanvas *old = s->c, layer;
    int faded = st->opacity < 1;
    if (faded) {
        layer = k_canvas_layer_begin(s->c);
        s->c = &layer;
    }
    const char *t = n->name;
    if (!strcmp(t, "g") || !strcmp(t, "a")) {
        children(s, n, m);
    } else if (!strcmp(t, "switch")) {
        for (const WebNode *c = n->first; c; c = c->next)
            if (c->name && strcmp(c->name, "foreignobject")) {
                element(s, c, m);
                break;
            }
    } else if (!strcmp(t, "svg")) {
        KMat q = k_mat_mul(k_mat(1, 0, 0, 1, len(s, n, "x", s->vw, 0), len(s, n, "y", s->vh, 0)), m);
        viewport(s, n, q, len(s, n, "width", s->vw, s->vw), len(s, n, "height", s->vh, s->vh), 1);
    } else if (!strcmp(t, "use")) {
        const WebNode *to = find(s, href(n));
        KMat q = k_mat_mul(k_mat(1, 0, 0, 1, len(s, n, "x", s->vw, 0), len(s, n, "y", s->vh, 0)), m);
        const Style *use = s->use, *home = s->home;
        if (to && to->parent && to->parent->style) s->use = st, s->home = to->parent->style;
        if (to && (!strcmp(to->name, "symbol") || !strcmp(to->name, "svg")))
            viewport(s, to, q, len(s, n, "width", s->vw, s->vw), len(s, n, "height", s->vh, s->vh), 1);
        else if (to && to->ns == WEB_NS_SVG)
            element(s, to, q);
        s->use = use;
        s->home = home;
    } else if (!strcmp(t, "image")) {
        if (st->visibility == VIS_VISIBLE) image(s, n, m);
    } else if (!strcmp(t, "text")) {
        TextPen pen = {0, 0, 1};
        text(s, n, m, &pen);
    } else {
        KPath p = {0};
        if (st->visibility == VIS_VISIBLE && shape(s, n, &p)) draw_path(s, st, &p, m);
        k_path_free(&p);
    }
    if (faded) {
        s->c = old;
        k_canvas_layer_end(s->c, &layer, K_CLAMP(st->opacity, 0, 1), K_BLEND_NORMAL);
    }
    k_canvas_restore(s->c, save);
    s->depth--;
}

void web_svg_paint(const WebDoc *d, const WebNode *n, KCanvas *c, KMat m, float w, float h) {
    Svg s = {d, n, c, 0, MAX_ELEMENTS, w, h, NULL, NULL};
    viewport(&s, n, m, w, h, 0);
}

/* Loads the fonts the drawings of a document need: painting may not. */
void web_svg_fonts(WebDoc *d) {
    for (const WebNode *n = d->root; n; n = web_next_node(n, d->root)) {
        const WebNode *up = n->parent;
        if (n->name || !up || up->ns != WEB_NS_SVG || !up->style) continue;
        for (const char *p = n->text, *e = p + n->text_len; p < e;) web_face_for(d, up->style, NULL, k_utf8_next(&p, e), -1);
    }
}
