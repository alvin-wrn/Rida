/* HTML presentational attributes and SVG presentation attributes, as CSS text. */
#include "web/css/hints.h"
#include "web/text/unicode.h"

static void color(KBuf *b, const char *prop, const char *v) {
    if (!v || !*v) return;
    size_t n = strspn(v, "0123456789abcdefABCDEF");
    k_buf_fmt(b, "%s:%s%s;", prop, !v[n] && (n == 6 || n == 3) ? "#" : "", v);
}

/* "50%", "120", "120px" */
static void length(KBuf *b, const char *prop, const char *v) {
    const char *e;
    if (!v) return;
    while (*v == ' ') v++;
    double d = k_strtod(v, &e);
    if (e == v || d < 0 || d > 1e5) return;
    k_buf_fmt(b, "%s:%g%s;", prop, d, *e == '%' ? "%" : "px");
}

static const WebNode *table_of(const WebNode *n) {
    while (n && n->tag != TAG_table) n = n->parent;
    return n;
}

static void block_align(KBuf *b, const char *v) {
    if (!v) return;
    if (!k_stricmp(v, "center") || !k_stricmp(v, "middle")) k_buf_str(b, "text-align:-webkit-center;");
    else if (!k_stricmp(v, "left") || !k_stricmp(v, "right") || !k_stricmp(v, "justify")) k_buf_fmt(b, "text-align:%s;", v);
}

static void cell(const WebNode *n, KBuf *b) {
    const WebNode *t = table_of(n);
    const char *v;
    length(b, "width", web_attr(n, "width"));
    length(b, "height", web_attr(n, "height"));
    if (web_attr(n, "nowrap")) k_buf_str(b, "white-space:nowrap;");
    if (!t) return;
    length(b, "padding", web_attr(t, "cellpadding"));
    if ((v = web_attr(t, "border")) != NULL && strcmp(v, "0")) k_buf_str(b, "border:1px inset;");
}

static void svg(const WebNode *n, KBuf *b) {
    static const char *const names[] = {
        "fill", "stroke", "fill-rule", "clip-rule", "fill-opacity", "stroke-opacity", "stroke-width", "stroke-linecap",
        "stroke-linejoin", "stroke-miterlimit", "stroke-dasharray", "stroke-dashoffset", "text-anchor", "opacity", "stop-color",
        "stop-opacity", "clip-path", "mask", "filter", "color", "display", "visibility", "font-family", "font-weight", "font-style",
        "text-decoration", "direction", "marker-start", "marker-mid", "marker-end", "paint-order", "dominant-baseline",
        "alignment-baseline", "baseline-shift", "vector-effect", "flood-color", "flood-opacity", "lighting-color", "mask-type",
        "color-interpolation-filters", "overflow", "writing-mode", "unicode-bidi", "mix-blend-mode"};
    static const char *const sizes[] = {"font-size", "letter-spacing", "word-spacing"};
    for (int i = 0; i < K_COUNT(names); i++) {
        const char *v = web_attr(n, names[i]);
        if (v) k_buf_fmt(b, "%s:%s;", names[i], v);
    }
    for (int i = 0; i < K_COUNT(sizes); i++) {
        const char *v = web_attr(n, sizes[i]), *e;
        if (!v) continue;
        k_strtod(v, &e);
        k_buf_fmt(b, "%s:%s%s;", sizes[i], v, e != v && !*e ? "px" : "");
    }
}

static void math(const WebNode *n, KBuf *b) {
    const char *v;
    color(b, "color", web_attr(n, "mathcolor"));
    color(b, "background-color", web_attr(n, "mathbackground"));
    if ((v = web_attr(n, "mathsize")) == NULL) return;
    k_buf_fmt(b, "font-size:%s;", !strcmp(v, "small") ? ".71em" : !strcmp(v, "big") ? "1.41em" : !strcmp(v, "normal") ? "1em" : v);
}

/* dir="auto": the direction of the first letter that has one. */
static int first_is_rtl(const WebNode *n) {
    for (const WebNode *c = n->first; c;) {
        if (c->name && (web_attr(c, "dir") || c->tag == TAG_script || c->tag == TAG_style)) {
            c = web_skip_node(c, n);
            continue;
        }
        for (const char *p = c->name ? NULL : c->text, *e = p ? p + c->text_len : NULL; p < e;) {
            BidiClass k = web_bidi_class(k_utf8_next(&p, e));
            if (k == BD_L || k == BD_R) return k == BD_R;
        }
        c = web_next_node(c, n);
    }
    return 0;
}

static void direction(const WebNode *n, KBuf *b) {
    const char *v = web_attr(n, "dir");
    int bdi = !n->ns && !strcmp(n->name, "bdi"), automatic = v ? !k_stricmp(v, "auto") : bdi;
    if (!automatic && (!v || (k_stricmp(v, "rtl") && k_stricmp(v, "ltr")))) return;
    k_buf_fmt(b, "direction:%s;", automatic ? (first_is_rtl(n) ? "rtl" : "ltr") : v);
    if (strcmp(n->name, "bdo")) k_buf_str(b, "unicode-bidi:isolate;");
}

void web_hints(const WebNode *n, KBuf *b) {
    const char *v;
    if (!n->nattrs && n->tag != TAG_td && n->tag != TAG_th && (n->name[0] != 'b' || strcmp(n->name, "bdi"))) return;
    if (n->ns == WEB_NS_SVG && n->tag != TAG_svg) {
        svg(n, b);
        return;
    }
    direction(n, b);
    if (n->ns == WEB_NS_MATH) {
        math(n, b);
        return;
    }
    if (web_attr(n, "hidden")) k_buf_str(b, "display:none;");
    switch (n->tag) {
    case TAG_svg:
        svg(n, b);
        length(b, "width", web_attr(n, "width"));
        length(b, "height", web_attr(n, "height"));
        break;
    case TAG_body:
        color(b, "color", web_attr(n, "text"));
        color(b, "background-color", web_attr(n, "bgcolor"));
        break;
    case TAG_table:
        length(b, "width", web_attr(n, "width"));
        length(b, "height", web_attr(n, "height"));
        length(b, "border-spacing", web_attr(n, "cellspacing"));
        color(b, "background-color", web_attr(n, "bgcolor"));
        if ((v = web_attr(n, "border")) != NULL && strcmp(v, "0")) {
            length(b, "border-width", *v ? v : "1");
            k_buf_str(b, "border-style:outset;");
        }
        if ((v = web_attr(n, "align")) != NULL) {
            if (!k_stricmp(v, "center")) k_buf_str(b, "margin-left:auto;margin-right:auto;");
            else if (!k_stricmp(v, "left") || !k_stricmp(v, "right")) k_buf_fmt(b, "float:%s;", v);
        }
        break;
    case TAG_td: case TAG_th: cell(n, b); /* fall through */
    case TAG_tr: case TAG_thead: case TAG_tbody: case TAG_tfoot:
        color(b, "background-color", web_attr(n, "bgcolor"));
        block_align(b, web_attr(n, "align"));
        if ((v = web_attr(n, "valign")) != NULL) k_buf_fmt(b, "vertical-align:%s;", v);
        break;
    case TAG_col: case TAG_colgroup: length(b, "width", web_attr(n, "width")); break;
    case TAG_caption:
        if ((v = web_attr(n, "align")) != NULL && !k_stricmp(v, "bottom")) k_buf_str(b, "caption-side:bottom;");
        break;
    case TAG_img: case TAG_video: case TAG_iframe: case TAG_object: case TAG_embed: case TAG_canvas:
        length(b, "width", web_attr(n, "width"));
        length(b, "height", web_attr(n, "height"));
        length(b, "margin-left", web_attr(n, "hspace"));
        length(b, "margin-right", web_attr(n, "hspace"));
        if ((v = web_attr(n, "border")) != NULL && strcmp(v, "0")) length(b, "border-width", v), k_buf_str(b, "border-style:solid;");
        if ((v = web_attr(n, "align")) != NULL) {
            if (!k_stricmp(v, "left") || !k_stricmp(v, "right")) k_buf_fmt(b, "float:%s;", v);
            else if (!k_stricmp(v, "middle") || !k_stricmp(v, "center")) k_buf_str(b, "vertical-align:middle;");
            else if (!k_stricmp(v, "top")) k_buf_str(b, "vertical-align:top;");
        }
        break;
    case TAG_hr:
        length(b, "width", web_attr(n, "width"));
        length(b, "border-top-width", web_attr(n, "size"));
        color(b, "border-top-color", web_attr(n, "color"));
        if ((v = web_attr(n, "align")) != NULL && k_stricmp(v, "center"))
            k_buf_fmt(b, "margin-%s:0;", !k_stricmp(v, "right") ? "right" : "left");
        break;
    case TAG_font:
        color(b, "color", web_attr(n, "color"));
        if ((v = web_attr(n, "face")) != NULL) k_buf_fmt(b, "font-family:%s;", v);
        if ((v = web_attr(n, "size")) != NULL) {
            static const char *const sizes[] = {"x-small", "small", "medium", "large", "x-large", "xx-large", "xxx-large"};
            int s = (int)k_strtod(v, NULL);
            if (*v == '+' || *v == '-') s += 3;
            k_buf_fmt(b, "font-size:%s;", sizes[K_CLAMP(s, 1, 7) - 1]);
        }
        break;
    case TAG_ol: case TAG_ul: case TAG_li:
        if ((v = web_attr(n, "type")) != NULL)
            k_buf_fmt(b, "list-style-type:%s;", !strcmp(v, "a") ? "lower-alpha" : !strcmp(v, "A") ? "upper-alpha"
                      : !strcmp(v, "i") ? "lower-roman" : !strcmp(v, "I") ? "upper-roman" : !strcmp(v, "1") ? "decimal" : v);
        break;
    case TAG_br:
        if ((v = web_attr(n, "clear")) != NULL) k_buf_fmt(b, "clear:%s;", !k_stricmp(v, "all") ? "both" : v);
        break;
    case TAG_p: case TAG_div: case TAG_h1: case TAG_h2: case TAG_h3: case TAG_h4: case TAG_h5: case TAG_h6:
        if ((v = web_attr(n, "align")) != NULL && n->tag != TAG_div && !k_stricmp(v, "center")) k_buf_str(b, "text-align:center;");
        else block_align(b, v);
        break;
    }
}
