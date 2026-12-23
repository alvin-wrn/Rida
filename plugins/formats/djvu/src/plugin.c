/* The format plugin table: DjVu documents. */
#include "djvu.h"

#define CACHE_BUDGET ((size_t)96 << 20)

static int djvu_open(const RidaHost *host, const wchar_t *path, const char *password, const RidaLayout *layout,
                     RidaDoc **out) {
    (void)host, (void)password, (void)layout;
    RidaDoc *d = k_alloc(sizeof(*d));
    int status = doc_read_index(d, path);
    if (status == RIDA_OK && !doc_meta(d, 0)) {
        /* The size of the first page stands for all until each is read. */
        PageMeta guess = {2550, 3300, 300, 0, 0};
        d->meta[0] = guess;
    }
    if (status != RIDA_OK) {
        k_file_close(d->file);
        doc_free_index(d);
        k_free(d);
        return status;
    }
    d->cache = cache_new(CACHE_BUDGET);
    *out = d;
    return RIDA_OK;
}

static void djvu_close(RidaDoc *d) {
    if (!d) return;
    cache_free(d->cache);
    k_file_close(d->file);
    doc_free_index(d);
    k_free(d);
}

static int djvu_page_count(RidaDoc *d) { return d->npages; }

static int valid(const RidaDoc *d, int page) { return page >= 0 && page < d->npages; }

static int djvu_page_info(RidaDoc *d, int page, RidaPageInfo *out) {
    if (!valid(d, page)) return RIDA_ERR_FORMAT;
    const PageMeta *m = &d->meta[page];
    out->flags = 0;
    if (!m->known) m = &d->meta[0], out->flags = RIDA_PAGE_ESTIMATED;
    page_css_size(m, &out->width, &out->height);
    return RIDA_OK;
}

static int djvu_prepare_page(RidaDoc *d, int page) {
    return valid(d, page) && doc_meta(d, page) ? RIDA_OK : RIDA_ERR_FORMAT;
}

static int djvu_render(RidaDoc *d, int page, const RidaTile *t) {
    if (!valid(d, page) || t->w < 1 || t->h < 1 || !(t->scale > 0)) return RIDA_ERR_FORMAT;
    Page *p = cache_get(d->cache, d, &page_ops, page, t->cancel);
    if (!p) return t->cancel && *t->cancel ? RIDA_ERR_CANCELLED : RIDA_ERR_FORMAT;
    const PageMeta *m = &d->meta[page];
    double step = m->dpi / (96.0 * t->scale), pw = p->w / step, ph = p->h / step;
    int status = RIDA_OK, w = t->w, h = t->h;
    if (!m->turns) {
        page_paint(p, t->x * step, t->y * step, step, w, h, t->pixels, t->stride, t->cancel);
    } else {
        /* Paints the same rectangle on the page as stored, then turns it. */
        int rw = m->turns == 2 ? w : h, rh = m->turns == 2 ? h : w;
        double x = m->turns == 1 ? pw - (t->y + h) : m->turns == 2 ? pw - (t->x + w) : t->y;
        double y = m->turns == 1 ? t->x : m->turns == 2 ? ph - (t->y + h) : ph - (t->x + w);
        u32 *tmp = k_try_alloc((size_t)w * (size_t)h * 4);
        for (int pass = 0; tmp && pass < 2; pass++) { /* there with the paper, back with the page */
            for (int j = 0; j < h; j++)
                for (int i = 0; i < w; i++) {
                    int a = m->turns == 1 ? h - 1 - j : m->turns == 2 ? w - 1 - i : j;
                    int b = m->turns == 1 ? i : m->turns == 2 ? h - 1 - j : w - 1 - i;
                    u32 *tile = &t->pixels[(ptrdiff_t)j * t->stride + i], *q = &tmp[(size_t)b * (size_t)rw + (size_t)a];
                    if (pass) *tile = *q;
                    else *q = *tile;
                }
            if (!pass) page_paint(p, x * step, y * step, step, rw, rh, tmp, rw, t->cancel);
        }
        if (!tmp) status = RIDA_ERR_MEMORY;
        k_free(tmp);
    }
    cache_release(d->cache, p);
    return t->cancel && *t->cancel ? RIDA_ERR_CANCELLED : status;
}

static int djvu_text_of(RidaDoc *d, int page, RidaTextFn fn, void *user) {
    return valid(d, page) ? djvu_text(d, page, fn, user) : RIDA_ERR_FORMAT;
}

static int djvu_links_of(RidaDoc *d, int page, RidaLinkFn fn, void *user) {
    return valid(d, page) ? djvu_links(d, page, fn, user) : RIDA_ERR_FORMAT;
}

static const RidaFormat format = {
    RIDA_FORMAT_ABI, sizeof(RidaFormat), "djvu", "1.0.0", 0,
    djvu_open, djvu_close, djvu_page_count, djvu_page_info, djvu_prepare_page, djvu_render,
    djvu_outline, djvu_text_of, djvu_links_of, djvu_metadata, NULL,
};

const RidaFormat *rida_format_entry(uint32_t host_abi) { return host_abi == RIDA_FORMAT_ABI ? &format : NULL; }
