/*
 * Chapters are laid out when somebody needs them, once, and kept while there is
 * room. The document lock only protects the bookkeeping; the slow work happens
 * under the lock of the chapter, so other chapters are never held up.
 */
#include "epub.h"
#include "web/dom/dom.h"

#define DOC_BUDGET ((size_t)96 << 20)
#define COLUMN_EM 44

/* Rules a book starts from, weaker than its own. */
static const char book_css[] =
    "html{line-height:1.45}body{margin:0}"
    "img,svg,video{max-width:100%;object-fit:contain}"
    "pre,code{overflow-wrap:break-word}table{max-width:100%}";

/* Size of a pre-paginated page: <meta name="viewport"> or the viewBox. */
static int page_viewport(const u8 *data, size_t n, float *w, float *h) {
    size_t m;
    char *u = web_to_utf8(data, n, &m);
    KArena a = {0};
    WebNode *root = web_parse_html(&a, u ? u : (const char *)data, u ? m : n);
    *w = *h = 0;
    for (WebNode *x = root; x && (*w <= 0 || *h <= 0); x = web_next_node(x, root)) {
        if (!x->name || x->tag != TAG_meta || !web_attr(x, "name") || k_stricmp(web_attr(x, "name"), "viewport")) continue;
        for (const char *s = web_attr(x, "content"); s && *s;) {
            while (*s == ' ' || *s == ',' || *s == ';') s++;
            float *to = !k_strnicmp(s, "width", 5) ? w : !k_strnicmp(s, "height", 6) ? h : NULL;
            const char *eq = strchr(s, '=');
            if (!eq) break;
            if (to) *to = (float)k_strtod(eq + 1 + strspn(eq + 1, " "), NULL);
            s = eq + 1 + strspn(eq + 1, " ");
            s += strcspn(s, " ,;");
        }
    }
    const WebNode *svg = *w > 0 && *h > 0 ? NULL : web_find_tag(root, TAG_svg);
    const char *box = svg ? web_attr(svg, "viewbox") : NULL;
    if (box) {
        float v[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4 && *box; i++) {
            const char *e;
            while (*box == ' ' || *box == ',') box++;
            v[i] = (float)k_strtod(box, &e);
            if (e == box) break;
            box = e;
        }
        *w = v[2];
        *h = v[3];
    }
    k_arena_free(&a);
    k_free(u);
    return *w >= 10 && *h >= 10 && *w < 1e5f && *h < 1e5f;
}

static void keep_anchor(void *user, const char *id, float y) {
    Chapter *c = user;
    Anchor a = {k_arena_strdup(&c->anchor_mem, id), y * c->scale};
    K_PUSH(c->anchors, c->nanchors, c->canchors, a);
}

static WebDoc *lay_out(RidaDoc *d, Chapter *c, float *scale, float *height) {
    const RidaLayout *l = &d->layout;
    WebView v;
    size_t n = 0;
    memset(&v, 0, sizeof(v));
    v.width = l->width;
    v.height = l->height;
    v.font_scale = l->font_scale;
    v.dark = l->dark;
    v.fg = l->fg;
    v.bg = l->bg;
    v.link = l->link;
    v.margin_x = l->margin > 0 ? K_MIN(l->margin, l->width * 0.4f) : K_CLAMP(l->width * 0.06f, 14, 40);
    v.margin_y = 32;
    v.column_em = l->margin > 0 ? 0 : COLUMN_EM;
    v.user_css = book_css;
    v.font_family = d->font_family;
    v.line_height = l->line_height;
    v.align = l->align;
    v.letter_spacing = l->letter_spacing;
    v.word_spacing = l->word_spacing;
    *scale = 1;
    u8 *data = NULL;
    KBuf page = {0};
    const Item *it = c->item;
    if (it->type && !strncmp(it->type, "image/", 6) && !strstr(it->type, "svg")) { /* a bare picture in the spine */
        const char *name = strrchr(it->href, '/');
        k_buf_str(&page, "<html><body><img src=\"");
        for (const char *s = name ? name + 1 : it->href; *s; s++) { /* reference: escape what an address may not have */
            if (*s == '"' || *s == '%' || *s == '#' || *s == '?' || *s == '&' || *s == ' ') k_buf_fmt(&page, "%%%02X", (u8)*s);
            else k_buf_byte(&page, (u8)*s);
        }
        k_buf_str(&page, "\"></body></html>");
        n = page.len;
    } else {
        data = epub_load(d, it->href, &n);
    }
    const u8 *src = page.data ? page.data : data ? data : (const u8 *)"";
    float w, h;
    if (c->fixed && page_viewport(src, n, &w, &h)) {
        /* designed for paper of one size: shown as it is, only scaled */
        memset(&v, 0, sizeof(v));
        v.width = w;
        v.height = h;
        v.font_scale = 1;
        v.fg = 0xFF000000;
        v.bg = 0xFFFFFFFF;
        v.link = 0xFF0000EE;
        v.fixed = 1;
        *scale = l->width / w;
    }
    WebDoc *doc = web_doc_open(d->env, it->href, src, n, &v);
    k_buf_free(&page);
    k_free(data);
    web_doc_size(doc, &w, &h);
    *height = K_MAX(h * *scale, 1);
    return doc;
}

/* With the document lock held: unlinks documents until the rest fits. They are
 * freed by the caller after letting go of the lock. */
static int evict(RidaDoc *d, WebDoc **out, int max) {
    int n = 0;
    while (d->bytes > DOC_BUDGET && n < max) {
        Chapter *old = NULL;
        for (int i = 0; i < d->nchapters; i++) {
            Chapter *c = &d->chapters[i];
            if (c->doc && !c->refs && (!old || c->used < old->used)) old = c;
        }
        if (!old) break;
        out[n++] = old->doc;
        old->doc = NULL;
        d->bytes -= old->bytes;
    }
    return n;
}

Chapter *epub_chapter(RidaDoc *d, int i) {
    Chapter *c = &d->chapters[i];
    AcquireSRWLockExclusive(&d->lock);
    c->refs++;
    c->used = ++d->clock;
    ReleaseSRWLockExclusive(&d->lock);
    AcquireSRWLockExclusive(&c->lock);
    if (!c->doc) { /* referenced: nobody can take it away once it is set */
        float scale, height;
        WebDoc *doc = lay_out(d, c, &scale, &height);
        AcquireSRWLockExclusive(&d->lock);
        c->scale = scale;
        c->height = height;
        if (!c->exact) web_doc_anchors(doc, keep_anchor, c);
        c->exact = 1;
        c->bytes = web_doc_memory(doc);
        c->doc = doc;
        d->bytes += c->bytes;
        if (c->fixed) d->fixed_ratio = height / d->layout.width;
        ReleaseSRWLockExclusive(&d->lock);
    }
    ReleaseSRWLockExclusive(&c->lock);
    return c;
}

void epub_chapter_release(RidaDoc *d, Chapter *c) {
    WebDoc *gone[16];
    AcquireSRWLockExclusive(&d->lock);
    c->refs--;
    int n = evict(d, gone, K_COUNT(gone));
    ReleaseSRWLockExclusive(&d->lock);
    while (n) web_doc_free(gone[--n]);
}

/* Height from the size of the file: about the right number of screens is all
 * it has to be. */
float epub_estimate(RidaDoc *d, const Chapter *c) {
    const RidaLayout *l = &d->layout;
    if (c->fixed) return l->width * (d->fixed_ratio > 0 ? d->fixed_ratio : 1.4f);
    float em = 16 * l->font_scale, side = l->margin > 0 ? l->margin : K_CLAMP(l->width * 0.06f, 14, 40);
    float column = K_MAX(l->width - 2 * side, 60);
    if (l->margin <= 0) column = K_MIN(column, COLUMN_EM * em);
    float chars = (float)K_MAX(c->size - 700, 0) * 0.72f, per_line = K_MAX(column / (em * 0.46f), 5);
    float h = chars / per_line * em * (l->line_height > 0 ? l->line_height : 1.5f) * 1.12f;
    return K_CLAMP(h, K_MAX(l->height, 200), 4e6f);
}

void epub_forget_layout(RidaDoc *d) {
    for (int i = 0; i < d->nchapters; i++) {
        Chapter *c = &d->chapters[i];
        web_doc_free(c->doc);
        k_free(c->anchors);
        k_arena_free(&c->anchor_mem);
        memset(&c->anchor_mem, 0, sizeof(c->anchor_mem));
        c->doc = NULL;
        c->anchors = NULL;
        c->nanchors = c->canchors = c->exact = 0;
        c->bytes = 0;
    }
    d->bytes = 0;
}

int epub_anchor(RidaDoc *d, int i, const char *id, float *y) {
    const Chapter *c = &d->chapters[i];
    int found = 0;
    AcquireSRWLockShared(&d->lock);
    for (int k = 0; k < c->nanchors && !found; k++) {
        if (strcmp(c->anchors[k].id, id)) continue;
        *y = c->anchors[k].y;
        found = 1;
    }
    ReleaseSRWLockShared(&d->lock);
    return found;
}
