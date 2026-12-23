/* Showing strings: glyph placement, render modes, Type 3 glyphs. */
#include "interp.h"

#include <math.h>

void text_begin(Interp *in) {
    in->tm = in->tlm = k_mat_identity();
    k_path_reset(&in->text_clip);
}

void text_end(Interp *in) {
    if (in->text_clip.nverbs && in->canvas) k_canvas_clip_path(in->canvas, &in->text_clip, k_mat_identity(), 0);
    k_path_reset(&in->text_clip);
}

void text_adjust(Interp *in, double amount) {
    const GState *g = &in->gs;
    float t = (float)(-K_CLAMP(amount, -1e7, 1e7) / 1000) * g->font_size;
    if (g->font && font_vertical(g->font)) in->tm = k_mat_mul(k_mat(1, 0, 0, 1, 0, t), in->tm);
    else in->tm = k_mat_mul(k_mat(1, 0, 0, 1, t * g->h_scale, 0), in->tm);
}

static void type3_glyph(Interp *in, const Font *f, const FontChar *c, KMat m) {
    const Obj *proc = font_proc(f, c->code);
    if (proc->type != O_STREAM || in->nesting > 8 || interp_nothing_visible(in)) return;
    CacheItem *item;
    const KBuf *code = stream_content(in->d, proc, &item);
    const Obj *res = font_resources(f);
    KMat tm = in->tm, tlm = in->tlm;
    int fixed = in->fixed_color;
    interp_save(in);
    in->gs.ctm = k_mat_mul(font_matrix(f), m);
    /* the glyph starts from the current colour, for strokes too */
    in->gs.stroke = in->gs.fill;
    in->gs.stroke_alpha = in->gs.fill_alpha;
    in->gs.text_mode = 0;
    in->gs.line_width = 1;
    in->gs.ndash = 0;
    if (code) interp_run(in, code->data, code->len, res->type == O_DICT ? res : in->res);
    interp_restore(in);
    in->fixed_color = fixed;
    in->tm = tm;
    in->tlm = tlm;
    cache_release(in->d, item);
}

/* Far from the clip? A generous guess, as no font box can be trusted. */
static int glyph_outside(const Interp *in, KMat m) {
    const KRect *c = &in->canvas->clip;
    float reach = 2.5f * K_MAX(hypotf(m.a, m.b), hypotf(m.c, m.d));
    return m.e + reach < (float)c->x0 || m.e - reach > (float)c->x1 || m.f + reach < (float)c->y0 || m.f - reach > (float)c->y1;
}

/* `m` maps the em square to the device, `user` maps it to user space. */
static void draw_glyph(Interp *in, const FontChar *c, KMat m, KMat user, KClipState *begun, int *active) {
    const GState *g = &in->gs;
    int mode = g->text_mode;
    if (!c->font || c->glyph < 0) return;
    if (mode < 4 && (mode == 3 || interp_nothing_visible(in) || glyph_outside(in, m))) return;
    if (!*active) { /* one combined clip for the whole string */
        *begun = paint_begin(in);
        *active = 1;
    }
    int fill = mode % 4 == 0 || mode % 4 == 2, stroke = mode % 4 == 1 || mode % 4 == 2;
    if (interp_nothing_visible(in)) fill = stroke = 0;
    if (fill && !g->fill.pattern) {
        KPaint p = k_solid(g->fill.rgb);
        p.alpha = g->fill_alpha;
        p.blend = g->blend;
        k_canvas_glyph(in->canvas, c->font, c->glyph, m, &p);
        fill = 0;
    }
    if (!fill && !stroke && mode < 4) return;
    KPath em = {0}, shape = {0};
    if (k_font_outline(c->font, c->glyph, &em)) {
        k_path_append(&shape, &em, user);
        SoftMask *sm = in->gs.smask; /* already in the clip */
        in->gs.smask = NULL;
        if (fill) paint_fill(in, &shape, g->ctm, 0);
        if (stroke) paint_stroke(in, &shape, g->ctm);
        in->gs.smask = sm;
        if (mode >= 4 && in->text_clip.npts < 2000000) k_path_append(&in->text_clip, &em, m);
    }
    k_path_free(&em);
    k_path_free(&shape);
}

void text_show(Interp *in, const Obj *str) {
    const GState *g = &in->gs;
    const Font *f = g->font;
    if (str->type != O_STRING || !f) return;
    const u8 *s = (const u8 *)str->u.s, *end = s + str->n;
    int type3 = font_is_type3(f), vertical = font_vertical(f), active = 0;
    float ascent, descent;
    KClipState begun;
    FontChar c;
    font_extent(f, &ascent, &descent);
    /* Letters set apart are still one word, unless they are very far apart. */
    float spacing = g->font_size != 0 ? g->char_space / g->font_size : 0;
    if (!(spacing > 0 && spacing < 0.6f)) spacing = 0;
    while (s < end && !in->stop) {
        int used = font_next(f, s, end, &c);
        if (!used) break;
        s += used;
        /* glyph space (em) -> text space -> user space -> device */
        KMat em = k_mat(g->font_size * g->h_scale, 0, 0, g->font_size, 0, g->rise);
        KMat user = k_mat_mul(em, in->tm);
        if (vertical) user = k_mat_mul(k_mat(1, 0, 0, 1, -c.vx, -c.vy), user);
        KMat m = k_mat_mul(user, g->ctm);
        if (in->text) {
            char t[256];
            int n = font_text(f, &c, t, (int)sizeof(t) - 1);
            if (!in->hidden) sink_char(in->text, t, n, m, vertical ? -c.down : c.width, spacing, ascent, descent, vertical);
        } else if (type3) {
            if (g->text_mode != 3 && !in->hidden) type3_glyph(in, f, &c, m);
        } else {
            if (c.stretch != 1) {
                KMat fit = k_mat(c.stretch, 0, 0, 1, 0, 0);
                m = k_mat_mul(fit, m);
                user = k_mat_mul(fit, user);
            }
            draw_glyph(in, &c, m, user, &begun, &active);
        }
        float extra = g->char_space + (c.bytes == 1 && c.code == 32 ? g->word_space : 0);
        if (vertical) in->tm = k_mat_mul(k_mat(1, 0, 0, 1, 0, c.down * g->font_size + extra), in->tm);
        else in->tm = k_mat_mul(k_mat(1, 0, 0, 1, (c.width * g->font_size + extra) * g->h_scale, 0), in->tm);
        in->ops_left--;
    }
    if (active) paint_end(in, begun);
}
