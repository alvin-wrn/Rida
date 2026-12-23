/* What an equation draws besides its letters. */
#include "web/layout/math.h"
#include "web/paint/paint.h"

#include <math.h>

void web_paint_math(Painter *p, const Box *b, float x, float y) {
    const MathBox *m = b->math;
    const Style *s = b->style;
    KPaint paint = k_solid(p->ink_only ? 0xFF000000 : s->text_fill.current ? s->color.v : s->text_fill.v);
    float scale = K_MAX(k_mat_scale(p->m), 1e-6f), base = y + m->asc;
    for (int i = 0; i < m->n; i++) {
        const MathPiece *v = &m->v[i];
        if (v->kind == PIECE_GLYPH) {
            KMat em = k_mat_mul(k_mat(v->flip ? -v->w : v->w, 0, 0, -v->h, x + v->x, base + v->y), p->m);
            k_canvas_glyph(p->c, p->d->faces[v->face]->font, (int)v->glyph, em, &paint);
        } else if (v->kind == PIECE_BAR) { /* never thinner than a pixel */
            float thin = 1 / scale;
            RectF r = {x + v->x, base + v->y, v->w, v->h};
            if (r.h < r.w) r.h = K_MAX(floorf(r.h * scale + 0.5f) / scale, thin);
            else r.w = K_MAX(floorf(r.w * scale + 0.5f) / scale, thin);
            web_fill(p, r, &paint);
        } else {
            KPath path = {0};
            KStroke k = {K_MAX(v->line, 1 / scale), 0, K_CAP_BUTT, K_JOIN_MITER, NULL, 0, 0};
            if (v->kind == PIECE_ELLIPSE) {
                k_path_ellipse(&path, x + v->x + v->w / 2, base + v->y + v->h / 2, v->w / 2, v->h / 2);
            } else {
                k_path_move(&path, x + v->x, base + v->y);
                k_path_line(&path, x + v->x + v->w, base + v->y + v->h);
            }
            k_canvas_stroke_path(p->c, &path, p->m, &k, &paint);
            k_path_free(&path);
        }
    }
}
