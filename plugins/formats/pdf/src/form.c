/* Form XObjects, transparency groups, soft masks, ExtGState and annotations. */
#include "interp.h"

#include <math.h>

/* ---- forms and groups ---------------------------------------------------- */

static double clip_area(const KCanvas *c) { return (double)(c->clip.x1 - c->clip.x0) * (c->clip.y1 - c->clip.y0); }

/* Runs the stream in its own coordinate system, clipped to its box. The caller
 * has saved the state. */
static void run_form(Interp *in, const Obj *form) {
    Doc *d = in->d;
    const Obj *dict = &form->u.st->dict;
    KMat m;
    float box[4];
    if (get_matrix(d, get(d, dict, "Matrix"), &m)) in->gs.ctm = k_mat_mul(m, in->gs.ctm);
    if (in->canvas && get_rect(d, get(d, dict, "BBox"), box)) {
        KPath p = {0};
        k_path_rect(&p, box[0], box[1], box[2] - box[0], box[3] - box[1]);
        paint_clip(in, &p, in->gs.ctm, 0);
        k_path_free(&p);
        if (interp_nothing_visible(in)) return;
    }
    CacheItem *item;
    const KBuf *code = stream_content(d, form, &item);
    const Obj *res = get(d, dict, "Resources");
    KMat base = in->base;
    KMat tm = in->tm, tlm = in->tlm;
    in->base = in->gs.ctm;
    if (code) interp_run(in, code->data, code->len, res->type == O_DICT ? res : in->res);
    in->base = base;
    in->tm = tm;
    in->tlm = tlm;
    cache_release(d, item);
}

static void plain_state(GState *g) {
    softmask_release(g->smask);
    g->smask = NULL;
    g->fill_alpha = g->stroke_alpha = 1;
    g->blend = K_BLEND_NORMAL;
}

void form_draw(Interp *in, const Obj *form) {
    if (form->type != O_STREAM || in->stop) return;
    const Obj *group = get(in->d, &form->u.st->dict, "Group");
    GState *g = &in->gs;
    /* A group that is composited as it is, over what is already there, gives
     * the same result as drawing its contents directly. */
    int transparent = in->canvas && obj_is_name(get(in->d, group, "S"), "Transparency");
    int plain = g->fill_alpha >= 1 && g->blend == K_BLEND_NORMAL && !g->smask;
    if (transparent && plain) {
        const Obj *iso = get(in->d, group, "I"), *ko = get(in->d, group, "K");
        if (!(iso->type == O_BOOL && iso->u.i) && !(ko->type == O_BOOL && ko->u.i)) transparent = 0;
    }
    if (!transparent) {
        interp_save(in);
        run_form(in, form);
        interp_restore(in);
        return;
    }
    if (interp_nothing_visible(in)) return;
    interp_save(in);
    /* shrink to the box first: layers cost by the pixel */
    float box[4];
    KMat m = g->ctm, own;
    if (get_matrix(in->d, get(in->d, &form->u.st->dict, "Matrix"), &own)) m = k_mat_mul(own, m);
    if (get_rect(in->d, get(in->d, &form->u.st->dict, "BBox"), box)) {
        KPath p = {0};
        k_path_rect(&p, box[0], box[1], box[2] - box[0], box[3] - box[1]);
        paint_clip(in, &p, m, 0);
        k_path_free(&p);
    }
    if (!interp_nothing_visible(in) && !interp_spend(in, clip_area(in->canvas))) {
        KCanvas *parent = in->canvas;
        KClipState s = paint_begin(in);
        float alpha = g->fill_alpha;
        KBlend blend = g->blend;
        KCanvas layer = k_canvas_layer_begin(parent);
        interp_save(in);
        plain_state(g);
        in->canvas = &layer;
        run_form(in, form);
        in->canvas = parent;
        interp_restore(in);
        k_canvas_layer_end(parent, &layer, alpha, blend);
        paint_end(in, s);
    }
    interp_restore(in);
}

/* ---- soft masks ---------------------------------------------------------- */

void softmask_release(SoftMask *m) {
    if (!m || --m->refs) return;
    k_canvas_done(&m->layer);
    k_free(m->layer.px);
    k_free(m);
}

void form_set_softmask(Interp *in, const Obj *o) {
    Doc *d = in->d;
    GState *g = &in->gs;
    softmask_release(g->smask);
    g->smask = NULL;
    const Obj *form = get(d, o, "G");
    if (o->type != O_DICT || form->type != O_STREAM || interp_nothing_visible(in) || in->nesting > 12) return;
    if (interp_spend(in, clip_area(in->canvas) * 2)) return;
    int luminosity = obj_is_name(get(d, o, "S"), "Luminosity");
    SoftMask *m = k_alloc(sizeof(*m));
    m->refs = 1;
    /* the mask has nothing to do with the clip in force, only with its extent */
    m->layer = k_canvas_layer_begin(in->canvas);
    u32 backdrop = 0xFF000000u;
    if (luminosity) {
        const Obj *group = get(d, &form->u.st->dict, "Group"), *bc = get(d, o, "BC"), *cso = get(d, group, "CS");
        CacheItem *item = NULL;
        float c[MAX_COMPS] = {0};
        if (bc->type == O_ARRAY && cso->type != O_NULL) {
            const ColorSpace *cs = cs_get(d, get(d, &form->u.st->dict, "Resources"), cso, &item);
            if (get_floats(d, bc, c, MAX_COMPS) >= cs->n && cs->kind != CS_PATTERN) backdrop = cs_rgb(cs, c);
            cache_release(d, item);
        } else if (bc->type == O_ARRAY) {
            int n = get_floats(d, bc, c, 4);
            if (n == 1 || n == 3 || n == 4) backdrop = cs_rgb(cs_device(n), c);
        }
        KPaint p = k_solid(backdrop);
        k_canvas_fill_rect(&m->layer, m->layer.area, &p);
    }
    KCanvas *parent = in->canvas;
    interp_save(in);
    plain_state(g);
    int hidden = in->hidden, fixed = in->fixed_color;
    in->hidden = in->fixed_color = 0;
    g->fill.cs = g->stroke.cs = cs_device(1);
    g->fill.pattern = g->stroke.pattern = NULL;
    g->fill.rgb = g->stroke.rgb = 0xFF000000u;
    in->canvas = &m->layer;
    /* restoring must not mix the mask's clip with the parent's */
    KClipState own = k_canvas_save(&m->layer);
    run_form(in, form);
    k_canvas_restore(&m->layer, own);
    in->canvas = parent;
    in->hidden = hidden;
    in->fixed_color = fixed;
    interp_restore(in);

    u8 curve[256];
    KArena a = {0};
    const Obj *tr = get(d, o, "TR");
    Func *f = tr->type == O_DICT || tr->type == O_STREAM ? func_load(d, &a, tr) : NULL;
    for (int i = 0; i < 256; i++) {
        float x = (float)i / 255, y[MAX_COMPS] = {x};
        if (f && func_inputs(f) == 1) func_eval(f, &x, y);
        curve[i] = (u8)(K_CLAMP(y[0], 0.0f, 1.0f) * 255 + 0.5f);
    }
    k_arena_free(&a);
    KCanvas *l = &m->layer;
    size_t n = (size_t)(l->area.x1 - l->area.x0) * (size_t)(l->area.y1 - l->area.y0);
    for (size_t i = 0; i < n; i++) {
        u32 p = l->px[i];
        u32 v = luminosity ? ((p >> 16 & 255) * 77 + (p >> 8 & 255) * 151 + (p & 255) * 28 + 128) >> 8 : p >> 24;
        l->px[i] = (u32)curve[v] << 24;
    }
    g->smask = m;
}

/* ---- ExtGState ----------------------------------------------------------- */

static KBlend blend_mode(Doc *d, const Obj *o) {
    static const char *const names[] = {"Normal", "Multiply", "Screen", "Overlay", "Darken", "Lighten", "ColorDodge",
                                        "ColorBurn", "HardLight", "SoftLight", "Difference", "Exclusion", "Hue",
                                        "Saturation", "Color", "Luminosity"};
    const Obj *list = o;
    for (u32 k = 0; k < (list->type == O_ARRAY ? list->n : 1); k++) { /* the first one known */
        o = list->type == O_ARRAY ? at(d, list, k) : list;
        for (int i = 0; i < K_COUNT(names); i++)
            if (obj_is_name(o, names[i])) return (KBlend)i;
    }
    return K_BLEND_NORMAL;
}

void form_set_extgstate(Interp *in, const Obj *gs) {
    Doc *d = in->d;
    GState *g = &in->gs;
    if (gs->type != O_DICT) return;
    g->line_width = (float)get_num(d, gs, "LW", g->line_width);
    g->cap = (KCap)K_CLAMP(get_int(d, gs, "LC", g->cap), 0, 2);
    g->join = (KJoin)K_CLAMP(get_int(d, gs, "LJ", g->join), 0, 2);
    g->miter = (float)get_num(d, gs, "ML", g->miter);
    g->fill_alpha = (float)K_CLAMP(get_num(d, gs, "ca", g->fill_alpha), 0.0, 1.0);
    g->stroke_alpha = (float)K_CLAMP(get_num(d, gs, "CA", g->stroke_alpha), 0.0, 1.0);
    const Obj *bm = get(d, gs, "BM"), *dash = get(d, gs, "D"), *font = get(d, gs, "Font"), *sm = get(d, gs, "SMask");
    if (bm->type != O_NULL) g->blend = blend_mode(d, bm);
    if (dash->type == O_ARRAY) {
        g->ndash = get_floats(d, at(d, dash, 0), g->dash, K_COUNT(g->dash));
        g->dash_phase = (float)obj_num(at(d, dash, 1), 0);
        float sum = 0;
        for (int i = 0; i < g->ndash; i++) sum += g->dash[i] = fabsf(g->dash[i]);
        if (!(sum > 0)) g->ndash = 0;
    }
    if (font->type == O_ARRAY) {
        CacheItem *item;
        g->font = font_get(d, at(d, font, 0), &item);
        interp_hold(in, item);
        g->font_size = (float)obj_num(at(d, font, 1), g->font_size);
    }
    if (sm->type == O_NAME) {
        softmask_release(g->smask);
        g->smask = NULL;
    } else if (sm->type == O_DICT && in->canvas) {
        form_set_softmask(in, sm);
    }
}

/* Does anything use a blend mode that shows on an empty page? Those have to be
 * composited before the paper gets under them (11.4.7); it is rare enough for
 * the others to be drawn straight onto the paper. */
static int blends(Doc *d, const Obj *res, int depth, int *budget) {
    const Obj *gs = get(d, res, "ExtGState"), *xo = get(d, res, "XObject");
    for (u32 i = 0; gs->type == O_DICT && i < gs->n && --*budget > 0; i++) {
        const Obj *bm = get(d, resolve(d, &gs->u.d[i].val), "BM");
        if (bm->type == O_NULL) continue;
        KBlend m = blend_mode(d, bm);
        if (m != K_BLEND_NORMAL && m != K_BLEND_MULTIPLY && m != K_BLEND_DARKEN) return 1;
    }
    for (u32 i = 0; depth < 3 && xo->type == O_DICT && i < xo->n && --*budget > 0; i++) {
        const Obj *x = resolve(d, &xo->u.d[i].val);
        if (x->type == O_STREAM && obj_is_name(get(d, x, "Subtype"), "Form") && blends(d, get(d, x, "Resources"), depth + 1, budget))
            return 1;
    }
    return 0;
}

int page_needs_group(Doc *d, const Page *p) {
    long known = p->group;
    if (!known) {
        int budget = 300;
        known = blends(d, p->resources, 0, &budget) ? 2 : 1;
        ((Page *)p)->group = known; /* every thread would write the same */
    }
    return known == 2;
}

/* ---- annotations --------------------------------------------------------- */

static const Obj *appearance(Doc *d, const Obj *annot) {
    const Obj *n = get(d, get(d, annot, "AP"), "N");
    if (n->type != O_DICT) return n;
    const Obj *state = get(d, annot, "AS"); /* one of several, such as a ticked box */
    return state->type == O_NAME ? get(d, n, state->u.s) : &obj_null;
}

void annots_draw(Interp *in, const Page *page) {
    Doc *d = in->d;
    const Obj *annots = get(d, page->dict, "Annots");
    for (u32 i = 0; annots->type == O_ARRAY && i < annots->n && !in->stop; i++) {
        const Obj *a = at(d, annots, i);
        float rect[4], box[4];
        i64 flags = get_int(d, a, "F", 0);
        if (a->type != O_DICT || (flags & (2 | 32)) || obj_is_name(get(d, a, "Subtype"), "Popup")) continue;
        const Obj *form = appearance(d, a), *oc = obj_raw(a, "OC");
        if (form->type != O_STREAM || !get_rect(d, get(d, a, "Rect"), rect)) continue;
        if (oc->type != O_NULL && !oc_visible(d, oc)) continue;
        if (in->canvas && !paint_touches(in, rect, in->gs.ctm, 1)) continue;
        if (!get_rect(d, get(d, &form->u.st->dict, "BBox"), box)) continue;
        /* 12.5.5: the transformed box of the appearance is fitted to the rectangle */
        KMat m = k_mat_identity();
        get_matrix(d, get(d, &form->u.st->dict, "Matrix"), &m);
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (int k = 0; k < 4; k++) {
            KPt p = k_mat_apply(m, box[k & 1 ? 2 : 0], box[k & 2 ? 3 : 1]);
            x0 = K_MIN(x0, p.x), x1 = K_MAX(x1, p.x), y0 = K_MIN(y0, p.y), y1 = K_MAX(y1, p.y);
        }
        if (!(x1 - x0 > 1e-6f && y1 - y0 > 1e-6f)) continue;
        float sx = (rect[2] - rect[0]) / (x1 - x0), sy = (rect[3] - rect[1]) / (y1 - y0);
        interp_save(in);
        in->gs.ctm = k_mat_mul(k_mat(sx, 0, 0, sy, rect[0] - x0 * sx, rect[1] - y0 * sy), in->gs.ctm);
        form_draw(in, form);
        interp_restore(in);
    }
}
