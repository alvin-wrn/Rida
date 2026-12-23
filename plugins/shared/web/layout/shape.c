/* Basic shapes as paths, and the room that floats with a shape leave. */
#include "web/paint/paint.h"

#include <math.h>

static void grow_box(RectF *r, const float e[4], float k) {
    r->x -= e[3] * k;
    r->y -= e[0] * k;
    r->w = K_MAX(r->w + (e[1] + e[3]) * k, 0);
    r->h = K_MAX(r->h + (e[0] + e[2]) * k, 0);
}

static void ellipse(const CssShape *s, RectF r, KPath *out) {
    float cx = css_px(s->v[2], r.w), cy = css_px(s->v[3], r.h), rad[2];
    float near[2] = {K_MIN(fabsf(cx), fabsf(r.w - cx)), K_MIN(fabsf(cy), fabsf(r.h - cy))};
    float far[2] = {K_MAX(fabsf(cx), fabsf(r.w - cx)), K_MAX(fabsf(cy), fabsf(r.h - cy))};
    int circle = s->kind == SHAPE_CIRCLE;
    for (int i = 0; i < 2; i++) {
        float basis = circle ? sqrtf((r.w * r.w + r.h * r.h) / 2) : i ? r.h : r.w;
        rad[i] = s->v[i].kind == L_AUTO ? near[i] : s->v[i].kind == L_NONE ? far[i] : K_MAX(css_px(s->v[i], basis), 0);
    }
    if (circle) rad[0] = rad[1] = s->v[0].kind == L_AUTO ? K_MIN(near[0], near[1]) : s->v[0].kind == L_NONE ? K_MAX(far[0], far[1]) : rad[0];
    if (rad[0] > 0 && rad[1] > 0) k_path_ellipse(out, r.x + cx, r.y + cy, rad[0], rad[1]);
}

/* The path in a reference box; box: the border box, whose corners it may follow. */
static void in_box(const CssShape *s, const Style *st, RectF r, RectF box, const float inset[4], KPath *out) {
    if (s->kind == SHAPE_BOX) {
        Corners c = web_inset_corners(web_corners(st, box.w, box.h), inset);
        web_rounded(out, r, &c);
    } else if (s->kind <= SHAPE_XYWH) {
        const CssLen *v = s->v;
        float x0 = r.x + css_px(v[3], r.w), y0 = r.y + css_px(v[0], r.h), x1 = r.x + r.w - css_px(v[1], r.w), y1 = r.y + r.h - css_px(v[2], r.h);
        if (s->kind == SHAPE_RECT) {
            if (v[1].kind != L_AUTO) x1 = r.x + css_px(v[1], r.w);
            if (v[2].kind != L_AUTO) y1 = r.y + css_px(v[2], r.h);
        } else if (s->kind == SHAPE_XYWH) {
            x0 = r.x + css_px(v[0], r.w);
            y0 = r.y + css_px(v[1], r.h);
            x1 = x0 + css_px(v[2], r.w);
            y1 = y0 + css_px(v[3], r.h);
        }
        RectF q = {x0, y0, x1 - x0, y1 - y0};
        if (q.w <= 0 || q.h <= 0) return;
        Style round;
        Corners c;
        memset(&c, 0, sizeof(c));
        if (s->round) {
            memset(&round, 0, sizeof(round));
            memcpy(round.radius, s->radius, sizeof(round.radius));
            c = web_corners(&round, q.w, q.h);
        }
        web_rounded(out, q, &c);
    } else if (s->kind == SHAPE_CIRCLE || s->kind == SHAPE_ELLIPSE) {
        ellipse(s, r, out);
    } else if (s->kind == SHAPE_POLYGON) {
        for (int i = 0; i < s->n; i++) {
            float x = r.x + css_px(s->pts[i * 2], r.w), y = r.y + css_px(s->pts[i * 2 + 1], r.h);
            if (i) k_path_line(out, x, y);
            else k_path_move(out, x, y);
        }
        k_path_close(out);
    } else if (s->kind == SHAPE_PATH) {
        KPath p = {0};
        k_path_svg(&p, s->url);
        k_path_append(out, &p, k_mat(1, 0, 0, 1, r.x, r.y));
        k_path_free(&p);
    }
}

void web_shape_path(KPath *out, const CssShape *s, const Style *st, RectF box, const float margin[4], const float border[4], const float pad[4]) {
    RectF r = box;
    float inset[4] = {0, 0, 0, 0};
    if (s->box == REF_MARGIN) {
        grow_box(&r, margin, 1);
        for (int i = 0; i < 4; i++) inset[i] = -margin[i];
    }
    if (s->box == REF_PADDING || s->box == REF_CONTENT || s->box == REF_FILL) {
        for (int i = 0; i < 4; i++) inset[i] = border[i] + (s->box == REF_PADDING ? 0 : pad[i]);
        grow_box(&r, inset, -1);
    }
    in_box(s, st, r, box, inset, out);
}

/* ---- floats ------------------------------------------------------------------------- */

typedef struct Lines { Outline *o; int cap; } Lines;

static void segment(Lines *l, KPt a, KPt b) {
    Outline *o = l->o;
    K_PUSH(o->v, o->n, l->cap, a);
    K_PUSH(o->v, o->n, l->cap, b);
}

static void flatten(Lines *l, const KPath *p) {
    const KPt *q = p->pts;
    KPt at = {0, 0}, first = at;
    for (int i = 0; i < p->nverbs; i++) {
        if (p->verbs[i] == K_MOVE) {
            first = at = *q++;
        } else if (p->verbs[i] == K_LINE) {
            segment(l, at, *q);
            at = *q++;
        } else if (p->verbs[i] == K_CLOSE) {
            segment(l, at, first);
            at = first;
        } else {
            KPt from = at;
            for (int k = 1; k <= 12; k++) {
                float t = (float)k / 12, u = 1 - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
                KPt to = {a * from.x + b * q[0].x + c * q[1].x + d * q[2].x, a * from.y + b * q[0].y + c * q[1].y + d * q[2].y};
                segment(l, at, to);
                at = to;
            }
            q += 3;
        }
    }
}

/* The outline of what is drawn in a picture, row by row. */
static void picture(Lines *l, WebDoc *d, const Box *b, const CssShape *s, RectF r) {
    int w = K_CLAMP((int)r.w, 1, 256), h = K_CLAMP((int)r.h, 1, 256), least = (int)(b->style->shape_threshold * 255);
    u32 *px = k_alloc((size_t)w * (size_t)h * sizeof(*px));
    KCanvas c;
    k_canvas_init(&c, px, w, 0, 0, w, h);
    KMat m = k_mat((float)w / r.w, 0, 0, (float)h / r.h, 0, 0);
    if (s->image->kind == IMG_URL) {
        const WebImage *im = d->is_image ? NULL : web_env_image(d->env, s->image->url);
        if (im && im->raster) k_canvas_draw_image(&c, im->raster, k_mat((float)w, 0, 0, (float)h, 0, 0), 1, K_BLEND_NORMAL);
        else if (im) web_doc_paint(im->svg, &c, k_mat((float)w / im->w, 0, 0, (float)h / im->h, 0, 0), NULL);
        if (im) web_env_image_release(d->env, im);
    } else {
        KPaint paint;
        RectF at = {0, 0, r.w, r.h};
        KRect all = {0, 0, w, h};
        if (web_gradient_paint(s->image, b->style, at, m, &paint)) {
            k_canvas_fill_rect(&c, all, &paint);
            web_gradient_free(&paint);
        }
    }
    k_canvas_done(&c);
    for (int y = 0; y < h; y++) {
        int x0 = 0, x1 = w;
        const u32 *row = px + (size_t)y * (size_t)w;
        while (x0 < w && (int)(row[x0] >> 24) <= least) x0++;
        while (x1 > x0 && (int)(row[x1 - 1] >> 24) <= least) x1--;
        if (x0 == x1) continue;
        KPt v[4] = {{(float)x0, (float)y}, {(float)x0, (float)y + 1}, {(float)x1, (float)y}, {(float)x1, (float)y + 1}};
        for (int i = 0; i < 4; i++) v[i].x = r.x + v[i].x * r.w / (float)w, v[i].y = r.y + v[i].y * r.h / (float)h;
        segment(l, v[0], v[1]);
        segment(l, v[2], v[3]);
    }
    k_free(px);
}

/* The outline of a float, from the corner of its margin box. Made again only
 * when the box changes size. */
const Outline *web_float_outline(WebDoc *d, Box *b) {
    const CssShape *s = b->style->shape_outside;
    if (!s || !s->kind || s->kind == SHAPE_URL) return NULL;
    if (b->outline && b->outline->w == b->w && b->outline->h == b->h) return b->outline;
    Lines l = {b->outline ? b->outline : k_arena_alloc(&d->arena, sizeof(Outline)), 0};
    KPath p = {0};
    int orient = b->style->orient;
    const Style *st = b->style->upright ? b->style->upright : b->style; /* made as seen on the page, then turned */
    float w = b->w + b->margin[1] + b->margin[3], h = b->h + b->margin[0] + b->margin[2], margin[4], border[4], pad[4];
    if (orient == OR_LR) { /* laid out from the left, and not exchanged yet */
        static const u8 from[4] = {3, 2, 1, 0};
        for (int i = 0; i < 4; i++) margin[i] = b->margin[from[i]], border[i] = b->border[from[i]], pad[i] = b->pad[from[i]];
    } else {
        web_upright_sides(orient, b->margin, margin);
        web_upright_sides(orient, b->border, border);
        web_upright_sides(orient, b->pad, pad);
    }
    RectF box = {margin[3], margin[0], orient ? b->h : b->w, orient ? b->w : b->h};
    memset(l.o, 0, sizeof(*l.o));
    l.o->w = b->w;
    l.o->h = b->h;
    l.o->margin = K_MAX(css_px(b->style->shape_margin, b->w), 0);
    if (s->kind == SHAPE_IMAGE) {
        float in[4];
        for (int i = 0; i < 4; i++) in[i] = border[i] + pad[i];
        grow_box(&box, in, -1);
        if (box.w > 0 && box.h > 0) picture(&l, d, b, s, box);
    } else {
        web_shape_path(&p, s, st, box, margin, border, pad);
        flatten(&l, &p);
        k_path_free(&p);
    }
    KMat m = orient == OR_LR ? k_mat(0, 1, 1, 0, 0, 0) : web_upright_mat(orient, w, h);
    for (int i = 0; i < l.o->n && orient; i++) l.o->v[i] = k_mat_apply(m, l.o->v[i].x, l.o->v[i].y);
    KPt *kept = k_arena_alloc(&d->arena, (size_t)l.o->n * sizeof(*kept) + 1);
    if (l.o->n) memcpy(kept, l.o->v, (size_t)l.o->n * sizeof(*kept));
    k_free(l.o->v);
    l.o->v = kept;
    return b->outline = l.o;
}

/* Furthest point to one side between two heights; 0 = nothing there. */
static int reach(const Outline *o, float y0, float y1, int left, float *x) {
    int any = 0;
    for (int i = 0; i + 1 < o->n; i += 2) {
        KPt a = o->v[i], b = o->v[i + 1];
        if (a.y > b.y) { KPt t = a; a = b, b = t; }
        if (b.y <= y0 || a.y >= y1) {
            if (a.y != b.y || a.y < y0 || a.y > y1) continue;
        }
        float dy = b.y - a.y, xa = a.x, xb = b.x;
        if (a.y < y0 && dy > 0) xa = a.x + (b.x - a.x) * (y0 - a.y) / dy;
        if (b.y > y1 && dy > 0) xb = a.x + (b.x - a.x) * (y1 - a.y) / dy;
        float v = left ? K_MIN(xa, xb) : K_MAX(xa, xb);
        *x = !any ? v : left ? K_MIN(*x, v) : K_MAX(*x, v);
        any = 1;
    }
    return any;
}

int web_outline_edge(const Outline *o, float y0, float y1, int left, float *x) {
    float m = o->margin, v;
    int any = reach(o, y0, y1, left, x);
    for (int i = -4; m > 0 && i <= 4; i++) { /* the shape, moved along the edge of a disc */
        float dy = m * (float)i / 4, dx = sqrtf(K_MAX(m * m - dy * dy, 0));
        if (!reach(o, y0 + dy, y1 + dy, left, &v)) continue;
        v += left ? -dx : dx;
        *x = !any ? v : left ? K_MIN(*x, v) : K_MAX(*x, v);
        any = 1;
    }
    return any;
}
