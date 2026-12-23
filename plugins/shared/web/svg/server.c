/* Filling and stroking: colours, gradients, patterns. */
#include "web/svg/draw.h"

#include <math.h>

/* Gradients and patterns inherit what they lack from the one they refer to. */
static const char *inherited_attr(const Svg *s, const WebNode *g, const char *name) {
    for (int i = 0; g && i < 8; i++) {
        const char *v = web_attr(g, name);
        if (v) return v;
        g = svg_find(s->d, svg_href(g));
    }
    return NULL;
}

static float server_len(const Svg *s, const WebNode *g, const char *name, int box, float basis, float fallback) {
    const char *v = inherited_attr(s, g, name), *e;
    if (!v) return fallback * (box ? 1 : basis);
    float r = svg_unit_length(v, &e, box ? 1 : basis, 16);
    return e == v ? fallback * (box ? 1 : basis) : r;
}

static int gradient(const Svg *s, const WebNode *g, const KPath *p, KMat m, float alpha, KPaint *out) {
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
        from = svg_find(s->d, svg_href(from));
    }
    if (!n) return 0;
    const char *units = inherited_attr(s, g, "gradientunits"), *spread = inherited_attr(s, g, "spreadmethod");
    int box = !units || strcmp(units, "userSpaceOnUse");
    float b[4];
    KMat local = svg_transform(inherited_attr(s, g, "gradienttransform"));
    if (box) {
        if (!k_path_bounds(p, b) || b[2] <= b[0] || b[3] <= b[1]) return 0;
        local = k_mat_mul(local, k_mat(b[2] - b[0], 0, 0, b[3] - b[1], b[0], b[1]));
    }
    CssImage im;
    memset(&im, 0, sizeof(im));
    im.stops = stops;
    im.nstops = n;
    im.repeating = spread && !strcmp(spread, "repeat") ? 1 : spread && !strcmp(spread, "reflect") ? 2 : 0;
    /* the shared code draws a ramp over the unit square: aim it with the matrix */
    RectF unit = {0, 0, 1, 1};
    if (linear) {
        float x1 = server_len(s, g, "x1", box, s->vw, 0), y1 = server_len(s, g, "y1", box, s->vh, 0);
        float x2 = server_len(s, g, "x2", box, s->vw, 1), y2 = server_len(s, g, "y2", box, s->vh, 0), dx = x2 - x1, dy = y2 - y1;
        if (dx == 0 && dy == 0) {
            *out = k_solid(stops[n - 1].color.v);
            return 1;
        }
        im.kind = IMG_LINEAR;
        im.angle = 90;
        local = k_mat_mul(k_mat(dx, dy, -dy, dx, x1, y1), local);
    } else {
        float diag = sqrtf((s->vw * s->vw + s->vh * s->vh) / 2);
        float cx = server_len(s, g, "cx", box, s->vw, 0.5f), cy = server_len(s, g, "cy", box, s->vh, 0.5f), r = server_len(s, g, "r", box, diag, 0.5f);
        im.kind = IMG_RADIAL;
        im.extent = EXTENT_SIZE;
        im.circle = 1;
        im.size[0].v = 1;
        r = K_MAX(r, 1e-6f);
        if (inherited_attr(s, g, "fx")) im.focus[0] = (server_len(s, g, "fx", box, s->vw, 0.5f) - cx) / r;
        if (inherited_attr(s, g, "fy")) im.focus[1] = (server_len(s, g, "fy", box, s->vh, 0.5f) - cy) / r;
        if (inherited_attr(s, g, "fr")) im.focus[2] = K_CLAMP(server_len(s, g, "fr", box, diag, 0) / r, 0, 1);
        local = k_mat_mul(k_mat(r, 0, 0, r, cx, cy), local);
    }
    return web_gradient_paint(&im, NULL, unit, k_mat_mul(local, m), out);
}

/* ---- patterns ------------------------------------------------------------------------- */

typedef struct Tile {
    KMat inv;          /* device to the pixels of the tile */
    int w, h;
    u32 *px;
} Tile;

static u32 between(u32 a, u32 b, u32 t) { return k_scale_px(a, 255 - t) + k_scale_px(b, t); }

static void tile_row(void *ctx, int x, int y, int n, u32 *out) {
    const Tile *t = ctx;
    for (int i = 0; i < n; i++) {
        KPt q = k_mat_apply(t->inv, (float)(x + i) + 0.5f, (float)y + 0.5f);
        float u = q.x - 0.5f, v = q.y - 0.5f;
        u -= floorf(u / (float)t->w) * (float)t->w;
        v -= floorf(v / (float)t->h) * (float)t->h;
        int x0 = K_CLAMP((int)u, 0, t->w - 1), y0 = K_CLAMP((int)v, 0, t->h - 1), x1 = x0 + 1 == t->w ? 0 : x0 + 1, y1 = y0 + 1 == t->h ? 0 : y0 + 1;
        u32 fx = (u32)((u - (float)x0) * 255 + 0.5f), fy = (u32)((v - (float)y0) * 255 + 0.5f);
        const u32 *a = t->px + (size_t)y0 * (size_t)t->w, *b = t->px + (size_t)y1 * (size_t)t->w;
        out[i] = between(between(a[x0], a[x1], K_MIN(fx, 255u)), between(b[x0], b[x1], K_MIN(fx, 255u)), K_MIN(fy, 255u));
    }
}

static void free_tile(Tile *t) {
    k_free(t->px);
    k_free(t);
}

static int pattern(const Svg *s, const WebNode *g, const KPath *path, KMat m, float alpha, KPaint *out) {
    if (strcmp(g->name, "pattern") || !svg_spend(s->p, 200)) return 0;
    const WebNode *from = g, *view = NULL;
    float b[4], v[4];
    for (int hop = 0; from && hop < 8; hop++) { /* the first that draws something */
        const WebNode *c = from->first;
        if (!view && svg_view_box(from, v)) view = from;
        while (c && !c->name) c = c->next;
        if (c) break;
        from = svg_find(s->d, svg_href(from));
    }
    const char *units = inherited_attr(s, g, "patternunits"), *inner = inherited_attr(s, g, "patterncontentunits");
    int box = !units || strcmp(units, "userSpaceOnUse"), content_box = inner && !strcmp(inner, "objectBoundingBox");
    if (!from || !k_path_bounds(path, b)) return 0;
    float bw = b[2] - b[0], bh = b[3] - b[1];
    if ((box || content_box) && (bw <= 0 || bh <= 0)) return 0;
    float x = server_len(s, g, "x", box, s->vw, 0), y = server_len(s, g, "y", box, s->vh, 0);
    float w = server_len(s, g, "width", box, s->vw, 0), h = server_len(s, g, "height", box, s->vh, 0);
    if (box) x = b[0] + x * bw, y = b[1] + y * bh, w *= bw, h *= bh;
    if (w <= 0 || h <= 0) return 0;
    KMat to = k_mat_mul(svg_transform(inherited_attr(s, g, "patterntransform")), m), inv;
    float sx = hypotf(to.a, to.b), sy = hypotf(to.c, to.d);
    Tile *t = k_alloc(sizeof(*t));
    t->w = (int)K_CLAMP(w * sx + 0.5f, 1, 2000);
    t->h = (int)K_CLAMP(h * sy + 0.5f, 1, 2000);
    float kx = (float)t->w / w, ky = (float)t->h / h;
    KMat px = k_mat(kx, 0, 0, ky, -x * kx, -y * ky), draw = px; /* pattern space to the tile */
    if (!k_mat_invert(to, &inv)) {
        k_free(t);
        return 0;
    }
    t->inv = k_mat_mul(inv, px);
    t->px = k_alloc((size_t)t->w * (size_t)t->h * sizeof(u32));
    Svg in = *s;
    Painter p = *s->p;
    KCanvas c;
    int slice;
    if (view) draw = k_mat_mul(k_mat_mul(svg_fit(view, v, w, h, &slice), k_mat(1, 0, 0, 1, x, y)), px), in.vw = v[2], in.vh = v[3];
    else if (content_box) draw = k_mat_mul(k_mat(bw, 0, 0, bh, b[0], b[1]), px);
    k_canvas_init(&c, t->px, t->w, 0, 0, t->w, t->h);
    in.p = &p;
    in.use = in.home = NULL;
    p.c = &c;
    p.depth++;
    svg_children(&in, from, draw);
    k_canvas_done(&c);
    s->p->budget = p.budget;
    *out = k_solid(0xFFFFFFFF);
    out->shader = tile_row;
    out->ctx = t;
    out->alpha = K_CLAMP(alpha, 0, 1);
    return 1;
}

/* ---- either -------------------------------------------------------------------------------- */

int svg_paint(const Svg *s, const CssPaint *p, const Style *st, const KPath *path, KMat m, float alpha, KPaint *out) {
    if (p->url && !strncmp(p->url, "context-", 8)) {
        if (!s->context) return 0;
        st = s->context;
        p = !strcmp(p->url, "context-fill") ? &st->fill : &st->stroke;
        if (p->url) p = &st->stroke; /* a gradient over a marker: its colour, if it has one */
    }
    if (p->none && !p->url) return 0;
    if (p->url) {
        const WebNode *g = svg_find(s->d, p->url);
        if (g && (gradient(s, g, path, m, alpha, out) || pattern(s, g, path, m, alpha, out))) return 1;
        if (p->none || g) return 0;
    }
    *out = k_solid(web_color(p->color, st));
    out->alpha = K_CLAMP(alpha, 0, 1);
    return out->color >> 24 != 0;
}

void svg_release(KPaint *p) {
    if (p->shader == tile_row) free_tile(p->ctx);
    else if (p->shader) web_gradient_free(p);
}

/* Styles were computed where the elements are written. A paint equal to the one inherited there is taken for inherited. */
static int inherited_paint(const CssPaint *a, const CssPaint *b) {
    return a->none == b->none && a->url == b->url && !memcmp(&a->color, &b->color, sizeof(a->color));
}

static void stroke_path(const Svg *s, const Style *st, const CssPaint *stroke, const KPath *p, KMat m) {
    KPaint paint;
    float width = css_px(st->stroke_width, sqrtf((s->vw * s->vw + s->vh * s->vh) / 2)), dash[32], sum = 0;
    if (width <= 0 || !svg_paint(s, stroke, st, p, m, st->stroke_opacity, &paint)) return;
    int nd = K_MIN(st->dash.n, 32);
    for (int i = 0; i < nd; i++) sum += dash[i] = K_MAX(css_px(((const CssLen *)st->dash.v)[i], s->vw), 0);
    KStroke k = {width, st->miter, (KCap)st->line_cap, (KJoin)st->line_join, sum > 0 ? dash : NULL, sum > 0 ? nd : 0, css_px(st->dash_offset, s->vw)};
    if (st->fixed_stroke) { /* as wide on the page as at the size it was drawn */
        KPath flat = {0};
        KMat page = s->p->m;
        float zoom = K_MAX(k_mat_scale(page), 1e-6f);
        k_path_append(&flat, p, k_mat_mul(m, k_mat(1 / zoom, 0, 0, 1 / zoom, 0, 0)));
        k_canvas_stroke_path(s->p->c, &flat, k_mat(zoom, 0, 0, zoom, 0, 0), &k, &paint);
        k_path_free(&flat);
    } else {
        k_canvas_stroke_path(s->p->c, p, m, &k, &paint);
    }
    svg_release(&paint);
}

void svg_draw_path(const Svg *s, const Style *st, const KPath *p, KMat m) {
    KPaint paint;
    const CssPaint *fill = &st->fill, *stroke = &st->stroke;
    if (s->collect) {
        k_path_append(s->collect, p, m);
        return;
    }
    if (s->black) {
        paint = k_solid(0xFF000000);
        k_canvas_fill_path(s->p->c, p, m, st->clip_evenodd, &paint);
        return;
    }
    if (s->use && inherited_paint(fill, &s->home->fill)) fill = &s->use->fill;
    if (s->use && inherited_paint(stroke, &s->home->stroke)) stroke = &s->use->stroke;
    if (st->stroke_first) stroke_path(s, st, stroke, p, m);
    if (svg_paint(s, fill, st, p, m, st->fill_opacity, &paint)) {
        k_canvas_fill_path(s->p->c, p, m, st->fill_evenodd, &paint);
        svg_release(&paint);
    }
    if (!st->stroke_first) stroke_path(s, st, stroke, p, m);
}
