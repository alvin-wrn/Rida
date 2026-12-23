/* Backgrounds: colours, pictures, gradients; rounded corners; object-fit. */
#include "web/paint/paint.h"
#include "web/svg/svg.h"

#include <math.h>

/* ---- corners ------------------------------------------------------------------- */

Corners web_corners(const Style *s, float w, float h) {
    Corners c;
    float k = 1;
    c.any = 0;
    for (int i = 0; i < 4; i++) {
        c.rx[i] = K_MAX(css_px(s->radius[i].v[0], w), 0);
        c.ry[i] = K_MAX(css_px(s->radius[i].v[1], h), 0);
        if (c.rx[i] <= 0 || c.ry[i] <= 0) c.rx[i] = c.ry[i] = 0;
        else c.any = 1;
    }
    if (!c.any) return c;
    /* corners that would overlap shrink together */
    float sums[4] = {c.rx[0] + c.rx[1], c.ry[1] + c.ry[2], c.rx[2] + c.rx[3], c.ry[3] + c.ry[0]};
    for (int i = 0; i < 4; i++)
        if (sums[i] > (i & 1 ? h : w) && sums[i] > 0) k = K_MIN(k, (i & 1 ? h : w) / sums[i]);
    for (int i = 0; i < 4; i++) c.rx[i] *= k, c.ry[i] *= k;
    return c;
}

Corners web_inset_corners(Corners c, const float e[4]) {
    static const int side_x[4] = {3, 1, 1, 3}, side_y[4] = {0, 0, 2, 2};
    c.any = 0;
    for (int i = 0; i < 4; i++) {
        c.rx[i] = K_MAX(c.rx[i] - e[side_x[i]], 0);
        c.ry[i] = K_MAX(c.ry[i] - e[side_y[i]], 0);
        if (c.rx[i] <= 0 || c.ry[i] <= 0) c.rx[i] = c.ry[i] = 0;
        else c.any = 1;
    }
    return c;
}

void web_rounded(KPath *path, RectF r, const Corners *c) {
    if (c && c->any) k_path_round_rect(path, r.x, r.y, r.w, r.h, c->rx, c->ry);
    else k_path_rect(path, r.x, r.y, r.w, r.h);
}

static RectF shrink(RectF r, const float e[4]) {
    RectF o = {r.x + e[3], r.y + e[0], K_MAX(r.w - e[1] - e[3], 0), K_MAX(r.h - e[0] - e[2], 0)};
    return o;
}

/* ---- gradients ------------------------------------------------------------------- */

typedef struct Gradient {
    KMat inv;          /* device to the gradient's own space */
    int kind, repeating;
    float span, x0, conic, focus[3];
    u32 lut[513];      /* premultiplied */
} Gradient;

/* Of the circles between the first and the unit one, the last through q; -1e9 = none. */
static float from_focus(const float f[3], KPt q) {
    float px = q.x - f[0], py = q.y - f[1], dr = 1 - f[2];
    float a = f[0] * f[0] + f[1] * f[1] - dr * dr, b = -px * f[0] - py * f[1] + f[2] * dr, c = px * px + py * py - f[2] * f[2];
    if (fabsf(a) < 1e-6f) return b != 0 ? c / (2 * b) : -1e9f;
    float d = b * b - a * c;
    if (d < 0) return -1e9f;
    d = sqrtf(d);
    float u = (b + d) / a, v = (b - d) / a, hi = K_MAX(u, v), lo = K_MIN(u, v);
    return f[2] + hi * dr >= 0 ? hi : f[2] + lo * dr >= 0 ? lo : -1e9f;
}

static void gradient_row(void *ctx, int x, int y, int n, u32 *out) {
    const Gradient *g = ctx;
    int focal = g->focus[0] != 0 || g->focus[1] != 0 || g->focus[2] != 0;
    for (int i = 0; i < n; i++) {
        KPt q = k_mat_apply(g->inv, (float)(x + i) + 0.5f, (float)y + 0.5f);
        float t = g->kind == IMG_LINEAR ? q.x : focal ? from_focus(g->focus, q) : g->kind == IMG_RADIAL ? sqrtf(q.x * q.x + q.y * q.y)
                : atan2f(q.x, -q.y) / (float)(2 * K_PI);
        if (t < -1e8f) {
            out[i] = 0;
            continue;
        }
        if (g->kind == IMG_CONIC) {
            t -= g->conic;
            t -= floorf(t);
        }
        t = (t - g->x0) / g->span;
        if (g->repeating == 2) t = fabsf(t - 2 * floorf(t / 2 + 0.5f)); /* there and back */
        else if (g->repeating) t -= floorf(t);
        out[i] = g->lut[(int)(K_CLAMP(t, 0, 1) * 512 + 0.5f)];
    }
}

static u32 mix(u32 a, u32 b, float t) {
    u32 o = 0;
    for (int i = 0; i < 32; i += 8) {
        float v = (float)(a >> i & 255) * (1 - t) + (float)(b >> i & 255) * t;
        o |= (u32)(v + 0.5f) << i;
    }
    return o;
}

int web_gradient_paint(const CssImage *im, const Style *s, RectF r, KMat m, KPaint *out) {
    if (im->nstops < 1 || r.w <= 0 || r.h <= 0) return 0;
    Gradient *g = k_alloc(sizeof(*g));
    KMat to = k_mat_identity(); /* gradient space, where the ramp is 0..1, to the document */
    float length = 1;
    g->kind = im->kind;
    memcpy(g->focus, im->focus, sizeof(g->focus));
    if (im->kind == IMG_LINEAR) {
        float dx, dy;
        if (im->corner) {
            dx = (float)(!!(im->corner & 2) - !!(im->corner & 8));
            dy = (float)(!!(im->corner & 4) - !!(im->corner & 1));
            if (dx != 0 && dy != 0) { /* the 50% line joins the other two corners */
                float ax = dx * r.h, ay = dy * r.w, k = hypotf(ax, ay);
                dx = ax / k;
                dy = ay / k;
            }
        } else {
            dx = sinf(im->angle * (float)K_PI / 180);
            dy = -cosf(im->angle * (float)K_PI / 180);
        }
        length = K_MAX(fabsf(r.w * dx) + fabsf(r.h * dy), 0.001f);
        float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        to = k_mat(dx * length, dy * length, -dy * length, dx * length, cx - dx * length / 2, cy - dy * length / 2);
    } else {
        float cx = css_px(im->pos[0], r.w), cy = css_px(im->pos[1], r.h), rx, ry;
        float x0 = fabsf(cx), x1 = fabsf(r.w - cx), y0 = fabsf(cy), y1 = fabsf(r.h - cy);
        int closest = im->extent == EXTENT_CLOSEST_SIDE || im->extent == EXTENT_CLOSEST_CORNER;
        rx = closest ? K_MIN(x0, x1) : K_MAX(x0, x1);
        ry = closest ? K_MIN(y0, y1) : K_MAX(y0, y1);
        if (im->extent == EXTENT_SIZE) {
            rx = css_px(im->size[0], r.w);
            ry = im->circle ? rx : css_px(im->size[1], r.h);
        } else if (im->circle) {
            rx = ry = im->extent == EXTENT_FARTHEST_CORNER || im->extent == EXTENT_CLOSEST_CORNER ? hypotf(rx, ry)
                    : closest ? K_MIN(rx, ry) : K_MAX(rx, ry);
        } else if (im->extent == EXTENT_FARTHEST_CORNER || im->extent == EXTENT_CLOSEST_CORNER) {
            rx *= 1.41421356f;
            ry *= 1.41421356f;
        }
        if (im->kind == IMG_CONIC) {
            rx = ry = 1;
            g->conic = im->angle / 360;
        }
        rx = K_MAX(rx, 0.01f);
        ry = K_MAX(ry, 0.01f);
        length = im->kind == IMG_CONIC ? 1 : rx;
        to = k_mat(rx, 0, 0, ry, r.x + cx, r.y + cy);
    }

    /* positions of the stops, then a table of colours between the first and the last */
    int n = K_MIN(im->nstops, 64);
    float at[64];
    for (int i = 0; i < n; i++) at[i] = im->stops[i].at.kind == L_AUTO ? -1e9f : css_px(im->stops[i].at, length) / length;
    if (at[0] < -1e8f) at[0] = 0;
    if (at[n - 1] < -1e8f) at[n - 1] = n > 1 ? 1 : at[0];
    for (int i = 1; i < n; i++) {
        if (at[i] < -1e8f) {
            int e = i;
            while (at[e] < -1e8f) e++;
            for (int k = i; k < e; k++) at[k] = at[i - 1] + (at[e] - at[i - 1]) * (float)(k - i + 1) / (float)(e - i + 1);
        }
        at[i] = K_MAX(at[i], at[i - 1]);
    }
    g->x0 = im->repeating ? at[0] : K_MIN(at[0], 0);
    g->span = (im->repeating ? at[n - 1] : K_MAX(at[n - 1], 1)) - g->x0;
    g->repeating = g->span > 0.0001f ? im->repeating : 0;
    g->span = K_MAX(g->span, 0.0001f);
    for (int i = 0, k = 0; i <= 512; i++) {
        float t = g->x0 + g->span * (float)i / 512;
        while (k < n && at[k] <= t) k++;
        u32 a = k_premul(web_color(im->stops[K_MAX(k - 1, 0)].color, s)), b = k_premul(web_color(im->stops[K_MIN(k, n - 1)].color, s));
        float d = k > 0 && k < n ? at[k] - at[k - 1] : 0;
        g->lut[i] = d > 0 ? mix(a, b, (t - at[k - 1]) / d) : k ? a : b;
    }
    if (!k_mat_invert(k_mat_mul(to, m), &g->inv)) {
        k_free(g);
        return 0;
    }
    *out = k_solid(0xFFFFFFFF);
    out->shader = gradient_row;
    out->ctx = g;
    return 1;
}

void web_gradient_free(KPaint *p) { k_free(p->ctx); }

/* ---- pictures ------------------------------------------------------------------------ */

static void draw(Painter *p, const WebImage *im, RectF r) {
    if (r.w <= 0 || r.h <= 0) return;
    if (im->raster) {
        KMat m = k_mat_mul(k_mat(r.w, 0, 0, r.h, r.x, r.y), p->m);
        if (web_is_straight(p->m)) { /* whole pixels: sharp edges, no seams between tiles */
            KRect k = web_device_rect(p, r);
            m = k_mat((float)K_MAX(k.x1 - k.x0, 1), 0, 0, (float)K_MAX(k.y1 - k.y0, 1), (float)k.x0, (float)k.y0);
        }
        k_canvas_draw_image(p->c, im->raster, m, 1, K_BLEND_NORMAL);
    } else {
        KClipState save = k_canvas_save(p->c);
        KPath path = {0};
        k_path_rect(&path, r.x, r.y, r.w, r.h);
        k_canvas_clip_path(p->c, &path, p->m, 0);
        k_path_free(&path);
        web_doc_paint(im->svg, p->c, k_mat_mul(k_mat(r.w / im->w, 0, 0, r.h / im->h, r.x, r.y), p->m), p->cancel);
        k_canvas_restore(p->c, save);
    }
}

void web_paint_image_fit(Painter *p, const Box *b, const char *url, RectF in) {
    const Style *s = b->style;
    const WebImage *im = web_env_image(p->d->env, url);
    if (!im) return;
    float iw = im->w, ih = im->h;
    if (p->d->vertical) { /* pictures stay upright on a page laid out sideways */
        KMat m = p->m;
        p->m = k_mat_mul(k_mat(0, -1, 1, 0, in.x, in.y + in.h), m);
        RectF up = {0, 0, in.h, in.w};
        draw(p, im, up);
        p->m = m;
        web_env_image_release(p->d->env, im);
        return;
    }
    RectF r = in;
    float kx = in.w / iw, ky = in.h / ih, k;
    int fit = s->object_fit;
    if (fit != FIT_FILL) {
        k = fit == FIT_CONTAIN ? K_MIN(kx, ky) : fit == FIT_COVER ? K_MAX(kx, ky) : fit == FIT_NONE ? 1 : K_MIN(K_MIN(kx, ky), 1);
        r.w = iw * k;
        r.h = ih * k;
        r.x += css_px(s->object_pos[0], in.w - r.w);
        r.y += css_px(s->object_pos[1], in.h - r.h);
    }
    if (p->d->view.dark && im->raster && !im->raster->opaque) {
        /* drawings on a transparent ground are usually black: give them their paper */
        KPaint paper = k_solid(0xFFE6E6E6);
        web_fill(p, r, &paper);
    }
    draw(p, im, r);
    web_env_image_release(p->d->env, im);
}

/* ---- layers of a background ------------------------------------------------------------- */

static const void *nth(const CssList *l, int i, size_t size) { return l->n ? (const char *)l->v + (size_t)(i % l->n) * size : NULL; }

/* Paints one image layer: `origin` positions it, the canvas is already clipped. 0 if there is no picture. */
static int image_layer(Painter *p, const Style *s, int i, RectF origin, RectF area) {
    const CssImage *im = nth(&s->bg_image, i, sizeof(*im));
    const CssPair *pos = nth(&s->bg_pos, i, sizeof(*pos)), *size = nth(&s->bg_size, i, sizeof(*size));
    const CssRepeat *rep = nth(&s->bg_repeat, i, sizeof(*rep));
    const WebImage *pic = NULL;
    if (im->kind == IMG_NONE || origin.w <= 0 || origin.h <= 0) return 0;
    if (im->kind == IMG_URL) {
        if (p->d->is_image || !(pic = web_env_image(p->d->env, im->url))) return 0;
    }
    float iw = pic ? pic->w : origin.w, ih = pic ? pic->h : origin.h, w = iw, h = ih;
    if (size) {
        const CssLen *a = &size->v[0], *b = &size->v[1];
        if (a->kind == L_MIN_CONTENT || a->kind == L_MAX_CONTENT) { /* contain, cover */
            float kx = origin.w / iw, ky = origin.h / ih, k = a->kind == L_MIN_CONTENT ? K_MIN(kx, ky) : K_MAX(kx, ky);
            w = iw * k;
            h = ih * k;
        } else {
            int aw = a->kind == L_AUTO, ah = b->kind == L_AUTO;
            if (!aw) w = css_px(*a, origin.w);
            if (!ah) h = css_px(*b, origin.h);
            if (aw && !ah) w = pic ? h * iw / ih : origin.w;
            if (ah && !aw) h = pic ? w * ih / iw : origin.h;
        }
    }
    int rx = rep ? rep->x : REPEAT, ry = rep ? rep->y : REPEAT;
    if (w > 0.05f && h > 0.05f) {
        if (rx == REPEAT_ROUND) w = origin.w / K_MAX(floorf(origin.w / w + 0.5f), 1);
        if (ry == REPEAT_ROUND) h = origin.h / K_MAX(floorf(origin.h / h + 0.5f), 1);
        float x = origin.x + (pos ? css_px(pos->v[0], origin.w - w) : 0), y = origin.y + (pos ? css_px(pos->v[1], origin.h - h) : 0);
        float sx = w, sy = h;
        if (rx == REPEAT_SPACE && origin.w >= 2 * w) x = origin.x, sx = w + fmodf(origin.w, w) / K_MAX(floorf(origin.w / w) - 1, 1);
        if (ry == REPEAT_SPACE && origin.h >= 2 * h) y = origin.y, sy = h + fmodf(origin.h, h) / K_MAX(floorf(origin.h / h) - 1, 1);
        float x0 = K_MAX(area.x, p->clip[0]), x1 = K_MIN(area.x + area.w, p->clip[2]);
        float y0 = K_MAX(area.y, p->clip[1]), y1 = K_MIN(area.y + area.h, p->clip[3]);
        int i0 = 0, i1 = 0, j0 = 0, j1 = 0;
        if (rx != NO_REPEAT) i0 = (int)floorf((x0 - x) / sx), i1 = (int)floorf((x1 - x) / sx);
        if (ry != NO_REPEAT) j0 = (int)floorf((y0 - y) / sy), j1 = (int)floorf((y1 - y) / sy);
        if ((i64)(i1 - i0 + 1) * (j1 - j0 + 1) > 200000) i1 = i0, j1 = j0; /* specks: not worth it */
        for (int j = j0; j <= j1 && !web_painter_stop(p); j++)
            for (int k = i0; k <= i1; k++) {
                RectF t = {x + (float)k * sx, y + (float)j * sy, w, h};
                KPaint paint;
                if (pic) {
                    draw(p, pic, t);
                } else if (web_gradient_paint(im, s, t, p->m, &paint)) {
                    web_fill(p, t, &paint);
                    web_gradient_free(&paint);
                }
            }
    }
    if (pic) web_env_image_release(p->d->env, pic);
    return 1;
}

static RectF area_of(int kind, RectF box, const float border[4], const float pad[4], float inset[4]) {
    memset(inset, 0, 4 * sizeof(float));
    if (kind == BX_BORDER || kind == BX_TEXT) return box;
    for (int i = 0; i < 4; i++) inset[i] = border[i] + (kind == BX_CONTENT ? pad[i] : 0);
    return shrink(box, inset);
}

int web_clips_to_text(const Style *s) {
    for (int i = 0; i < s->bg_clip.n; i++)
        if (((const u8 *)s->bg_clip.v)[i] == BX_TEXT) return 1;
    return 0;
}

void web_paint_background(Painter *p, const Style *s, RectF box, const float border[4], const float pad[4], int text) {
    u32 color = web_color(s->background, s);
    int images = 0;
    for (int i = 0; i < s->bg_image.n; i++) images |= ((const CssImage *)s->bg_image.v)[i].kind != IMG_NONE;
    if (!(color >> 24) && !images) return;
    if (box.w <= 0 || box.h <= 0) return;
    Corners c = web_corners(s, box.w, box.h);
    float inset[4];
    int n = K_MAX(s->bg_image.n, 1);
    const u8 *last = nth(&s->bg_clip, n - 1, 1);
    if (color >> 24 && (last && *last == BX_TEXT) == text) {
        RectF r = area_of(last ? *last : BX_BORDER, box, border, pad, inset);
        KPaint paint = k_solid(color);
        if (c.any) {
            Corners in = web_inset_corners(c, inset);
            KPath path = {0};
            web_rounded(&path, r, &in);
            k_canvas_fill_path(p->c, &path, p->m, 0, &paint);
            k_path_free(&path);
        } else {
            web_fill(p, r, &paint);
        }
    }
    for (int i = n; images && i-- > 0;) {
        const u8 *cl = nth(&s->bg_clip, i, 1), *org = nth(&s->bg_origin, i, 1);
        if ((cl && *cl == BX_TEXT) != text) continue;
        RectF area = area_of(cl ? *cl : BX_BORDER, box, border, pad, inset);
        Corners in = web_inset_corners(c, inset);
        KClipState save = k_canvas_save(p->c);
        if (in.any || !web_is_straight(p->m)) {
            KPath path = {0};
            web_rounded(&path, area, &in);
            k_canvas_clip_path(p->c, &path, p->m, 0);
            k_path_free(&path);
        } else {
            k_canvas_clip_rect(p->c, web_device_rect(p, area));
        }
        RectF origin = area_of(org ? *org : BX_PADDING, box, border, pad, inset);
        image_layer(p, s, i, origin, area);
        k_canvas_restore(p->c, save);
    }
}

void web_paint_canvas(Painter *p, const Style *s, RectF page) {
    static const float none[4] = {0, 0, 0, 0};
    Style flat = *s; /* the page is not a box: no corners */
    memset(flat.radius, 0, sizeof(flat.radius));
    flat.bg_clip.n = 0;
    web_paint_background(p, &flat, page, none, none, 0);
}

/* ---- masks: the same layers, but what they do is let through --------------------------------- */

static u32 brightness(u32 c) { return ((c >> 16 & 255) * 54 + (c >> 8 & 255) * 183 + (c & 255) * 19 + 128) >> 8; }

void web_paint_mask(Painter *p, const Style *s, RectF box, const float border[4], const float pad[4]) {
    Style as = *s; /* its layers taken for those of a background */
    as.bg_image = s->mask_image;
    as.bg_pos = s->mask_pos;
    as.bg_size = s->mask_size;
    as.bg_repeat = s->mask_repeat;
    KCanvas all = k_canvas_layer_begin(p->c), *old = p->c;
    int n = (all.area.x1 - all.area.x0) * (all.area.y1 - all.area.y0), any = 0;
    for (int i = s->mask_image.n; i-- > 0;) {
        const CssImage *im = nth(&s->mask_image, i, sizeof(*im));
        const u8 *cl = nth(&s->mask_clip, i, 1), *org = nth(&s->mask_origin, i, 1);
        float inset[4];
        int alpha = 1, done;
        if (im->kind == IMG_NONE) continue;
        KCanvas one = k_canvas_layer_begin(p->c);
        p->c = &one;
        KMat m;
        RectF at = box;
        web_space(p, &m, &at);
        done = im->kind == IMG_URL && web_svg_mask(p, im->url, m, at, &alpha);
        if (!done) {
            RectF area = area_of(cl ? *cl : BX_BORDER, box, border, pad, inset), origin;
            KPath path = {0};
            Corners in = web_inset_corners(web_corners(s, box.w, box.h), inset);
            web_rounded(&path, area, &in);
            k_canvas_clip_path(&one, &path, p->m, 0);
            k_path_free(&path);
            origin = area_of(org ? *org : BX_BORDER, box, border, pad, inset);
            web_painter_update(p);
            done = image_layer(p, &as, i, origin, area);
        }
        if (s->mask_mode) alpha = s->mask_mode == 1;
        p->c = old;
        for (int k = 0; k < n && done; k++) {
            u32 a = alpha ? one.px[k] >> 24 : brightness(one.px[k]), b = all.px[k] >> 24;
            if (!any || !s->mask_composite) b = a + (b * (255 - a) + 127) / 255;
            else if (s->mask_composite == 1) b = a * (255 - b) / 255;
            else if (s->mask_composite == 2) b = a * b / 255;
            else b = (a * (255 - b) + b * (255 - a)) / 255;
            all.px[k] = b << 24;
        }
        any |= done;
        k_canvas_done(&one);
        k_free(one.px);
    }
    if (any) k_canvas_clip_layer(p->c, &all, 0); /* a picture that is not there hides nothing */
    k_canvas_done(&all);
    k_free(all.px);
    web_painter_update(p);
}
