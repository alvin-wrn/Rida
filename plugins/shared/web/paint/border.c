/* Borders in all their styles, outlines and box shadows. */
#include "web/paint/paint.h"

#include <math.h>

static u32 shade(u32 c, float k) {
    u32 o = c & 0xFF000000u;
    for (int i = 0; i < 24; i += 8) {
        float v = (float)(c >> i & 255);
        v = k < 0 ? v * (1 + k) : v + (255 - v) * k;
        o |= (u32)v << i;
    }
    return o;
}

static void part(Painter *p, RectF r, int side, float from, float to, u32 color) {
    KPaint paint = k_solid(color);
    if (side & 1) r.x += r.w * from, r.w *= to - from;
    else r.y += r.h * from, r.h *= to - from;
    web_fill(p, r, &paint);
}

/* A straight border: `r` is the strip it fills. */
void web_paint_edge(Painter *p, RectF r, int side, int style, u32 color) {
    float t = side & 1 ? r.w : r.h, len = side & 1 ? r.h : r.w;
    if (!(color >> 24) || t <= 0 || len <= 0) return;
    int first = side == 0 || side == 3; /* the outer part comes first */
    switch (style) {
    case BS_NONE: case BS_HIDDEN: return;
    case BS_DOUBLE: {
        float px = t * k_mat_scale(p->m), third = px >= 3 ? floorf((px + 1) / 3) / px : 0;
        if (third <= 0) break;
        part(p, r, side, 0, third, color);
        part(p, r, side, 1 - third, 1, color);
        return;
    }
    case BS_DOTTED: case BS_DASHED: {
        KPath path = {0}, out = {0};
        float on = style == BS_DOTTED ? 0 : t * 2, unit = style == BS_DOTTED ? t * 2 : t * 4;
        float n = floorf((len - (style == BS_DOTTED ? t : on)) / unit + 0.5f);
        if (n < 1) break;
        float step = (len - (style == BS_DOTTED ? t : on)) / n, dash[2] = {on > 0 ? on : 0.001f, step - on};
        float a = style == BS_DOTTED ? t / 2 : 0;
        if (side & 1) k_path_move(&path, r.x + t / 2, r.y + a), k_path_line(&path, r.x + t / 2, r.y + len - a + 0.01f);
        else k_path_move(&path, r.x + a, r.y + t / 2), k_path_line(&path, r.x + len - a + 0.01f, r.y + t / 2);
        KStroke st = {t, 0, style == BS_DOTTED ? K_CAP_ROUND : K_CAP_BUTT, K_JOIN_MITER, dash, 2, 0};
        KPaint paint = k_solid(color);
        k_canvas_stroke_path(p->c, &path, p->m, &st, &paint);
        k_path_free(&path);
        k_path_free(&out);
        return;
    }
    case BS_GROOVE: case BS_RIDGE: {
        u32 dark = shade(color, -0.4f), light = shade(color, 0.25f);
        int d = (style == BS_GROOVE) == first;
        part(p, r, side, 0, 0.5f, d ? dark : light);
        part(p, r, side, 0.5f, 1, d ? light : dark);
        return;
    }
    case BS_INSET: color = shade(color, first ? -0.4f : 0.25f); break;
    case BS_OUTSET: color = shade(color, first ? 0.25f : -0.4f); break;
    }
    KPaint paint = k_solid(color);
    web_fill(p, r, &paint);
}

static int same(const Style *s, const float b[4]) {
    for (int i = 1; i < 4; i++)
        if (s->border_style[i] != s->border_style[0] || web_color(s->border_color[i], s) != web_color(s->border_color[0], s) || b[i] != b[0]) return 0;
    return 1;
}

/* Area of one side: a trapezoid whose slanted ends split the corners. */
static void side_path(KPath *path, RectF o, const float b[4], int side) {
    float x0 = o.x, y0 = o.y, x1 = o.x + o.w, y1 = o.y + o.h;
    KPt out[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    KPt in[4] = {{x0 + b[3], y0 + b[0]}, {x1 - b[1], y0 + b[0]}, {x1 - b[1], y1 - b[2]}, {x0 + b[3], y1 - b[2]}};
    int a = side, z = (side + 1) & 3;
    /* follow the slant to the middle, for rounded boxes */
    float k = 1;
    float t = side & 1 ? b[side] / K_MAX(o.w, 1) : b[side] / K_MAX(o.h, 1);
    if (t > 0) k = K_MIN(0.5f / t, 1e4f);
    KPt ia = {out[a].x + (in[a].x - out[a].x) * k, out[a].y + (in[a].y - out[a].y) * k};
    KPt iz = {out[z].x + (in[z].x - out[z].x) * k, out[z].y + (in[z].y - out[z].y) * k};
    float along = side & 1 ? iz.y - ia.y : iz.x - ia.x; /* sides run clockwise */
    if (side < 2 ? along < 0 : along > 0) {
        /* the slants cross before the middle: cut at the crossing */
        ia.x = iz.x = (ia.x + iz.x) / 2;
        ia.y = iz.y = (ia.y + iz.y) / 2;
    }
    k_path_move(path, out[a].x, out[a].y);
    k_path_line(path, out[z].x, out[z].y);
    k_path_line(path, iz.x, iz.y);
    k_path_line(path, ia.x, ia.y);
    k_path_close(path);
}

static void ring(Painter *p, RectF box, Corners c, const float outer[4], const float inner[4], u32 color) {
    KPath path = {0};
    RectF a = {box.x + outer[3], box.y + outer[0], box.w - outer[1] - outer[3], box.h - outer[0] - outer[2]};
    RectF b = {box.x + inner[3], box.y + inner[0], box.w - inner[1] - inner[3], box.h - inner[0] - inner[2]};
    Corners ca = web_inset_corners(c, outer), cb = web_inset_corners(c, inner);
    KPaint paint = k_solid(color);
    web_rounded(&path, a, &ca);
    if (b.w > 0 && b.h > 0) web_rounded(&path, b, &cb);
    k_canvas_fill_path(p->c, &path, p->m, 1, &paint);
    k_path_free(&path);
}

/* left, right: whether those sides exist, for pieces of inline boxes. */
void web_paint_border(Painter *p, const Style *s, RectF box, const float b[4], int left, int right) {
    if (s->border_image.n && web_paint_border_image(p, s, box, b, left, right)) return;
    if (b[0] <= 0 && b[1] <= 0 && b[2] <= 0 && b[3] <= 0) return;
    Corners c = web_corners(s, box.w, box.h);
    static const float none[4] = {0, 0, 0, 0};
    (void)left;
    (void)right;
    if (c.any) {
        for (int side = 0; side < 4; side++) {
            u32 color = web_color(s->border_color[side], s);
            int st = s->border_style[side], whole = same(s, b);
            if (b[side] <= 0 || st <= BS_HIDDEN || !(color >> 24)) continue;
            KClipState save = k_canvas_save(p->c);
            if (!whole) {
                KPath path = {0};
                side_path(&path, box, b, side);
                k_canvas_clip_path(p->c, &path, p->m, 0);
                k_path_free(&path);
            }
            if (st == BS_DOTTED || st == BS_DASHED) {
                KPath path = {0};
                float half[4];
                for (int i = 0; i < 4; i++) half[i] = b[i] / 2;
                Corners mid = web_inset_corners(c, half);
                RectF r = {box.x + half[3], box.y + half[0], box.w - half[1] - half[3], box.h - half[0] - half[2]};
                web_rounded(&path, r, &mid);
                float t = b[side], dash[2] = {st == BS_DOTTED ? 0.001f : t * 2, t * 2};
                KStroke k = {t, 0, st == BS_DOTTED ? K_CAP_ROUND : K_CAP_BUTT, K_JOIN_ROUND, dash, 2, 0};
                KPaint paint = k_solid(color);
                k_canvas_stroke_path(p->c, &path, p->m, &k, &paint);
                k_path_free(&path);
            } else if (st == BS_DOUBLE && b[side] >= 3) {
                float a[4], z[4];
                for (int i = 0; i < 4; i++) a[i] = b[i] / 3, z[i] = b[i] * 2 / 3;
                ring(p, box, c, none, a, color);
                ring(p, box, c, z, b, color);
            } else {
                if (st == BS_INSET || st == BS_OUTSET) color = shade(color, (st == BS_INSET) == (side == 0 || side == 3) ? -0.4f : 0.25f);
                ring(p, box, c, none, b, color);
            }
            k_canvas_restore(p->c, save);
            if (whole && st != BS_INSET && st != BS_OUTSET) break;
        }
        return;
    }
    /* square corners: plain strips, unless different colours meet in a corner */
    int uniform = 1;
    u32 color = 0;
    for (int i = 0, seen = 0; i < 4; i++) {
        if (b[i] <= 0) continue;
        u32 k = web_color(s->border_color[i], s);
        if (s->border_style[i] != BS_SOLID || (seen && k != color)) uniform = 0;
        color = k;
        seen = 1;
    }
    for (int side = 0; side < 4; side++) {
        if (b[side] <= 0) continue;
        RectF r = box;
        if (side == 0) r.h = b[0];
        if (side == 2) r.y += box.h - b[2], r.h = b[2];
        if (side == 1) r.x += box.w - b[1], r.w = b[1];
        if (side == 3) r.w = b[3];
        if (uniform && side & 1) r.y += b[0], r.h -= b[0] + b[2]; /* do not paint corners twice */
        KClipState save = k_canvas_save(p->c);
        int slanted = !uniform && b[(side + 1) & 3] > 0 && b[(side + 3) & 3] >= 0 &&
                      (b[(side + 1) & 3] > 1.01f || b[(side + 3) & 3] > 1.01f || b[side] > 1.01f);
        if (slanted) {
            KPath path = {0};
            side_path(&path, box, b, side);
            k_canvas_clip_path(p->c, &path, p->m, 0);
            k_path_free(&path);
        }
        web_paint_edge(p, r, side, s->border_style[side], web_color(s->border_color[side], s));
        k_canvas_restore(p->c, save);
    }
}

void web_paint_outline(Painter *p, const Style *s, RectF box) {
    float w = s->outline_width.v, o = s->outline_offset.v;
    if (w <= 0 || s->outline_style <= BS_HIDDEN || s->visibility != VIS_VISIBLE) return;
    RectF r = {box.x - o - w, box.y - o - w, box.w + 2 * (o + w), box.h + 2 * (o + w)};
    for (int side = 0; side < 4; side++) {
        RectF e = r;
        if (side == 0) e.h = w;
        if (side == 2) e.y += r.h - w, e.h = w;
        if (side == 1) e.x += r.w - w, e.w = w;
        if (side == 3) e.w = w;
        web_paint_edge(p, e, side, s->outline_style, web_color(s->outline_color, s));
    }
}

/* ---- shadows --------------------------------------------------------------------- */

typedef struct Blur {
    KMat inv;
    RectF r;
    float sigma, radius;
    u32 color;
    int inset;
} Blur;

/* Integral of a Gaussian, close enough for a shadow. */
static float ramp(float x) {
    float t = 1 / (1 + 0.47047f * fabsf(x)), e = 1 - (0.3480242f * t - 0.0958798f * t * t + 0.7478556f * t * t * t) * expf(-x * x);
    return x < 0 ? (1 - e) / 2 : (1 + e) / 2;
}

/* A blurred rectangle is the product of two one-dimensional ramps. Rounded
 * corners are imitated by treating the distance to the rounded shape. */
static void blur_row(void *ctx, int x, int y, int n, u32 *out) {
    const Blur *b = ctx;
    float k = 1 / (b->sigma * 1.41421356f), cx = b->r.x + b->r.w / 2, cy = b->r.y + b->r.h / 2;
    u32 px = k_premul(b->color);
    for (int i = 0; i < n; i++) {
        KPt q = k_mat_apply(b->inv, (float)(x + i) + 0.5f, (float)y + 0.5f);
        float a;
        if (b->radius > 0.5f) {
            float r = b->radius, dx = fabsf(q.x - cx) - b->r.w / 2 + r, dy = fabsf(q.y - cy) - b->r.h / 2 + r;
            float d = hypotf(K_MAX(dx, 0), K_MAX(dy, 0)) + K_MIN(K_MAX(dx, dy), 0) - r;
            a = ramp(-d * k);
        } else {
            a = (ramp((q.x - b->r.x) * k) - ramp((q.x - b->r.x - b->r.w) * k)) * (ramp((q.y - b->r.y) * k) - ramp((q.y - b->r.y - b->r.h) * k));
        }
        if (b->inset) a = 1 - a;
        out[i] = k_scale_px(px, (u32)(K_CLAMP(a, 0, 1) * 255 + 0.5f));
    }
}

void web_paint_shadows(Painter *p, const Style *s, RectF box, const float border[4], int inset) {
    const CssShadow *v = s->box_shadow.v;
    for (int i = s->box_shadow.n; i-- > 0;) {
        u32 color = web_color(v[i].color, s);
        if (!v[i].inset != !inset || !(color >> 24)) continue;
        Corners c = web_corners(s, box.w, box.h);
        RectF hole = box, r;
        if (inset) {
            c = web_inset_corners(c, border);
            hole = (RectF){box.x + border[3], box.y + border[0], box.w - border[1] - border[3], box.h - border[0] - border[2]};
        }
        float grow = inset ? -v[i].spread : v[i].spread;
        r = (RectF){hole.x + v[i].x - grow, hole.y + v[i].y - grow, hole.w + 2 * grow, hole.h + 2 * grow};
        if (!inset && (r.w <= 0 || r.h <= 0)) continue;
        for (int k = 0; k < 4; k++)
            if (c.rx[k] > 0) c.rx[k] = K_MAX(c.rx[k] + grow, 0), c.ry[k] = K_MAX(c.ry[k] + grow, 0);
        /* the shadow never shows under (or, inset, outside) the box itself */
        KClipState save = k_canvas_save(p->c);
        KPath path = {0};
        Corners own = inset ? web_inset_corners(web_corners(s, box.w, box.h), border) : web_corners(s, box.w, box.h);
        web_rounded(&path, hole, &own);
        float reach = v[i].blur * 1.5f + 2;
        if (!inset) k_path_rect(&path, K_MIN(r.x, hole.x) - reach - 10, K_MIN(r.y, hole.y) - reach - 10, K_MAX(r.w, hole.w) + 2 * reach + 20 + fabsf(v[i].x), K_MAX(r.h, hole.h) + 2 * reach + 20 + fabsf(v[i].y));
        k_canvas_clip_path(p->c, &path, p->m, 1);
        k_path_reset(&path);
        KPaint paint = k_solid(color);
        Blur b;
        if (v[i].blur > 0.1f) {
            KMat inv;
            if (k_mat_invert(p->m, &inv)) {
                b = (Blur){inv, r, v[i].blur / 2, c.any ? K_MIN(c.rx[0], K_MIN(r.w, r.h) / 2) : 0, color, inset};
                paint.shader = blur_row;
                paint.ctx = &b;
                k_path_rect(&path, K_MIN(r.x - reach, hole.x), K_MIN(r.y - reach, hole.y), K_MAX(r.w + 2 * reach, hole.w), K_MAX(r.h + 2 * reach, hole.h));
                k_canvas_fill_path(p->c, &path, p->m, 0, &paint);
            }
        } else {
            if (r.w > 0 && r.h > 0) web_rounded(&path, r, &c);
            if (inset) k_path_rect(&path, hole.x - 1, hole.y - 1, hole.w + 2, hole.h + 2);
            k_canvas_fill_path(p->c, &path, p->m, inset, &paint);
        }
        k_path_free(&path);
        k_canvas_restore(p->c, save);
    }
}
