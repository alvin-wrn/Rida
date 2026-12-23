/* <clipPath> and <mask>, for drawings and for boxes. */
#include "web/svg/draw.h"

#include <math.h>

static Svg on_box(Painter *p, RectF box) {
    Svg s;
    memset(&s, 0, sizeof(s));
    s.p = p;
    s.d = p->d;
    s.vw = p->vw > 0 ? p->vw : box.w;
    s.vh = p->vh > 0 ? p->vh : box.h;
    return s;
}

static int is_box(const WebNode *n, const char *name, int otherwise) {
    const char *u = web_attr(n, name);
    return u ? !strcmp(u, "objectBoundingBox") : otherwise;
}

static KMat unit_box(RectF b) { return k_mat(b.w, 0, 0, b.h, b.x, b.y); }

/* One shape cuts by its outline; more, text, or clips inside clips, by what they paint. */
void web_svg_clip(Painter *p, const char *ref, KMat m, RectF box) {
    const WebNode *c = svg_find(p->d, ref), *only = NULL;
    if (!c || !c->style || strcmp(c->name, "clippath")) return;
    if (!svg_spend(p, 20)) return;
    Svg s = on_box(p, box);
    int shapes = 0;
    KMat t = k_mat_mul(svg_transform(web_attr(c, "transform")), m);
    if (is_box(c, "clippathunits", 0)) t = k_mat_mul(unit_box(box), t);
    for (const WebNode *k = c->first; k; k = k->next)
        if (k->name && k->style && k->style->display != DISP_NONE) only = k, shapes++;
    if (!shapes) {
        p->c->clip.x1 = p->c->clip.x0; /* an empty clip hides everything */
        return;
    }
    if (shapes == 1 && strcmp(only->name, "text") && strcmp(only->name, "use") && !only->style->clip_path && !c->style->clip_path) {
        KPath path = {0};
        s.collect = &path;
        svg_children(&s, c, k_mat_identity());
        if (path.nverbs) k_canvas_clip_path(p->c, &path, t, only->style->clip_evenodd);
        else p->c->clip.x1 = p->c->clip.x0;
        k_path_free(&path);
        return;
    }
    if (c->style->clip_path && c->style->clip_path->kind == SHAPE_URL && p->depth < WEB_MAX_NESTING) {
        p->depth += 20; /* they may go round in circles */
        web_svg_clip(p, c->style->clip_path->url, m, box);
        p->depth -= 20;
    }
    KCanvas *old = p->c, layer = k_canvas_layer_begin(p->c);
    s.black = 1;
    p->c = &layer;
    p->depth++;
    svg_children(&s, c, t);
    p->depth--;
    p->c = old;
    k_canvas_clip_layer(p->c, &layer, 0);
    k_canvas_done(&layer);
    k_free(layer.px);
}

int web_svg_mask(Painter *p, const char *ref, KMat m, RectF box, int *alpha) {
    const WebNode *n = svg_find(p->d, ref);
    if (!n || !n->style || strcmp(n->name, "mask") || !svg_spend(p, 200)) return 0;
    Svg s = on_box(p, box);
    RectF r = svg_region(&s, n, "maskunits", box, -0.1f, -0.1f, 1.2f, 1.2f);
    KPath edge = {0};
    KClipState save = k_canvas_save(p->c);
    k_path_rect(&edge, r.x, r.y, r.w, r.h);
    k_canvas_clip_path(p->c, &edge, m, 0);
    k_path_free(&edge);
    p->depth += 10;
    svg_children(&s, n, is_box(n, "maskcontentunits", 0) ? k_mat_mul(unit_box(box), m) : m);
    p->depth -= 10;
    k_canvas_restore(p->c, save);
    *alpha = n->style->mask_alpha;
    return 1;
}
