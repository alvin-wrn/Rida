/*
 * One file per document, named after its path, in the folder of the extension.
 *
 * It is a list of what happened, a line each: a checksum and then
 *
 *     H 1 "path"            whose file this is
 *     A id ...              a drawing or a note, new or changed
 *     D id   R id           deleted; brought back
 *
 * Every change is one more line, so nothing already written is ever at risk. A
 * line that was cut short by a power failure is skipped, and the rest remains.
 */
#include "draw.h"

#include "kit/io.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static wchar_t *file;    /* of the open document */
static int must_rewrite; /* adding a line failed: the next time, all of it */
static int warned;

int store_failing(void) { return must_rewrite; }

/* Paths are the same whatever their case. */
static wchar_t *file_for(const wchar_t *path) {
    size_t n = wcslen(path) + 1;
    wchar_t *low = k_alloc(n * sizeof(wchar_t)), *out;
    memcpy(low, path, n * sizeof(wchar_t));
    CharLowerW(low);
    const wchar_t *dir = app->data_dir(app->ctx);
    size_t size = wcslen(dir) + 32;
    out = k_alloc(size * sizeof(wchar_t));
    swprintf(out, size, L"%ls\\%016llx.ink", dir, (unsigned long long)k_hash(low, (n - 1) * sizeof(wchar_t), 0));
    k_free(low);
    return out;
}

/* ---- lines ---- */

static void line(KBuf *out, KBuf *what) {
    char *s = k_buf_cstr(what);
    k_buf_fmt(out, "%08x ", (u32)k_hash(s, strlen(s), 0));
    k_buf_str(out, s);
    k_buf_byte(out, '\n');
    k_buf_free(what);
}

static void put_header(KBuf *out, const wchar_t *path) {
    KBuf b = {0};
    char *u = k_wide_to_utf8(path);
    k_buf_str(&b, "H 1 ");
    k_json_quote(&b, u);
    line(out, &b);
    k_free(u);
}

static void put_item(KBuf *out, const Item *it) {
    KBuf b = {0};
    k_buf_fmt(&b, "A %u %d %d %d %d %.3f %.3f %.3f %d %.3f %.3f %u %.0f %d", it->id, (int)it->tool, it->at.page, it->at.index, it->at.chars,
              (double)it->at.dx, (double)it->at.dy, (double)it->at.unit, it->color, (double)it->opacity, (double)it->width, it->flags, it->time, it->n);
    for (int i = 0; i < it->n; i++) k_buf_fmt(&b, " %.2f %.2f %.3g", (double)it->pts[i].x, (double)it->pts[i].y, (double)it->pts[i].w);
    if (it->tool == NOTE) {
        k_buf_str(&b, " [");
        k_json_quote(&b, it->title ? it->title : "");
        k_buf_str(&b, ",");
        k_json_quote(&b, it->text ? it->text : "");
        k_buf_str(&b, "]");
    }
    line(out, &b);
}

/* ---- reading ---- */

static double number(const char **s, int *ok) {
    const char *end;
    while (**s == ' ') ++*s;
    double v = k_strtod(*s, &end);
    if (end == *s || !(v > -1e12 && v < 1e12)) *ok = 0;
    *s = end;
    return *ok ? v : 0;
}

static Item *with_id(Doc *d, u32 id) {
    for (int i = d->n - 1; i >= 0; i--)
        if (d->items[i].id == id) return &d->items[i];
    return NULL;
}

static int get_item(Doc *d, const char *s) {
    int ok = 1;
    Item x, *it;
    memset(&x, 0, sizeof(x));
    x.id = (u32)number(&s, &ok);
    x.tool = (Tool)number(&s, &ok);
    x.at.page = (int)number(&s, &ok), x.at.index = (int)number(&s, &ok), x.at.chars = (int)number(&s, &ok);
    x.at.dx = (float)number(&s, &ok), x.at.dy = (float)number(&s, &ok), x.at.unit = (float)number(&s, &ok);
    x.color = (int)number(&s, &ok);
    x.color = K_CLAMP(x.color, 0, COLORS - 1);
    x.opacity = (float)number(&s, &ok), x.width = (float)number(&s, &ok);
    x.flags = (u32)number(&s, &ok);
    x.time = number(&s, &ok);
    x.n = (int)number(&s, &ok);
    if (!ok || !x.id || (int)x.tool < 0 || x.tool >= TOOLS || x.n < 1 || x.n > 10000000 || (x.tool == NOTE && x.n != 2)) return 0;
    if (!(x.pts = k_try_alloc((size_t)x.n * sizeof(RidaPoint)))) return 0;
    for (int i = 0; i < x.n && ok; i++) {
        x.pts[i].x = (float)number(&s, &ok), x.pts[i].y = (float)number(&s, &ok), x.pts[i].w = (float)number(&s, &ok);
    }
    if (x.tool == NOTE && ok) {
        KArena a = {0};
        const KJson *j = k_json_parse(&a, s, strlen(s)), *t = j ? j->child : NULL;
        if (t && t->next && t->str && t->next->str) x.title = k_strdup(t->str), x.text = k_strdup(t->next->str);
        else ok = 0;
        k_arena_free(&a);
    }
    if (!ok) {
        item_free(&x);
        return 0;
    }
    shape_box(&x);
    if (x.id < d->next_id && (it = with_id(d, x.id)) != NULL) item_free(it);
    else it = item_new(d);
    *it = x;
    d->next_id = K_MAX(d->next_id, x.id + 1);
    return 1;
}

typedef struct Read { int lines, bad, missing, open_end; } Read; /* open_end: the last line has no end */

static Read read_items(const wchar_t *path, Doc *d) {
    Read r = {0, 0, 0, 0};
    size_t n;
    char *s = (char *)k_file_load(path, &n), *p = s, *end;
    if (!s) {
        r.missing = GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES ? 1 : 2; /* 2: it is there, but cannot be read */
        return r;
    }
    r.open_end = n && s[n - 1] != '\n';
    for (; p < s + n; p = end + 1) {
        end = memchr(p, '\n', (size_t)(s + n - p));
        if (!end) end = s + n;
        *end = 0;
        if (end == p) continue;
        r.lines++;
        char *rest;
        int ok = end - p > 10 && p[8] == ' ' && strlen(p) == (size_t)(end - p) && (u32)strtoul(p, &rest, 16) == (u32)k_hash(p + 9, (size_t)(end - p - 9), 0) && rest == p + 8;
        const char *q = p + 10;
        if (ok && p[9] == 'A') {
            ok = get_item(d, q);
        } else if (ok && (p[9] == 'D' || p[9] == 'R')) {
            Item *it = with_id(d, (u32)strtoul(q, NULL, 10));
            if (it) it->gone = p[9] == 'D';
        } else if (ok && p[9] != 'H') {
            ok = 0;
        }
        r.bad += !ok;
    }
    k_free(s);
    return r;
}

/* ---- writing ---- */

static void warn(void) {
    if (!warned) app->notify(app->ctx, tr("Your drawings cannot be saved right now", "Tus dibujos no se pueden guardar ahora"));
    warned = 1;
    app->log(app->ctx, "could not write the drawings");
}

static int save_all(const wchar_t *path, const wchar_t *to, const Doc *d) {
    KBuf b = {0};
    put_header(&b, path);
    for (int i = 0; i < d->n; i++)
        if (!d->items[i].gone) put_item(&b, &d->items[i]);
    int ok = k_file_save(to, b.data, b.len);
    k_buf_free(&b);
    return ok;
}

static void append(KBuf *b) {
    if (!file) {
        k_buf_free(b);
        return;
    }
    if (must_rewrite) {
        if (save_all(doc.path, file, &doc)) must_rewrite = warned = 0;
        else warn();
        k_buf_free(b);
        return;
    }
    HANDLE h = CreateFileW(file, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    int ok = h != INVALID_HANDLE_VALUE;
    LARGE_INTEGER size = {{0, 0}};
    if (ok && GetFileSizeEx(h, &size) && !size.QuadPart) { /* new */
        KBuf all = {0};
        put_header(&all, doc.path);
        k_buf_append(&all, b->data, b->len);
        k_buf_free(b);
        *b = all;
    }
    DWORD done = 0;
    if (ok) ok = WriteFile(h, b->data, (DWORD)b->len, &done, NULL) && done == b->len;
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (!ok) must_rewrite = 1, warn();
    k_buf_free(b);
}

void store_put(Item *it) {
    KBuf b = {0};
    put_item(&b, it);
    it->fresh = 0;
    append(&b);
}

void store_gone(const Item *it) {
    KBuf b = {0}, w = {0};
    k_buf_fmt(&w, "%c %u", it->gone ? 'D' : 'R', it->id);
    line(&b, &w);
    append(&b);
}

/* ---- documents ---- */

static void doc_free(Doc *d) {
    for (int i = 0; i < d->n; i++) item_free(&d->items[i]);
    k_free(d->items);
    k_free(d->path);
    memset(d, 0, sizeof(*d));
}

void store_open(const wchar_t *path) {
    store_close();
    size_t n = wcslen(path) + 1;
    doc.path = k_alloc(n * sizeof(wchar_t));
    memcpy(doc.path, path, n * sizeof(wchar_t));
    doc.next_id = 1;
    file = file_for(path);
    Read r = read_items(file, &doc);
    if (r.missing == 2) { /* do not write over what could not be read */
        app->notify(app->ctx, tr("The drawings of this document cannot be read now", "Los dibujos de este documento no se pueden leer ahora"));
        k_free(file);
        file = NULL;
        return;
    }
    int live = 0;
    for (int i = 0; i < doc.n; i++) live += !doc.items[i].gone;
    int safe = 1;
    if (r.bad) {
        wchar_t keep[MAX_PATH * 4];
        char s[200];
        SYSTEMTIME t;
        GetLocalTime(&t);
        swprintf(keep, K_COUNT(keep), L"%ls.damaged-%04d%02d%02d-%02d%02d%02d", file, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        safe = CopyFileW(file, keep, FALSE);
        snprintf(s, sizeof(s), tr("%d drawings of this document were damaged. The rest is here, and a copy of the file was kept",
                                  "%d dibujos de este documento estaban da\xC3\xB1" "ados. El resto est\xC3\xA1 aqu\xC3\xAD, y se guard\xC3\xB3 una copia del archivo"), r.bad);
        app->notify(app->ctx, s);
        app->log(app->ctx, "damaged lines in a file of drawings; a copy was kept beside it");
    }
    /* what is dead goes when it is most of the file; nothing can be undone yet */
    if (((r.bad || r.open_end) && safe) || r.lines > live * 2 + 200) must_rewrite = !save_all(path, file, &doc);
    for (int i = doc.n - 1; i >= 0; i--) {
        if (!doc.items[i].gone) continue;
        item_free(&doc.items[i]);
        memmove(&doc.items[i], &doc.items[i + 1], (size_t)(--doc.n - i) * sizeof(Item));
    }
}

void store_close(void) {
    if (must_rewrite && file) save_all(doc.path, file, &doc);
    must_rewrite = warned = 0;
    k_free(file);
    file = NULL;
    doc_free(&doc);
}

/* The document must not be open here. */
void store_moved(const wchar_t *from, const wchar_t *to) {
    wchar_t *a = file_for(from), *b = file_for(to);
    if (wcscmp(a, b) && GetFileAttributesW(a) != INVALID_FILE_ATTRIBUTES) {
        Doc d = {NULL, NULL, 0, 0, 1}, x = {NULL, NULL, 0, 0, 1};
        int ok = read_items(b, &d).missing != 2; /* there may be drawings of something that was there before */
        u32 base = d.n ? d.next_id : 0;
        ok = read_items(a, &x).missing == 0 && ok;
        for (int i = 0; i < x.n; i++) {
            Item *it = item_new(&d);
            *it = x.items[i];
            if (base) it->id = base + (u32)i;
        }
        k_free(x.items);
        if (ok && save_all(to, b, &d)) DeleteFileW(a);
        else app->notify(app->ctx, tr("The drawings could not follow the document", "Los dibujos no pudieron seguir al documento"));
        doc_free(&d);
    }
    k_free(a);
    k_free(b);
}
