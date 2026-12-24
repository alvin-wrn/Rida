#include "web/dom/dom.h"

static const char *const tag_names[] = {
#define X(n) #n,
    WEB_TAGS(X)
#undef X
};

WebTag web_tag_id(const char *name) {
    int lo = 0, hi = K_COUNT(tag_names) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, d = strcmp(name, tag_names[mid]);
        if (!d) return (WebTag)(mid + 1);
        if (d < 0) hi = mid - 1;
        else lo = mid + 1;
    }
    return TAG_OTHER;
}

u32 web_name_hash(const char *s, size_t n) {
    u32 h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        u8 c = (u8)s[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        h = (h ^ c) * 16777619u;
    }
    return h;
}

const char *web_attr(const WebNode *n, const char *name) {
    for (int i = 0; i < n->nattrs; i++)
        if (!strcmp(n->attrs[i].name, name)) return n->attrs[i].value;
    for (int i = 0; i < n->nattrs; i++) {
        const char *c = strchr(n->attrs[i].name, ':');
        if (c && !strcmp(c + 1, name)) return n->attrs[i].value;
    }
    return NULL;
}

WebNode *web_skip_node(const WebNode *n, const WebNode *root) {
    while (n && n != root) {
        if (n->next) return n->next;
        n = n->parent;
    }
    return NULL;
}

WebNode *web_next_node(const WebNode *n, const WebNode *root) { return n->first ? n->first : web_skip_node(n, root); }

WebNode *web_find_tag(WebNode *root, WebTag tag) {
    for (WebNode *n = root; n; n = web_next_node(n, root))
        if (n->name && n->tag == tag) return n;
    return NULL;
}

const char *web_math_source(const WebNode *math) {
    static const char *const shapes[] = {"mfrac", "msqrt", "mroot", "msub", "msup", "msubsup", "munder", "mover", "munderover", "mmultiscripts", "mtable", "menclose"};
    const char *s = math && math->tag == TAG_math ? web_attr(math, "alttext") : NULL;
    if (!s || !strpbrk(s, "\\^_")) return NULL; /* it may also be a description in words */
    for (const WebNode *n = math->first; n; n = web_next_node(n, math))
        for (int i = 0; n->name && i < K_COUNT(shapes); i++)
            if (!strcmp(n->name, shapes[i])) return s;
    return NULL;
}

char *web_node_text(const WebNode *root) {
    KBuf b = {0};
    int space = 0;
    for (const WebNode *n = root; n; n = web_next_node(n, root)) {
        if (n->name && (n->tag == TAG_br || n->tag == TAG_img)) space = 1;
        if (n->name) continue;
        for (u32 i = 0; i < n->text_len; i++) {
            char c = n->text[i];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                space = 1;
                continue;
            }
            if (space && b.len) k_buf_byte(&b, ' ');
            space = 0;
            k_buf_byte(&b, (u8)c);
        }
    }
    return k_buf_cstr(&b);
}
