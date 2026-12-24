/* Document tree. Everything lives in the arena of the document. */
#ifndef WEB_DOM_H
#define WEB_DOM_H

#include "kit/base.h"

/* Elements the engine treats specially; everything else is TAG_OTHER and gets
 * its behaviour from style sheets alone. Sorted: the lookup is a binary search. */
#define WEB_TAGS(X)                                                                                              \
    X(a) X(address) X(article) X(aside) X(audio) X(blockquote) X(body) X(br) X(button) X(canvas) X(caption)      \
    X(center) X(col) X(colgroup) X(dd) X(details) X(dir) X(div) X(dl) X(dt) X(embed) X(fieldset) X(figcaption)   \
    X(figure) X(font) X(footer) X(form) X(h1) X(h2) X(h3) X(h4) X(h5) X(h6) X(head) X(header) X(hr) X(html)      \
    X(iframe) X(image) X(img) X(input) X(li) X(link) X(main) X(math) X(menu) X(meta) X(nav) X(noscript)          \
    X(object) X(ol) X(option) X(p) X(param) X(pre) X(q) X(rb) X(rp) X(rt) X(rtc) X(ruby) X(script) X(section)    \
    X(select) X(source) X(style) X(summary) X(svg) X(table) X(tbody) X(td) X(template) X(textarea) X(tfoot)      \
    X(th) X(thead) X(title) X(tr) X(track) X(ul) X(video) X(wbr)

typedef enum WebTag {
    TAG_OTHER,
#define X(n) TAG_##n,
    WEB_TAGS(X)
#undef X
    TAG_COUNT
} WebTag;

typedef enum { WEB_NS_HTML, WEB_NS_SVG, WEB_NS_MATH } WebNs;

typedef struct WebAttr {
    const char *name, *value; /* names are lower case and keep their prefix */
} WebAttr;

typedef struct WebNode WebNode;
struct WebNode {
    WebNode *parent, *first, *last, *prev, *next;
    const char *name;  /* lower case local name; NULL for text */
    const char *text;  /* text nodes */
    u32 text_len;
    u32 hash;          /* of the name */
    u8 tag, ns;
    u16 nclasses, nattrs;
    const char **classes;
    u32 *class_hash;
    const char *id;
    u32 id_hash;
    WebAttr *attrs;
    struct Style *style;    /* computed; set by the cascade */
    struct Pseudos *pseudo; /* styles of ::before and friends, or NULL */
    struct Box *box;        /* first box it made */
};

#define WEB_MAX_DEPTH 160 /* deeper elements become siblings: layout recurses */

/* Always gives an <html> element with a <body>. */
WebNode *web_parse_html(KArena *a, const char *text, size_t n);

const char *web_attr(const WebNode *n, const char *name); /* exact, then ignoring a prefix */
u32 web_name_hash(const char *s, size_t n);               /* ASCII case-insensitive */
WebTag web_tag_id(const char *name);
WebNode *web_next_node(const WebNode *n, const WebNode *root); /* pre-order walk */
WebNode *web_skip_node(const WebNode *n, const WebNode *root); /* same, without the children */
WebNode *web_find_tag(WebNode *root, WebTag tag);
/* Concatenated text of a subtree, white space collapsed. */
char *web_node_text(const WebNode *n);
/* The LaTeX of a <math> that would lose its meaning as a row of letters: a half is
 * not 12. NULL if it says none, or if the letters are enough. */
const char *web_math_source(const WebNode *math);

/* Code point(s) for an entity name without '&' and ';', or 0. */
u32 web_entity(const char *name, size_t n);

#endif
