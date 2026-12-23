/* Shadings 1 to 3 as per-pixel shaders; the meshes are in mesh.c. */
#include "interp.h"

#include <math.h>

u32 shade_color(const ShadeColors *c, const float *v) {
    float out[MAX_COMPS] = {0};
    if (!c->nfuncs) return cs_rgb(c->cs, v);
    if (c->nfuncs == 1) {
        func_eval(c->funcs[0], v, out);
    } else {
        for (int i = 0; i < c->nfuncs; i++) {
            float t[MAX_COMPS];
            func_eval(c->funcs[i], v, t);
            out[i] = t[0];
        }
    }
    return cs_rgb(c->cs, out);
}

typedef struct Gradient {
    KMat inv; /* device to shading space */
    const ShadeColors *colors;
    float x0, y0, r0, x1, y1, r1;
    float domain[4];
    int extend[2], type;
} Gradient;

static u32 from_lut(const Gradient *g, double s) {
    if (s < 0) {
        if (!g->extend[0]) return 0;
        s = 0;
    } else if (s > 1) {
        if (!g->extend[1]) return 0;
        s = 1;
    } else if (!(s == s)) {
        return 0;
    }
    return g->colors->lut[(int)(s * 255 + 0.5)];
}

/* The circle nearest to the end that passes through the point. */
static u32 radial(const Gradient *g, double px, double py) {
    double dx = g->x1 - g->x0, dy = g->y1 - g->y0, dr = g->r1 - g->r0;
    px -= g->x0;
    py -= g->y0;
    double a = dx * dx + dy * dy - dr * dr, b = px * dx + py * dy + g->r0 * dr, c = px * px + py * py - (double)g->r0 * g->r0;
    double s[2];
    int n;
    if (fabs(a) < 1e-9 * (dx * dx + dy * dy + dr * dr)) {
        if (fabs(b) < 1e-12) return 0;
        s[0] = c / (2 * b);
        n = 1;
    } else {
        double disc = b * b - a * c;
        if (disc < 0) return 0;
        disc = sqrt(disc);
        s[0] = (b + disc) / a;
        s[1] = (b - disc) / a;
        if (s[0] < s[1]) {
            double t = s[0];
            s[0] = s[1];
            s[1] = t;
        }
        n = 2;
    }
    for (int i = 0; i < n; i++) {
        if (g->r0 + s[i] * dr < 0) continue;
        u32 p = from_lut(g, s[i]);
        if (p) return p;
    }
    return 0;
}

static void gradient_shader(void *ctx, int x, int y, int n, u32 *out) {
    const Gradient *g = ctx;
    double fx = x + 0.5, fy = y + 0.5;
    double u = g->inv.a * fx + g->inv.c * fy + g->inv.e, v = g->inv.b * fx + g->inv.d * fy + g->inv.f;
    double dx = g->x1 - g->x0, dy = g->y1 - g->y0, len = dx * dx + dy * dy;
    for (int i = 0; i < n; i++, u += g->inv.a, v += g->inv.b) {
        if (g->type == 2) {
            out[i] = len > 0 ? from_lut(g, ((u - g->x0) * dx + (v - g->y0) * dy) / len) : 0;
        } else if (g->type == 3) {
            out[i] = radial(g, u, v);
        } else {
            float in[2] = {(float)u, (float)v};
            int inside = u >= g->domain[0] && u <= g->domain[1] && v >= g->domain[2] && v <= g->domain[3];
            out[i] = inside ? shade_color(g->colors, in) : 0;
        }
    }
}

static int load_functions(Doc *d, KArena *a, const Obj *o, ShadeColors *c, int inputs) {
    const Obj *f = get(d, o, "Function");
    if (f->type == O_NULL) return 1;
    int n = f->type == O_ARRAY ? (int)K_MIN(f->n, (u32)MAX_COMPS) : 1, outputs = 0;
    for (int i = 0; i < n; i++) {
        Func *q = func_load(d, a, f->type == O_ARRAY ? at(d, f, (u32)i) : f);
        if (!q || func_inputs(q) != inputs) return 0;
        c->funcs[c->nfuncs++] = q;
        outputs += func_outputs(q);
    }
    return outputs >= c->cs->n;
}

static void shader_fill(Interp *in, KShaderFn fn, void *ctx, float alpha) {
    KPaint p = k_solid(0xFF000000u);
    p.shader = fn;
    p.ctx = ctx;
    p.alpha = alpha;
    p.blend = in->gs.blend;
    interp_spend(in, (double)(in->canvas->clip.x1 - in->canvas->clip.x0) * (in->canvas->clip.y1 - in->canvas->clip.y0) * 4);
    k_canvas_fill_rect(in->canvas, in->canvas->clip, &p);
}

typedef struct Pixels {
    const u32 *px;
    KRect area;
} Pixels;

static void pixels_shader(void *ctx, int x, int y, int n, u32 *out) {
    const Pixels *p = ctx;
    memcpy(out, p->px + (size_t)(y - p->area.y0) * (size_t)(p->area.x1 - p->area.x0) + (x - p->area.x0), (size_t)n * sizeof(u32));
}

void shading_paint(Interp *in, const Obj *o, const Obj *res, KMat ctm, float alpha, int as_pattern) {
    Doc *d = in->d;
    int type = (int)get_int(d, o, "ShadingType", 0);
    if ((o->type != O_DICT && o->type != O_STREAM) || type < 1 || type > 7) return;
    ShadeColors c;
    KArena a = {0};
    CacheItem *item;
    float v[MAX_COMPS], box[4], domain[4] = {0, 1, 0, 1}, coords[6] = {0};
    u32 lut[256];
    memset(&c, 0, sizeof(c));
    c.cs = cs_get(d, res, get2(d, o, "ColorSpace", "CS"), &item);
    KClipState saved = k_canvas_save(in->canvas);
    if (c.cs->kind == CS_PATTERN || !load_functions(d, &a, o, &c, type == 1 ? 2 : 1)) goto done;

    const Obj *bg = get(d, o, "Background");
    if (as_pattern && get_floats(d, bg, v, MAX_COMPS) >= c.cs->n) {
        KPaint p = k_solid(cs_rgb(c.cs, v));
        p.alpha = alpha;
        p.blend = in->gs.blend;
        k_canvas_fill_rect(in->canvas, in->canvas->clip, &p);
    }
    if (get_rect(d, get(d, o, "BBox"), box)) {
        KPath p = {0};
        k_path_rect(&p, box[0], box[1], box[2] - box[0], box[3] - box[1]);
        paint_clip(in, &p, ctm, 0);
        k_path_free(&p);
    }
    if (interp_nothing_visible(in)) goto done;

    get_floats(d, get(d, o, "Domain"), domain, type == 1 ? 4 : 2);
    if (type >= 4) {
        const Obj *dec = get(d, o, "Decode"); /* the range of the parameter */
        if (dec->type == O_ARRAY && dec->n >= 6) {
            domain[0] = (float)obj_num(at(d, dec, 4), 0);
            domain[1] = (float)obj_num(at(d, dec, 5), 1);
        }
    }
    c.t0 = domain[0];
    c.t1 = domain[1];
    if (type != 1 && c.nfuncs) {
        for (int i = 0; i < 256; i++) {
            float t = c.t0 + (float)i / 255 * (c.t1 - c.t0);
            lut[i] = shade_color(&c, &t);
        }
        c.lut = lut;
    }
    if (type <= 3) {
        Gradient g;
        memset(&g, 0, sizeof(g));
        g.type = type;
        g.colors = &c;
        memcpy(g.domain, domain, sizeof(domain));
        if (type == 1) {
            KMat m;
            if (get_matrix(d, get(d, o, "Matrix"), &m)) ctm = k_mat_mul(m, ctm);
            if (!c.nfuncs) goto done;
        } else {
            int need = type == 2 ? 4 : 6;
            if (get_floats(d, get(d, o, "Coords"), coords, need) < need || !c.lut) goto done;
            g.x0 = coords[0];
            g.y0 = coords[1];
            g.r0 = type == 3 ? fabsf(coords[2]) : 0;
            g.x1 = coords[type == 3 ? 3 : 2];
            g.y1 = coords[type == 3 ? 4 : 3];
            g.r1 = type == 3 ? fabsf(coords[5]) : 0;
            const Obj *e = get(d, o, "Extend");
            for (u32 i = 0; i < 2; i++) g.extend[i] = at(d, e, i)->type == O_BOOL && at(d, e, i)->u.i;
        }
        if (k_mat_invert(ctm, &g.inv)) shader_fill(in, gradient_shader, &g, alpha);
    } else if (o->type == O_STREAM) {
        Pixels p;
        p.area = in->canvas->clip;
        size_t n = (size_t)(p.area.x1 - p.area.x0) * (size_t)(p.area.y1 - p.area.y0);
        u32 *px = k_alloc(n * sizeof(u32));
        mesh_draw(in, o, type, ctm, &c, px, p.area);
        p.px = px;
        shader_fill(in, pixels_shader, &p, alpha);
        k_free(px);
    }
done:
    k_canvas_restore(in->canvas, saved);
    k_arena_free(&a);
    cache_release(d, item);
}
