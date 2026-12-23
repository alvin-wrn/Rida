/* The functions the application calls. */
#include "interp.h"
#include "metadata.h"

struct RidaDoc { Doc d; }; /* only to have the ABI's type; the pointer is a Doc */

static Doc *doc(RidaDoc *d) { return (Doc *)d; }

static int open(const RidaHost *host, const wchar_t *path, const char *password, const RidaLayout *layout, RidaDoc **out) {
    (void)layout;
    Doc *d = NULL;
    *out = NULL;
    int st = doc_open(host, path, password, &d);
    if (!st) *out = (RidaDoc *)d;
    return st;
}

static void close(RidaDoc *d) { doc_close(doc(d)); }
static int page_count(RidaDoc *d) { return doc(d)->page_count; }

static int page_info(RidaDoc *rd, int page, RidaPageInfo *out) {
    Doc *d = doc(rd);
    if (page < 0 || page >= d->page_count) return RIDA_ERR_FORMAT;
    const Page *p = page_known(d, page);
    out->width = p ? p->w : d->def_w;
    out->height = p ? p->h : d->def_h;
    out->flags = p ? 0 : RIDA_PAGE_ESTIMATED;
    return RIDA_OK;
}

static int prepare_page(RidaDoc *rd, int page) { return page_get(doc(rd), page) ? RIDA_OK : RIDA_ERR_FORMAT; }

static int render(RidaDoc *rd, int page, const RidaTile *t) {
    Doc *d = doc(rd);
    const Page *p = page_get(d, page);
    if (!p) return RIDA_ERR_FORMAT;
    if (t->w < 1 || t->h < 1 || !(t->scale > 0)) return RIDA_OK;
    KCanvas c;
    Interp *in = k_alloc(sizeof(*in));
    CacheItem *item;
    k_canvas_init(&c, t->pixels, t->stride, t->x, t->y, t->w, t->h);
    interp_init(in, d, &c, k_mat_mul(p->to_css, k_mat(t->scale, 0, 0, t->scale, 0, 0)));
    in->cancel = t->cancel;
    const KBuf *code = page_content(d, p, &item);
    int group = page_needs_group(d, p);
    KCanvas layer;
    if (group) {
        layer = k_canvas_layer_begin(&c);
        in->canvas = &layer;
    }
    interp_save(in);
    if (code) interp_run(in, code->data, code->len, p->resources);
    interp_restore(in);
    cache_release(d, item);
    annots_draw(in, p);
    if (group) {
        in->canvas = &c;
        k_canvas_layer_end(&c, &layer, 1, K_BLEND_NORMAL);
    }
    int cancelled = t->cancel && *t->cancel;
    interp_done(in);
    k_canvas_done(&c);
    k_free(in);
    return cancelled ? RIDA_ERR_CANCELLED : RIDA_OK;
}

static int text(RidaDoc *rd, int page, RidaTextFn fn, void *user) {
    Doc *d = doc(rd);
    const Page *p = page_get(d, page);
    if (!p) return RIDA_ERR_FORMAT;
    Interp *in = k_alloc(sizeof(*in));
    CacheItem *item;
    interp_init(in, d, NULL, p->to_css);
    in->text = sink_new(fn, user, p->w, p->h);
    const KBuf *code = page_content(d, p, &item);
    if (code) interp_run(in, code->data, code->len, p->resources);
    cache_release(d, item);
    sink_free(in->text);
    interp_done(in);
    k_free(in);
    return RIDA_OK;
}

static int links(RidaDoc *rd, int page, RidaLinkFn fn, void *user) {
    const Page *p = page_get(doc(rd), page);
    return p ? links_walk(doc(rd), p, fn, user) : RIDA_ERR_FORMAT;
}

static int outline(RidaDoc *d, RidaOutlineFn fn, void *user) { return outline_walk(doc(d), fn, user); }

static int metadata(RidaDoc *d, const char *key, char *buf, int size) { return metadata_get(doc(d), key, buf, size); }

static const RidaFormat format = {RIDA_FORMAT_ABI, sizeof(RidaFormat), "pdf", "1.0.0", 0,      open,  close, page_count,
                                  page_info,       prepare_page,       render, outline, text,   links, metadata, NULL};

const RidaFormat *rida_format_entry(uint32_t host_abi) { return host_abi == RIDA_FORMAT_ABI ? &format : NULL; }
