/* Arrow heads and dots at the vertices of a path. */
#include "web/svg/draw.h"

#include <math.h>

typedef struct Vertex { KPt at, in, out; } Vertex; /* directions of what comes and goes */

static KPt from_to(KPt a, KPt b) {
    KPt d = {b.x - a.x, b.y - a.y};
    return d;
}

static int is_zero(KPt d) { return fabsf(d.x) + fabsf(d.y) < 1e-6f; }

static int vertices(const KPath *p, Vertex **out) {
    Vertex *v = NULL;
    int n = 0, cap = 0, start = 0;
    const KPt *q = p->pts;
    for (int i = 0; i < p->nverbs && n < 5000; i++) {
        Vertex w;
        memset(&w, 0, sizeof(w));
        KPt last = n ? v[n - 1].at : w.at;
        if (p->verbs[i] == K_MOVE) {
            w.at = *q++;
            start = n;
        } else if (p->verbs[i] == K_LINE) {
            w.at = *q++;
            if (n) v[n - 1].out = w.in = from_to(last, w.at);
        } else if (p->verbs[i] == K_CUBIC) {
            KPt a = from_to(last, q[0]), b = from_to(q[1], q[2]);
            if (is_zero(a)) a = from_to(last, q[1]);
            if (is_zero(a)) a = from_to(last, q[2]);
            if (is_zero(b)) b = from_to(q[0], q[2]);
            if (is_zero(b)) b = from_to(last, q[2]);
            w.at = q[2];
            w.in = b;
            if (n) v[n - 1].out = a;
            q += 3;
        } else {
            if (!n) continue;
            w.at = v[start].at;
            w.in = from_to(last, w.at);
            if (is_zero(w.in)) { /* already there */
                v[n - 1].out = v[start].out;
                v[start].in = v[n - 1].in;
                continue;
            }
            v[n - 1].out = v[start].in = w.in;
            w.out = v[start].out;
        }
        K_PUSH(v, n, cap, w);
    }
    *out = v;
    return n;
}

static float angle_of(const Vertex *v) {
    KPt a = v->in, b = v->out;
    float la = hypotf(a.x, a.y), lb = hypotf(b.x, b.y);
    if (la > 0) a.x /= la, a.y /= la;
    if (lb > 0) b.x /= lb, b.y /= lb;
    KPt d = {a.x + b.x, a.y + b.y};
    if (is_zero(d)) d = is_zero(a) ? b : a;
    return atan2f(d.y, d.x);
}

static void one(Svg *s, const Style *st, const char *ref, const Vertex *v, int start, KMat m) {
    const WebNode *k = svg_find(s->d, ref);
    if (!k || strcmp(k->name, "marker") || !svg_spend(s->p, 4)) return;
    const char *orient = web_attr(k, "orient"), *units = web_attr(k, "markerunits"), *e;
    float w = svg_len(s, k, "markerwidth", s->vw, 3), h = svg_len(s, k, "markerheight", s->vh, 3), box[4], a = 0;
    if (w <= 0 || h <= 0) return;
    if (orient && !strncmp(orient, "auto", 4)) a = angle_of(v) + (start && orient[4] ? (float)K_PI : 0);
    else if (orient) a = (float)k_strtod(orient, &e) * (float)K_PI / 180;
    float zoom = units && !strcmp(units, "userSpaceOnUse") ? 1 : css_px(st->stroke_width, s->vw), c = cosf(a) * zoom, q = sinf(a) * zoom;
    int slice = 0, boxed = svg_view_box(k, box);
    KMat fit = boxed ? svg_fit(k, box, w, h, &slice) : k_mat_identity();
    KPt ref_at = k_mat_apply(fit, svg_len(s, k, "refx", w, 0), svg_len(s, k, "refy", h, 0));
    m = k_mat_mul(k_mat_mul(k_mat(1, 0, 0, 1, -ref_at.x, -ref_at.y), k_mat(c, q, -q, c, v->at.x, v->at.y)), m);
    Svg in = *s;
    KClipState save = k_canvas_save(s->p->c);
    if (!k->style || k->style->overflow_x != OVER_VISIBLE) {
        KPath edge = {0};
        k_path_rect(&edge, 0, 0, w, h);
        k_canvas_clip_path(s->p->c, &edge, m, 0);
        k_path_free(&edge);
    }
    in.context = st;
    in.use = in.home = NULL;
    if (boxed) in.vw = box[2], in.vh = box[3];
    s->p->depth++;
    svg_children(&in, k, k_mat_mul(fit, m));
    s->p->depth--;
    k_canvas_restore(s->p->c, save);
}

void svg_markers(Svg *s, const WebNode *n, const KPath *p, KMat m) {
    const Style *st = n->style;
    if (s->collect || s->black || (!st->marker[0] && !st->marker[1] && !st->marker[2])) return;
    if (strcmp(n->name, "path") && strcmp(n->name, "line") && strncmp(n->name, "poly", 4)) return;
    Vertex *v;
    int k = vertices(p, &v);
    for (int i = 0; i < k; i++) {
        if (i == 0 && st->marker[0]) one(s, st, st->marker[0], &v[i], 1, m);
        if (i > 0 && i < k - 1 && st->marker[1]) one(s, st, st->marker[1], &v[i], 0, m);
        if (i == k - 1 && st->marker[2]) one(s, st, st->marker[2], &v[i], 0, m);
    }
    k_free(v);
}
