/* The container and the package document: what the book is made of. */
#include "epub.h"

static const char *keep(RidaDoc *d, const char *s) { return s ? k_arena_strdup(&d->arena, s) : NULL; }

/* Resolves a reference of a file and keeps the result, without its fragment. */
static const char *path(RidaDoc *d, const char *base, const char *ref) {
    char *u = web_url_resolve(base, ref), *f = strchr(u, '#');
    if (f) *f = 0;
    const char *r = keep(d, u);
    k_free(u);
    return r;
}

static u8 *read_name(RidaDoc *d, const char *name, size_t *n) {
    int i = k_zip_find(d->zip, name);
    return i < 0 ? NULL : k_zip_read(d->zip, i, n);
}

/* XML may come in UTF-16. */
static char *read_xml(RidaDoc *d, const char *name, size_t *n) {
    u8 *raw = read_name(d, name, n);
    if (!raw) return NULL;
    size_t m;
    char *u = web_to_utf8(raw, *n, &m);
    if (!u) return (char *)raw;
    k_free(raw);
    *n = m;
    return u;
}

/* ---- META-INF ------------------------------------------------------------------- */

static const char *find_package(RidaDoc *d) {
    size_t n;
    const char *found = NULL;
    char *s = read_xml(d, "META-INF/container.xml", &n);
    if (s) {
        KXml x;
        k_xml_init(&x, s, n);
        for (KXmlEvent e; (e = k_xml_next(&x)) != K_XML_EOF && !found;) {
            if (e != K_XML_OPEN || strcmp(k_xml_local(x.name), "rootfile")) continue;
            const char *type = k_xml_attr(&x, "media-type"), *p = k_xml_attr(&x, "full-path");
            if (p && (!type || strstr(type, "oebps-package")) && k_zip_find(d->zip, p) >= 0) found = keep(d, p);
        }
        k_xml_free(&x);
        k_free(s);
    }
    for (int i = 0; !found && i < k_zip_count(d->zip); i++) /* damaged container: look for it */
        if (k_ends_with_i(k_zip_name(d->zip, i), ".opf")) found = keep(d, k_zip_name(d->zip, i));
    return found;
}

static void read_encryption(RidaDoc *d) {
    size_t n;
    char *s = read_xml(d, "META-INF/encryption.xml", &n);
    d->cipher = k_alloc((size_t)k_zip_count(d->zip) * sizeof(*d->cipher) + 1);
    if (!s) return;
    KXml x;
    Cipher c = CIPHER_NONE;
    k_xml_init(&x, s, n);
    for (KXmlEvent e; (e = k_xml_next(&x)) != K_XML_EOF;) {
        if (e != K_XML_OPEN) continue;
        const char *name = k_xml_local(x.name);
        if (!strcmp(name, "EncryptedData")) c = CIPHER_NONE;
        if (!strcmp(name, "EncryptionMethod") && c == CIPHER_NONE) {
            const char *a = k_xml_attr(&x, "Algorithm");
            c = !a ? CIPHER_UNKNOWN : !strcmp(a, "http://www.idpf.org/2008/embedding") ? CIPHER_IDPF
              : !strcmp(a, "http://ns.adobe.com/pdf/enc#RC") ? CIPHER_ADOBE : CIPHER_UNKNOWN;
        }
        if (!strcmp(name, "CipherReference") && k_xml_attr(&x, "URI")) {
            const char *p = path(d, "", k_xml_attr(&x, "URI"));
            int i = k_zip_find(d->zip, p);
            if (i >= 0) d->cipher[i] = c == CIPHER_NONE ? CIPHER_UNKNOWN : c;
        }
    }
    k_xml_free(&x);
    k_free(s);
}

/* ---- the package document ----------------------------------------------------------- */

typedef struct SpineRef { const char *idref, *properties; } SpineRef;

typedef struct Meta {
    KBuf author, subject;
    char *unique, *uuid;    /* identifiers */
    const char *unique_id;  /* id of the element that has it */
    const char *layout, *kindle_fixed, *cover;
} Meta;

static void join(KBuf *b, const char *s) {
    if (!*s) return;
    if (b->len) k_buf_str(b, ", ");
    k_buf_str(b, s);
}

/* Text of the current element, with white space collapsed. Descriptions often
 * carry escaped HTML: tags are dropped. */
static char *element_text(KXml *x, int html) {
    KBuf raw = {0}, b = {0};
    int depth = x->depth;
    for (KXmlEvent e; (e = k_xml_next(x)) != K_XML_EOF;) {
        if (e == K_XML_CLOSE && x->depth < depth) break;
        if (e == K_XML_TEXT) k_buf_append(&raw, x->text, x->text_len);
    }
    int tag = 0, gap = 0;
    for (const char *s = k_buf_cstr(&raw); *s; s++) {
        if (html && *s == '<') tag = 1;
        if (tag || (u8)*s <= ' ') {
            gap = 1;
            if (*s == '>') tag = 0;
            continue;
        }
        if (gap && b.len) k_buf_byte(&b, ' ');
        gap = 0;
        k_buf_byte(&b, (u8)*s);
    }
    k_buf_free(&raw);
    return k_buf_cstr(&b);
}

static void set(RidaDoc *d, const char **field, const char *v) {
    if (!*field && *v) *field = keep(d, v);
}

static void read_meta(RidaDoc *d, KXml *x, Meta *m, const char *name) {
    if (!strcmp(name, "meta")) {
        const char *p = k_xml_attr(x, "property"), *k = k_xml_attr(x, "name"), *c = k_xml_attr(x, "content");
        if (k && c) {
            if (!strcmp(k, "calibre:series")) set(d, &d->series, c);
            if (!strcmp(k, "fixed-layout")) m->kindle_fixed = keep(d, c);
            if (!strcmp(k, "rendition:layout")) m->layout = keep(d, c);
        }
        if (!p) return;
        p = keep(d, p); /* reading the text reuses the parser's memory */
        char *t = element_text(x, 0);
        if (!strcmp(p, "rendition:layout")) m->layout = keep(d, t);
        if (!strcmp(p, "belongs-to-collection")) set(d, &d->series, t);
        k_free(t);
        return;
    }
    static const char *const names[] = {"title", "creator", "publisher", "date", "language", "subject", "description", "identifier"};
    int i = 0;
    while (i < K_COUNT(names) && strcmp(names[i], name)) i++;
    if (i == K_COUNT(names)) return;
    const char *id = keep(d, k_xml_attr(x, "id"));
    char *t = element_text(x, i == 6);
    switch (i) {
    case 0: set(d, &d->title, t); break;
    case 1: join(&m->author, t); break;
    case 2: set(d, &d->publisher, t); break;
    case 3: set(d, &d->date, t); break;
    case 4: set(d, &d->language, t); break;
    case 5: join(&m->subject, t); break;
    case 6: set(d, &d->description, t); break;
    case 7:
        if (id && m->unique_id && !strcmp(id, m->unique_id)) {
            k_free(m->unique);
            m->unique = k_strdup(t);
        } else if (!m->unique) {
            m->unique = k_strdup(t);
        }
        if (!m->uuid && epub_adobe_key(t, d->adobe_key)) {
            m->uuid = k_strdup(t);
            d->has_adobe_key = 1;
        }
        break;
    }
    k_free(t);
}

static const Item *item_by_id(const RidaDoc *d, const char *id) {
    for (int i = 0; id && i < d->nitems; i++)
        if (d->items[i].id && !strcmp(d->items[i].id, id)) return &d->items[i];
    return NULL;
}

static int is_document(const Item *i) {
    const char *t = i->type;
    if (t && (!strcmp(t, "application/xhtml+xml") || !strcmp(t, "text/html") || !strcmp(t, "image/svg+xml") ||
              !strcmp(t, "text/x-oeb1-document")))
        return 1;
    return k_ends_with_i(i->href, ".xhtml") || k_ends_with_i(i->href, ".html") || k_ends_with_i(i->href, ".htm");
}

/* A spine may point to something else, with a readable fallback. */
static const Item *readable(const RidaDoc *d, const Item *i) {
    const Item *first = i;
    for (int hop = 0; i && hop < 16; hop++) {
        if (is_document(i) && i->entry >= 0) return i;
        i = item_by_id(d, i->fallback);
    }
    if (first && first->entry >= 0 && first->type && !strncmp(first->type, "image/", 6)) return first;
    return NULL;
}

static int has_word(const char *list, const char *w) {
    size_t n = strlen(w);
    for (const char *s = list; s && (s = strstr(s, w)) != NULL; s += n)
        if ((s == list || s[-1] == ' ') && (!s[n] || s[n] == ' ')) return 1;
    return 0;
}

int epub_open_package(RidaDoc *d) {
    read_encryption(d);
    const char *opf = find_package(d), *toc_id = NULL;
    size_t n;
    char *s = opf ? read_xml(d, opf, &n) : NULL;
    if (!s) return RIDA_ERR_FORMAT;

    Meta m;
    SpineRef *spine = NULL;
    int nspine = 0, cspine = 0, in_meta = 0;
    memset(&m, 0, sizeof(m));
    KXml x;
    k_xml_init(&x, s, n);
    for (KXmlEvent e; (e = k_xml_next(&x)) != K_XML_EOF;) {
        const char *name = e == K_XML_TEXT ? "" : k_xml_local(x.name);
        if (e == K_XML_CLOSE && !strcmp(name, "metadata")) in_meta = 0;
        if (e != K_XML_OPEN) continue;
        if (!strcmp(name, "package")) {
            m.unique_id = keep(d, k_xml_attr(&x, "unique-identifier"));
        } else if (!strcmp(name, "metadata")) {
            in_meta = 1;
        } else if (in_meta) {
            read_meta(d, &x, &m, name);
        } else if (!strcmp(name, "item") && k_xml_attr(&x, "href")) {
            Item i;
            i.id = keep(d, k_xml_attr(&x, "id"));
            i.href = path(d, opf, k_xml_attr(&x, "href"));
            i.type = keep(d, k_xml_attr(&x, "media-type"));
            i.properties = keep(d, k_xml_attr(&x, "properties"));
            i.fallback = keep(d, k_xml_attr(&x, "fallback"));
            i.entry = k_zip_find(d->zip, i.href);
            K_PUSH(d->items, d->nitems, d->citems, i);
        } else if (!strcmp(name, "spine")) {
            const char *dir = k_xml_attr(&x, "page-progression-direction");
            d->rtl = dir && !strcmp(dir, "rtl");
            toc_id = keep(d, k_xml_attr(&x, "toc"));
        } else if (!strcmp(name, "itemref")) {
            SpineRef r = {keep(d, k_xml_attr(&x, "idref")), keep(d, k_xml_attr(&x, "properties"))};
            K_PUSH(spine, nspine, cspine, r);
        }
    }
    k_xml_free(&x);
    k_free(s);

    if (m.author.len) d->author = keep(d, k_buf_cstr(&m.author));
    if (m.subject.len) d->subject = keep(d, k_buf_cstr(&m.subject));
    epub_idpf_key(m.unique ? m.unique : "", d->idpf_key);
    d->fixed = (m.layout && !strcmp(m.layout, "pre-paginated")) || (m.kindle_fixed && !strcmp(m.kindle_fixed, "true"));
    k_buf_free(&m.author);
    k_buf_free(&m.subject);
    k_free(m.unique);
    k_free(m.uuid);

    for (int i = 0; i < d->nitems; i++) {
        const Item *it = &d->items[i];
        if (has_word(it->properties, "nav")) d->nav = it->href;
        if ((toc_id && it->id && !strcmp(it->id, toc_id)) || (!d->ncx && it->type && !strcmp(it->type, "application/x-dtbncx+xml"))) d->ncx = it->href;
    }
    /* without a usable spine, the documents in the order of the manifest */
    int usable = 0;
    for (int i = 0; i < nspine; i++) usable += readable(d, item_by_id(d, spine[i].idref)) != NULL;
    d->chapters = k_alloc((size_t)(usable ? nspine : d->nitems) * sizeof(Chapter) + 1);
    int locked = 0;
    for (int i = 0; i < (usable ? nspine : d->nitems); i++) {
        const Item *it = usable ? readable(d, item_by_id(d, spine[i].idref)) : is_document(&d->items[i]) && d->items[i].entry >= 0 ? &d->items[i] : NULL;
        if (!it) continue;
        Chapter *c = &d->chapters[d->nchapters++];
        const char *p = usable ? spine[i].properties : NULL;
        c->item = it;
        c->fixed = has_word(p, "rendition:layout-pre-paginated") || (d->fixed && !has_word(p, "rendition:layout-reflowable"));
        c->size = (int)K_MIN(k_zip_size(d->zip, it->entry), 0x7FFFFFFF);
        c->scale = 1;
        InitializeSRWLock(&c->lock);
        locked += d->cipher[it->entry] != CIPHER_NONE;
    }
    k_free(spine);
    if (locked) return RIDA_ERR_UNSUPPORTED; /* DRM: the text itself is encrypted */
    return d->nchapters ? RIDA_OK : RIDA_ERR_FORMAT;
}

u8 *epub_load(RidaDoc *d, const char *name, size_t *size) {
    int i = k_zip_find(d->zip, name);
    if (i < 0) return NULL;
    u8 *p = k_zip_read(d->zip, i, size);
    if (!p) return NULL;
    if (d->cipher[i] == CIPHER_IDPF) epub_deobfuscate(p, *size, d->idpf_key, 20, 1040);
    if (d->cipher[i] == CIPHER_ADOBE && d->has_adobe_key) epub_deobfuscate(p, *size, d->adobe_key, 16, 1024);
    return p;
}

int epub_find_chapter(const RidaDoc *d, const char *href) {
    size_t n = strcspn(href, "#");
    for (int i = 0; i < d->nchapters; i++) {
        const char *h = d->chapters[i].item->href;
        if (!strncmp(h, href, n) && !h[n]) return i;
    }
    for (int i = 0; i < d->nchapters; i++) { /* links that get the case wrong */
        const char *h = d->chapters[i].item->href;
        if (strlen(h) == n && !k_strnicmp(h, href, n)) return i;
    }
    return -1;
}
