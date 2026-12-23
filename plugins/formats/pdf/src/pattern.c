/* Tiling patterns, and shading patterns as a wrapper around shadings. */
#include "interp.h"

#include <math.h>

#define MAX_CELL 2048

typedef struct Tiling {
    const Obj *stream;
    const Ink *ink;
    int uncolored;
    float box[4], xstep, ystep;
} Tiling;

/* Draws one cell with a fresh graphics state. */
static void run_cell(Interp *in, const Tiling *t, KCanvas *canvas, KMat m) {
    CacheItem *item;
    const KBuf *code = stream_content(in->d, t->stream, &item);
    const Obj *res = get(in->d, &t->stream->u.st->dict, "Resources");
    KCanvas *parent = in->canvas;
    KPath path = in->path, text_clip = in->text_clip; /* may be what is being painted */
    KMat base = in->base, tm = in->tm, tlm = in->tlm;
    int fixed = in->fixed_color, hidden = in->hidden, rule = in->clip_rule;
    u32 rgb = t->ink->rgb;
    memset(&in->path, 0, sizeof(in->path));
    memset(&in->text_clip, 0, sizeof(in->text_clip));
    interp_save(in);
    GState *g = &in->gs;
    softmask_release(g->smask);
    memset(g, 0, sizeof(*g));
    g->ctm = in->base = m;
    g->line_width = 1;
    g->miter = 10;
    g->h_scale = g->fill_alpha = g->stroke_alpha = 1;
    g->fill.cs = g->stroke.cs = cs_device(1);
    g->fill.rgb = g->stroke.rgb = t->uncolored ? rgb : 0xFF000000u;
    in->fixed_color = t->uncolored;
    in->hidden = 0;
    in->canvas = canvas;
    KClipState s = k_canvas_save(canvas);
    KPath box = {0};
    k_path_rect(&box, t->box[0], t->box[1], t->box[2] - t->box[0], t->box[3] - t->box[1]);
    paint_clip(in, &box, m, 0);
    k_path_free(&box);
    if (code) interp_run(in, code->data, code->len, res->type == O_DICT ? res : in->res);
    k_canvas_restore(canvas, s);
    in->canvas = parent;
    interp_restore(in);
    k_path_free(&in->path);
    k_path_free(&in->text_clip);
    in->path = path;
    in->text_clip = text_clip;
    in->clip_rule = rule;
    in->base = base;
    in->tm = tm;
    in->tlm = tlm;
    in->fixed_color = fixed;
    in->hidden = hidden;
    cache_release(in->d, item);
}

typedef struct CellShader {
    const u32 *px;
    int w, h, smooth;
    KMat inv; /* device to cells: the integer part counts cells */
} CellShader;

static u32 wrapped(const CellShader *s, int x, int y) {
    x = x >= s->w ? x - s->w : x < 0 ? x + s->w : x;
    y = y >= s->h ? y - s->h : y < 0 ? y + s->h : y;
    return s->px[(size_t)y * (size_t)s->w + (size_t)x];
}

static u32 mix(u32 a, u32 b, u32 t) {
    u32 rb = ((a & 0xFF00FF) * (256 - t) + (b & 0xFF00FF) * t) >> 8 & 0xFF00FF;
    return rb | (((a >> 8 & 0xFF00FF) * (256 - t) + (b >> 8 & 0xFF00FF) * t) & 0xFF00FF00);
}

static void cell_shader(void *ctx, int x, int y, int n, u32 *out) {
    const CellShader *s = ctx;
    double fx = x + 0.5, fy = y + 0.5;
    double u = s->inv.a * fx + s->inv.c * fy + s->inv.e, v = s->inv.b * fx + s->inv.d * fy + s->inv.f;
    for (int i = 0; i < n; i++, u += s->inv.a, v += s->inv.b) {
        double cu = (u - floor(u)) * s->w, cv = (v - floor(v)) * s->h;
        if (!s->smooth) {
            out[i] = wrapped(s, K_MIN((int)cu, s->w - 1), K_MIN((int)cv, s->h - 1));
            continue;
        }
        cu -= 0.5, cv -= 0.5;
        int ix = (int)floor(cu), iy = (int)floor(cv);
        u32 tx = (u32)((cu - ix) * 256), ty = (u32)((cv - iy) * 256);
        out[i] = mix(mix(wrapped(s, ix, iy), wrapped(s, ix + 1, iy), tx), mix(wrapped(s, ix, iy + 1), wrapped(s, ix + 1, iy + 1), tx), ty);
    }
}

static void paint_cells(Interp *in, const Tiling *t, KMat m, float alpha) {
    int w = (int)K_CLAMP(hypotf(m.a, m.b) * t->xstep + 0.5f, 1.0f, (float)MAX_CELL);
    int h = (int)K_CLAMP(hypotf(m.c, m.d) * t->ystep + 0.5f, 1.0f, (float)MAX_CELL);
    KMat unit = k_mat_mul(k_mat(t->xstep, 0, 0, t->ystep, t->box[0], t->box[1]), m);
    CellShader s = {NULL, w, h, m.b != 0 || m.c != 0, {0, 0, 0, 0, 0, 0}};
    if (!k_mat_invert(unit, &s.inv) || interp_spend(in, (double)w * h)) return;
    u32 *px = k_alloc((size_t)w * (size_t)h * sizeof(u32));
    KCanvas cell;
    k_canvas_init(&cell, px, w, 0, 0, w, h);
    float kx = (float)w / t->xstep, ky = (float)h / t->ystep;
    /* a box larger than the step spills over into the next cells */
    int nx = (int)K_CLAMP(ceilf((t->box[2] - t->box[0]) / t->xstep - 0.01f), 1.0f, 4.0f);
    int ny = (int)K_CLAMP(ceilf((t->box[3] - t->box[1]) / t->ystep - 0.01f), 1.0f, 4.0f);
    for (int j = ny - 1; j >= 0; j--)
        for (int i = nx - 1; i >= 0; i--)
            run_cell(in, t, &cell, k_mat(kx, 0, 0, ky, (-t->box[0] - (float)i * t->xstep) * kx, (-t->box[1] - (float)j * t->ystep) * ky));
    k_canvas_done(&cell);
    s.px = px;
    KPaint p = k_solid(0xFF000000u);
    p.shader = cell_shader;
    p.ctx = &s;
    p.alpha = alpha;
    p.blend = in->gs.blend;
    k_canvas_fill_rect(in->canvas, in->canvas->clip, &p);
    k_free(px);
}

static void paint_tiling(Interp *in, const Tiling *t, KMat m, float alpha) {
    KMat inv;
    const KRect clip = in->canvas->clip;
    if (!k_mat_invert(m, &inv)) return;
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (int i = 0; i < 4; i++) {
        KPt p = k_mat_apply(inv, (float)(i & 1 ? clip.x1 : clip.x0), (float)(i & 2 ? clip.y1 : clip.y0));
        x0 = K_MIN(x0, p.x), x1 = K_MAX(x1, p.x), y0 = K_MIN(y0, p.y), y1 = K_MAX(y1, p.y);
    }
    double i0 = floor((x0 - t->box[2]) / t->xstep), i1 = ceil((x1 - t->box[0]) / t->xstep);
    double j0 = floor((y0 - t->box[3]) / t->ystep), j1 = ceil((y1 - t->box[1]) / t->ystep);
    double cell = (double)hypotf(m.a, m.b) * t->xstep * hypotf(m.c, m.d) * t->ystep;
    if (!((i1 - i0 + 1) * (j1 - j0 + 1) <= 36 || cell > (double)MAX_CELL * MAX_CELL)) {
        paint_cells(in, t, m, alpha);
        return;
    }
    /* Few cells: drawing each one keeps it exact. Not all in range are visible. */
    int group = alpha < 1 || in->gs.blend != K_BLEND_NORMAL;
    KCanvas *target = in->canvas, layer;
    if (interp_spend(in, (double)(clip.x1 - clip.x0) * (clip.y1 - clip.y0))) return;
    if (group) {
        layer = k_canvas_layer_begin(in->canvas);
        target = &layer;
    }
    int budget = 400;
    for (double j = j0; j <= j1 && !in->stop && budget > 0; j++) {
        for (double i = i0; i <= i1 && !in->stop && budget > 0; i++) {
            KMat c = k_mat_mul(k_mat(1, 0, 0, 1, (float)(i * t->xstep), (float)(j * t->ystep)), m);
            if (!paint_touches(in, t->box, c, 0)) continue;
            run_cell(in, t, target, c);
            budget--;
        }
    }
    if (group) k_canvas_layer_end(in->canvas, &layer, alpha, in->gs.blend);
}

void pattern_paint(Interp *in, const Ink *ink, float alpha) {
    Doc *d = in->d;
    const Obj *o = ink->pattern;
    KMat m = k_mat_identity();
    get_matrix(d, get(d, o, "Matrix"), &m);
    m = k_mat_mul(m, in->base);
    if (get_int(d, o, "PatternType", 1) == 2) {
        shading_paint(in, get(d, o, "Shading"), in->res, m, alpha, 1);
        return;
    }
    Tiling t;
    if (o->type != O_STREAM || in->nesting > 10 || !get_rect(d, get(d, o, "BBox"), t.box)) return;
    t.stream = o;
    t.ink = ink;
    t.uncolored = get_int(d, o, "PaintType", 1) == 2;
    t.xstep = fabsf((float)get_num(d, o, "XStep", 0));
    t.ystep = fabsf((float)get_num(d, o, "YStep", 0));
    if (!(t.box[2] > t.box[0]) || !(t.box[3] > t.box[1])) return;
    if (!(t.xstep > 1e-4f)) t.xstep = t.box[2] - t.box[0];
    if (!(t.ystep > 1e-4f)) t.ystep = t.box[3] - t.box[1];
    paint_tiling(in, &t, m, alpha);
}
