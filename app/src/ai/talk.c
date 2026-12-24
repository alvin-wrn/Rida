#include "ai/talk.h"

#include "core/jobs.h"
#include "core/paths.h"
#include "core/settings.h"
#include "kit/io.h"
#include "ui/ui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>

const u32 talk_colors[TALK_COLORS] = {0xFF9B7FE0, 0xFFE8B84A, 0xFF7DBB6A, 0xFF6BA6DC, 0xFFE07F9C};
const char *const talk_color_names[TALK_COLORS] = {"violet", "yellow", "green", "blue", "pink"};

volatile long talk_news;

static Talk **all, *gone;
static int n, cap;
static wchar_t *book; /* whose they are */
static double save_at;

static int next_id(void) {
    int id = (int)setting_num("ai.next", 1);
    setting_set_num("ai.next", id + 1);
    return id;
}

static void talk_free(Talk *t) {
    if (!t) return;
    for (int i = 0; i < t->n; i++) k_free(t->v[i].who), k_free(t->v[i].text), k_free(t->v[i].options), k_free(t->v[i].source);
    k_free(t->v);
    k_free(t->who);
    k_free(t->quote);
    k_free(t);
}

static char *copy(const char *s) { return s && *s ? k_strdup(s) : NULL; }

TalkMessage *talk_waiting(const Talk *t) {
    return t->n && !t->v[t->n - 1].who ? &t->v[t->n - 1] : NULL;
}

int talk_taken(void) {
    for (int i = 0; i < n; i++) {
        const TalkMessage *m = talk_waiting(all[i]);
        if (m && m->given) return 1;
    }
    return 0;
}

void talk_news_again(void) {
    long most = 0;
    for (int i = 0; i < n; i++) {
        const TalkMessage *m = talk_waiting(all[i]);
        if (m && m->given < 2 && m->id > most) most = m->id;
    }
    InterlockedExchange(&talk_news, most);
}

/* ---- on disk ---- */

static wchar_t *file_of(const wchar_t *path) {
    wchar_t name[60], low[1024];
    wcsncpy(low, path, 1023);
    low[1023] = 0;
    CharLowerW(low);
    u64 h = k_hash(low, wcslen(low) * sizeof(wchar_t), 0);
    swprintf(name, 60, L"companion\\%08lx%08lx.json", (unsigned long)(h >> 32), (unsigned long)(h & 0xFFFFFFFFu));
    return path_join(path_data_dir(), name);
}

static void field(KBuf *b, const char *key, const char *value) {
    if (!value) return;
    k_buf_fmt(b, ", \"%s\": ", key);
    k_json_quote(b, value);
}

typedef struct Saving { wchar_t *path; KBuf b; int empty; long version; } Saving;

static SRWLOCK writing = SRWLOCK_INIT;
static long version, written;

static Saving *to_save(void) {
    Saving *s = k_alloc(sizeof(*s));
    char *u = k_wide_to_utf8(book);
    memset(s, 0, sizeof(*s));
    s->path = file_of(book);
    s->empty = !n;
    s->version = ++version;
    k_buf_str(&s->b, "{\"document\": ");
    k_json_quote(&s->b, u);
    k_buf_str(&s->b, ", \"talks\": [");
    for (int i = 0; i < n; i++) {
        const Talk *t = all[i];
        k_buf_fmt(&s->b, "%s\n{\"id\": %d, \"kind\": %d, \"color\": %d, \"unread\": %d, \"place\": [%d, %d, %d, %d]", i ? "," : "", t->id, (int)t->kind, t->color, t->unread, t->page_a, t->a, t->page_b, t->b);
        if (t->kind == TALK_REGION)
            k_buf_fmt(&s->b, ", \"at\": [%d, %d, %d, %.3f, %.3f, %.3f, %.3f, %.3f]", t->at.page, t->at.index, t->at.chars, t->at.dx, t->at.dy, t->at.unit, t->w, t->h);
        field(&s->b, "who", t->who);
        field(&s->b, "quote", t->quote);
        k_buf_str(&s->b, ", \"messages\": [");
        for (int k = 0; k < t->n; k++) {
            k_buf_fmt(&s->b, "%s\n  {\"id\": %d, \"time\": %.0f", k ? "," : "", t->v[k].id, (double)t->v[k].time);
            field(&s->b, "who", t->v[k].who);
            field(&s->b, "text", t->v[k].text);
            field(&s->b, "options", t->v[k].options);
            field(&s->b, "source", t->v[k].source);
            if (t->v[k].source) k_buf_fmt(&s->b, ", \"at\": [%d, %d, %d]", t->v[k].page, t->v[k].a, t->v[k].b);
            k_buf_byte(&s->b, '}');
        }
        k_buf_str(&s->b, "]}");
    }
    k_buf_str(&s->b, "\n]}\n");
    k_free(u);
    return s;
}

static void save_work(void *arg) {
    Saving *s = arg;
    AcquireSRWLockExclusive(&writing);
    if (s->version > written) {
        written = s->version;
        if (s->empty) {
            DeleteFileW(s->path);
        } else {
            wchar_t *dir = path_join(path_data_dir(), L"companion");
            path_make_dirs(dir);
            k_file_save(s->path, s->b.data, s->b.len);
            k_free(dir);
        }
    }
    ReleaseSRWLockExclusive(&writing);
}

static void save_done(void *arg) {
    Saving *s = arg;
    k_free(s->path);
    k_buf_free(&s->b);
    k_free(s);
}

void talk_changed(void) {
    talk_news_again();
    if (!save_at) save_at = ui.time + 1;
    ui_redraw();
}

void talk_step(void) {
    if (!save_at) return;
    ui.animating = 1;
    if (ui.time < save_at) return;
    save_at = 0;
    if (book) job_run(JOB_SOON, save_work, save_done, to_save());
}

void talk_save_now(void) {
    if (!book || (!save_at && written == version)) return;
    Saving *s = to_save();
    save_at = 0;
    save_work(s);
    save_done(s);
}

static double number(const KJson *list, int i) {
    const KJson *j = list ? list->child : NULL;
    while (j && i--) j = j->next;
    return j ? j->num : 0;
}

static int by_place(const void *x, const void *y) {
    const Talk *a = *(Talk *const *)x, *b = *(Talk *const *)y;
    if (a->page_a != b->page_a) return a->page_a - b->page_a;
    return a->a != b->a ? a->a - b->a : a->id - b->id;
}

static void load(void) {
    wchar_t *p = file_of(book);
    size_t size;
    char *s = (char *)k_file_load(p, &size);
    KArena arena = {0};
    const KJson *j = s ? k_json_parse(&arena, s, size) : NULL, *l = k_json_get(j, "talks");
    for (const KJson *e = l ? l->child : NULL; e; e = e->next) {
        Talk *t = k_alloc(sizeof(*t));
        const KJson *place = k_json_get(e, "place"), *at = k_json_get(e, "at"), *v = k_json_get(e, "messages");
        memset(t, 0, sizeof(*t));
        t->id = (int)k_json_num(e, "id", 0);
        t->kind = (TalkKind)K_CLAMP((int)k_json_num(e, "kind", 0), 0, 2);
        t->color = K_CLAMP((int)k_json_num(e, "color", 0), 0, TALK_COLORS - 1);
        t->unread = (int)k_json_num(e, "unread", 0);
        t->page_a = K_MAX((int)number(place, 0), 0), t->a = (int)number(place, 1), t->page_b = K_MAX((int)number(place, 2), 0), t->b = (int)number(place, 3);
        RidaAnchor a = {(int)number(at, 0), (int)number(at, 1), (int)number(at, 2), (float)number(at, 3), (float)number(at, 4), (float)number(at, 5)};
        t->at = a;
        t->w = (float)number(at, 6), t->h = (float)number(at, 7);
        t->who = copy(k_json_str(e, "who", NULL));
        t->quote = copy(k_json_str(e, "quote", NULL));
        for (const KJson *m = v ? v->child : NULL; m; m = m->next) {
            const KJson *to = k_json_get(m, "at");
            TalkMessage o = {(int)k_json_num(m, "id", 0), copy(k_json_str(m, "who", NULL)), k_strdup(k_json_str(m, "text", "")), copy(k_json_str(m, "options", NULL)), copy(k_json_str(m, "source", NULL)),
                             K_MAX((int)number(to, 0), 0), (int)number(to, 1), (int)number(to, 2), (u64)k_json_num(m, "time", 0), 0};
            K_PUSH(t->v, t->n, t->cap, o);
        }
        K_PUSH(all, n, cap, t);
    }
    if (n) qsort(all, (size_t)n, sizeof(*all), by_place);
    k_arena_free(&arena);
    k_free(s);
    k_free(p);
}

void talk_follow(const wchar_t *path) {
    if (path && book && !wcscmp(path, book)) return;
    if (!path && !book) return;
    talk_save_now();
    save_at = 0;
    for (int i = 0; i < n; i++) talk_free(all[i]);
    talk_free(gone);
    gone = NULL;
    n = 0;
    k_free(book);
    book = path ? path_dup(path) : NULL;
    if (book) load();
    talk_news_again();
}

void talk_moved(const wchar_t *from, const wchar_t *to) {
    wchar_t *a, *b;
    if (book && !_wcsicmp(book, from)) talk_save_now();
    a = file_of(from), b = file_of(to);
    if (wcscmp(a, b)) MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
    if (book && !_wcsicmp(book, from)) k_free(book), book = path_dup(to);
    k_free(a);
    k_free(b);
}

/* ---- changing them ---- */

int talk_count(void) { return n; }
Talk *talk_at(int i) { return all[i]; }

Talk *talk_find(int id) {
    for (int i = 0; i < n; i++)
        if (all[i]->id == id) return all[i];
    return NULL;
}

static void put(Talk *t) {
    K_PUSH(all, n, cap, t);
    qsort(all, (size_t)n, sizeof(*all), by_place);
    talk_changed();
}

Talk *talk_new(const Talk *place, const char *who) {
    Talk *t = k_alloc(sizeof(*t));
    *t = *place;
    t->id = next_id();
    t->who = copy(who);
    t->quote = copy(place->quote);
    memset(&t->spot, 0, sizeof(t->spot));
    t->v = NULL;
    t->n = t->cap = t->unread = 0;
    put(t);
    return t;
}

TalkMessage *talk_say(Talk *t, const char *who, const char *text, const char *options) {
    TalkMessage m = {next_id(), copy(who), k_strdup(text), copy(options), NULL, 0, 0, 0, time_now(), 0};
    K_PUSH(t->v, t->n, t->cap, m);
    talk_changed();
    return &t->v[t->n - 1];
}

void talk_say_again(TalkMessage *m, const char *text, const char *options) {
    k_free(m->text), k_free(m->options), k_free(m->source);
    m->text = k_strdup(text), m->options = copy(options), m->source = NULL;
    m->time = time_now();
    talk_changed();
}

void talk_remove(int id) {
    for (int i = 0; i < n; i++) {
        if (all[i]->id != id) continue;
        talk_free(gone);
        gone = all[i];
        memmove(&all[i], &all[i + 1], (size_t)(--n - i) * sizeof(*all));
        talk_changed();
        return;
    }
}

int talk_bring_back(void) {
    if (!gone) return 0;
    Talk *t = gone;
    gone = NULL;
    put(t);
    return t->id;
}

int talk_remove_marks_of_agents(void) {
    int kept = 0, was = n;
    for (int i = 0; i < n; i++) {
        int mine = !all[i]->who;
        for (int k = 0; k < all[i]->n; k++) mine |= !all[i]->v[k].who;
        if (mine) all[kept++] = all[i];
        else talk_free(all[i]);
    }
    n = kept;
    if (n != was) talk_changed();
    return was - n;
}
