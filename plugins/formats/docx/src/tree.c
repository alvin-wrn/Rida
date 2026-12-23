/* XML in memory. Prefixes are dropped: names do not clash where we look. */
#include "docx.h"

#define TREE_DEPTH 400

static int blank(const char *s, size_t n) {
    while (n && (u8)s[n - 1] <= ' ') n--;
    return !n;
}

Node *tree_parse(KArena *a, const char *s, size_t n) {
    Node *root = k_arena_alloc(a, sizeof(*root)), *cur = root;
    int skip = 0, depth = 0; /* elements too deep are dropped with their content */
    KXml x;
    root->name = "";
    k_xml_init(&x, s, n);
    for (KXmlEvent e; (e = k_xml_next(&x)) != K_XML_EOF;) {
        if (e == K_XML_CLOSE) {
            if (skip) skip--;
            else if (cur->parent) cur = cur->parent, depth--;
            continue;
        }
        if (skip || (e == K_XML_OPEN && depth >= TREE_DEPTH)) {
            skip += e == K_XML_OPEN;
            continue;
        }
        if (e == K_XML_TEXT && blank(x.text, x.text_len) && strcmp(cur->name, "t") && strcmp(cur->name, "instrText")) continue;
        Node *c = k_arena_alloc(a, sizeof(*c));
        c->parent = cur;
        if (cur->last) cur->last->next = c;
        else cur->first = c;
        cur->last = c;
        if (e == K_XML_TEXT) {
            c->text = k_arena_strndup(a, x.text, x.text_len);
            continue;
        }
        c->name = k_arena_strdup(a, k_xml_local(x.name));
        c->nattrs = x.attr_count;
        Attr *at = k_arena_alloc(a, (size_t)x.attr_count * sizeof(*at));
        for (int i = 0; i < x.attr_count; i++) {
            /* r:id and w:id may meet in one element */
            const char *full = x.attrs[i].name, *local = k_xml_local(full);
            at[i].name = k_arena_strdup(a, !strncmp(full, "r:", 2) ? full : local);
            at[i].value = k_arena_strdup(a, x.attrs[i].value);
        }
        c->attrs = at;
        cur = c;
        depth++;
    }
    k_xml_free(&x);
    return root;
}

int is(const Node *n, const char *name) { return n && n->name && !strcmp(n->name, name); }

const Node *kid(const Node *n, const char *name) {
    for (const Node *c = n ? n->first : NULL; c; c = c->next)
        if (is(c, name)) return c;
    return NULL;
}

const Node *at(const Node *n, const char *path) {
    char part[48];
    while (n && *path) {
        size_t k = strcspn(path, "/");
        k_strlcpy(part, path, K_MIN(k + 1, sizeof(part)));
        n = kid(n, part);
        path += k + (path[k] == '/');
    }
    return n;
}

const Node *deep(const Node *n, const char *name) {
    const Node *c = n ? n->first : NULL;
    while (c) {
        if (is(c, name)) return c;
        if (c->first) {
            c = c->first;
            continue;
        }
        while (c && c != n && !c->next) c = c->parent;
        c = !c || c == n ? NULL : c->next;
    }
    return NULL;
}

const char *attr(const Node *n, const char *name) {
    for (int i = 0; n && i < n->nattrs; i++)
        if (!strcmp(n->attrs[i].name, name)) return n->attrs[i].value;
    return NULL;
}

const char *kid_val(const Node *n, const char *name) { return attr(kid(n, name), "val"); }

int is_on(const char *v) { return !v || !(!strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "off") || !strcmp(v, "none")); }

float num(const char *s, float fallback) {
    const char *e;
    if (!s) return fallback;
    double v = k_strtod(s, &e);
    if (e == s) return fallback;
    if (!strncmp(e, "pt", 2)) v *= 20; /* strict files write units where twips are meant */
    else if (!strncmp(e, "in", 2)) v *= 1440;
    else if (!strncmp(e, "cm", 2)) v *= 567;
    else if (!strncmp(e, "mm", 2)) v *= 56.7;
    return (float)K_CLAMP(v, -1e9, 1e9);
}

const Node *alternate(const Node *n) {
    static const char *const known[] = {"wps", "wpg", "wp14", "w14", "w15", "w16", "a14", "wpc"};
    for (const Node *c = n->first; c; c = c->next) {
        const char *r = is(c, "Choice") ? attr(c, "Requires") : NULL;
        for (int i = 0; r && i < K_COUNT(known); i++)
            if (strstr(r, known[i])) return c;
    }
    return kid(n, "Fallback");
}
