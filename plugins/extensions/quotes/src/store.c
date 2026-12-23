/*
 * quotes.json, in the folder of the extension.
 *
 * It is written whole, to another name first, and the one there was when the
 * app started is kept as quotes.bak.json. A file that cannot be understood is
 * put aside, never written over.
 */
#include "quotes.h"

#include "kit/io.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

Quote *quotes;
int count;
List *lists;
int nlists;
static int cap, clists;
static u32 next_id = 1;
static int waiting, writing, dirty, blocked, failing, backed_up;

static SRWLOCK disk = SRWLOCK_INIT;
static LONG newest, written; /* a slow write must not land on a later one */

int store_failing(void) { return failing || blocked; }

static wchar_t *in_dir(const wchar_t *name) {
    const wchar_t *dir = app->data_dir(app->ctx);
    size_t size = wcslen(dir) + wcslen(name) + 2;
    wchar_t *s = k_alloc(size * sizeof(wchar_t));
    swprintf(s, size, L"%ls\\%ls", dir, name);
    return s;
}

/* ---- lists and quotes ---- */

List *list_new(u32 id, const char *name) {
    List l = {id ? id : next_id, k_strdup(name), 0};
    next_id = K_MAX(next_id, l.id + 1);
    K_PUSH(lists, nlists, clists, l);
    return &lists[nlists - 1];
}

List *list_find(u32 id) {
    for (int i = 0; i < nlists && id; i++)
        if (lists[i].id == id) return &lists[i];
    return NULL;
}

Quote *quote_new(void) {
    Quote q;
    memset(&q, 0, sizeof(q));
    q.id = next_id++;
    q.match = 1;
    K_PUSH(quotes, count, cap, q);
    return &quotes[count - 1];
}

void quote_free(Quote *q) {
    char **s[] = {&q->path, &q->doc, &q->author, &q->where, &q->text, &q->comment};
    for (int i = 0; i < K_COUNT(s); i++) k_free(*s[i]), *s[i] = NULL;
    k_free(q->in);
    q->in = NULL;
    q->n = q->cap = 0;
}

Quote *quote_find(u32 id) {
    for (int i = 0; i < count && id; i++)
        if (quotes[i].id == id) return &quotes[i];
    return NULL;
}
/* ---- writing ---- */

static void field(KBuf *b, const char *key, const char *value) {
    k_buf_fmt(b, ", \"%s\": ", key);
    k_json_quote(b, value ? value : "");
}

static char *as_json(void) {
    KBuf b = {0};
    int first = 1;
    k_buf_str(&b, "{\"version\": 1, \"lists\": [");
    for (int i = 0; i < nlists; i++) {
        k_buf_fmt(&b, "%s\n{\"id\": %u", first ? "" : ",", lists[i].id);
        field(&b, "name", lists[i].name);
        if (lists[i].gone) k_buf_fmt(&b, ", \"gone\": %.0f", lists[i].gone);
        k_buf_str(&b, "}");
        first = 0;
    }
    k_buf_str(&b, "\n], \"quotes\": [");
    first = 1;
    for (int i = 0; i < count; i++) {
        const Quote *q = &quotes[i];
        int some = 0;
        k_buf_fmt(&b, "%s\n{\"made\": %.0f, \"at\": [%d, %d, %d, %.3f, %.3f, %.3f], \"lists\": [", first ? "" : ",", q->made, q->at.page, q->at.index, q->at.chars,
                  (double)q->at.dx, (double)q->at.dy, (double)q->at.unit);
        for (int k = 0; k < q->n; k++) {
            const List *l = list_find(q->in[k]);
            if (l) k_buf_fmt(&b, some++ ? ", %u" : "%u", l->id);
        }
        k_buf_str(&b, "]");
        if (q->gone) k_buf_fmt(&b, ", \"gone\": %.0f", q->gone);
        field(&b, "path", q->path), field(&b, "doc", q->doc), field(&b, "author", q->author), field(&b, "where", q->where);
        field(&b, "text", q->text), field(&b, "comment", q->comment);
        k_buf_str(&b, "}");
        first = 0;
    }
    k_buf_str(&b, "\n]}\n");
    return k_buf_cstr(&b);
}
typedef struct Write { wchar_t *path; char *text; LONG turn; int ok; } Write;

static Write *write_new(void) {
    Write *w = k_alloc(sizeof(*w));
    w->path = in_dir(L"quotes.json");
    w->text = as_json();
    w->turn = ++newest;
    if (!backed_up) {
        wchar_t *bak = in_dir(L"quotes.bak.json");
        CopyFileW(w->path, bak, FALSE);
        k_free(bak);
        backed_up = 1;
    }
    return w;
}

static void write_work(void *arg) {
    Write *w = arg;
    AcquireSRWLockExclusive(&disk);
    w->ok = w->turn < written || k_file_save(w->path, w->text, strlen(w->text));
    if (w->ok && w->turn > written) written = w->turn;
    ReleaseSRWLockExclusive(&disk);
}

static void write_end(Write *w) {
    if (!w->ok) {
        if (!failing) app->notify(app->ctx, tr("Your quotes cannot be saved right now", "Tus citas no se pueden guardar ahora"));
        app->log(app->ctx, "quotes.json could not be written");
        dirty = 1;
    }
    failing = !w->ok;
    k_free(w->path);
    k_free(w->text);
    k_free(w);
}

static void write_later(void *user);

static void write_done(void *arg) {
    writing = 0;
    write_end(arg);
    if (dirty && !waiting) waiting = 1, app->post_later(app->ctx, failing ? 5000 : 600, write_later, NULL);
}

static void write_later(void *user) {
    (void)user;
    waiting = 0;
    if (!dirty || writing || blocked) return;
    dirty = 0;
    writing = 1;
    app->run_async(app->ctx, write_work, write_done, write_new());
}

void store_changed(void) {
    dirty = 1;
    if (!waiting && !writing) waiting = 1, app->post_later(app->ctx, 600, write_later, NULL);
}

void store_flush(void) {
    if (!dirty || blocked) return;
    Write *w = write_new();
    dirty = 0;
    write_work(w);
    write_end(w);
}

/* ---- reading ---- */

static char *text_of(const KJson *j, const char *key) { return k_strdup(k_json_str(j, key, "")); }

static int read_quotes(const KJson *root) {
    const KJson *l = k_json_get(root, "lists"), *list = k_json_get(root, "quotes");
    int bad = 0;
    if (!l || l->type != K_JSON_ARRAY || !list || list->type != K_JSON_ARRAY) return -1;
    for (l = l->child; l; l = l->next) {
        double id = k_json_num(l, "id", 0);
        if (l->type == K_JSON_OBJECT && id >= 1 && id < 4e9 && !list_find((u32)id)) list_new((u32)id, k_json_str(l, "name", "?"))->gone = k_json_num(l, "gone", 0);
        else bad++;
    }
    for (const KJson *j = list->child; j; j = j->next) {
        if (j->type != K_JSON_OBJECT || !*k_json_str(j, "text", "")) {
            bad++;
            continue;
        }
        Quote *q = quote_new();
        q->made = k_json_num(j, "made", 0);
        q->gone = k_json_num(j, "gone", 0);
        q->path = text_of(j, "path"), q->doc = text_of(j, "doc"), q->author = text_of(j, "author"), q->where = text_of(j, "where");
        q->text = text_of(j, "text"), q->comment = text_of(j, "comment");
        const KJson *a = k_json_get(j, "lists");
        for (a = a ? a->child : NULL; a; a = a->next)
            if (a->num >= 1 && a->num < 4e9 && list_find((u32)a->num)) K_PUSH(q->in, q->n, q->cap, (u32)a->num);
        double v[6] = {0, -1, -1, 0, 0, 0};
        int k = 0;
        a = k_json_get(j, "at");
        for (a = a ? a->child : NULL; a && k < 6; a = a->next) v[k++] = a->num;
        RidaAnchor at = {(int)v[0], (int)v[1], (int)v[2], (float)v[3], (float)v[4], (float)v[5]};
        q->at = at;
    }
    return bad;
}
/* 1: read; 0: it is not there; -1: damaged; -2: it is there but cannot be read now */
static int read_file(const wchar_t *path, int *bad) {
    size_t size;
    u8 *d = k_file_load(path, &size);
    if (!d) return GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES ? 0 : -2;
    KArena a = {0};
    const KJson *j = k_json_parse(&a, (char *)d, size);
    *bad = j ? read_quotes(j) : -1;
    k_arena_free(&a);
    k_free(d);
    return *bad < 0 ? -1 : 1;
}

static void put_aside(const wchar_t *path) {
    wchar_t name[80];
    SYSTEMTIME t;
    GetLocalTime(&t);
    swprintf(name, K_COUNT(name), L"quotes.damaged-%04d%02d%02d-%02d%02d%02d.json", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    wchar_t *to = in_dir(name);
    if (!CopyFileW(path, to, FALSE)) blocked = 1; /* then nothing is written over it */
    k_free(to);
}

static int damaged; /* 1: in part; 2: the previous file is used; 3: all of it */

const char *store_problem(void) {
    if (damaged == 1) return tr("Part of the quotes was damaged. A copy of the file was kept in the folder of the extension.", "Parte de las citas estaba da\xC3\xB1" "ada. Se guard\xC3\xB3 una copia del archivo en la carpeta de la extensi\xC3\xB3n.");
    if (damaged == 2) return tr("The file of quotes was damaged and the previous one is used. A copy was kept in the folder of the extension.", "El archivo de citas estaba da\xC3\xB1" "ado y se usa el anterior. Se guard\xC3\xB3 una copia en la carpeta de la extensi\xC3\xB3n.");
    if (damaged) return tr("The file of quotes was damaged and could not be read. A copy was kept in the folder of the extension.", "El archivo de citas estaba da\xC3\xB1" "ado y no se pudo leer. Se guard\xC3\xB3 una copia en la carpeta de la extensi\xC3\xB3n.");
    return NULL;
}
void store_load(void) {
    wchar_t *path = in_dir(L"quotes.json"), *bak = in_dir(L"quotes.bak.json");
    int bad = 0, got = read_file(path, &bad);

    if (got == -2) {
        blocked = 1;
        app->notify(app->ctx, tr("Your quotes cannot be read right now, so nothing will be changed", "Tus citas no se pueden leer ahora, as\xC3\xAD que no se cambiar\xC3\xA1 nada"));
    } else if (got == -1 || bad > 0) {
        put_aside(path);
        int other = got == -1 ? read_file(bak, &bad) == 1 : 0;
        damaged = got > 0 ? 1 : other ? 2 : 3;
        app->notify(app->ctx, store_problem());
        app->log(app->ctx, "quotes.json is damaged; a copy was kept beside it");
        backed_up = 1; /* the good one must not be replaced by the damaged one */
        store_changed();
    }
    k_free(path);
    k_free(bak);
}
