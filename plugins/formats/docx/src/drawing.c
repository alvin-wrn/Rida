/* Pictures, shapes, text boxes (DrawingML and the older VML) and equations. */
#include "docx.h"

#include <math.h>

#define EMU(s, d) (num(s, d) / 9525.0f)

typedef struct Placed {
    KBuf css;                 /* position of the object in the text */
    float w, h;
} Placed;

/* ---- colours ------------------------------------------------------------------ */

static u32 lighten(u32 c, float mod, float off) {
    /* luminance changes, done on the HSL lightness */
    float v[3] = {(float)(c >> 16 & 255) / 255, (float)(c >> 8 & 255) / 255, (float)(c & 255) / 255};
    float hi = K_MAX(v[0], K_MAX(v[1], v[2])), lo = K_MIN(v[0], K_MIN(v[1], v[2])), l = (hi + lo) / 2, s = 0;
    if (hi > lo) s = (hi - lo) / (1 - fabsf(2 * l - 1) + 1e-6f);
    float to = K_CLAMP(l * mod + off, 0, 1), chroma = (1 - fabsf(2 * to - 1)) * K_MIN(s, 1);
    u32 out = 0;
    for (int i = 0; i < 3; i++) {
        float t = hi > lo ? (v[i] - lo) / (hi - lo) : 0.5f;
        float x = hi > lo ? to - chroma / 2 + chroma * t : to;
        out = out << 8 | (u32)(K_CLAMP(x, 0, 1) * 255 + 0.5f);
    }
    return out;
}

/* Reads a colour element inside `n`. `ph` replaces the placeholder of a theme style. */
static int draw_color(const RidaDoc *d, const Node *n, u32 *rgb, float *alpha) {
    *alpha = 1;
    for (const Node *c = n ? n->first : NULL; c; c = c->next) {
        const char *v = attr(c, "val");
        int ok = 0;
        if (is(c, "srgbClr")) ok = hex_color(v, rgb);
        else if (is(c, "schemeClr")) ok = theme_color(d, v, rgb);
        else if (is(c, "sysClr")) ok = hex_color(attr(c, "lastClr"), rgb);
        else if (is(c, "prstClr")) *rgb = v && !strcmp(v, "white") ? 0xFFFFFF : v && !strcmp(v, "red") ? 0xFF0000 : 0, ok = 1;
        if (!ok) continue;
        float mod = 1, off = 0;
        for (const Node *k = c->first; k; k = k->next) {
            float p = num(attr(k, "val"), 100000) / 100000;
            if (is(k, "lumMod")) mod *= p;
            else if (is(k, "lumOff")) off += p;
            else if (is(k, "shade")) mod *= p;
            else if (is(k, "tint")) off += 1 - p, mod *= p;
            else if (is(k, "alpha")) *alpha = p;
        }
        if (mod != 1 || off != 0) *rgb = lighten(*rgb, mod, off);
        return 1;
    }
    return 0;
}

static void css_rgb(KBuf *b, u32 c, float a) {
    if (a >= 0.999f) k_buf_fmt(b, "#%06X", c);
    else k_buf_fmt(b, "rgba(%u,%u,%u,%.3f)", c >> 16 & 255, c >> 8 & 255, c & 255, a);
}

/* ---- pictures --------------------------------------------------------------------- */

static void placeholder(Ctx *c, const char *css, float w, float h) {
    k_buf_fmt(c->out, "<div style=\"display:inline-block;%swidth:%.2fpx;height:%.2fpx;box-sizing:border-box;border:1px solid #C8C8C8;background:#F4F4F4\"></div>", css, w, h);
}

static void image(Ctx *c, const char *path, const char *css, float w, float h, const float crop[4]) {
    if (!path || k_ends_with_i(path, ".emf") || k_ends_with_i(path, ".wmf") || k_zip_find(c->d->zip, path) < 0) {
        placeholder(c, css, w, h); /* vector formats of Windows are not drawn */
        return;
    }
    float kx = 1 - crop[0] - crop[2], ky = 1 - crop[1] - crop[3];
    int cut = (crop[0] || crop[1] || crop[2] || crop[3]) && kx > 0.01f && ky > 0.01f;
    if (cut) {
        k_buf_fmt(c->out, "<div style=\"display:inline-block;position:relative;%soverflow:hidden;width:%.2fpx;height:%.2fpx\">", css, w, h);
        css = "position:absolute;";
    }
    k_buf_str(c->out, "<img src=\"");
    write_url(c->out, path);
    k_buf_fmt(c->out, "\" style=\"%s", css);
    if (cut) k_buf_fmt(c->out, "left:%.2fpx;top:%.2fpx;width:%.2fpx;height:%.2fpx\"></div>", -crop[0] * w / kx, -crop[1] * h / ky, w / kx, h / ky);
    else k_buf_fmt(c->out, "width:%.2fpx;height:%.2fpx\">", w, h);
}

static const char *rel_path(const Ctx *c, const char *id) {
    const Rel *r = part_rel(c->part, id);
    return r && !r->external ? r->target : NULL;
}

static void picture(Ctx *c, const Node *pic, const char *css, float w, float h) {
    const Node *fill = kid(pic, "blipFill"), *blip = kid(fill, "blip"), *src = kid(fill, "srcRect"), *svg = deep(blip, "svgBlip");
    const char *path = rel_path(c, attr(svg, "r:embed"));
    if (!path) path = rel_path(c, attr(blip, "r:embed"));
    float crop[4] = {num(attr(src, "l"), 0) / 1e5f, num(attr(src, "t"), 0) / 1e5f, num(attr(src, "r"), 0) / 1e5f, num(attr(src, "b"), 0) / 1e5f};
    float turn = num(attr(at(pic, "spPr/xfrm"), "rot"), 0) / 60000;
    KBuf b = {0};
    k_buf_str(&b, css);
    if (turn != 0) k_buf_fmt(&b, "transform:rotate(%.2fdeg);", turn);
    image(c, path, k_buf_cstr(&b), w, h, crop);
    k_buf_free(&b);
}

/* ---- shapes ------------------------------------------------------------------------------ */

static void block_text(Ctx *c, const Node *content, float width, u32 ground) {
    if (!content || c->depth >= MAX_DEPTH) return;
    Ctx *in = k_alloc(sizeof(*in));
    ctx_init(in, c->d, c->part, c->out, c->flow, K_MAX(width, 10));
    in->depth = c->depth + 1;
    in->furniture = c->furniture;
    in->note = c->note;
    in->ground = ground;
    write_blocks(in, content, content->first, NULL);
    ctx_free(in);
    k_free(in);
}

static void custom_path(KBuf *b, const Node *geom, float w, float h) {
    for (const Node *p = kid(geom, "pathLst") ? kid(geom, "pathLst")->first : NULL; p; p = p->next) {
        float pw = num(attr(p, "w"), 0), ph = num(attr(p, "h"), 0), kx = pw > 0 ? w / pw : 1 / 9525.0f, ky = ph > 0 ? h / ph : 1 / 9525.0f;
        for (const Node *s = p->first; s; s = s->next) {
            const char *op = is(s, "moveTo") ? "M" : is(s, "lnTo") ? "L" : is(s, "cubicBezTo") ? "C" : is(s, "quadBezTo") ? "Q" : is(s, "close") ? "Z" : NULL;
            if (!op) continue;
            k_buf_str(b, op);
            for (const Node *q = s->first; q; q = q->next)
                if (is(q, "pt")) k_buf_fmt(b, "%.2f %.2f ", num(attr(q, "x"), 0) * kx, num(attr(q, "y"), 0) * ky);
        }
    }
}

static void preset_path(KBuf *b, const char *name, float w, float h) {
    if (!strcmp(name, "line") || strstr(name, "Connector1")) k_buf_fmt(b, "M0 0L%.2f %.2f", w, h);
    else if (!strcmp(name, "triangle")) k_buf_fmt(b, "M%.2f 0L%.2f %.2fL0 %.2fZ", w / 2, w, h, h);
    else if (!strcmp(name, "rtTriangle")) k_buf_fmt(b, "M0 0L%.2f %.2fL0 %.2fZ", w, h, h);
    else if (!strcmp(name, "diamond") || !strcmp(name, "flowChartDecision")) k_buf_fmt(b, "M%.2f 0L%.2f %.2fL%.2f %.2fL0 %.2fZ", w / 2, w, h / 2, w / 2, h, h / 2);
    else if (!strcmp(name, "ellipse") || !strcmp(name, "flowChartConnector"))
        k_buf_fmt(b, "M0 %.2fA%.2f %.2f 0 0 1 %.2f %.2fA%.2f %.2f 0 0 1 0 %.2fZ", h / 2, w / 2, h / 2, w, h / 2, w / 2, h / 2, h / 2);
    else if (!strcmp(name, "rightArrow") || !strcmp(name, "leftArrow")) {
        float head = K_MIN(h / 2, w);
        int left = name[0] == 'l';
#define FLIP(x) (left ? w - (x) : (x))
        k_buf_fmt(b, "M%.2f %.2fL%.2f %.2fL%.2f 0L%.2f %.2fL%.2f %.2fL%.2f %.2fL%.2f %.2fZ", FLIP(0), h / 4, FLIP(w - head), h / 4, FLIP(w - head), FLIP(w), h / 2,
                  FLIP(w - head), h, FLIP(w - head), h * 3 / 4, FLIP(0), h * 3 / 4);
#undef FLIP
    }
}

typedef struct Paint { u32 fill, line; float fill_a, line_a, width; const char *dash; int filled, stroked; } Paint;

static void read_paint(const RidaDoc *d, const Node *sp, const Node *style, Paint *p) {
    memset(p, 0, sizeof(*p));
    const Node *ln = kid(sp, "ln"), *grad = at(sp, "gradFill/gsLst");
    if (kid(sp, "solidFill")) p->filled = draw_color(d, kid(sp, "solidFill"), &p->fill, &p->fill_a);
    else if (grad) p->filled = draw_color(d, kid(grad, "gs"), &p->fill, &p->fill_a); /* its first colour */
    else if (!kid(sp, "noFill") && num(attr(kid(style, "fillRef"), "idx"), 0) > 0) p->filled = draw_color(d, kid(style, "fillRef"), &p->fill, &p->fill_a);
    p->width = EMU(attr(ln, "w"), 9525);
    if (kid(ln, "solidFill")) p->stroked = draw_color(d, kid(ln, "solidFill"), &p->line, &p->line_a);
    else if (!kid(ln, "noFill") && num(attr(kid(style, "lnRef"), "idx"), 0) > 0) p->stroked = draw_color(d, kid(style, "lnRef"), &p->line, &p->line_a);
    p->width = K_CLAMP(p->width, 0.5f, 100);
    p->dash = kid_val(ln, "prstDash");
    if (p->dash && !strcmp(p->dash, "solid")) p->dash = NULL;
}

/* A box with paint, and the text it holds. inset: top, right, bottom, left. */
static void box_open(Ctx *c, const char *css, float w, float h, const Paint *p, const char *path, float radius, const float inset[4], const char *valign, float turn) {
    KBuf *o = c->out;
    k_buf_fmt(o, "<div style=\"display:inline-block;position:relative;%sbox-sizing:border-box;width:%.2fpx;height:%.2fpx;text-indent:0;", css, w, h);
    k_buf_fmt(o, "padding:%.2fpx %.2fpx %.2fpx %.2fpx;", inset[0], inset[1], inset[2], inset[3]);
    if (turn != 0) k_buf_fmt(o, "transform:rotate(%.2fdeg);", turn);
    if (!path && p->filled) k_buf_str(o, "background:"), css_rgb(o, p->fill, p->fill_a), k_buf_byte(o, ';');
    if (!path && p->stroked) k_buf_fmt(o, "border:%.2fpx %s ", p->width, p->dash ? strstr(p->dash, "ot") ? "dotted" : "dashed" : "solid"), css_rgb(o, p->line, p->line_a), k_buf_byte(o, ';');
    if (radius > 0) k_buf_fmt(o, "border-radius:%.2fpx;", radius);
    k_buf_str(o, "\">");
    if (path) {
        k_buf_fmt(o, "<svg width=\"%.2f\" height=\"%.2f\" style=\"position:absolute;left:0;top:0;overflow:visible\"><path d=\"%s\" fill=\"", w, h, path);
        if (p->filled) css_rgb(o, p->fill, p->fill_a);
        else k_buf_str(o, "none");
        k_buf_str(o, "\" stroke=\"");
        if (p->stroked) css_rgb(o, p->line, p->line_a);
        else k_buf_str(o, "none");
        k_buf_fmt(o, "\" stroke-width=\"%.2f\"", p->width);
        if (p->dash) k_buf_fmt(o, " stroke-dasharray=\"%.2f %.2f\"", p->width * 3, p->width * 2);
        k_buf_str(o, "/></svg>");
    }
    float room = h - inset[0] - inset[2];
    k_buf_str(o, "<div style=\"position:relative;");
    if (valign) k_buf_fmt(o, "display:flex;flex-direction:column;justify-content:%s;height:%.2fpx;", valign, K_MAX(room, 0));
    k_buf_str(o, "\"><div>");
}

static void box_close(Ctx *c) { k_buf_str(c->out, "</div></div></div>"); }

static void shape(Ctx *c, const Node *wsp, const char *css, float w, float h) {
    const Node *sp = kid(wsp, "spPr"), *body = kid(wsp, "bodyPr"), *geom = kid(sp, "custGeom"), *xf = kid(sp, "xfrm");
    const char *name = attr(kid(sp, "prstGeom"), "prst"), *anchor = attr(body, "anchor");
    Paint p;
    KBuf path = {0};
    float adj = 0, line = 0;
    read_paint(c->d, sp, kid(wsp, "style"), &p);
    if (geom) custom_path(&path, geom, w, h);
    else if (name) preset_path(&path, name, w, h);
    if (name && !strcmp(name, "roundRect")) {
        const char *v = attr(at(sp, "prstGeom/avLst/gd"), "fmla");
        adj = K_MIN(w, h) * (v && !strncmp(v, "val ", 4) ? num(v + 4, 16667) : 16667) / 1e5f;
    }
    if (!path.len && p.stroked) line = p.width;
    float inset[4] = {EMU(attr(body, "tIns"), 45720) - line, EMU(attr(body, "rIns"), 91440) - line, EMU(attr(body, "bIns"), 45720) - line, EMU(attr(body, "lIns"), 91440) - line};
    for (int i = 0; i < 4; i++) inset[i] = K_CLAMP(inset[i], 0, 400);
    const char *valign = anchor && !strcmp(anchor, "ctr") ? "center" : anchor && !strcmp(anchor, "b") ? "flex-end" : NULL;
    box_open(c, css, w, h, &p, path.len ? k_buf_cstr(&path) : NULL, adj, inset, valign, num(attr(xf, "rot"), 0) / 60000);
    block_text(c, at(wsp, "txbx/txbxContent"), w - inset[1] - inset[3] - 2 * line, p.filled && p.fill_a > 0.5f ? p.fill : 0xFFFFFF);
    box_close(c);
    k_buf_free(&path);
}

static void group(Ctx *c, const Node *g, const char *css, float w, float h, int depth);

static void object(Ctx *c, const Node *n, const char *css, float w, float h, int depth) {
    if (is(n, "pic")) picture(c, n, css, w, h);
    else if (is(n, "wsp") || is(n, "sp")) shape(c, n, css, w, h);
    else if (is(n, "wgp") || is(n, "grpSp") || is(n, "wpc")) group(c, n, css, w, h, depth + 1);
    else placeholder(c, css, w, h); /* charts and diagrams */
}

static void group(Ctx *c, const Node *g, const char *css, float w, float h, int depth) {
    const Node *xf = at(g, "grpSpPr/xfrm"), *co = kid(xf, "chOff"), *ce = kid(xf, "chExt");
    float ox = EMU(attr(co, "x"), 0), oy = EMU(attr(co, "y"), 0), cw = EMU(attr(ce, "cx"), 0), ch = EMU(attr(ce, "cy"), 0);
    float kx = cw > 0 ? w / cw : 1, ky = ch > 0 ? h / ch : 1;
    if (depth > 12) return;
    k_buf_fmt(c->out, "<div style=\"display:inline-block;position:relative;%swidth:%.2fpx;height:%.2fpx;text-indent:0\">", css, w, h);
    for (const Node *n = g->first; n; n = n->next) {
        const Node *x = is(n, "grpSp") ? at(n, "grpSpPr/xfrm") : at(n, "spPr/xfrm"), *off = kid(x, "off"), *ext = kid(x, "ext");
        if (!x || !(is(n, "pic") || is(n, "wsp") || is(n, "sp") || is(n, "grpSp"))) continue;
        char pos[120];
        snprintf(pos, sizeof(pos), "position:absolute;left:%.2fpx;top:%.2fpx;", (EMU(attr(off, "x"), 0) - ox) * kx, (EMU(attr(off, "y"), 0) - oy) * ky);
        object(c, n, pos, EMU(attr(ext, "cx"), 0) * kx, EMU(attr(ext, "cy"), 0) * ky, depth);
    }
    k_buf_str(c->out, "</div>");
}

/* ---- where an object goes --------------------------------------------------------------------- */

enum { WRAP_NONE, WRAP_SIDE, WRAP_BLOCK };

typedef struct Spot {
    float x, y;               /* from the column; from the paragraph or the paper */
    float dist[4];
    int on_paper, wrap, behind;
} Spot;

static float along(const char *from, int vertical, const Ctx *c, float *size) {
    const Flow *f = c->flow;
    float text = f->w - f->left - f->right;
    *size = vertical ? f->h : c->width;
    if (!from) return 0;
    if (vertical) {
        if (!strcmp(from, "page")) return 0;
        if (!strcmp(from, "topMargin")) return *size = f->top, 0;
        if (!strcmp(from, "bottomMargin")) return *size = f->bottom, f->h - f->bottom;
        *size = f->h - f->top - f->bottom;
        return f->top;
    }
    if (!strcmp(from, "page")) return *size = f->w, -f->left;
    if (!strcmp(from, "margin")) return *size = text, 0;
    if (!strcmp(from, "leftMargin") || !strcmp(from, "insideMargin")) return *size = f->left, -f->left;
    if (!strcmp(from, "rightMargin") || !strcmp(from, "outsideMargin")) return *size = f->right, text;
    return 0;
}

static float aligned(const char *how, float base, float size, float own) {
    if (!strcmp(how, "center")) return base + (size - own) / 2;
    if (!strcmp(how, "right") || !strcmp(how, "bottom") || !strcmp(how, "outside")) return base + size - own;
    return base;
}

/* Writes the position; returns the buffer to restore when the object goes to
 * the paper instead of the text. */
static KBuf *place(Ctx *c, const Spot *s, float w, float h, Placed *p, KBuf *aside) {
    memset(p, 0, sizeof(*p));
    memset(aside, 0, sizeof(*aside));
    p->w = w;
    p->h = h;
    if (s->wrap == WRAP_SIDE && w < c->width * 0.85f) {
        int left = s->x + w / 2 < c->width / 2;
        float edge = left ? s->x : c->width - s->x - w;
        k_buf_fmt(&p->css, "float:%s;margin:%.2fpx %.2fpx %.2fpx %.2fpx;", left ? "left" : "right", s->on_paper ? 0 : K_MAX(s->y, 0), left ? s->dist[1] : edge, s->dist[2],
                  left ? edge : s->dist[3]);
        return NULL;
    }
    if (s->wrap != WRAP_NONE) {
        k_buf_fmt(&p->css, "display:block;margin:%.2fpx 0 %.2fpx %.2fpx;", s->on_paper ? 0 : K_MAX(s->y, s->dist[0]), s->dist[2], s->x - c->indent);
        return NULL;
    }
    float y = s->y;
    if (s->on_paper && c->flow && !c->furniture && !c->depth && c->anchor) {
        KBuf *old = c->out;
        Overlay o;
        memset(&o, 0, sizeof(o));
        o.anchor = c->anchor;
        o.x = c->flow->left + s->x;
        o.y = y;
        o.w = w;
        o.h = h;
        o.behind = s->behind;
        K_PUSH(c->flow->overlays, c->flow->noverlays, c->flow->coverlays, o);
        c->out = aside;
        return old;
    }
    if (s->on_paper && c->flow) y -= c->furniture == 1 ? c->flow->head : c->furniture == 2 ? c->flow->h - c->flow->foot - 20 : c->flow->top;
    k_buf_fmt(&p->css, "position:absolute;left:%.2fpx;top:%.2fpx;z-index:%d;", s->x - c->indent, y, s->behind ? -1 : 1);
    return NULL;
}

static void placed(Ctx *c, KBuf *old, KBuf *aside, Placed *p) {
    if (old) {
        c->flow->overlays[c->flow->noverlays - 1].html = k_strdup(k_buf_cstr(aside));
        c->out = old;
    }
    k_buf_free(aside);
    k_buf_free(&p->css);
}

void write_drawing(Ctx *c, const Node *drawing) {
    for (const Node *n = drawing->first; n; n = n->next) {
        int anchor = is(n, "anchor");
        if (!anchor && !is(n, "inline")) continue;
        const Node *ext = kid(n, "extent"), *data = at(n, "graphic/graphicData"), *what = data ? data->first : NULL;
        const char *hidden = attr(kid(n, "docPr"), "hidden");
        float w = K_CLAMP(EMU(attr(ext, "cx"), 0), 0, 20000), h = K_CLAMP(EMU(attr(ext, "cy"), 0), 0, 20000);
        while (what && !what->name) what = what->next;
        if (!what || (hidden && is_on(hidden))) continue;
        run_open(c);
        if (!anchor || !c->flow) {
            object(c, what, "", w, h, 0);
            continue;
        }
        Spot s;
        memset(&s, 0, sizeof(s));
        const Node *ph = kid(n, "positionH"), *pv = kid(n, "positionV"), *al = kid(ph, "align"), *off = kid(ph, "posOffset");
        const char *vfrom = attr(pv, "relativeFrom");
        float size, base = along(attr(ph, "relativeFrom"), 0, c, &size);
        s.x = al && al->first ? aligned(al->first->text, base, size, w) : base + (off && off->first ? EMU(off->first->text, 0) : 0);
        s.on_paper = vfrom && strcmp(vfrom, "paragraph") && strcmp(vfrom, "line");
        base = s.on_paper ? along(vfrom, 1, c, &size) : 0;
        al = kid(pv, "align"), off = kid(pv, "posOffset");
        s.y = al && al->first ? s.on_paper ? aligned(al->first->text, base, size, h) : 0 : base + (off && off->first ? EMU(off->first->text, 0) : 0);
        s.behind = attr(n, "behindDoc") && is_on(attr(n, "behindDoc"));
        s.wrap = kid(n, "wrapTopAndBottom") ? WRAP_BLOCK : kid(n, "wrapSquare") || kid(n, "wrapTight") || kid(n, "wrapThrough") ? WRAP_SIDE : WRAP_NONE;
        static const char *const dist[] = {"distT", "distR", "distB", "distL"};
        for (int i = 0; i < 4; i++) s.dist[i] = K_CLAMP(EMU(attr(n, dist[i]), 0), 0, 200);
        Placed p;
        KBuf aside, *old = place(c, &s, w, h, &p, &aside);
        object(c, what, k_buf_cstr(&p.css), w, h, 0);
        placed(c, old, &aside, &p);
    }
}

/* ---- VML -------------------------------------------------------------------------------------------- */

static const char *style_value(const char *style, const char *name, char *buf, size_t n) {
    size_t k = strlen(name);
    for (const char *s = style; s && *s;) {
        while (*s == ' ' || *s == ';') s++;
        if (!k_strnicmp(s, name, k) && s[k] == ':') {
            size_t len = strcspn(s + k + 1, ";");
            k_strlcpy(buf, s + k + 1, K_MIN(len + 1, n));
            return buf;
        }
        s += strcspn(s, ";");
    }
    return NULL;
}

static float vml_px(const char *v, float unit) {
    const char *e;
    if (!v) return 0;
    double x = k_strtod(v, &e);
    double k = !strncmp(e, "pt", 2) ? 4 / 3.0 : !strncmp(e, "in", 2) ? 96 : !strncmp(e, "cm", 2) ? 96 / 2.54 : !strncmp(e, "mm", 2) ? 96 / 25.4 : !strncmp(e, "px", 2) ? 1 : unit;
    return (float)K_CLAMP(x * k, -20000, 20000);
}

static void vml_shape(Ctx *c, const Node *n, int inside, float kx, float ky, float ox, float oy, int depth) {
    char v[64], u[64];
    const char *style = attr(n, "style"), *stroked = attr(n, "stroked"), *filled = attr(n, "filled");
    int absolute = !inside && style_value(style, "position", v, sizeof(v)) && !strcmp(v, "absolute");
    float w = vml_px(style_value(style, "width", v, sizeof(v)), inside ? kx : 1), h = vml_px(style_value(style, "height", v, sizeof(v)), inside ? ky : 1);
    const Node *img = kid(n, "imagedata"), *box = kid(n, "textbox");
    if (kid(n, "textpath") || w <= 0 || h <= 0 || depth > 12) return; /* watermarks are left out */
    Spot s;
    Placed p;
    KBuf aside = {0}, *old = NULL;
    memset(&p, 0, sizeof(p));
    if (inside) {
        k_buf_fmt(&p.css, "position:absolute;left:%.2fpx;top:%.2fpx;", vml_px(style_value(style, "left", v, sizeof(v)), kx) - ox * kx, vml_px(style_value(style, "top", v, sizeof(v)), ky) - oy * ky);
    } else if (absolute && c->flow) {
        memset(&s, 0, sizeof(s));
        const char *hr = style_value(style, "mso-position-horizontal-relative", u, sizeof(u)), *how;
        float size, base = along(hr && !strcmp(hr, "page") ? "page" : hr && !strcmp(hr, "margin") ? "margin" : NULL, 0, c, &size);
        how = style_value(style, "mso-position-horizontal", v, sizeof(v));
        s.x = how && strcmp(how, "absolute") ? aligned(how, base, size, w) : base + vml_px(style_value(style, "margin-left", v, sizeof(v)), 1);
        const char *vr = style_value(style, "mso-position-vertical-relative", u, sizeof(u));
        s.on_paper = vr && (!strcmp(vr, "page") || !strcmp(vr, "margin"));
        base = s.on_paper ? along(!strcmp(vr, "page") ? "page" : "margin", 1, c, &size) : 0;
        s.y = base + vml_px(style_value(style, "margin-top", v, sizeof(v)), 1);
        s.behind = style_value(style, "z-index", v, sizeof(v)) && v[0] == '-';
        const char *wrap = attr(kid(n, "wrap"), "type");
        s.wrap = !wrap || !strcmp(wrap, "none") ? WRAP_NONE : !strcmp(wrap, "topAndBottom") ? WRAP_BLOCK : WRAP_SIDE;
        s.dist[1] = s.dist[3] = 12;
        old = place(c, &s, w, h, &p, &aside);
    }
    const char *css = k_buf_cstr(&p.css);
    if (is(n, "group")) {
        float gx = 0, gy = 0, gw = 1000, gh = 1000;
        const char *q = attr(n, "coordorigin"), *z = attr(n, "coordsize"), *e;
        if (q) gx = (float)k_strtod(q, &e), gy = *e == ',' ? (float)k_strtod(e + 1, NULL) : 0;
        if (z) gw = (float)k_strtod(z, &e), gh = *e == ',' ? (float)k_strtod(e + 1, NULL) : gw;
        k_buf_fmt(c->out, "<div style=\"display:inline-block;position:relative;%swidth:%.2fpx;height:%.2fpx;text-indent:0\">", css, w, h);
        for (const Node *k = n->first; k; k = k->next)
            if (k->name) vml_shape(c, k, 1, gw > 0 ? w / gw : 1, gh > 0 ? h / gh : 1, gx, gy, depth + 1);
        k_buf_str(c->out, "</div>");
    } else if (img) {
        const float none[4] = {0, 0, 0, 0};
        image(c, rel_path(c, attr(img, "r:id")), css, w, h, none);
    } else {
        Paint paint;
        memset(&paint, 0, sizeof(paint));
        paint.fill = 0xFFFFFF;
        paint.fill_a = paint.line_a = 1;
        paint.filled = is(n, "rect") || is(n, "roundrect") || is(n, "oval") || attr(n, "fillcolor") ? !filled || is_on(filled) : 0;
        if (filled && (*filled == 'f' || *filled == 'F')) paint.filled = 0;
        hex_color(attr(n, "fillcolor"), &paint.fill);
        paint.stroked = !stroked || !(*stroked == 'f' || *stroked == 'F');
        hex_color(attr(n, "strokecolor"), &paint.line);
        paint.width = K_CLAMP(attr(n, "strokeweight") ? vml_px(attr(n, "strokeweight"), 1) : 1, 0.5f, 100);
        const float inset[4] = {4.8f, 9.6f, 4.8f, 9.6f}, none[4] = {0, 0, 0, 0};
        KBuf path = {0};
        if (is(n, "oval")) preset_path(&path, "ellipse", w, h);
        if (is(n, "line")) preset_path(&path, "line", w, h);
        box_open(c, css, w, h, &paint, path.len ? k_buf_cstr(&path) : NULL, is(n, "roundrect") ? K_MIN(w, h) * 0.17f : 0, box ? inset : none, NULL, 0);
        block_text(c, kid(box, "txbxContent"), w - 19.2f, paint.filled ? paint.fill : 0xFFFFFF);
        box_close(c);
        k_buf_free(&path);
    }
    placed(c, old, &aside, &p);
}

void write_vml(Ctx *c, const Node *pict) {
    for (const Node *n = pict->first; n; n = n->next) {
        if (!n->name || is(n, "shapetype") || is(n, "OLEObject") || is(n, "lock")) continue;
        run_open(c);
        const char *hr = attr(n, "hr");
        if (hr && is_on(hr)) k_buf_str(c->out, "<hr>");
        else vml_shape(c, n, 0, 1, 1, 0, 0, 0);
    }
}

/* ---- equations --------------------------------------------------------------------------------------- */

static void math(Ctx *c, const Node *n, int depth);

static void math_part(Ctx *c, const Node *n, const char *name, const char *before, const char *after, int depth) {
    const Node *k = kid(n, name);
    if (!k) return;
    k_buf_str(c->out, before);
    math(c, k->first, depth + 1);
    k_buf_str(c->out, after);
}

#define SCRIPT(raise) "<span style=\"font-size:.7em;line-height:0;vertical-align:" raise "\">"

static void math(Ctx *c, const Node *n, int depth) {
    KBuf *o = c->out;
    if (depth > 60) return;
    for (; n; n = n->next) {
        if (!n->name) continue;
        size_t k = strlen(n->name);
        if (k > 2 && !strcmp(n->name + k - 2, "Pr")) continue;
        if (is(n, "r")) {
            const char *sty = kid_val(kid(n, "rPr"), "sty");
            int upright = (sty && !strcmp(sty, "p")) || kid(kid(n, "rPr"), "nor") != NULL;
            for (const Node *t = n->first; t; t = t->next) {
                if (!is(t, "t") || !t->first) continue;
                int letters = !upright && ((t->first->text[0] | 32) >= 'a' && (t->first->text[0] | 32) <= 'z');
                k_buf_str(o, letters ? "<i>" : "");
                write_text(o, t->first->text);
                k_buf_str(o, letters ? "</i>" : "");
            }
        } else if (is(n, "f")) {
            math_part(c, n, "num", "<span style=\"display:inline-block;vertical-align:middle;text-align:center;text-indent:0\"><span style=\"display:block;border-bottom:1px solid;padding:0 2px\">", "</span>", depth);
            math_part(c, n, "den", "<span style=\"display:block;padding:0 2px\">", "</span></span>", depth);
        } else if (is(n, "sSup") || is(n, "sSub") || is(n, "sSubSup")) {
            math_part(c, n, "e", "", "", depth);
            math_part(c, n, "sub", SCRIPT("-.3em"), "</span>", depth);
            math_part(c, n, "sup", SCRIPT(".6em"), "</span>", depth);
        } else if (is(n, "rad")) {
            math_part(c, n, "deg", SCRIPT(".6em"), "</span>", depth);
            math_part(c, n, "e", "\xE2\x88\x9A<span style=\"border-top:1px solid\">", "</span>", depth);
        } else if (is(n, "d")) {
            const Node *pr = kid(n, "dPr");
            const char *a = kid_val(pr, "begChr"), *z = kid_val(pr, "endChr"), *sep = kid_val(pr, "sepChr");
            int first = 1;
            write_text(o, a ? a : "(");
            for (const Node *e = n->first; e; e = e->next) {
                if (!is(e, "e")) continue;
                if (!first) write_text(o, sep ? sep : "|");
                first = 0;
                math(c, e->first, depth + 1);
            }
            write_text(o, z ? z : ")");
        } else if (is(n, "nary")) {
            const char *chr = kid_val(kid(n, "naryPr"), "chr");
            k_buf_str(o, "<span style=\"font-size:1.4em;line-height:0;vertical-align:-.1em\">");
            write_text(o, chr ? chr : "\xE2\x88\xAB");
            k_buf_str(o, "</span>");
            math_part(c, n, "sub", SCRIPT("-.4em"), "</span>", depth);
            math_part(c, n, "sup", SCRIPT(".7em"), "</span>", depth);
            math_part(c, n, "e", " ", "", depth);
        } else if (is(n, "limLow") || is(n, "limUpp")) {
            math_part(c, n, "e", "", "", depth);
            math_part(c, n, "lim", is(n, "limLow") ? SCRIPT("-.4em") : SCRIPT(".7em"), "</span>", depth);
        } else if (is(n, "m")) {
            k_buf_str(o, "<span style=\"display:inline-table;vertical-align:middle;text-align:center;text-indent:0\">");
            for (const Node *r = n->first; r; r = r->next) {
                if (!is(r, "mr")) continue;
                k_buf_str(o, "<span style=\"display:table-row\">");
                for (const Node *e = r->first; e; e = e->next) {
                    if (!is(e, "e")) continue;
                    k_buf_str(o, "<span style=\"display:table-cell;padding:0 4px\">");
                    math(c, e->first, depth + 1);
                    k_buf_str(o, "</span>");
                }
                k_buf_str(o, "</span>");
            }
            k_buf_str(o, "</span>");
        } else {
            math(c, n->first, depth + 1); /* functions, accents, boxes: what they hold */
        }
    }
}

void write_math(Ctx *c, const Node *n) {
    int display = is(n, "oMathPara");
    k_buf_fmt(c->out, "<span style=\"font-family:'Cambria Math',Cambria;%s\">", display ? "display:block;text-align:center;text-indent:0" : "");
    math(c, n->first, 0);
    k_buf_str(c->out, "</span>");
}
