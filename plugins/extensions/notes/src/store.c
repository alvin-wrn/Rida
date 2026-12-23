/*
 * notes.json, in the folder of the extension.
 *
 * It is written whole, to another name first, and the one there was when the
 * app started is kept as notes.bak.json. A file that cannot be understood is
 * put aside, never written over.
 */
#include "notes.h"

#include "kit/io.h"

#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

Note *notes;
int count;
static int cap;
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

/* ---- notes ---- */

Note *note_new(void) {
    Note n;
    memset(&n, 0, sizeof(n));
    n.id = next_id++;
    n.match = 1;
    K_PUSH(notes, count, cap, n);
    return &notes[count - 1];
}

void note_free(Note *n) {
    char **s[] = {&n->path, &n->doc, &n->author, &n->where, &n->title, &n->quote, &n->comment};
    for (int i = 0; i < K_COUNT(s); i++) k_free(*s[i]), *s[i] = NULL;
}

Note *note_find(u32 id) {
    for (int i = 0; i < count && id; i++)
        if (notes[i].id == id) return &notes[i];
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
    k_buf_str(&b, "{\"version\": 1, \"notes\": [");
    for (int i = 0; i < count; i++) {
        const Note *n = &notes[i];
        k_buf_fmt(&b, "%s\n{\"scope\": %d, \"color\": %d, \"made\": %.0f, \"changed\": %.0f", first ? "" : ",", (int)n->scope, n->color, n->made, n->changed);
        k_buf_fmt(&b, ", \"at\": [%d, %d, %d, %.3f, %.3f, %.3f], \"rough\": %d", n->at.page, n->at.index, n->at.chars, (double)n->at.dx, (double)n->at.dy, (double)n->at.unit, n->rough);
        if (n->gone) k_buf_fmt(&b, ", \"gone\": %.0f", n->gone);
        field(&b, "path", n->path), field(&b, "doc", n->doc), field(&b, "author", n->author), field(&b, "where", n->where);
        field(&b, "title", n->title), field(&b, "quote", n->quote), field(&b, "comment", n->comment);
        k_buf_str(&b, "}");
        first = 0;
    }
    k_buf_str(&b, "\n]}\n");
    return k_buf_cstr(&b);
}

typedef struct Write { wchar_t *path; char *text; LONG turn; int ok; } Write;

static Write *write_new(void) {
    Write *w = k_alloc(sizeof(*w));
    w->path = in_dir(L"notes.json");
    w->text = as_json();
    w->turn = ++newest;
    if (!backed_up) {
        wchar_t *bak = in_dir(L"notes.bak.json");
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
        if (!failing) app->notify(app->ctx, tr("Your notes cannot be saved right now", "Tus notas no se pueden guardar ahora"));
        app->log(app->ctx, "notes.json could not be written");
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

static int read_notes(const KJson *root) {
    const KJson *list = k_json_get(root, "notes");
    int bad = 0;
    if (!list || list->type != K_JSON_ARRAY) return -1;
    for (const KJson *j = list->child; j; j = j->next) {
        if (j->type != K_JSON_OBJECT || !*k_json_str(j, "path", "")) {
            bad++;
            continue;
        }
        Note *n = note_new();
        int scope = (int)k_json_num(j, "scope", 0);
        n->scope = scope == 1 ? PAGE : scope == 2 ? WHOLE : PASSAGE;
        n->color = (int)k_json_num(j, "color", 0);
        n->color = K_CLAMP(n->color, 0, COLORS - 1);
        n->made = k_json_num(j, "made", 0), n->changed = k_json_num(j, "changed", 0);
        n->rough = k_json_num(j, "rough", 0) != 0;
        n->gone = k_json_num(j, "gone", 0);
        n->path = text_of(j, "path"), n->doc = text_of(j, "doc"), n->author = text_of(j, "author"), n->where = text_of(j, "where");
        n->title = text_of(j, "title"), n->quote = text_of(j, "quote"), n->comment = text_of(j, "comment");
        double v[6] = {0, -1, -1, 0, 0, 0};
        const KJson *a = k_json_get(j, "at");
        int k = 0;
        for (a = a ? a->child : NULL; a && k < 6; a = a->next) v[k++] = a->num;
        RidaAnchor at = {(int)v[0], (int)v[1], (int)v[2], (float)v[3], (float)v[4], (float)v[5]};
        n->at = at;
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
    *bad = j ? read_notes(j) : -1;
    k_arena_free(&a);
    k_free(d);
    return *bad < 0 ? -1 : 1;
}

static void put_aside(const wchar_t *path) {
    wchar_t name[80];
    SYSTEMTIME t;
    GetLocalTime(&t);
    swprintf(name, K_COUNT(name), L"notes.damaged-%04d%02d%02d-%02d%02d%02d.json", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    wchar_t *to = in_dir(name);
    if (!CopyFileW(path, to, FALSE)) blocked = 1; /* then nothing is written over it */
    k_free(to);
}

/* ---- version 1.0.0: one setting, with fields split by control characters ---- */

static int known(const char *path, int page, const char *quote) {
    for (int i = 0; i < count; i++)
        if (!notes[i].made && notes[i].at.page == page && !strcmp(notes[i].path, path) && !strcmp(notes[i].quote, quote)) return 1;
    return 0;
}

static void migrate(void) {
    int n = app->setting_get(app->ctx, "notes", NULL, 0), whole = 1, before = count;
    if (n <= 0 || blocked) return;
    char *s = k_alloc((size_t)n + 1), *p = s;
    app->setting_get(app->ctx, "notes", s, n + 1);
    wchar_t *copy = in_dir(L"notes-1.0.0.txt");
    int safe = k_file_save(copy, s, (size_t)n);
    k_free(copy);
    while (*p) {
        char *end = strchr(p, '\x1e'), *a = strchr(p, '\x1f'), *b = a ? strchr(a + 1, '\x1f') : NULL;
        if (!end) end = p + strlen(p), whole = 0;
        if (b && b < end) {
            char *next = *end ? end + 1 : end;
            *end = *a = *b = 0;
            int page = atoi(a + 1);
            if (!known(p, page, b + 1)) {
                char label[16];
                const char *slash = strrchr(p, '\\');
                snprintf(label, sizeof(label), "%d", page + 1);
                Note *x = note_new();
                RidaAnchor at = {page, -1, -1, 0, 0, 0};
                x->path = k_strdup(p), x->doc = k_strdup(slash ? slash + 1 : p), x->author = k_strdup(""), x->where = k_strdup(label);
                x->title = k_strdup(""), x->quote = k_strdup(b + 1), x->comment = k_strdup("");
                x->at = at;
                x->rough = 1;
            }
            p = next;
        } else {
            whole = 0;
            p = *end ? end + 1 : end;
        }
    }
    k_free(s);
    dirty = 1;
    store_flush();
    /* the old copy only goes when the new one is on disk */
    if (!dirty && safe) app->setting_set(app->ctx, "notes", NULL);
    char t[120];
    snprintf(t, sizeof(t), "%d notes of version 1.0.0 moved to notes.json%s", count - before, whole ? "" : "; some of it could not be understood, see notes-1.0.0.txt");
    app->log(app->ctx, t);
}

static int damaged; /* 1: in part; 2: the previous file is used; 3: all of it */

const char *store_problem(void) {
    if (damaged == 1) return tr("Part of the notes was damaged. A copy of the file was kept in the folder of the extension.", "Parte de las notas estaba da\xC3\xB1" "ada. Se guard\xC3\xB3 una copia del archivo en la carpeta de la extensi\xC3\xB3n.");
    if (damaged == 2) return tr("The file of notes was damaged and the previous one is used. A copy was kept in the folder of the extension.", "El archivo de notas estaba da\xC3\xB1" "ado y se usa el anterior. Se guard\xC3\xB3 una copia en la carpeta de la extensi\xC3\xB3n.");
    if (damaged) return tr("The file of notes was damaged and could not be read. A copy was kept in the folder of the extension.", "El archivo de notas estaba da\xC3\xB1" "ado y no se pudo leer. Se guard\xC3\xB3 una copia en la carpeta de la extensi\xC3\xB3n.");
    return NULL;
}
void store_load(void) {
    wchar_t *path = in_dir(L"notes.json"), *bak = in_dir(L"notes.bak.json");
    int bad = 0, got = read_file(path, &bad);

    if (got == -2) {
        blocked = 1;
        app->notify(app->ctx, tr("Your notes cannot be read right now, so nothing will be changed", "Tus notas no se pueden leer ahora, as\xC3\xAD que no se cambiar\xC3\xA1 nada"));
    } else if (got == -1 || bad > 0) {
        put_aside(path);
        int other = got == -1 ? read_file(bak, &bad) == 1 : 0;
        damaged = got > 0 ? 1 : other ? 2 : 3;
        app->notify(app->ctx, store_problem());
        app->log(app->ctx, "notes.json is damaged; a copy was kept beside it");
        backed_up = 1; /* the good one must not be replaced by the damaged one */
        store_changed();
    }
    k_free(path);
    k_free(bak);
    migrate();
}
