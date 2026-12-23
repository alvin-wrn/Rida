/* From the parts of the file to numbered pages. */
#include "docx.h"

#define PAGE_MARK "\xEF\xA3\xB0"
#define TOTAL_MARK "\xEF\xA3\xB1"
#define IMAGE_BUDGET ((size_t)128 << 20)

static const char base_css[] =
    "body{margin:0;white-space:pre-wrap;overflow-wrap:break-word;font-variant-ligatures:none}"
    "h1,h2,h3,h4,h5,h6{margin:0}a{color:inherit;text-decoration:none}.t{display:-rida-tab}"
    "table{border-collapse:collapse;border-spacing:0;text-indent:0}td{vertical-align:top;padding:0}"
    ".fn{position:-rida-footnote;text-indent:0;text-align:start}img{max-width:none}\n";

/* ---- parts ---------------------------------------------------------------------- */

static void read_settings(RidaDoc *d) {
    const Node *s = kid(d->settings.root, "settings"), *c = kid(s, "compat");
    d->tab_stop = K_MAX(num(kid_val(s, "defaultTabStop"), 720), 60);
    d->even_odd = kid(s, "evenAndOddHeaders") && is_on(kid_val(s, "evenAndOddHeaders"));
    d->sum_spacing = kid(c, "doNotUseHTMLParagraphAutoSpacing") && is_on(kid_val(c, "doNotUseHTMLParagraphAutoSpacing"));
    d->compat = 12;
    for (const Node *n = c ? c->first : NULL; n; n = n->next)
        if (is(n, "compatSetting") && attr(n, "name") && !strcmp(attr(n, "name"), "compatibilityMode")) d->compat = (int)num(attr(n, "val"), 12);
}

/* Fonts inside the file become @font-face rules. */
static void read_fonts(RidaDoc *d) {
    static const char *const kinds[][2] = {{"embedRegular", ""}, {"embedBold", "font-weight:700;"}, {"embedItalic", "font-style:italic;"},
                                           {"embedBoldItalic", "font-weight:700;font-style:italic;"}};
    const Node *root = kid(d->fonts.root, "fonts");
    for (const Node *f = root ? root->first : NULL; f; f = f->next)
        for (int i = 0; is(f, "font") && i < 4; i++) {
            const Node *e = kid(f, kinds[i][0]);
            const Rel *r = part_rel(&d->fonts, attr(e, "r:id"));
            const char *name = attr(f, "name"), *key = attr(e, "fontKey");
            if (!r || !name || !key || strchr(name, '\'') || strchr(name, '<') || d->nfont_keys == K_COUNT(d->font_keys)) continue;
            u8 *k = d->font_keys[d->nfont_keys].key;
            int n = 0;
            memset(k, 0, 16);
            for (; *key && n < 32; key++) {
                int c = *key | 32, v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                if (v < 0 || *key == '{' || *key == '-') continue;
                k[n / 2] |= (u8)(v << (n & 1 ? 0 : 4));
                n++;
            }
            d->font_keys[d->nfont_keys++].path = k_arena_strdup(&d->arena, r->target);
            k_buf_fmt(&d->css, "@font-face{font-family:'%s';%ssrc:url(\"", name, kinds[i][1]);
            write_url(&d->css, r->target);
            k_buf_str(&d->css, "\")}\n");
        }
}

/* ---- sections ----------------------------------------------------------------------- */

typedef struct Section { const Node *pr, *from, *to; } Section;

static float margin(const Node *m, const char *name, float fallback) { return K_CLAMP(PX(num(attr(m, name), fallback)), -4000, 4000); }

static void geometry(Flow *f, const Node *s) {
    const Node *size = kid(s, "pgSz"), *m = kid(s, "pgMar"), *c = kid(s, "cols"), *n = kid(s, "pgNumType");
    f->sect = s;
    f->w = K_CLAMP(PX(num(attr(size, "w"), 12240)), 60, 4000);
    f->h = K_CLAMP(PX(num(attr(size, "h"), 15840)), 60, 4000);
    f->left = K_MAX(margin(m, "left", 1440) + margin(m, "gutter", 0), 0);
    f->right = K_MAX(margin(m, "right", 1440), 0);
    if (f->left + f->right > f->w - 40) f->left = f->right = K_MAX(f->w - 40, 0) / 4;
    f->top = margin(m, "top", 1440);
    f->bottom = margin(m, "bottom", 1440);
    f->head = K_MAX(margin(m, "header", 720), 0);
    f->foot = K_MAX(margin(m, "footer", 720), 0);
    f->cols = (int)K_CLAMP(num(attr(c, "num"), 1), 1, 20);
    f->gap = K_CLAMP(PX(num(attr(c, "space"), 720)), 0, 400);
    f->title_page = kid(s, "titlePg") && is_on(kid_val(s, "titlePg"));
    f->restart = (int)num(attr(n, "start"), -1);
    f->format = number_format(attr(n, "fmt"));
}

static float column_width(const Flow *f) {
    return K_MAX((f->w - f->left - f->right - (float)(f->cols - 1) * f->gap) / (float)f->cols, 20);
}

static int same_paper(const Node *a, const Node *b) {
    Flow x, y;
    memset(&x, 0, sizeof(x));
    memset(&y, 0, sizeof(y));
    geometry(&x, a);
    geometry(&y, b);
    return x.w == y.w && x.h == y.h && x.left == y.left && x.right == y.right;
}

static void write_furniture(RidaDoc *d, Flow *f) {
    for (const Node *r = f->sect ? f->sect->first : NULL; r; r = r->next) {
        int foot = is(r, "footerReference");
        if (!foot && !is(r, "headerReference")) continue;
        const char *type = attr(r, "type");
        int kind = type && !strcmp(type, "first") ? HF_FIRST : type && !strcmp(type, "even") ? HF_EVEN : HF_DEFAULT;
        const Rel *rel = part_rel(&d->doc, attr(r, "r:id"));
        Part part;
        if (!rel || !part_load(d, &part, rel->target)) continue;
        KBuf out = {0};
        Ctx *c = k_alloc(sizeof(*c));
        ctx_init(c, d, &part, &out, f, f->w - f->left - f->right);
        c->furniture = 1 + foot;
        write_blocks(c, part.root->first, part.root->first->first, NULL);
        ctx_free(c);
        k_free(c);
        part_free(&part);
        Furniture *hf = k_arena_alloc(&d->work, sizeof(*hf));
        hf->varies = strstr(k_buf_cstr(&out), PAGE_MARK) || strstr(k_buf_cstr(&out), TOTAL_MARK);
        hf->html = k_buf_cstr(&out); /* the buffer's memory, owned from now on */
        f->hf[foot][kind] = hf;
    }
}

static void translate(RidaDoc *d) {
    const Node *body;
    Section *v = NULL;
    int n = 0, cap = 0;
    if (!part_load(d, &d->doc, d->main)) return;
    part_related(d, &d->doc, "/styles", &d->styles_part);
    part_related(d, &d->doc, "/numbering", &d->numbering);
    part_related(d, &d->doc, "/footnotes", &d->footnotes);
    part_related(d, &d->doc, "/endnotes", &d->endnotes);
    part_related(d, &d->doc, "/settings", &d->settings);
    part_related(d, &d->doc, "/theme", &d->theme);
    part_related(d, &d->doc, "/fontTable", &d->fonts);
    read_settings(d);
    styles_read(d);
    numbering_read(d);
    read_fonts(d);
    body = at(d->doc.root, "document/body");
    if (!body) return;

    const Node *from = body->first;
    for (const Node *k = body->first; k; k = k->next) {
        const Node *pr = at(k, "pPr/sectPr");
        if (!pr) continue;
        Section s = {pr, from, k->next};
        K_PUSH(v, n, cap, s);
        from = k->next;
    }
    Section last = {kid(body, "sectPr"), from, NULL};
    if (from || !n) K_PUSH(v, n, cap, last);

    for (int i = 0; i < n;) {
        Flow f;
        int end = i + 1;
        memset(&f, 0, sizeof(f));
        geometry(&f, v[i].pr);
        if (d->nflows) memcpy(f.hf, d->flows[d->nflows - 1].hf, sizeof(f.hf)); /* headers go on unless replaced */
        const char *type = kid_val(v[i].pr, "type");
        f.parity = type && !strcmp(type, "oddPage") ? 1 : type && !strcmp(type, "evenPage") ? 2 : 0;
        /* sections that begin in the middle of a page belong to the same strip */
        for (; end < n; end++) {
            const char *t = kid_val(v[end].pr, "type");
            if (!t || strcmp(t, "continuous") || !same_paper(v[i].pr, v[end].pr)) break;
        }
        int shared = end - i > 1;
        if (shared) f.cols = 1;
        write_furniture(d, &f);
        Ctx *c = k_alloc(sizeof(*c));
        ctx_init(c, d, &d->doc, &f.html, &f, column_width(&f));
        for (; i < end; i++) {
            Flow g;
            geometry(&g, v[i].pr);
            int split = shared && g.cols > 1;
            if (split) k_buf_fmt(&f.html, "<div style=\"column-count:%d;column-gap:%.2fpx\">", g.cols, g.gap);
            c->width = split ? column_width(&g) : column_width(&f);
            write_blocks(c, body, v[i].from, v[i].to);
            if (split) k_buf_str(&f.html, "</div>");
        }
        if (i == n && d->enote_html.len) {
            k_buf_str(&f.html, "<div style=\"width:192px;border-top:1px solid #000;margin:12px 0 6px\"></div>");
            k_buf_append(&f.html, d->enote_html.data, d->enote_html.len);
        }
        ctx_free(c);
        k_free(c);
        K_PUSH(d->flows, d->nflows, d->cflows, f);
    }
    k_free(v);
}

/* ---- layout --------------------------------------------------------------------------------- */

static WebDoc *open_html(RidaDoc *d, const char *html, float w, float page_h) {
    KBuf b = {0};
    WebView v;
    memset(&v, 0, sizeof(v));
    v.width = w;
    v.height = page_h > 0 ? page_h : 1000;
    v.page_height = page_h;
    v.font_scale = 1;
    v.fg = 0xFF000000;
    v.bg = 0xFFFFFFFF;
    v.link = 0xFF0563C1;
    v.font_family = d->font_family;
    v.line_height = d->prefs.line_height;
    v.align = d->prefs.align;
    v.letter_spacing = d->prefs.letter_spacing;
    v.word_spacing = d->prefs.word_spacing;
    k_buf_str(&b, "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>");
    k_buf_str(&b, base_css);
    if (d->css.len) k_buf_append(&b, d->css.data, d->css.len);
    k_buf_str(&b, "</style></head><body>");
    k_buf_str(&b, html);
    k_buf_str(&b, "</body></html>");
    WebDoc *doc = web_doc_open(d->env, "x", b.data, b.len, &v);
    k_buf_free(&b);
    return doc;
}

static char *fill_marks(const char *html, const char *page, const char *total) {
    KBuf b = {0};
    for (const char *s = html; *s;) {
        const char *a = strstr(s, "\xEF\xA3");
        if (!a) {
            k_buf_str(&b, s);
            break;
        }
        k_buf_append(&b, s, (size_t)(a - s));
        if (!strncmp(a, PAGE_MARK, 3)) k_buf_str(&b, page);
        else if (!strncmp(a, TOTAL_MARK, 3)) k_buf_str(&b, total);
        else k_buf_append(&b, a, 3);
        s = a + 3;
    }
    return k_buf_cstr(&b);
}

static WebDoc *open_furniture(RidaDoc *d, const Furniture *hf, const Flow *f, const char *page) {
    char total[16];
    snprintf(total, sizeof(total), "%d", d->pages);
    char *html = fill_marks(hf->html, page, total);
    WebDoc *doc = open_html(d, html, f->w - f->left - f->right, 0);
    k_free(html);
    return doc;
}

/* Tall headers push the text down. */
static float room_for(RidaDoc *d, Flow *f, int which) {
    float edge = which ? f->foot : f->head, need = 0, own = which ? f->bottom : f->top;
    for (int k = 0; k < 3; k++) {
        Furniture *hf = f->hf[which][k];
        if (!hf || (k == HF_FIRST && !f->title_page) || (k == HF_EVEN && !d->even_odd)) continue;
        if (hf->height <= 0) {
            float w;
            WebDoc *doc = open_furniture(d, hf, f, "1");
            web_doc_size(doc, &w, &hf->height);
            if (hf->varies) web_doc_free(doc);
            else hf->doc = doc;
        }
        need = K_MAX(need, edge + hf->height);
    }
    if (own < 0) return -own; /* a negative margin is fixed: the header may overlap */
    return K_MAX(own, need);
}

typedef struct Found { RidaDoc *d; Flow *f; } Found;

static void found(void *user, const char *id, float y) {
    const Found *u = user;
    Flow *f = u->f;
    RidaDoc *d = u->d;
    int slice = (int)((y + 0.05f) / f->text_h), page = f->first + slice / f->cols;
    float on = f->top + y - (float)slice * f->text_h;
    if (!strncmp(id, "rida-h", 6)) {
        int i = (int)k_strtod(id + 6, NULL);
        if (i >= 0 && i < d->nheads) d->heads[i].page = page, d->heads[i].y = on;
    }
    if (!strncmp(id, "rida-", 5)) {
        for (int i = 0; i < f->noverlays; i++)
            if (f->overlays[i].anchor && !strcmp(f->overlays[i].anchor, id)) f->overlays[i].page = page;
        return;
    }
    Mark m = {id, page, on}; /* the name belongs to the document, which stays */
    K_PUSH(d->marks, d->nmarks, d->cmarks, m);
}

static void lay_out(RidaDoc *d) {
    int page = 0, number = 1;
    for (int i = 0; i < d->nflows; i++) {
        Flow *f = &d->flows[i];
        f->top = room_for(d, f, 0);
        f->bottom = room_for(d, f, 1);
        if (f->top + f->bottom > f->h - 40) f->bottom = K_MAX(f->h - 40 - f->top, 0);
        f->text_h = K_MAX(f->h - f->top - f->bottom, 40);
        f->doc = open_html(d, k_buf_cstr(&f->html), column_width(f), f->text_h);
        k_buf_free(&f->html);
        f->pages = K_MAX((web_doc_page_count(f->doc) + f->cols - 1) / f->cols, 1);
        if (f->restart >= 0) number = f->restart;
        if (i && f->parity && (number & 1) != (f->parity & 1)) page++, number++; /* an empty page in between */
        f->first = page;
        f->number = number;
        Found u = {d, f};
        for (int k = 0; k < f->noverlays; k++) f->overlays[k].page = f->first;
        web_doc_anchors(f->doc, found, &u);
        for (int k = 0; k < f->noverlays; k++)
            if (f->overlays[k].html) f->overlays[k].doc = open_html(d, f->overlays[k].html, K_MAX(f->overlays[k].w, 1) + 2, 0);
        page += f->pages;
        number += f->pages;
    }
    d->pages = K_MAX(page, 1);
}

static void free_parts(RidaDoc *d) {
    Part *all[] = {&d->doc, &d->styles_part, &d->numbering, &d->footnotes, &d->endnotes, &d->settings, &d->theme, &d->fonts};
    for (int i = 0; i < K_COUNT(all); i++) part_free(all[i]);
    k_free(d->styles);
    k_free(d->abstracts);
    k_free(d->nums);
    k_free(d->classes);
    k_buf_free(&d->enote_html);
    d->styles = NULL;
    d->abstracts = NULL;
    d->nums = NULL;
    d->classes = NULL;
    d->nstyles = d->cstyles = d->nabstracts = d->cabstracts = d->nnums = d->cnums = d->nclasses = d->cclasses = 0;
    d->def_rpr = d->def_ppr = NULL;
}

void docx_ensure(RidaDoc *d) {
    if (InterlockedCompareExchange(&d->ready, 0, 0)) return;
    AcquireSRWLockExclusive(&d->lock);
    if (!d->ready) {
        WebLoader l = {d, docx_load};
        if (!d->env) d->env = web_env_new(&l, IMAGE_BUDGET);
        translate(d);
        lay_out(d);
        free_parts(d);
        InterlockedExchange(&d->ready, 1);
    }
    ReleaseSRWLockExclusive(&d->lock);
}

void docx_forget(RidaDoc *d) {
    for (int i = 0; i < K_COUNT(d->side); i++) web_doc_free(d->side[i].doc);
    memset(d->side, 0, sizeof(d->side));
    for (int i = 0; i < d->nflows; i++) {
        Flow *f = &d->flows[i];
        for (int w = 0; w < 2; w++)
            for (int k = 0; k < 3; k++) {
                Furniture *hf = f->hf[w][k];
                if (!hf || (i && d->flows[i - 1].hf[w][k] == hf)) continue; /* inherited: the last one frees it */
                int shared = 0;
                for (int j = i + 1; j < d->nflows; j++) shared |= d->flows[j].hf[w][k] == hf;
                (void)shared;
                web_doc_free(hf->doc);
                k_free(hf->html);
                hf->doc = NULL;
                hf->html = NULL;
            }
    }
    for (int i = 0; i < d->nflows; i++) {
        Flow *f = &d->flows[i];
        for (int k = 0; k < f->noverlays; k++) {
            web_doc_free(f->overlays[k].doc);
            k_free(f->overlays[k].html);
        }
        k_free(f->overlays);
        k_buf_free(&f->html);
        web_doc_free(f->doc);
    }
    k_free(d->flows);
    k_free(d->heads);
    k_free(d->marks);
    k_buf_free(&d->css);
    d->flows = NULL;
    d->heads = NULL;
    d->marks = NULL;
    d->nflows = d->cflows = d->nheads = d->cheads = d->nmarks = d->cmarks = 0;
    d->notes = d->enotes = d->ids = d->nfont_keys = d->pages = 0;
    k_arena_free(&d->work);
    memset(&d->work, 0, sizeof(d->work));
    d->ready = 0;
}

/* ---- pages -------------------------------------------------------------------------------------------- */

const Flow *docx_flow(const RidaDoc *d, int page) {
    for (int i = 0; i < d->nflows; i++)
        if (page >= d->flows[i].first && page < d->flows[i].first + d->flows[i].pages) return &d->flows[i];
    return NULL; /* the empty page before a section that starts on the right */
}

WebDoc *docx_side(RidaDoc *d, int page, int which, float *y, int *slot) {
    const Flow *f = docx_flow(d, page);
    *slot = -1;
    if (!f) return NULL;
    int number = f->number + page - f->first;
    int kind = f->title_page && page == f->first ? HF_FIRST : d->even_odd && !(number & 1) ? HF_EVEN : HF_DEFAULT;
    const Furniture *hf = f->hf[which][kind];
    if (!hf || !hf->html) return NULL;
    *y = which ? f->h - f->foot - hf->height : f->head;
    if (hf->doc) return hf->doc;

    AcquireSRWLockExclusive(&d->side_lock);
    for (int i = 0; i < K_COUNT(d->side); i++) {
        Side *s = &d->side[i];
        if (!s->doc || s->page != page || s->which != which) continue;
        s->refs++;
        s->used = ++d->clock;
        *slot = i;
        ReleaseSRWLockExclusive(&d->side_lock);
        return s->doc;
    }
    ReleaseSRWLockExclusive(&d->side_lock);

    KBuf label = {0};
    number_text(&label, number, f->format);
    WebDoc *doc = open_furniture(d, hf, f, k_buf_cstr(&label)), *old = NULL;
    k_buf_free(&label);
    AcquireSRWLockExclusive(&d->side_lock);
    int best = -1;
    for (int i = 0; i < K_COUNT(d->side); i++)
        if (!d->side[i].refs && (best < 0 || d->side[i].used < d->side[best].used)) best = i;
    if (best >= 0) {
        old = d->side[best].doc;
        d->side[best] = (Side){0, which, kind, page, doc, 1, ++d->clock};
    }
    ReleaseSRWLockExclusive(&d->side_lock);
    web_doc_free(old);
    *slot = best >= 0 ? best : -2; /* every place is taken: the caller frees it */
    return doc;
}

void docx_side_release(RidaDoc *d, int slot, WebDoc *doc) {
    if (slot == -2) web_doc_free(doc);
    if (slot < 0) return;
    AcquireSRWLockExclusive(&d->side_lock);
    d->side[slot].refs--;
    ReleaseSRWLockExclusive(&d->side_lock);
}
