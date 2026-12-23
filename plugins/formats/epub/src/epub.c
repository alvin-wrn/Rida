/* The functions the application calls. */
#include "epub.h"

#define IMAGE_BUDGET ((size_t)128 << 20)

static u8 *load(void *ctx, const char *url, size_t *size) { return epub_load(ctx, url, size); }

/* Older hosts know fewer fields: take what they sent. */
static void copy_layout(RidaDoc *d, const RidaLayout *l) {
    RidaLayout v;
    memset(&v, 0, sizeof(v));
    if (l) memcpy(&v, l, K_MIN(l->struct_size ? l->struct_size : offsetof(RidaLayout, font_family), sizeof(v)));
    v.struct_size = sizeof(v);
    if (!(v.width >= 50 && v.width < 20000)) v.width = 800;
    if (!(v.height >= 50 && v.height < 20000)) v.height = 1000;
    if (!(v.font_scale > 0.05f && v.font_scale < 50)) v.font_scale = 1;
    if (!(v.fg >> 24)) v.fg = v.dark ? 0xFFE0E0E0 : 0xFF1A1A1A;
    if (!(v.bg >> 24)) v.bg = v.dark ? 0xFF1A1A1A : 0xFFFFFFFF;
    if (!(v.link >> 24)) v.link = v.dark ? 0xFF8AB4F8 : 0xFF1A5FB4;
    v.line_height = v.line_height > 0 ? K_CLAMP(v.line_height, 0.8f, 5) : 0;
    v.margin = K_CLAMP(v.margin, 0, 2000);
    k_free(d->font_family);
    d->font_family = v.font_family && *v.font_family ? k_strdup(v.font_family) : NULL;
    if (v.font_folder && *v.font_folder) k_sysfont_add_folder(v.font_folder);
    v.font_family = NULL; /* the caller's memory */
    v.font_folder = NULL;
    d->layout = v;
}

static void epub_close(RidaDoc *d) {
    if (!d) return;
    epub_forget_layout(d);
    web_env_free(d->env);
    k_free(d->chapters);
    k_free(d->items);
    k_free(d->cipher);
    k_free(d->toc);
    k_free(d->font_family);
    k_arena_free(&d->arena);
    k_zip_close(d->zip);
    k_free(d);
}

static int epub_open(const RidaHost *host, const wchar_t *path, const char *password, const RidaLayout *layout, RidaDoc **out) {
    (void)password;
    *out = NULL;
    KFile *f = k_file_open(path);
    if (!f) return RIDA_ERR_IO;
    k_file_close(f);
    RidaDoc *d = k_alloc(sizeof(*d));
    if (host) d->host = *host;
    InitializeSRWLock(&d->lock);
    InitOnceInitialize(&d->toc_once);
    d->zip = k_zip_open(path);
    int status = d->zip ? epub_open_package(d) : RIDA_ERR_FORMAT;
    if (status != RIDA_OK) {
        epub_close(d);
        return status;
    }
    copy_layout(d, layout);
    WebLoader l = {d, load};
    k_font_use_woff2();
    d->env = web_env_new(&l, IMAGE_BUDGET);
    *out = d;
    return RIDA_OK;
}

static int epub_page_count(RidaDoc *d) { return d->nchapters; }

static int valid(const RidaDoc *d, int page) { return page >= 0 && page < d->nchapters; }

static int epub_page_info(RidaDoc *d, int page, RidaPageInfo *out) {
    if (!valid(d, page)) return RIDA_ERR_FORMAT;
    const Chapter *c = &d->chapters[page];
    AcquireSRWLockShared(&d->lock);
    out->width = d->layout.width;
    out->height = c->exact ? c->height : epub_estimate(d, c);
    out->flags = c->exact ? 0 : RIDA_PAGE_ESTIMATED;
    ReleaseSRWLockShared(&d->lock);
    return RIDA_OK;
}

static int epub_prepare(RidaDoc *d, int page) {
    if (!valid(d, page)) return RIDA_ERR_FORMAT;
    epub_chapter_release(d, epub_chapter(d, page));
    return RIDA_OK;
}

static int epub_render(RidaDoc *d, int page, const RidaTile *t) {
    if (!valid(d, page)) return RIDA_ERR_FORMAT;
    if (t->cancel && *t->cancel) return RIDA_ERR_CANCELLED;
    Chapter *c = epub_chapter(d, page);
    KCanvas canvas;
    k_canvas_init(&canvas, (u32 *)t->pixels, t->stride, t->x, t->y, t->w, t->h);
    if (c->fixed) { /* its paper is white whatever the theme */
        KPaint white = k_solid(0xFFFFFFFF);
        k_canvas_fill_rect(&canvas, canvas.area, &white);
    }
    float s = t->scale * c->scale;
    web_doc_paint(c->doc, &canvas, k_mat(s, 0, 0, s, 0, 0), t->cancel);
    k_canvas_done(&canvas);
    epub_chapter_release(d, c);
    return t->cancel && *t->cancel ? RIDA_ERR_CANCELLED : RIDA_OK;
}

static int epub_outline(RidaDoc *d, RidaOutlineFn fn, void *user) {
    epub_read_toc(d);
    for (int i = 0; i < d->ntoc; i++) {
        const Outline *o = &d->toc[i];
        RidaOutlineItem it = {o->title, o->level, o->href ? epub_find_chapter(d, o->href) : -1, 0};
        const char *frag = o->href ? strchr(o->href, '#') : NULL;
        if (it.page >= 0 && frag) epub_anchor(d, it.page, frag + 1, &it.y);
        if (!fn(user, &it)) break;
    }
    return RIDA_OK;
}

/* ---- text and links ----------------------------------------------------------------- */

typedef struct Relay {
    RidaDoc *d;
    float scale;
    RidaTextFn text;
    RidaLinkFn link;
    void *user;
} Relay;

static int relay_text(void *user, const char *s, float x, float y, float w, float h, int end) {
    const Relay *r = user;
    float k = r->scale;
    RidaTextRun run = {s, x * k, y * k, w * k, h * k, end};
    return r->text(r->user, &run);
}

static int relay_link(void *user, const char *href, float x, float y, float w, float h) {
    const Relay *r = user;
    float k = r->scale;
    RidaLink l = {x * k, y * k, w * k, h * k, -1, 0, NULL};
    if (web_url_external(href)) {
        l.uri = href;
    } else {
        l.page = epub_find_chapter(r->d, href);
        if (l.page < 0) return 1; /* leads nowhere the reader can go */
        const char *frag = strchr(href, '#');
        if (frag && frag[1]) epub_anchor(r->d, l.page, frag + 1, &l.target_y);
    }
    return r->link(r->user, &l);
}

static int epub_text(RidaDoc *d, int page, RidaTextFn fn, void *user) {
    if (!valid(d, page)) return RIDA_ERR_FORMAT;
    Chapter *c = epub_chapter(d, page);
    Relay r = {d, c->scale, fn, NULL, user};
    web_doc_text(c->doc, relay_text, &r);
    epub_chapter_release(d, c);
    return RIDA_OK;
}

static int epub_links(RidaDoc *d, int page, RidaLinkFn fn, void *user) {
    if (!valid(d, page)) return RIDA_ERR_FORMAT;
    Chapter *c = epub_chapter(d, page);
    Relay r = {d, c->scale, NULL, fn, user};
    web_doc_links(c->doc, relay_link, &r);
    epub_chapter_release(d, c);
    return RIDA_OK;
}

static int epub_metadata(RidaDoc *d, const char *key, char *buf, int size) {
    const struct { const char *key, *value; } all[] = {
        {"title", d->title}, {"author", d->author}, {"series", d->series}, {"publisher", d->publisher},
        {"date", d->date}, {"language", d->language}, {"subject", d->subject}, {"description", d->description}};
    if (size > 0) buf[0] = 0;
    for (int i = 0; i < K_COUNT(all); i++) {
        if (strcmp(all[i].key, key) || !all[i].value) continue;
        if (size > 0) k_strlcpy(buf, all[i].value, (size_t)size);
        return (int)strlen(all[i].value);
    }
    return 0;
}

static int epub_set_layout(RidaDoc *d, const RidaLayout *l) {
    epub_forget_layout(d);
    copy_layout(d, l);
    return RIDA_OK;
}

static const RidaFormat format = {
    RIDA_FORMAT_ABI, sizeof(RidaFormat), "epub", "1.0.0", RIDA_FORMAT_REFLOW,
    epub_open, epub_close, epub_page_count, epub_page_info, epub_prepare, epub_render,
    epub_outline, epub_text, epub_links, epub_metadata, epub_set_layout};

const RidaFormat *rida_format_entry(uint32_t host_abi) { return host_abi == RIDA_FORMAT_ABI ? &format : NULL; }
