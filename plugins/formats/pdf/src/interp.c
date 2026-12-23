/* The content stream machine: operands, operators, graphics state, paths. */
#include "interp.h"

#include <math.h>

#define MAX_OPERANDS 64
#define MAX_SAVED 2048
#define MAX_NESTING 24
#define MAX_PATH_POINTS 4000000

/* ---- life cycle ---------------------------------------------------------- */

static void ink_black(Ink *k) {
    memset(k, 0, sizeof(*k));
    k->cs = cs_device(1);
    k->rgb = 0xFF000000u;
}

void interp_init(Interp *in, Doc *d, KCanvas *canvas, KMat ctm) {
    memset(in, 0, sizeof(*in));
    in->d = d;
    in->canvas = canvas;
    in->base = in->gs.ctm = ctm;
    in->res = &obj_null;
    in->ops_left = 60000000;
    in->pixels_left = 4e10;
    ink_black(&in->gs.fill);
    ink_black(&in->gs.stroke);
    in->gs.line_width = 1;
    in->gs.miter = 10;
    in->gs.fill_alpha = in->gs.stroke_alpha = in->gs.h_scale = 1;
    in->tm = in->tlm = k_mat_identity();
}

void interp_done(Interp *in) {
    while (in->depth) interp_restore(in);
    softmask_release(in->gs.smask);
    softmask_release(in->masked.mask);
    clip_release(in->masked.base);
    clip_release(in->masked.clip);
    for (int i = 0; i < in->nholds; i++) cache_release(in->d, in->holds[i]);
    k_free(in->holds);
    k_free(in->stack);
    k_path_free(&in->path);
    k_path_free(&in->text_clip);
}

void interp_hold(Interp *in, CacheItem *item) {
    if (!item) return;
    for (int i = in->nholds; i-- > 0 && i > in->nholds - 32;)
        if (in->holds[i] == item) {
            cache_release(in->d, item);
            return;
        }
    K_PUSH(in->holds, in->nholds, in->cholds, item);
}

void interp_save(Interp *in) {
    if (in->depth >= MAX_SAVED) {
        in->stop = 1;
        return;
    }
    K_GROW(in->stack, in->depth, in->cap);
    Saved *s = &in->stack[in->depth++];
    s->gs = in->gs;
    if (in->gs.smask) in->gs.smask->refs++;
    memset(&s->clip, 0, sizeof(s->clip));
    if (in->canvas) s->clip = k_canvas_save(in->canvas);
}

void interp_restore(Interp *in) {
    if (!in->depth) return;
    Saved *s = &in->stack[--in->depth];
    softmask_release(in->gs.smask);
    in->gs = s->gs;
    if (in->canvas) k_canvas_restore(in->canvas, s->clip);
}

int interp_spend(Interp *in, double pixels) {
    in->pixels_left -= pixels;
    if (in->ops_left <= 0 || in->pixels_left <= 0 || (in->cancel && *in->cancel)) in->stop = 1;
    return in->stop;
}

int interp_nothing_visible(const Interp *in) {
    const KCanvas *c = in->canvas;
    return !c || in->hidden || c->clip.x0 >= c->clip.x1 || c->clip.y0 >= c->clip.y1;
}

/* ---- operands ------------------------------------------------------------ */

typedef struct Frame { /* one content stream being executed */
    Lexer lex;
    Obj v[MAX_OPERANDS];
    int n;
    KArena arena;
} Frame;

static float num(const Frame *f, int i) {
    double v = i >= 0 && i < f->n ? obj_num(&f->v[i], 0) : 0;
    return (float)K_CLAMP(v, -1e9, 1e9);
}

static const Obj *arg(const Frame *f, int i) { return i >= 0 && i < f->n ? &f->v[i] : &obj_null; }

static const Obj *resource(Interp *in, const char *kind, const Obj *name) {
    return name->type == O_NAME ? get(in->d, get(in->d, in->res, kind), name->u.s) : &obj_null;
}

/* ---- paths --------------------------------------------------------------- */

static void finish_path(Interp *in) {
    if (in->clip_rule && in->canvas) paint_clip(in, &in->path, in->gs.ctm, in->clip_rule == 2);
    in->clip_rule = 0;
    k_path_reset(&in->path);
}

enum { FILL = 1, EVEN_ODD = 2, STROKE = 4, CLOSE = 8 };

static void paint_path(Interp *in, int what) {
    if (what & CLOSE) k_path_close(&in->path);
    if (!interp_nothing_visible(in) && in->path.nverbs) {
        if (what & FILL) paint_fill(in, &in->path, in->gs.ctm, (what & EVEN_ODD) != 0);
        if (what & STROKE) paint_stroke(in, &in->path, in->gs.ctm);
    }
    finish_path(in);
}

static void curve(Interp *in, float a, float b, float c, float d, float e, float f) {
    if (in->path.npts > MAX_PATH_POINTS) return;
    k_path_cubic(&in->path, a, b, c, d, e, f);
    in->cur.x = e;
    in->cur.y = f;
}

/* ---- colour -------------------------------------------------------------- */

static void device_color(Interp *in, Ink *ink, const Frame *f, int n) {
    if (in->fixed_color) return;
    float c[4];
    int from = K_MAX(f->n - n, 0);
    for (int i = 0; i < n; i++) c[i] = num(f, from + i);
    ink->cs = cs_device(n);
    ink_set_color(ink, c, n);
}

static void general_color(Interp *in, Ink *ink, const Frame *f) {
    if (in->fixed_color) return;
    float c[MAX_COMPS] = {0};
    int n = 0;
    for (int i = 0; i < f->n && n < MAX_COMPS; i++)
        if (obj_is_num(&f->v[i])) c[n++] = num(f, i);
    ink_set_color(ink, c, n);
    const Obj *last = arg(f, f->n - 1);
    if (last->type == O_NAME) {
        const Obj *p = resource(in, "Pattern", last);
        ink->pattern = p->type == O_DICT || p->type == O_STREAM ? p : NULL;
        if (!ink->pattern && ink->cs->kind == CS_PATTERN) ink->rgb = 0; /* paints nothing */
    }
}

/* ---- inline images -------------------------------------------------------- */

/* Finds the end of the data: "EI" on its own, followed by something that looks
 * like content rather than like more image. */
static size_t inline_length(const u8 *p, size_t n) {
    for (size_t i = 0; i + 2 <= n; i++) {
        if (p[i] != 'E' || p[i + 1] != 'I' || (i && !lex_is_space(p[i - 1]))) continue;
        if (i + 2 < n && !lex_is_space(p[i + 2])) continue;
        size_t end = K_MIN(n, i + 12), k = i + 2;
        while (k < end && (p[k] == '\t' || p[k] == '\n' || p[k] == '\r' || (p[k] >= ' ' && p[k] < 0x7F))) k++;
        if (k == end) return i;
    }
    return n;
}

static void inline_image(Interp *in, Frame *f) {
    Lexer *l = &f->lex;
    Entry v[24];
    int n = 0;
    for (;;) {
        Obj k, o;
        lex_next(l, &k);
        if (k.type != O_NAME) {
            if (obj_is_keyword(&k, "ID")) break;
            if (k.type == O_EOF) return;
            continue;
        }
        lex_next(l, &o);
        if (o.type == O_KEYWORD || o.type == O_EOF) return;
        if (n < K_COUNT(v)) {
            v[n].key = k.u.s;
            v[n++].val = o;
        }
    }
    if (l->p < l->end && lex_is_space(*l->p)) l->p++;
    size_t left = (size_t)(l->end - l->p), size = inline_length(l->p, left);
    Stream s;
    memset(&s, 0, sizeof(s));
    s.dict.type = O_DICT;
    s.dict.n = (u32)n;
    s.dict.u.d = v;
    s.data = l->p;
    s.size = size;
    l->p += K_MIN(size + 2, left);
    Obj o = {O_STREAM, 0, {.st = &s}};
    if (!interp_nothing_visible(in)) paint_image(in, &o);
}

/* ---- marked content ------------------------------------------------------ */

static void begin_marked(Interp *in, const Frame *f, int with_props) {
    in->marks++;
    if (!with_props || in->hidden || !obj_is_name(arg(f, 0), "OC")) return;
    const Obj *name = arg(f, 1);
    if (name->type != O_NAME) return;
    if (!oc_visible(in->d, obj_raw(get(in->d, in->res, "Properties"), name->u.s))) in->hidden = in->marks;
}

static void end_marked(Interp *in) {
    if (in->hidden == in->marks) in->hidden = 0;
    if (in->marks) in->marks--;
}

static void draw_xobject(Interp *in, const Obj *name) {
    const Obj *x = resource(in, "XObject", name);
    if (x->type != O_STREAM || in->hidden) return;
    const Obj *oc = obj_raw(x, "OC");
    if (oc->type != O_NULL && !oc_visible(in->d, oc)) return;
    const char *sub = obj_name(get(in->d, x, "Subtype"));
    if (!strcmp(sub, "Form")) form_draw(in, x);
    else if (!strcmp(sub, "Image") && !interp_nothing_visible(in)) paint_image(in, x);
}

/* ---- operators ----------------------------------------------------------- */

#define OP(a, b, c) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16)

static void next_line(Interp *in, float x, float y) {
    in->tlm = k_mat_mul(k_mat(1, 0, 0, 1, x, y), in->tlm);
    in->tm = in->tlm;
}

static void set_font(Interp *in, const Obj *font, float size) {
    CacheItem *item;
    in->gs.font = font_get(in->d, font, &item);
    interp_hold(in, item);
    in->gs.font_size = size;
}

static void set_dash(Interp *in, const Obj *a, float phase) {
    GState *g = &in->gs;
    float sum = 0;
    g->ndash = get_floats(in->d, a, g->dash, K_COUNT(g->dash));
    for (int i = 0; i < g->ndash; i++) sum += g->dash[i] = fabsf(g->dash[i]);
    if (!(sum > 0)) g->ndash = 0;
    g->dash_phase = phase;
}

static void operator(Interp *in, Frame *f, const char *w, u32 len) {
    GState *g = &in->gs;
    KPath *p = &in->path;
    int n = f->n;
    u32 op = len <= 3 ? OP((u8)w[0], len > 1 ? (u8)w[1] : 0, len > 2 ? (u8)w[2] : 0) : 0;
    switch (op) {
    /* graphics state */
    case OP('q', 0, 0): interp_save(in); break;
    case OP('Q', 0, 0): interp_restore(in); break;
    case OP('c', 'm', 0):
        if (n >= 6) g->ctm = k_mat_mul(k_mat(num(f, 0), num(f, 1), num(f, 2), num(f, 3), num(f, 4), num(f, 5)), g->ctm);
        break;
    case OP('w', 0, 0): g->line_width = fabsf(num(f, n - 1)); break;
    case OP('J', 0, 0): g->cap = (KCap)K_CLAMP((int)num(f, n - 1), 0, 2); break;
    case OP('j', 0, 0): g->join = (KJoin)K_CLAMP((int)num(f, n - 1), 0, 2); break;
    case OP('M', 0, 0): g->miter = num(f, n - 1); break;
    case OP('d', 0, 0): set_dash(in, arg(f, n - 2), num(f, n - 1)); break;
    case OP('g', 's', 0): form_set_extgstate(in, resource(in, "ExtGState", arg(f, n - 1))); break;
    case OP('r', 'i', 0): case OP('i', 0, 0): break;

    /* path construction */
    case OP('m', 0, 0):
        in->cur.x = num(f, n - 2);
        in->cur.y = num(f, n - 1);
        if (p->nverbs && p->verbs[p->nverbs - 1] == K_MOVE) { /* only the last of several counts */
            p->pts[p->npts - 1] = in->cur;
            break;
        }
        k_path_move(p, in->cur.x, in->cur.y);
        break;
    case OP('l', 0, 0):
        if (p->npts > MAX_PATH_POINTS) break;
        in->cur.x = num(f, n - 2);
        in->cur.y = num(f, n - 1);
        k_path_line(p, in->cur.x, in->cur.y);
        break;
    case OP('c', 0, 0): curve(in, num(f, n - 6), num(f, n - 5), num(f, n - 4), num(f, n - 3), num(f, n - 2), num(f, n - 1)); break;
    case OP('v', 0, 0): curve(in, in->cur.x, in->cur.y, num(f, n - 4), num(f, n - 3), num(f, n - 2), num(f, n - 1)); break;
    case OP('y', 0, 0): curve(in, num(f, n - 4), num(f, n - 3), num(f, n - 2), num(f, n - 1), num(f, n - 2), num(f, n - 1)); break;
    case OP('h', 0, 0): {
        k_path_close(p);
        int i = p->npts, v = p->nverbs - 1; /* the current point goes back to the start */
        for (; v >= 0; v--) {
            i -= p->verbs[v] == K_CUBIC ? 3 : p->verbs[v] == K_CLOSE ? 0 : 1;
            if (p->verbs[v] == K_MOVE) break;
        }
        if (v >= 0) in->cur = p->pts[i];
        break;
    }
    case OP('r', 'e', 0):
        if (n < 4 || p->npts > MAX_PATH_POINTS) break;
        in->cur.x = num(f, n - 4);
        in->cur.y = num(f, n - 3);
        k_path_rect(p, in->cur.x, in->cur.y, num(f, n - 2), num(f, n - 1));
        break;

    /* path painting */
    case OP('S', 0, 0): paint_path(in, STROKE); break;
    case OP('s', 0, 0): paint_path(in, STROKE | CLOSE); break;
    case OP('f', 0, 0): case OP('F', 0, 0): paint_path(in, FILL); break;
    case OP('f', '*', 0): paint_path(in, FILL | EVEN_ODD); break;
    case OP('B', 0, 0): paint_path(in, FILL | STROKE); break;
    case OP('B', '*', 0): paint_path(in, FILL | EVEN_ODD | STROKE); break;
    case OP('b', 0, 0): paint_path(in, FILL | STROKE | CLOSE); break;
    case OP('b', '*', 0): paint_path(in, FILL | EVEN_ODD | STROKE | CLOSE); break;
    case OP('n', 0, 0): finish_path(in); break;
    case OP('W', 0, 0): in->clip_rule = 1; break;
    case OP('W', '*', 0): in->clip_rule = 2; break;

    /* colour */
    case OP('g', 0, 0): device_color(in, &g->fill, f, 1); break;
    case OP('G', 0, 0): device_color(in, &g->stroke, f, 1); break;
    case OP('r', 'g', 0): device_color(in, &g->fill, f, 3); break;
    case OP('R', 'G', 0): device_color(in, &g->stroke, f, 3); break;
    case OP('k', 0, 0): device_color(in, &g->fill, f, 4); break;
    case OP('K', 0, 0): device_color(in, &g->stroke, f, 4); break;
    case OP('c', 's', 0): if (!in->fixed_color) ink_set_space(in, &g->fill, arg(f, n - 1)); break;
    case OP('C', 'S', 0): if (!in->fixed_color) ink_set_space(in, &g->stroke, arg(f, n - 1)); break;
    case OP('s', 'c', 0): case OP('s', 'c', 'n'): general_color(in, &g->fill, f); break;
    case OP('S', 'C', 0): case OP('S', 'C', 'N'): general_color(in, &g->stroke, f); break;
    case OP('s', 'h', 0): {
        const Obj *s = resource(in, "Shading", arg(f, n - 1));
        if (!interp_nothing_visible(in)) {
            KClipState c = paint_begin(in);
            shading_paint(in, s, in->res, g->ctm, g->fill_alpha, 0);
            paint_end(in, c);
        }
        break;
    }

    /* text */
    case OP('B', 'T', 0): text_begin(in); break;
    case OP('E', 'T', 0): text_end(in); break;
    case OP('T', 'c', 0): g->char_space = num(f, n - 1); break;
    case OP('T', 'w', 0): g->word_space = num(f, n - 1); break;
    case OP('T', 'z', 0): g->h_scale = num(f, n - 1) / 100; break;
    case OP('T', 'L', 0): g->leading = num(f, n - 1); break;
    case OP('T', 's', 0): g->rise = num(f, n - 1); break;
    case OP('T', 'r', 0): g->text_mode = K_CLAMP((int)num(f, n - 1), 0, 7); break;
    case OP('T', 'f', 0): set_font(in, resource(in, "Font", arg(f, n - 2)), num(f, n - 1)); break;
    case OP('T', 'd', 0): next_line(in, num(f, n - 2), num(f, n - 1)); break;
    case OP('T', 'D', 0):
        g->leading = -num(f, n - 1);
        next_line(in, num(f, n - 2), num(f, n - 1));
        break;
    case OP('T', 'm', 0):
        if (n >= 6) in->tm = in->tlm = k_mat(num(f, n - 6), num(f, n - 5), num(f, n - 4), num(f, n - 3), num(f, n - 2), num(f, n - 1));
        break;
    case OP('T', '*', 0): next_line(in, 0, -g->leading); break;
    case OP('T', 'j', 0): text_show(in, arg(f, n - 1)); break;
    case OP('\'', 0, 0):
        next_line(in, 0, -g->leading);
        text_show(in, arg(f, n - 1));
        break;
    case OP('"', 0, 0):
        g->word_space = num(f, n - 3);
        g->char_space = num(f, n - 2);
        next_line(in, 0, -g->leading);
        text_show(in, arg(f, n - 1));
        break;
    case OP('T', 'J', 0): {
        const Obj *a = arg(f, n - 1);
        for (u32 i = 0; a->type == O_ARRAY && i < a->n && !in->stop; i++) {
            if (a->u.a[i].type == O_STRING) text_show(in, &a->u.a[i]);
            else text_adjust(in, obj_num(&a->u.a[i], 0));
        }
        break;
    }

    /* Type 3 glyph descriptions */
    case OP('d', '0', 0): break;
    case OP('d', '1', 0): in->fixed_color = 1; break;

    /* objects and marked content */
    case OP('D', 'o', 0): draw_xobject(in, arg(f, n - 1)); break;
    case OP('B', 'I', 0): inline_image(in, f); break;
    case OP('B', 'M', 'C'): begin_marked(in, f, 0); break;
    case OP('B', 'D', 'C'): begin_marked(in, f, 1); break;
    case OP('E', 'M', 'C'): end_marked(in); break;
    default: break; /* unknown operators are skipped, with their operands */
    }
}

void interp_run(Interp *in, const u8 *code, size_t n, const Obj *res) {
    if (in->nesting >= MAX_NESTING || !code) return;
    Frame *f = k_alloc(sizeof(*f)); /* nested streams must not eat the thread's stack */
    const Obj *outer = in->res;
    int depth = in->depth, marks = in->marks, hidden = in->hidden;
    lex_init(&f->lex, &f->arena, code, n, 0);
    in->res = res;
    in->nesting++;
    while (!in->stop) {
        Obj o;
        lex_next(&f->lex, &o);
        if (o.type == O_EOF) break;
        if (o.type != O_KEYWORD) {
            if (f->n == MAX_OPERANDS) { /* keep the last ones */
                memmove(f->v, f->v + 1, (MAX_OPERANDS - 1) * sizeof(Obj));
                f->n--;
            }
            f->v[f->n++] = o;
            continue;
        }
        if (o.u.s[0] == 'Q' && !o.u.s[1] && in->depth <= depth) { /* unbalanced: must not undo the caller's state */
            f->n = 0;
            continue;
        }
        operator(in, f, o.u.s, o.n);
        f->n = 0;
        f->lex.budget = 4000000;
        if (f->arena.total > 1 << 18) k_arena_free(&f->arena);
        in->ops_left--;
        if (!(in->ops_left & 63)) interp_spend(in, 0);
    }
    while (in->depth > depth) interp_restore(in);
    in->marks = marks;
    in->hidden = hidden;
    in->nesting--;
    in->res = outer;
    k_path_reset(&in->path);
    in->clip_rule = 0;
    k_arena_free(&f->arena);
    k_free(f);
}
