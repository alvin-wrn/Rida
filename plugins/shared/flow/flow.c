/*
 * One file, one page as long as it needs. The text is read and converted once;
 * the layout is made again each time the reader changes something.
 */
#include "flow/flow.h"
#include "kit/draw.h"
#include "kit/font.h"
#include "web/dom/dom.h"
#include "web/web.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define IMAGE_BUDGET ((size_t)96 << 20)
#define MAX_SOURCE ((u64)64 << 20)
#define COLUMN_EM 44
#define HASH 1 /* stands for a '#' in the name of a folder: in an address it means something else */

typedef struct Head { const char *title, *id; int level; } Head;

struct RidaDoc {
    wchar_t *path;
    char *url;          /* the path without its root, with '/' */
    wchar_t *root;      /* "D:\" or "\\server\share\": nothing outside it is ever read */
    int size;
    WebEnv *env;

    INIT_ONCE once;     /* what follows comes from the file */
    KArena arena;
    KBuf html;
    Head *heads;
    int nheads, cheads;
    int designed;       /* brings style sheets */
    const char *title, *author, *date, *language, *description;

    RidaLayout layout;
    char *font_family;
    SRWLOCK lock;       /* held while it is laid out; set_layout runs alone */
    WebDoc *doc;
    float height;
    volatile LONG ready;
};

/* ---- files around the document ---------------------------------------------------- */

static int split_path(RidaDoc *d, const wchar_t *path) {
    wchar_t full[2048];
    DWORD n = GetFullPathNameW(path, K_COUNT(full), full, NULL);
    if (!n || n >= K_COUNT(full)) return 0;
    const wchar_t *p = full;
    if (!wcsncmp(p, L"\\\\?\\", 4) && p[4] && p[5] == ':') p += 4;
    size_t root;
    if (p[0] && p[1] == ':' && p[2] == '\\') {
        root = 3;
    } else if (p[0] == '\\' && p[1] == '\\') {
        const wchar_t *s = wcschr(p + 2, '\\');
        s = s ? wcschr(s + 1, '\\') : NULL;
        if (!s) return 0;
        root = (size_t)(s + 1 - p);
    } else {
        return 0;
    }
    d->root = k_alloc((root + 1) * sizeof(wchar_t));
    memcpy(d->root, p, root * sizeof(wchar_t));
    d->url = k_wide_to_utf8(p + root);
    for (char *s = d->url; *s; s++) *s = *s == '\\' ? '/' : *s == '#' ? HASH : *s;
    return 1;
}

/* `url` as web_url_resolve gives it: without "..", never absolute. */
static wchar_t *file_of(const RidaDoc *d, const char *url) {
    size_t n = strcspn(url, "#");
    if (!n || *url == '/' || memchr(url, ':', n) || memchr(url, '\\', n)) return NULL;
    char *s = k_strndup(url, n);
    for (char *c = s; *c; c++) *c = *c == '/' ? '\\' : *c == HASH ? '#' : *c;
    wchar_t *w = k_utf8_to_wide(s), *full = k_alloc((wcslen(d->root) + wcslen(w) + 1) * sizeof(wchar_t));
    wcscat(wcscpy(full, d->root), w);
    k_free(s);
    k_free(w);
    return full;
}

static u8 *load(void *ctx, const char *url, size_t *size) {
    wchar_t *path = file_of(ctx, url);
    if (!path) return NULL;
    WIN32_FILE_ATTRIBUTE_DATA a;
    u8 *r = NULL;
    if (GetFileAttributesExW(path, GetFileExInfoStandard, &a) && !(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !a.nFileSizeHigh && a.nFileSizeLow <= MAX_SOURCE)
        r = k_file_load(path, size);
    k_free(path);
    return r;
}

static u8 *load_near(void *ctx, const char *ref, size_t *size) {
    const RidaDoc *d = ctx;
    if (web_url_external(ref)) return NULL;
    char *url = web_url_resolve(d->url, ref);
    u8 *r = load(ctx, url, size);
    k_free(url);
    return r;
}

/* ---- the text --------------------------------------------------------------------- */

static int is_utf8(const u8 *s, size_t n) {
    for (size_t i = 0; i < n;) {
        int more = s[i] < 0x80 ? 0 : s[i] >= 0xC2 && s[i] < 0xE0 ? 1 : (s[i] & 0xF0) == 0xE0 ? 2 : s[i] >= 0xF0 && s[i] < 0xF5 ? 3 : -1;
        if (more < 0 || i + (size_t)more >= n + (more == 0)) return 0;
        for (int k = 1; k <= more; k++)
            if ((s[i + (size_t)k] & 0xC0) != 0x80) return 0;
        i += (size_t)more + 1;
    }
    return 1;
}

/* What it declares, UTF-8 if it can be, and otherwise what Windows wrote for years. */
static char *decode(const u8 *data, size_t n, int html, size_t *out) {
    int wide = n >= 2 && ((data[0] == 0xFF && data[1] == 0xFE) || (data[0] == 0xFE && data[1] == 0xFF));
    char *r = html || wide ? web_to_utf8(data, n, out) : NULL;
    if (r) return r;
    if (n >= 3 && !memcmp(data, "\xEF\xBB\xBF", 3)) data += 3, n -= 3;
    if (!is_utf8(data, n) && n < 0x3FFFFFFF) {
        int w = MultiByteToWideChar(1252, 0, (const char *)data, (int)n, NULL, 0);
        wchar_t *t = w > 0 ? k_try_alloc(((size_t)w + 1) * sizeof(wchar_t)) : NULL;
        if (t) {
            MultiByteToWideChar(1252, 0, (const char *)data, (int)n, t, w);
            r = k_utf16_to_utf8((const u8 *)t, (size_t)w * 2, 0);
            k_free(t);
            *out = strlen(r);
            return r;
        }
    }
    *out = n;
    return k_strndup((const char *)data, n);
}

static void collect(KBuf *b, const WebNode *n) {
    for (const WebNode *x = n->first; x; x = web_next_node(x, n)) {
        const char *tex;
        while (x && x->name && (tex = web_math_source(x)) != NULL) k_buf_str(b, tex), x = web_skip_node(x, n);
        if (!x) break;
        for (u32 i = 0; !x->name && i < x->text_len; i++) {
            int space = strchr(" \t\r\n", x->text[i]) != NULL;
            if (!space) k_buf_byte(b, (u8)x->text[i]);
            else if (b->len && b->data[b->len - 1] != ' ') k_buf_byte(b, ' ');
        }
        if (b->len > 2000) break;
    }
    while (b->len && b->data[b->len - 1] == ' ') b->len--;
}

static const char *words(RidaDoc *d, const WebNode *n) {
    KBuf b = {0};
    collect(&b, n);
    const char *s = b.len ? k_arena_strdup(&d->arena, k_buf_cstr(&b)) : NULL;
    k_buf_free(&b);
    return s;
}

static void look(RidaDoc *d) {
    KArena a = {0};
    const char *first = NULL;
    WebNode *root = web_parse_html(&a, (const char *)d->html.data, d->html.len);
    for (WebNode *n = root; n; n = web_next_node(n, root)) {
        if (!n->name) continue;
        const char *s = n->name;
        if (s[0] == 'h' && s[1] >= '1' && s[1] <= '6' && !s[2]) {
            const char *id = web_attr(n, "id"), *t = id ? words(d, n) : NULL;
            if (!t) continue;
            Head h = {t, k_arena_strdup(&d->arena, id), s[1] - '1'};
            K_PUSH(d->heads, d->nheads, d->cheads, h);
            if (!first && s[1] == '1') first = t;
        } else if (!strcmp(s, "title") && !d->title && n->parent && n->parent->name && !strcmp(n->parent->name, "head")) {
            d->title = words(d, n);
        } else if (!strcmp(s, "html") && !d->language) {
            const char *l = web_attr(n, "lang");
            if (l && *l) d->language = k_arena_strdup(&d->arena, l);
        } else if (!strcmp(s, "style") || (!strcmp(s, "link") && web_attr(n, "rel") && !k_stricmp(web_attr(n, "rel"), "stylesheet"))) {
            d->designed = 1;
        } else if (!strcmp(s, "meta") && web_attr(n, "name") && web_attr(n, "content")) {
            const struct { const char *name, **to; } all[] = {{"author", &d->author}, {"description", &d->description}, {"date", &d->date}};
            for (int i = 0; i < K_COUNT(all); i++)
                if (!*all[i].to && !k_stricmp(web_attr(n, "name"), all[i].name) && *web_attr(n, "content")) *all[i].to = k_arena_strdup(&d->arena, web_attr(n, "content"));
        }
    }
    if (!d->title) d->title = first;
    /* a document that starts at <h2> should not hang from nothing */
    int top = 5;
    for (int i = 0; i < d->nheads; i++) top = K_MIN(top, d->heads[i].level);
    for (int i = 0; i < d->nheads; i++) d->heads[i].level -= top;
    k_arena_free(&a);
}

static BOOL CALLBACK read_source(PINIT_ONCE once, PVOID arg, PVOID *out) {
    RidaDoc *d = arg;
    size_t n = 0, m = 0;
    (void)once, (void)out;
    u8 *data = k_file_load(d->path, &n);
    char *text = decode(data ? data : (const u8 *)"", n, !flow_kind.convert, &m);
    k_free(data);
    KBuf made = {0};
    if (flow_kind.convert) {
        FlowInput in = {text, m, &d->arena, NULL, NULL, NULL, NULL, d, load_near};
        flow_kind.convert(&in, &made);
        d->title = in.title, d->author = in.author, d->date = in.date, d->language = in.language;
    }
    k_buf_str(&d->html, "\xEF\xBB\xBF"); /* whatever it declared, it is UTF-8 now */
    if (flow_kind.convert) flow_number_headings(k_buf_cstr(&made), made.len, &d->html);
    else flow_number_headings(text, m, &d->html);
    k_buf_free(&made);
    k_free(text);
    look(d);
    return TRUE;
}

static void source(RidaDoc *d) { InitOnceExecuteOnce(&d->once, read_source, d, NULL); }

/* ---- layout ----------------------------------------------------------------------- */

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
    char *family = v.font_family && *v.font_family ? k_strdup(v.font_family) : NULL;
    k_free(d->font_family);
    d->font_family = family;
    if (v.font_folder && *v.font_folder) k_sysfont_add_folder(v.font_folder);
    v.font_family = NULL; /* the caller's memory */
    v.font_folder = NULL;
    d->layout = v;
}

static float side(const RidaLayout *l) { return l->margin > 0 ? K_MIN(l->margin, l->width * 0.4f) : K_CLAMP(l->width * 0.06f, 14, 40); }

static WebDoc *laid_out(RidaDoc *d) {
    source(d);
    AcquireSRWLockExclusive(&d->lock);
    if (!d->doc) {
        const RidaLayout *l = &d->layout;
        WebView v;
        float w;
        memset(&v, 0, sizeof(v));
        v.width = l->width;
        v.height = l->height;
        v.font_scale = l->font_scale;
        v.dark = l->dark;
        v.fg = l->fg;
        v.bg = l->bg;
        v.link = l->link;
        v.margin_x = side(l);
        v.margin_y = 32;
        v.column_em = l->margin > 0 || (d->designed && !flow_kind.plain) ? 0 : COLUMN_EM;
        v.user_css = flow_kind.css;
        v.font_family = d->font_family;
        v.line_height = l->line_height;
        v.align = l->align;
        v.letter_spacing = l->letter_spacing;
        v.word_spacing = l->word_spacing;
        d->doc = web_doc_open(d->env, d->url, d->html.data, d->html.len, &v);
        web_doc_size(d->doc, &w, &d->height);
        d->height = K_MAX(d->height, 1);
        InterlockedExchange(&d->ready, 1);
    }
    ReleaseSRWLockExclusive(&d->lock);
    return d->doc; /* stays until set_layout or close, which run alone */
}

/* ---- what the application calls ----------------------------------------------------- */

void flow_close(RidaDoc *d) {
    if (!d) return;
    web_doc_free(d->doc);
    web_env_free(d->env);
    k_buf_free(&d->html);
    k_free(d->heads);
    k_free(d->font_family);
    k_free(d->path);
    k_free(d->root);
    k_free(d->url);
    k_arena_free(&d->arena);
    k_free(d);
}

int flow_open(const RidaHost *host, const wchar_t *path, const char *password, const RidaLayout *layout, RidaDoc **out) {
    (void)host, (void)password;
    *out = NULL;
    KFile *f = k_file_open(path);
    if (!f) return RIDA_ERR_IO;
    u64 size = k_file_size(f);
    k_file_close(f);
    if (size > MAX_SOURCE) return RIDA_ERR_UNSUPPORTED;
    RidaDoc *d = k_alloc(sizeof(*d));
    InitializeSRWLock(&d->lock);
    InitOnceInitialize(&d->once);
    d->size = (int)size;
    if (!split_path(d, path)) {
        flow_close(d);
        return RIDA_ERR_IO;
    }
    d->path = k_alloc((wcslen(path) + 1) * sizeof(wchar_t));
    wcscpy(d->path, path);
    copy_layout(d, layout);
    WebLoader l = {d, load};
    k_font_use_woff2();
    d->env = web_env_new(&l, IMAGE_BUDGET);
    *out = d;
    return RIDA_OK;
}

int flow_page_count(RidaDoc *d) { return (void)d, 1; }

int flow_page_info(RidaDoc *d, int page, RidaPageInfo *out) {
    if (page) return RIDA_ERR_FORMAT;
    const RidaLayout *l = &d->layout;
    int ready = InterlockedCompareExchange(&d->ready, 0, 0);
    out->width = l->width;
    out->flags = ready ? 0 : RIDA_PAGE_ESTIMATED;
    if (ready) {
        out->height = d->height;
    } else { /* from the size of the file: about the right number of screens is enough */
        float em = 16 * l->font_scale, column = K_CLAMP(l->width - 2 * side(l), 60, COLUMN_EM * em);
        float h = (float)d->size * 0.8f / K_MAX(column / (em * 0.46f), 5) * em * 1.7f;
        out->height = K_CLAMP(h, K_MAX(l->height, 200), 4e6f);
    }
    return RIDA_OK;
}

int flow_prepare(RidaDoc *d, int page) {
    if (page) return RIDA_ERR_FORMAT;
    laid_out(d);
    return RIDA_OK;
}

int flow_render(RidaDoc *d, int page, const RidaTile *t) {
    if (page) return RIDA_ERR_FORMAT;
    if (t->cancel && *t->cancel) return RIDA_ERR_CANCELLED;
    WebDoc *doc = laid_out(d);
    KCanvas c;
    k_canvas_init(&c, (u32 *)t->pixels, t->stride, t->x, t->y, t->w, t->h);
    web_doc_paint(doc, &c, k_mat(t->scale, 0, 0, t->scale, 0, 0), t->cancel);
    k_canvas_done(&c);
    return t->cancel && *t->cancel ? RIDA_ERR_CANCELLED : RIDA_OK;
}

int flow_outline(RidaDoc *d, RidaOutlineFn fn, void *user) {
    WebDoc *doc = laid_out(d);
    for (int i = 0; i < d->nheads; i++) {
        RidaOutlineItem it = {d->heads[i].title, d->heads[i].level, 0, 0};
        web_doc_anchor(doc, d->heads[i].id, &it.y);
        if (!fn(user, &it)) break;
    }
    return RIDA_OK;
}

typedef struct Relay {
    RidaDoc *d;
    RidaTextFn text;
    RidaLinkFn link;
    void *user;
} Relay;

static int relay_text(void *user, const char *s, float x, float y, float w, float h, int end) {
    const Relay *r = user;
    RidaTextRun run = {s, x, y, w, h, end};
    return r->text(r->user, &run);
}

/* Another file beside this one, as an address; only on drives with a letter. */
static char *file_uri(const RidaDoc *d, const char *href) {
    if (d->root[1] != ':') return NULL;
    size_t n = strcspn(href, "#");
    if (memchr(href, ':', n)) return NULL;
    KBuf b = {0};
    k_buf_fmt(&b, "file:///%c:/", (char)d->root[0]);
    for (size_t i = 0; i < n; i++) {
        u8 c = (u8)href[i];
        if (c == HASH) k_buf_str(&b, "%23");
        else if (c <= ' ' || c == '%' || c == '?') k_buf_fmt(&b, "%%%02X", c);
        else k_buf_byte(&b, c);
    }
    return k_buf_cstr(&b);
}

static int relay_link(void *user, const char *href, float x, float y, float w, float h) {
    const Relay *r = user;
    RidaDoc *d = r->d;
    RidaLink l = {x, y, w, h, -1, 0, NULL};
    char *file = NULL;
    size_t n = strcspn(href, "#");
    if (web_url_external(href)) {
        l.uri = href;
    } else if (n == strlen(d->url) && !strncmp(href, d->url, n)) {
        if (href[n] && href[n + 1] && !web_doc_anchor(d->doc, href + n + 1, &l.target_y)) return 1;
        l.page = 0;
    } else if (!(l.uri = file = file_uri(d, href))) {
        return 1;
    }
    int more = r->link(r->user, &l);
    k_free(file);
    return more;
}

int flow_text(RidaDoc *d, int page, RidaTextFn fn, void *user) {
    if (page) return RIDA_ERR_FORMAT;
    Relay r = {d, fn, NULL, user};
    web_doc_text(laid_out(d), relay_text, &r);
    return RIDA_OK;
}

int flow_links(RidaDoc *d, int page, RidaLinkFn fn, void *user) {
    if (page) return RIDA_ERR_FORMAT;
    Relay r = {d, NULL, fn, user};
    web_doc_links(laid_out(d), relay_link, &r);
    return RIDA_OK;
}

int flow_metadata(RidaDoc *d, const char *key, char *buf, int size) {
    source(d);
    const struct { const char *key, *value; } all[] = {{"title", d->title}, {"author", d->author}, {"date", d->date}, {"language", d->language}, {"description", d->description}};
    if (size > 0) buf[0] = 0;
    for (int i = 0; i < K_COUNT(all); i++) {
        if (strcmp(all[i].key, key) || !all[i].value) continue;
        if (size > 0) k_strlcpy(buf, all[i].value, (size_t)size);
        return (int)strlen(all[i].value);
    }
    return 0;
}

int flow_set_layout(RidaDoc *d, const RidaLayout *l) {
    web_doc_free(d->doc);
    d->doc = NULL;
    d->ready = 0;
    copy_layout(d, l);
    return RIDA_OK;
}
