/* The zip container: parts and the relationships between them. */
#include "docx.h"

static char *read_part(RidaDoc *d, const char *path, size_t *n) {
    int i = k_zip_find(d->zip, path);
    u8 *raw = i < 0 ? NULL : k_zip_read(d->zip, i, n);
    if (!raw) return NULL;
    size_t m;
    char *u = web_to_utf8(raw, *n, &m);
    if (!u) return (char *)raw;
    k_free(raw);
    *n = m;
    return u;
}

static void read_rels(RidaDoc *d, Part *p, KArena *a) {
    const char *slash = strrchr(p->path, '/');
    int dir = slash ? (int)(slash - p->path) + 1 : 0;
    char name[600];
    snprintf(name, sizeof(name), "%.*s_rels/%s.rels", dir, p->path, p->path + dir);
    size_t n;
    char *s = read_part(d, name, &n);
    if (!s) return;
    KXml x;
    k_xml_init(&x, s, n);
    for (KXmlEvent e; (e = k_xml_next(&x)) != K_XML_EOF;) {
        if (e != K_XML_OPEN || strcmp(k_xml_local(x.name), "Relationship")) continue;
        const char *id = k_xml_attr(&x, "Id"), *to = k_xml_attr(&x, "Target"), *mode = k_xml_attr(&x, "TargetMode"), *type = k_xml_attr(&x, "Type");
        if (!id || !to) continue;
        Rel r = {k_arena_strdup(a, id), NULL, mode && !strcmp(mode, "External")};
        char *u = r.external ? k_strdup(to) : web_url_resolve(p->path, *to == '/' ? to + 1 : to);
        if (*to == '/') { /* from the root of the package */
            k_free(u);
            u = web_url_resolve("", to + 1);
        }
        /* the type goes along, after the target */
        size_t k = strlen(u) + 1, t = type ? strlen(type) + 1 : 1;
        char *both = k_arena_alloc(a, k + t);
        memcpy(both, u, k);
        if (type) memcpy(both + k, type, t);
        r.target = both;
        k_free(u);
        K_PUSH(p->rels, p->nrels, p->crels, r);
    }
    k_xml_free(&x);
    k_free(s);
}

static const char *rel_type(const Rel *r) { return r->target + strlen(r->target) + 1; }

const Rel *part_rel(const Part *p, const char *id) {
    for (int i = 0; id && i < p->nrels; i++)
        if (!strcmp(p->rels[i].id, id)) return &p->rels[i];
    return NULL;
}

int part_load(RidaDoc *d, Part *p, const char *path) {
    size_t n;
    memset(p, 0, sizeof(*p));
    char *s = read_part(d, path, &n);
    if (!s) return 0;
    p->path = k_arena_strdup(&d->work, path);
    p->root = tree_parse(&d->work, s, n);
    k_free(s);
    read_rels(d, p, &d->work);
    return p->root->first != NULL;
}

int part_related(RidaDoc *d, const Part *from, const char *type, Part *out) {
    memset(out, 0, sizeof(*out));
    for (int i = 0; i < from->nrels; i++)
        if (!from->rels[i].external && k_ends_with_i(rel_type(&from->rels[i]), type)) return part_load(d, out, from->rels[i].target);
    return 0;
}

void part_free(Part *p) {
    k_free(p->rels);
    memset(p, 0, sizeof(*p));
}

/* ---- opening ------------------------------------------------------------------ */

static void read_core(RidaDoc *d, const char *path) {
    static const char *const names[] = {"title", "creator", "created", "language", "subject", "description", "modified"};
    const char **to[] = {&d->title, &d->author, &d->date, &d->language, &d->subject, &d->description, &d->date};
    size_t n;
    char *s = read_part(d, path, &n);
    if (!s) return;
    const Node *core = tree_parse(&d->arena, s, n)->first;
    for (int i = 0; i < K_COUNT(names); i++) {
        const Node *v = kid(core, names[i]);
        if (v && v->first && v->first->text && !*to[i]) *to[i] = v->first->text;
    }
    k_free(s);
}

/* Attribute of a tag in raw text, without parsing the whole document. */
static float raw_attr(const char *tag, const char *name) {
    const char *end = strchr(tag, '>'), *p = strstr(tag, name);
    return p && end && p < end ? (float)k_strtod(p + strlen(name), NULL) : 0;
}

/* Paper and number of pages, before laying anything out. */
static void guess(RidaDoc *d, const char *app) {
    size_t n = 0;
    char *s = app ? read_part(d, app, &n) : NULL;
    if (s) {
        const char *p = strstr(s, "<Pages>");
        if (p) d->guess = (int)k_strtod(p + 7, NULL);
        k_free(s);
    }
    s = read_part(d, d->main, &n);
    d->guess_w = 816;
    d->guess_h = 1056;
    if (!s) return;
    const char *first = strstr(s, "<w:pgSz");
    if (first) {
        float w = raw_attr(first, "w:w=\""), h = raw_attr(first, "w:h=\"");
        if (w > 700 && h > 700 && w < 50000 && h < 50000) d->guess_w = PX(w), d->guess_h = PX(h);
    }
    if (d->guess <= 1) { /* programs that write files without laying them out leave a 1 */
        int paragraphs = 0;
        for (const char *p = s; (p = strstr(p, "<w:p")) != NULL; p++) paragraphs += p[4] == ' ' || p[4] == '>';
        d->guess = paragraphs / 28 + 1;
    }
    d->guess = K_CLAMP(d->guess, 1, 20000);
    k_free(s);
}

int docx_open_package(RidaDoc *d) {
    Part top;
    const char *core = NULL, *app = NULL;
    memset(&top, 0, sizeof(top));
    top.path = "";
    read_rels(d, &top, &d->arena);
    for (int i = 0; i < top.nrels; i++) {
        const char *t = rel_type(&top.rels[i]);
        if (k_ends_with_i(t, "/officeDocument")) d->main = top.rels[i].target;
        if (k_ends_with_i(t, "/core-properties")) core = top.rels[i].target;
        if (k_ends_with_i(t, "/extended-properties")) app = top.rels[i].target;
    }
    k_free(top.rels);
    if (!d->main || k_zip_find(d->zip, d->main) < 0) d->main = "word/document.xml";
    if (k_zip_find(d->zip, d->main) < 0) return RIDA_ERR_FORMAT;
    if (core) read_core(d, core);
    guess(d, app);
    return RIDA_OK;
}

/* Pictures and embedded fonts, asked for by the engine. Embedded fonts have
 * their first 32 bytes mixed with a key. */
u8 *docx_load(void *ctx, const char *url, size_t *size) {
    RidaDoc *d = ctx;
    int i = k_zip_find(d->zip, url);
    u8 *p = i < 0 ? NULL : k_zip_read(d->zip, i, size);
    for (int k = 0; p && k < d->nfont_keys; k++)
        if (!strcmp(d->font_keys[k].path, url))
            for (size_t j = 0; j < 32 && j < *size; j++) p[j] ^= d->font_keys[k].key[15 - j % 16];
    return p;
}
