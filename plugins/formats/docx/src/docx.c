/* The functions the application calls. */
#include "docx.h"

/* The paper is fixed: of the layout, only what the reader prefers for the text
 * matters. Returns whether anything changed. */
static int copy_prefs(RidaDoc *d, const RidaLayout *l) {
    RidaLayout v;
    memset(&v, 0, sizeof(v));
    if (l) memcpy(&v, l, K_MIN(l->struct_size ? l->struct_size : offsetof(RidaLayout, font_family), sizeof(v)));
    const char *family = v.font_family && *v.font_family ? v.font_family : NULL;
    v.line_height = v.line_height > 0 ? K_CLAMP(v.line_height, 0.8f, 5) : 0;
    int same = d->prefs.line_height == v.line_height && d->prefs.align == v.align && d->prefs.letter_spacing == v.letter_spacing &&
               d->prefs.word_spacing == v.word_spacing && !strcmp(family ? family : "", d->font_family ? d->font_family : "");
    if (v.font_folder && *v.font_folder) k_sysfont_add_folder(v.font_folder);
    if (same) return 0;
    char *copy = family ? k_strdup(family) : NULL;
    k_free(d->font_family);
    d->font_family = copy;
    v.font_family = NULL;
    v.font_folder = NULL;
    d->prefs = v;
    return 1;
}

static void docx_close(RidaDoc *d) {
    if (!d) return;
    docx_forget(d);
    web_env_free(d->env);
    k_free(d->font_family);
    k_arena_free(&d->arena);
    k_zip_close(d->zip);
    k_free(d);
}

/* Files with a password, and the .doc of old, are not zip files. */
static int is_compound(const wchar_t *path) {
    static const u8 magic[8] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
    u8 head[8] = {0};
    DWORD n = 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    ReadFile(f, head, 8, &n, NULL);
    CloseHandle(f);
    return n == 8 && !memcmp(head, magic, 8);
}

static int docx_open(const RidaHost *host, const wchar_t *path, const char *password, const RidaLayout *layout, RidaDoc **out) {
    (void)password;
    *out = NULL;
    int compound = is_compound(path);
    if (compound) return compound < 0 ? RIDA_ERR_IO : RIDA_ERR_UNSUPPORTED;
    RidaDoc *d = k_alloc(sizeof(*d));
    if (host) d->host = *host;
    InitializeSRWLock(&d->lock);
    InitializeSRWLock(&d->side_lock);
    d->zip = k_zip_open(path);
    int status = d->zip ? docx_open_package(d) : RIDA_ERR_FORMAT;
    if (status != RIDA_OK) {
        docx_close(d);
        return status;
    }
    copy_prefs(d, layout);
    *out = d;
    return RIDA_OK;
}

static int is_ready(RidaDoc *d) { return InterlockedCompareExchange(&d->ready, 0, 0) != 0; }
static int docx_page_count(RidaDoc *d) { return is_ready(d) ? d->pages : d->guess; }

static int docx_page_info(RidaDoc *d, int page, RidaPageInfo *out) {
    int ready = is_ready(d);
    if (page < 0) return RIDA_ERR_FORMAT;
    const Flow *f = ready ? docx_flow(d, page) : NULL;
    if (ready && !f && d->nflows) f = &d->flows[page < d->pages ? 0 : d->nflows - 1];
    out->width = f ? f->w : d->guess_w;
    out->height = f ? f->h : d->guess_h;
    out->flags = ready ? 0 : RIDA_PAGE_ESTIMATED;
    return RIDA_OK;
}

static int docx_prepare(RidaDoc *d, int page) {
    (void)page;
    docx_ensure(d);
    return RIDA_OK;
}

static float column_step(const Flow *f) {
    float w = (f->w - f->left - f->right - (float)(f->cols - 1) * f->gap) / (float)f->cols;
    return K_MAX(w, 20) + f->gap;
}

static void clip(KCanvas *c, float s, float x0, float y0, float x1, float y1) {
    KRect r = {(int)(x0 * s - 1), (int)(y0 * s + 0.5f), (int)(x1 * s + 1), (int)(y1 * s + 0.5f)};
    k_canvas_clip_rect(c, r);
}

static void paint_overlays(const Flow *f, int page, int behind, KCanvas *c, float s, const volatile long *cancel) {
    for (int i = 0; i < f->noverlays; i++) {
        const Overlay *o = &f->overlays[i];
        if (o->doc && o->page == page && o->behind == behind) web_doc_paint(o->doc, c, k_mat(s, 0, 0, s, o->x * s, o->y * s), cancel);
    }
}

static int docx_render(RidaDoc *d, int page, const RidaTile *t) {
    if (page < 0) return RIDA_ERR_FORMAT;
    if (t->cancel && *t->cancel) return RIDA_ERR_CANCELLED;
    docx_ensure(d);
    KCanvas c;
    KPaint white = k_solid(0xFFFFFFFF);
    float s = t->scale;
    k_canvas_init(&c, (u32 *)t->pixels, t->stride, t->x, t->y, t->w, t->h);
    k_canvas_fill_rect(&c, c.area, &white);
    const Flow *f = docx_flow(d, page);
    if (f) {
        paint_overlays(f, page, 1, &c, s, t->cancel);
        for (int which = 0; which < 2; which++) {
            float y = 0;
            int slot;
            WebDoc *side = docx_side(d, page, which, &y, &slot);
            if (side) web_doc_paint(side, &c, k_mat(s, 0, 0, s, f->left * s, y * s), t->cancel);
            docx_side_release(d, slot, side);
        }
        for (int k = 0; k < f->cols; k++) {
            int slice = (page - f->first) * f->cols + k;
            float x = f->left + (float)k * column_step(f);
            KClipState save = k_canvas_save(&c);
            clip(&c, s, f->cols > 1 && k ? x - f->gap / 2 : 0, f->top, f->cols > 1 && k < f->cols - 1 ? x + column_step(f) - f->gap / 2 : f->w, f->top + f->text_h);
            web_doc_paint(f->doc, &c, k_mat(s, 0, 0, s, x * s, (f->top - (float)slice * f->text_h) * s), t->cancel);
            k_canvas_restore(&c, save);
        }
        paint_overlays(f, page, 0, &c, s, t->cancel);
    }
    k_canvas_done(&c);
    return t->cancel && *t->cancel ? RIDA_ERR_CANCELLED : RIDA_OK;
}

static int docx_outline(RidaDoc *d, RidaOutlineFn fn, void *user) {
    docx_ensure(d);
    for (int i = 0; i < d->nheads; i++) {
        RidaOutlineItem it = {d->heads[i].title, d->heads[i].level, d->heads[i].page, d->heads[i].y};
        if (!fn(user, &it)) break;
    }
    return RIDA_OK;
}

/* ---- text and links ---------------------------------------------------------------- */

typedef struct Relay {
    RidaDoc *d;
    float dx, dy, y0, y1;     /* part of the strip that is on the page, and how far it moves */
    int stop;
    RidaTextFn text;
    RidaLinkFn link;
    void *user;
} Relay;

static int relay_text(void *user, const char *s, float x, float y, float w, float h, int end) {
    Relay *r = user;
    float mid = y + h / 2;
    if (mid < r->y0 || mid >= r->y1) return 1;
    RidaTextRun run = {s, x + r->dx, y + r->dy, w, h, end};
    r->stop = !r->text(r->user, &run);
    return !r->stop;
}

static int relay_link(void *user, const char *href, float x, float y, float w, float h) {
    Relay *r = user;
    float mid = y + h / 2;
    if (mid < r->y0 || mid >= r->y1) return 1;
    RidaLink l = {x + r->dx, y + r->dy, w, h, -1, 0, NULL};
    if (web_url_external(href)) {
        l.uri = href;
    } else {
        const char *id = strchr(href, '#');
        int i = 0;
        while (id && i < r->d->nmarks && strcmp(r->d->marks[i].id, id + 1)) i++;
        if (!id || i == r->d->nmarks) return 1;
        l.page = r->d->marks[i].page;
        l.target_y = r->d->marks[i].y;
    }
    r->stop = !r->link(r->user, &l);
    return !r->stop;
}

/* Headers and footers are left out: they would answer every search on every page. */
static int visit(RidaDoc *d, int page, Relay *r) {
    if (page < 0) return RIDA_ERR_FORMAT;
    docx_ensure(d);
    const Flow *f = docx_flow(d, page);
    if (!f) return RIDA_OK;
    for (int k = 0; k < f->cols && !r->stop; k++) {
        int slice = (page - f->first) * f->cols + k;
        r->y0 = (float)slice * f->text_h;
        r->y1 = r->y0 + f->text_h;
        r->dx = f->left + (float)k * column_step(f);
        r->dy = f->top - r->y0;
        if (r->text) web_doc_text_in(f->doc, r->y0, r->y1, relay_text, r);
        else web_doc_links_in(f->doc, r->y0, r->y1, relay_link, r);
    }
    for (int i = 0; i < f->noverlays && !r->stop; i++) {
        const Overlay *o = &f->overlays[i];
        if (!o->doc || o->page != page) continue;
        r->y0 = -1e6f;
        r->y1 = 1e6f;
        r->dx = o->x;
        r->dy = o->y;
        if (r->text) web_doc_text(o->doc, relay_text, r);
        else web_doc_links(o->doc, relay_link, r);
    }
    return RIDA_OK;
}

static int docx_text(RidaDoc *d, int page, RidaTextFn fn, void *user) {
    Relay r = {d, 0, 0, 0, 0, 0, fn, NULL, user};
    return visit(d, page, &r);
}

static int docx_links(RidaDoc *d, int page, RidaLinkFn fn, void *user) {
    Relay r = {d, 0, 0, 0, 0, 0, NULL, fn, user};
    return visit(d, page, &r);
}

static int docx_metadata(RidaDoc *d, const char *key, char *buf, int size) {
    const struct { const char *key, *value; } all[] = {{"title", d->title}, {"author", d->author}, {"date", d->date},
                                                       {"language", d->language}, {"subject", d->subject}, {"description", d->description}};
    if (size > 0) buf[0] = 0;
    for (int i = 0; i < K_COUNT(all); i++) {
        if (strcmp(all[i].key, key) || !all[i].value) continue;
        if (size > 0) k_strlcpy(buf, all[i].value, (size_t)size);
        return (int)strlen(all[i].value);
    }
    return 0;
}

static int docx_set_layout(RidaDoc *d, const RidaLayout *l) {
    if (copy_prefs(d, l)) docx_forget(d); /* not for a new window size or theme: they change nothing */
    return RIDA_OK;
}

static const RidaFormat format = {
    RIDA_FORMAT_ABI, sizeof(RidaFormat), "docx", "1.1.0", 0,
    docx_open, docx_close, docx_page_count, docx_page_info, docx_prepare, docx_render,
    docx_outline, docx_text, docx_links, docx_metadata, docx_set_layout};

const RidaFormat *rida_format_entry(uint32_t host_abi) { return host_abi == RIDA_FORMAT_ABI ? &format : NULL; }
