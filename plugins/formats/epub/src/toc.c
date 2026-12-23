/* Table of contents: the navigation document of EPUB 3 or the NCX of EPUB 2. */
#include "epub.h"
#include "web/dom/dom.h"

#define MAX_LEVEL 32

static void add(RidaDoc *d, const char *title, const char *base, const char *ref, int level) {
    if (!title || !*title) return;
    Outline o = {k_arena_strdup(&d->arena, title), NULL, level};
    if (ref && *ref) {
        char *u = web_url_resolve(base, ref);
        o.href = k_arena_strdup(&d->arena, u);
        k_free(u);
    }
    K_PUSH(d->toc, d->ntoc, d->ctoc, o);
}

static void list(RidaDoc *d, const WebNode *ol, int level) {
    for (const WebNode *li = ol->first; li; li = li->next) {
        if (!li->name || strcmp(li->name, "li")) continue;
        int titled = 0;
        for (const WebNode *c = li->first; c; c = c->next) {
            if (!c->name) continue;
            if (c->tag == TAG_ol || c->tag == TAG_ul) {
                if (level < MAX_LEVEL) list(d, c, level + titled);
            } else if (!titled) { /* <a> or <span>, perhaps wrapped */
                const WebNode *a = c->tag == TAG_a ? c : web_find_tag((WebNode *)c, TAG_a);
                char *t = web_node_text(c);
                add(d, t, d->nav, a ? web_attr(a, "href") : NULL, level);
                titled = *t != 0;
                k_free(t);
            }
        }
    }
}

static void read_nav(RidaDoc *d) {
    size_t n, m;
    u8 *raw = d->nav ? epub_load(d, d->nav, &n) : NULL;
    if (!raw) return;
    char *u = web_to_utf8(raw, n, &m);
    KArena a = {0};
    WebNode *root = web_parse_html(&a, u ? u : (char *)raw, u ? m : n), *best = NULL;
    for (WebNode *x = root; x; x = web_next_node(x, root)) {
        if (!x->name || x->tag != TAG_nav) continue;
        const char *t = web_attr(x, "epub:type"), *role = web_attr(x, "role");
        if ((t && strstr(t, "toc")) || (role && strstr(role, "doc-toc"))) {
            best = x;
            break;
        }
        if (!best && !t) best = x;
    }
    const WebNode *ol = best ? web_find_tag(best, TAG_ol) : NULL;
    if (ol) list(d, ol, 0);
    k_arena_free(&a);
    k_free(u);
    k_free(raw);
}

static void read_ncx(RidaDoc *d) {
    size_t n, m;
    u8 *raw = d->ncx ? epub_load(d, d->ncx, &n) : NULL;
    if (!raw) return;
    char *u = web_to_utf8(raw, n, &m);
    KXml x;
    KBuf title = {0};
    int level = -1, label = 0, map = 0;
    k_xml_init(&x, u ? u : (char *)raw, u ? m : n);
    for (KXmlEvent e; (e = k_xml_next(&x)) != K_XML_EOF;) {
        if (e == K_XML_TEXT) {
            if (label) k_buf_append(&title, x.text, x.text_len);
            continue;
        }
        const char *name = k_xml_local(x.name);
        if (!strcmp(name, "navMap")) map = e == K_XML_OPEN;
        if (!map) continue;
        if (!strcmp(name, "navPoint")) {
            level += e == K_XML_OPEN ? 1 : -1;
            title.len = 0;
        } else if (!strcmp(name, "navLabel")) {
            label = e == K_XML_OPEN;
        } else if (!strcmp(name, "content") && e == K_XML_OPEN) {
            char *s = k_buf_cstr(&title), *w = s;
            int gap = 0;
            for (const char *r = s; *r; r++) {
                if ((u8)*r <= ' ') {
                    gap = 1;
                    continue;
                }
                if (gap && w > s) *w++ = ' ';
                gap = 0;
                *w++ = *r;
            }
            *w = 0;
            add(d, s, d->ncx, k_xml_attr(&x, "src"), K_CLAMP(level, 0, MAX_LEVEL));
        }
    }
    k_xml_free(&x);
    k_buf_free(&title);
    k_free(u);
    k_free(raw);
}

static BOOL CALLBACK read_once(PINIT_ONCE once, PVOID doc, PVOID *ctx) {
    (void)once;
    (void)ctx;
    read_nav(doc);
    if (!((RidaDoc *)doc)->ntoc) read_ncx(doc);
    return TRUE;
}

void epub_read_toc(RidaDoc *d) { InitOnceExecuteOnce(&d->toc_once, read_once, d, NULL); }
