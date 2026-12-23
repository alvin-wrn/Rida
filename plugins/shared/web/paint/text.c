/* Glyphs, decorations, emphasis marks, tab leaders and text shadows. */
#include "web/paint/paint.h"

#include <math.h>

typedef struct Pen {
    Painter *p;
    const Style *s;
    float size;
} Pen;

static void glyph(const Pen *n, const Face *f, u32 g, float x, float y, float size, int upright, const KPaint *paint) {
    KMat em = k_mat(size, 0, f->oblique ? size * 0.2f : 0, -size, x, y);
    if (upright) { /* turned back against the page, centred on the line's axis */
        const KFontMetrics *m = k_font_metrics(f->font);
        float adv = k_font_advance(f->font, (int)g), mid = (0.88f - 0.12f) / 2;
        (void)m;
        em = k_mat(0, -size, -size, 0, x + size * 0.88f, y - size * mid + size * adv / 2);
    }
    em = k_mat_mul(em, n->p->m);
    if (web_is_straight(n->p->m) && !upright) em.f = floorf(em.f + 0.5f); /* crisp baselines */
    k_canvas_glyph(n->p->c, f->font, (int)g, em, paint);
    if (f->bold) {
        KMat again = em;
        float d = K_MAX(size * 0.028f * k_mat_scale(n->p->m), 0.3f), k = k_mat_scale(n->p->m);
        again.e += d * n->p->m.a / K_MAX(k, 1e-6f);
        again.f += d * n->p->m.b / K_MAX(k, 1e-6f);
        k_canvas_glyph(n->p->c, f->font, (int)g, again, paint);
    }
}

static void run(const Pen *n, const Inline *in, const Frag *f, float x, float y, const KPaint *paint) {
    const WebDoc *d = n->p->d;
    const Atom *v = f->alt ? in->first_atoms : in->atoms;
    const Move *moves = f->alt ? in->first_moves : in->moves;
    float pen = x + (f->rtl ? f->x + f->w : f->x), base = y + f->y;
    float lo = n->p->clip[0] - n->size * 3, hi = n->p->clip[2] + n->size * 3;
    for (int i = f->a0; i < f->a1; i++) {
        const Atom *a = &v[i];
        float adv = a->adv + (a->flags & AF_SPACE ? f->space_add : a->flags & AF_CJK ? f->cjk_add : 0);
        if (f->rtl) pen -= adv;
        if (!(a->flags & AF_SPACE) && pen < hi && pen + adv > lo && a->glyph) {
            float size = a->glyph & GLYPH_SMALL ? n->size * SMALL_CAPS : n->size;
            const Move *m = GLYPH_MOVE(a->glyph) ? &moves[GLYPH_MOVE(a->glyph)] : NULL;
            glyph(n, d->faces[a->face], GLYPH_ID(a->glyph), pen + (m ? m->x : 0), base - (m ? m->y : 0), size, a->flags & AF_UPRIGHT, paint);
        }
        if (!f->rtl) pen += adv;
    }
}

/* ---- lines under, over and through --------------------------------------------------- */

static void decoration_line(Painter *p, float x, float y, float w, float t, int style, u32 color) {
    KPaint paint = k_solid(color);
    float px = K_MAX(floorf(t * k_mat_scale(p->m) + 0.5f), 1) / K_MAX(k_mat_scale(p->m), 1e-6f);
    RectF r = {x, y - px / 2, w, px};
    if (style == DS_WAVY) {
        KPath path = {0};
        float step = K_MAX(t * 3, 3), at = floorf(x / step) * step;
        KClipState save = k_canvas_save(p->c);
        RectF clip = {x, y - step * 2, w, step * 4};
        k_canvas_clip_rect(p->c, web_device_rect(p, clip));
        k_path_move(&path, at, y);
        for (int up = 1; at < x + w && path.nverbs < 20000; at += step, up = -up)
            k_path_quad(&path, at + step / 2, y + (float)up * step * 0.8f, at + step, y);
        KStroke s = {px, 0, K_CAP_BUTT, K_JOIN_ROUND, NULL, 0, 0};
        k_canvas_stroke_path(p->c, &path, p->m, &s, &paint);
        k_path_free(&path);
        k_canvas_restore(p->c, save);
        return;
    }
    if (style == DS_DOTTED || style == DS_DASHED) {
        web_paint_edge(p, r, 0, style == DS_DOTTED ? BS_DOTTED : BS_DASHED, color);
        return;
    }
    web_fill(p, r, &paint);
    if (style == DS_DOUBLE) {
        r.y += 2 * px;
        web_fill(p, r, &paint);
    }
}

static void decorate(Painter *p, const Box *text, const Frag *f, float x, float y, int through) {
    const Box *b = text->style->deco_line ? text : text->parent;
    int guard = 0;
    for (; b && guard < WEB_MAX_NESTING; b = b->parent, guard++) {
        const Style *s = b->style;
        int lines = through ? s->deco_line & DECO_THROUGH : s->deco_line & ~DECO_THROUGH;
        if (lines && b->type != BOX_TEXT) {
            const KFontMetrics *m = k_font_metrics(p->d->faces[web_face_primary((WebDoc *)p->d, s)]->font);
            float t = css_is_len(s->deco_thickness) ? css_px(s->deco_thickness, s->font_size)
                    : K_CLAMP(m->underline_size, 0.03f, 0.12f) * s->font_size;
            float under = css_is_len(s->underline_offset) ? css_px(s->underline_offset, s->font_size) + t / 2
                        : K_CLAMP(-m->underline_pos, 0.08f, 0.2f) * s->font_size;
            u32 color = web_color(s->deco_color, s);
            float fx = x + f->x, fy = y + f->y;
            if ((s->orient == OR_RL && s->writing_mode != WM_SIDEWAYS_RL) || s->orient == OR_LR) under = -s->font_size * 0.95f; /* on the right of the column */
            if (lines & DECO_UNDERLINE) decoration_line(p, fx, fy + under, f->w, t, s->deco_style, color);
            if (lines & DECO_OVERLINE) decoration_line(p, fx, fy - K_CLAMP(m->ascent, 0.5f, 1.2f) * s->font_size, f->w, t, s->deco_style, color);
            if (lines & DECO_THROUGH) decoration_line(p, fx, fy - K_CLAMP(m->x_height, 0.35f, 0.6f) * s->font_size * 0.55f, f->w, t, s->deco_style, color);
        }
        if (b->atomic || b->flt || b->abs || b->type == BOX_CELL) break; /* does not get into these */
    }
}

/* ---- emphasis ------------------------------------------------------------------------------- */

static void emphasis(const Pen *n, const Inline *in, const Frag *f, float x, float y) {
    static const u32 marks[][2] = {{0, 0}, {0x2022, 0x25E6}, {0x25CF, 0x25CB}, {0x25C9, 0x25CE}, {0x25B2, 0x25B3}, {0xFE45, 0xFE46}};
    const Style *s = n->s;
    const CssEmphasis *e = &s->text_emphasis;
    const Atom *v = f->alt ? in->first_atoms : in->atoms;
    u32 cp = e->kind < K_COUNT(marks) ? marks[e->kind][e->open != 0] : '*';
    if (e->kind == EM_STRING && e->string) {
        const char *q = e->string;
        cp = k_utf8_next(&q, NULL);
    }
    KFont *font = NULL;
    for (int i = f->a0; i < f->a1 && !font; i++)
        if (k_font_glyph(n->p->d->faces[v[i].face]->font, cp)) font = n->p->d->faces[v[i].face]->font;
    if (!font) font = k_sysfont_for_char(cp, 400, 0);
    if (!font) return;
    Face face = {font, 0, 0, 0, NULL, 0, 0, 0, 0};
    int g = k_font_glyph(font, cp);
    float size = n->size / 2, w = k_font_advance(font, g) * size, pen = x + f->x;
    float base = y + f->y + (s->emphasis_under ? n->size * 0.62f : -n->size * 0.95f);
    KPaint paint = k_solid(web_color(s->emphasis_color, s));
    for (int i = f->a0; i < f->a1; i++) {
        float adv = v[i].adv + (v[i].flags & AF_SPACE ? f->space_add : v[i].flags & AF_CJK ? f->cjk_add : 0);
        if (v[i].flags & AF_MARK) glyph(n, &face, (u32)g, pen + (adv - w) / 2, base, size, 0, &paint);
        pen += adv;
    }
}

/* ---- a fragment ---------------------------------------------------------------------------------- */

static void leader(const Pen *n, const Frag *f, float x, float y) {
    const WebDoc *d = n->p->d;
    if (!f->leader || f->leader == ' ') return;
    KPaint paint = k_solid(n->s->color.v);
    if (f->leader == '_') {
        RectF r = {x + f->x, y + f->y + n->size * 0.1f, f->w, K_MAX(n->size * 0.05f, 0.7f)};
        web_fill(n->p, r, &paint);
        return;
    }
    const Face *face = d->faces[web_face_primary((WebDoc *)d, n->s)];
    int g = k_font_glyph(face->font, (u32)(u8)f->leader);
    float w = k_font_advance(face->font, g) * n->size;
    if (w < 0.5f) return;
    /* the dots of all lines fall on the same grid */
    float at = ceilf((x + f->x) / w) * w, end = x + f->x + f->w;
    for (int guard = 0; at + w <= end + 0.1f && guard < 5000; at += w, guard++) glyph(n, face, (u32)g, at, y + f->y, n->size, 0, &paint);
}

void web_paint_text(Painter *p, const Box *block, const Frag *f, float x, float y) {
    const Box *b = f->box;
    const Style *s = f->alt && b->style == block->style && block->first_line ? block->first_line : b->style;
    const Inline *in = block->inl;
    if (s->visibility != VIS_VISIBLE) return;
    if (x + f->x - s->font_size * 2 > p->clip[2] || x + f->x + f->w + s->font_size * 2 < p->clip[0]) return;
    Pen n = {p, s, s->font_size};
    if (p->ink_only) {
        KPaint black = k_solid(0xFF000000);
        if (f->type != FRAG_LEADER) run(&n, in, f, x, y, &black);
        return;
    }
    decorate(p, b, f, x, y, 0);
    if (f->type == FRAG_LEADER) {
        leader(&n, f, x, y);
        return;
    }
    const CssShadow *v = s->text_shadow.v;
    for (int i = s->text_shadow.n; i-- > 0;) {
        KPaint paint = k_solid(web_color(v[i].color, s));
        if (v[i].blur < 1) {
            run(&n, in, f, x + v[i].x, y + v[i].y, &paint);
            continue;
        }
        /* a soft shadow out of a few faint copies */
        paint.alpha = 0.16f;
        for (int k = 0; k < 9; k++) {
            float a = (float)k * (float)K_PI / 4, r = k == 8 ? 0 : v[i].blur / 2;
            run(&n, in, f, x + v[i].x + cosf(a) * r, y + v[i].y + sinf(a) * r, &paint);
        }
    }
    u32 color = s->text_fill.current ? s->color.v : s->text_fill.v;
    if (color >> 24) {
        KPaint paint = k_solid(color);
        run(&n, in, f, x, y, &paint);
    }
    if (s->text_emphasis.kind) emphasis(&n, in, f, x, y);
    decorate(p, b, f, x, y, 1);
}
