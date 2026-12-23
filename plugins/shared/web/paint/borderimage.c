/* border-image: a picture cut in nine and laid around a box. */
#include "web/paint/paint.h"

#include <math.h>

float web_image_outset(const Style *s, const float border[4], int side) {
    if (!s->bi_outset) return 0;
    CssLen l = s->bi_outset->v[side];
    return l.kind == L_FR ? l.v * border[side] : css_px(l, 0);
}

/* The source as pixels; kx, ky: how many of them make one of its own units. */
static KImage *source(Painter *p, const Style *s, RectF area, float *w, float *h, float *kx, float *ky) {
    const CssImage *im = s->border_image.v;
    const WebImage *pic = NULL;
    KImage *out = NULL;
    float k = K_CLAMP(k_mat_scale(p->m), 0.1f, 8);
    if (im->kind == IMG_NONE || (im->kind == IMG_URL && (p->d->is_image || !(pic = web_env_image(p->d->env, im->url))))) return NULL;
    *w = pic ? pic->w : area.w;
    *h = pic ? pic->h : area.h;
    if (*w > 0 && *h > 0) {
        k = K_MIN(k, 4000 / K_MAX(*w, *h));
        int iw = pic && pic->raster ? pic->raster->w : K_MAX((int)(*w * k + 0.5f), 1), ih = pic && pic->raster ? pic->raster->h : K_MAX((int)(*h * k + 0.5f), 1);
        *kx = (float)iw / *w;
        *ky = (float)ih / *h;
        out = k_image_new(iw, ih);
    }
    if (out && pic && pic->raster) {
        memcpy(out->px, pic->raster->px, (size_t)out->w * (size_t)out->h * sizeof(u32));
    } else if (out) {
        KCanvas c;
        KMat m = k_mat(*kx, 0, 0, *ky, 0, 0);
        KPaint paint;
        RectF all = {0, 0, *w, *h};
        KRect r = {0, 0, out->w, out->h};
        k_canvas_init(&c, out->px, out->w, 0, 0, out->w, out->h);
        if (pic) {
            web_doc_paint(pic->svg, &c, m, p->cancel);
        } else if (web_gradient_paint(im, s, all, m, &paint)) {
            k_canvas_fill_rect(&c, r, &paint);
            web_gradient_free(&paint);
        }
        k_canvas_done(&c);
    }
    if (pic) web_env_image_release(p->d->env, pic);
    return out;
}

/* Where the tiles go along an axis: first one, step and size. */
static int tiles(int mode, float at, float room, float size, float *x, float *step, float *w) {
    *x = at;
    *w = *step = room;
    if (mode == NO_REPEAT || size <= 0.05f) return 1;
    int n = (int)K_MIN(floorf(room / size + (mode == REPEAT_ROUND ? 0.5f : 0.001f)), 2000);
    if (mode == REPEAT_ROUND) {
        n = K_MAX(n, 1);
        *w = *step = room / (float)n;
        return n;
    }
    *w = *step = size;
    if (mode == REPEAT_SPACE) {
        float gap = (room - (float)n * size) / (float)(n + 1);
        *x = at + gap;
        *step = size + gap;
        return n;
    }
    n = (int)K_MIN(ceilf((room / size - 1) / 2), 1000);
    *x = at + (room - size) / 2 - (float)n * size;
    return 2 * n + 1;
}

static void piece(Painter *p, const KImage *im, KRect cut, RectF to, CssRepeat rep, float tw, float th) {
    int w = cut.x1 - cut.x0, h = cut.y1 - cut.y0;
    if (w <= 0 || h <= 0 || to.w <= 0 || to.h <= 0) return;
    KImage *part = k_image_new(w, h);
    if (!part) return;
    for (int y = 0; y < h; y++) memcpy(part->px + (size_t)y * (size_t)w, im->px + (size_t)(cut.y0 + y) * (size_t)im->w + cut.x0, (size_t)w * sizeof(u32));
    float x, y, sx, sy;
    int nx = tiles(rep.x, to.x, to.w, tw, &x, &sx, &tw), ny = tiles(rep.y, to.y, to.h, th, &y, &sy, &th);
    KClipState save = k_canvas_save(p->c);
    if (web_is_straight(p->m)) {
        k_canvas_clip_rect(p->c, web_device_rect(p, to));
    } else {
        KPath path = {0};
        k_path_rect(&path, to.x, to.y, to.w, to.h);
        k_canvas_clip_path(p->c, &path, p->m, 0);
        k_path_free(&path);
    }
    for (int j = 0; j < ny && !web_painter_stop(p); j++)
        for (int i = 0; i < nx; i++) {
            RectF t = {x + (float)i * sx, y + (float)j * sy, tw, th};
            KMat m = k_mat_mul(k_mat(t.w, 0, 0, t.h, t.x, t.y), p->m);
            if (web_is_straight(p->m)) { /* whole pixels, so that the pieces meet */
                KRect k = web_device_rect(p, t);
                m = k_mat((float)K_MAX(k.x1 - k.x0, 1), 0, 0, (float)K_MAX(k.y1 - k.y0, 1), (float)k.x0, (float)k.y0);
            }
            k_canvas_draw_image(p->c, part, m, 1, K_BLEND_NORMAL);
        }
    k_canvas_restore(p->c, save);
    k_image_free(part);
}

int web_paint_border_image(Painter *p, const Style *s, RectF box, const float border[4], int left, int right) {
    RectF a = {box.x, box.y, box.w, box.h};
    float iw, ih, kx, ky, cut[4], w[4], out[4], k = 1;
    for (int i = 0; i < 4; i++) out[i] = (i == 1 && !right) || (i == 3 && !left) ? 0 : web_image_outset(s, border, i);
    a.x -= out[3], a.y -= out[0], a.w += out[1] + out[3], a.h += out[0] + out[2];
    KImage *im = source(p, s, a, &iw, &ih, &kx, &ky);
    if (!im) return 0;
    for (int i = 0; i < 4; i++) {
        float natural = i & 1 ? iw : ih, room = i & 1 ? a.w : a.h, scale = i & 1 ? kx : ky;
        CssLen c = {0, 1, NULL, L_LEN}, l = {1, 0, NULL, L_FR};
        if (s->bi_slice) c = s->bi_slice->v[i];
        if (s->bi_width) l = s->bi_width->v[i];
        float own = K_MIN(c.kind == L_FR ? c.v : css_px(c, natural), natural);
        cut[i] = own * scale;
        w[i] = l.kind == L_FR ? l.v * border[i] : l.kind == L_AUTO ? own : css_px(l, room);
        if ((i == 1 && !right) || (i == 3 && !left)) w[i] = 0;
    }
    if (w[1] + w[3] > a.w) k = K_MIN(k, a.w / (w[1] + w[3]));
    if (w[0] + w[2] > a.h) k = K_MIN(k, a.h / (w[0] + w[2]));
    for (int i = 0; i < 4; i++) w[i] *= k;
    int cx[4] = {0, (int)(cut[3] + 0.5f), im->w - (int)(cut[1] + 0.5f), im->w}, cy[4] = {0, (int)(cut[0] + 0.5f), im->h - (int)(cut[2] + 0.5f), im->h};
    float x[4] = {a.x, a.x + w[3], a.x + a.w - w[1], a.x + a.w}, y[4] = {a.y, a.y + w[0], a.y + a.h - w[2], a.y + a.h};
    /* how much each part is enlarged: the middle follows the sides that exist */
    float up[3] = {cut[0] > 0 ? w[0] / cut[0] : 0, 0, cut[2] > 0 ? w[2] / cut[2] : 0}, along[3] = {cut[3] > 0 ? w[3] / cut[3] : 0, 0, cut[1] > 0 ? w[1] / cut[1] : 0};
    up[1] = up[0] > 0 ? up[0] : up[2] > 0 ? up[2] : 1 / kx;
    along[1] = along[0] > 0 ? along[0] : along[2] > 0 ? along[2] : 1 / ky;
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            if (i == 1 && j == 1 && !(s->bi_slice && s->bi_slice->fill)) continue;
            KRect c = {cx[i], cy[j], cx[i + 1], cy[j + 1]};
            RectF to = {x[i], y[j], x[i + 1] - x[i], y[j + 1] - y[j]};
            CssRepeat rep = {i == 1 ? s->bi_repeat.x : NO_REPEAT, j == 1 ? s->bi_repeat.y : NO_REPEAT};
            piece(p, im, c, to, rep, (float)(c.x1 - c.x0) * up[j], (float)(c.y1 - c.y0) * along[i]);
        }
    k_image_free(im);
    return 1;
}
