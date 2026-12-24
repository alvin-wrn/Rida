/*
 * The servers of AI Mode, with real connections: who may come in, what is
 * refused, many at once, clients that say nothing, and turning it off while
 * something is being answered. The app is replaced by a few functions, below;
 * the answers themselves are not checked here.
 */
#include <winsock2.h>
#include <ws2tcpip.h>

#include "ai/ai.h"
#include "ai/mcp_tools.h"
#include "ai/pipe.h"
#include "ai/serve.h"
#include "ai/talk.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "ui/ui.h"

#include <stdio.h>
#include <stdlib.h>

static int checks, bad;
#define CHECK(x)                                                    \
    do {                                                            \
        checks++;                                                   \
        if (!(x)) bad++, printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); \
    } while (0)

/* ---- instead of the app ---- */

Ui ui;
volatile long talk_news;
static HANDLE posted;
static CRITICAL_SECTION lock;
static struct { JobFn fn; void *arg; } queue[512];
static int queued;
static volatile LONG slow, answered; /* ms that finding something out takes */

void ui_redraw(void) {}
void ui_post(JobFn fn, void *arg) {
    EnterCriticalSection(&lock);
    if (queued < K_COUNT(queue)) queue[queued].fn = fn, queue[queued++].arg = arg;
    LeaveCriticalSection(&lock);
    SetEvent(posted);
}

void ui_run_posted(void) {
    for (;;) {
        EnterCriticalSection(&lock);
        JobFn fn = queued ? queue[0].fn : NULL;
        void *a = queue[0].arg;
        if (queued) memmove(queue, queue + 1, (size_t)--queued * sizeof(*queue));
        LeaveCriticalSection(&lock);
        if (!fn) return;
        fn(a);
    }
}

static DWORD WINAPI ui_thread(void *arg) {
    (void)arg;
    while (posted) {
        JobFn fn = NULL;
        void *a = NULL;
        EnterCriticalSection(&lock);
        if (queued) {
            fn = queue[0].fn, a = queue[0].arg;
            memmove(queue, queue + 1, (size_t)--queued * sizeof(*queue));
        }
        LeaveCriticalSection(&lock);
        if (fn) fn(a);
        else WaitForSingleObject(posted, INFINITE);
    }
    return 0;
}

static void level_now(void *arg) { ai_set((AiLevel)(intptr_t)arg); }
static void renew_now(void *none) { (void)none, ai_new_password(); }
static void raise(void *event) { SetEvent(event); }
static void on_ui(JobFn fn, void *arg) { /* and waits for it */
    HANDLE done = CreateEventW(NULL, FALSE, FALSE, NULL);
    ui_post(fn, arg);
    ui_post(raise, done);
    WaitForSingleObject(done, INFINITE);
    CloseHandle(done);
}

static char kept_password[60];
static double kept_port = 47400;
const char *setting(const char *key, const char *fallback) { return !strcmp(key, "ai.password") && *kept_password ? kept_password : fallback; }
double setting_num(const char *key, double fallback) { return !strcmp(key, "ai.port") ? kept_port : fallback; }
void setting_set(const char *key, const char *value) { if (!strcmp(key, "ai.password")) k_strlcpy(kept_password, value, sizeof(kept_password)); }
void setting_set_num(const char *key, double v) { if (!strcmp(key, "ai.port")) kept_port = v; }
void app_log(const char *fmt, ...) { (void)fmt; }
const char *tr(StringId id) { (void)id; return "{0} {1}"; }
const char *tr_fill(char *buf, size_t size, const char *text, const char *a0, const char *a1) { (void)text; snprintf(buf, size, "%s %s", a0, a1); return buf; }
const wchar_t *path_data_dir(void) {
    static wchar_t dir[60];
    if (!*dir) swprintf(dir, 60, L"ai-test-%lu", GetCurrentProcessId());
    return dir;
}
void document_release_later(Document *d) { (void)d; }
void talk_step(void) {}
static volatile LONG taken;
int talk_taken(void) { return taken != 0; }
void share_track(void) {}
long share_moment(void) { return 7; }
void share_seek(Share *s) { (void)s; }
void share_find_quote(Share *s) { (void)s; }
void share_talking(Share *s) { s->waited = 0; }
void share_answer(Share *s) { (void)s; }
void share_finish(Share *s) {
    if (slow) Sleep((DWORD)slow);
    InterlockedIncrement(&answered);
    k_buf_str(&s->text, "{\"secret\": \"THE-TEXT\"}");
}

/* ---- a client by HTTP ---- */

typedef struct Got { int code; char *all; } Got;

static SOCKET reach(void) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)kept_port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!connect(s, (struct sockaddr *)&a, sizeof(a))) return s;
    closesocket(s);
    return INVALID_SOCKET;
}

static Got raw(const char *request) {
    Got g = {0, NULL};
    KBuf b = {0};
    char part[4096];
    int n;
    SOCKET s = reach();
    if (s == INVALID_SOCKET) return g;
    send(s, request, (int)strlen(request), 0);
    while ((n = recv(s, part, sizeof(part), 0)) > 0) k_buf_append(&b, part, (size_t)n);
    closesocket(s);
    g.all = k_buf_cstr(&b);
    if (b.len > 12) g.code = atoi(g.all + 9);
    return g;
}

static Got ask(const char *method, const char *path, const char *more, const char *body) {
    KBuf b = {0};
    k_buf_fmt(&b, "%s %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nAgent: Test\r\nContent-Length: %d\r\n%s\r\n%s", method, path, (int)kept_port, (int)strlen(body), more, body);
    Got g = raw(k_buf_cstr(&b));
    k_buf_free(&b);
    return g;
}

static char *key(void) {
    static char h[120];
    snprintf(h, sizeof(h), "Authorization: Bearer %s\r\n", ai_password());
    return h;
}

/* The code that comes, and that the answer has some words. */
static int says(Got g, int code, const char *words) {
    int ok = g.code == code && g.all && strstr(g.all, words);
    if (!ok) printf("  got %d: %.300s\n", g.code, g.all ? g.all : "nothing");
    k_free(g.all);
    return ok;
}

static int secret(Got g) {
    int is = g.all && strstr(g.all, "THE-TEXT");
    k_free(g.all);
    return is;
}

static int open_soon(void) {
    for (int i = 0; i < 100 && !http_port(); i++) Sleep(20);
    return http_port() != 0;
}

/* ---- who may come in ---- */

static void doors(void) {
    CHECK(strlen(ai_password()) == 23);
    CHECK(says(ask("GET", "/", key(), ""), 200, "WHAT IS EXPECTED OF YOU"));
    CHECK(says(ask("GET", "/tools", key(), ""), 200, "\"listen\""));
    CHECK(says(ask("GET", "/tools", "", ""), 401, "wrong_password"));
    CHECK(says(ask("GET", "/tools", "Authorization: Bearer \r\n", ""), 401, "wrong_password"));
    CHECK(says(ask("GET", "/tools", "Authorization: Bearer aaaaa-aaaaa-aaaaa-aaaaa\r\n", ""), 401, "wrong_password"));
    char more[300];
    snprintf(more, sizeof(more), "%sx", key()); /* a longer one that starts well */
    char *end = strstr(more, "\r\n");
    strcpy(end, "x\r\n");
    CHECK(says(ask("GET", "/tools", more, ""), 401, "wrong_password"));
    snprintf(more, sizeof(more), "X-Password: %s\r\n", ai_password());
    CHECK(says(ask("GET", "/tools", more, ""), 200, "tools"));
    snprintf(more, sizeof(more), "%sOrigin: https://example.com\r\n", key());
    CHECK(says(ask("GET", "/tools", more, ""), 403, "forbidden"));
    snprintf(more, sizeof(more), "GET /tools HTTP/1.1\r\nHost: example.com\r\n%s\r\n", key());
    CHECK(says(raw(more), 403, "forbidden"));
    snprintf(more, sizeof(more), "GET /tools HTTP/1.1\r\n%s\r\n", key());
    CHECK(says(raw(more), 403, "forbidden"));
}

static void malformed(void) {
    char more[300];
    CHECK(says(ask("DELETE", "/", key(), ""), 405, "bad_request"));
    CHECK(says(ask("GET", "/nothing", key(), ""), 404, "not_found"));
    CHECK(says(ask("GET", "/tools/look?page=1", key(), ""), 400, "bad_request"));
    CHECK(says(ask("GET", "/images/99.png", key(), ""), 404, "not_found"));
    CHECK(says(ask("GET", "/images/-1", key(), ""), 404, "not_found"));
    CHECK(says(ask("POST", "/tools/nothing", key(), ""), 404, "not_found"));
    CHECK(says(ask("POST", "/tools/look", key(), "{\"a\":"), 400, "bad_json"));
    CHECK(says(ask("POST", "/tools/look", key(), "[1]"), 400, "bad_json"));
    CHECK(says(ask("POST", "/tools/look", key(), "{\"page\": 1}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/read_text", key(), "{\"page\": \"1\"}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/read_text", key(), "{\"page\": 1.5}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/read_text", key(), "{\"what\": \"page document\"}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/read_text", key(), "{\"page\": null}"), 200, "secret"));
    CHECK(says(ask("POST", "/tools/mark", key(), "{\"area\": [90, 0, 20, 10]}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/mark", key(), "{\"area\": [1, 2, 3]}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/mark", key(), "{\"until\": \"x\"}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/reply", key(), "{\"options\": [\"a\",\"b\",\"c\",\"d\",\"e\"]}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/reply", key(), "{\"options\": [\"a|b\"]}"), 200, "bad_argument"));
    CHECK(says(ask("POST", "/tools/look", key(), "\xEF\xBB\xBF{}"), 200, "secret"));
    snprintf(more, sizeof(more), "POST /tools/look HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n%sTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", (int)kept_port, key());
    CHECK(says(raw(more), 411, "bad_request"));
    snprintf(more, sizeof(more), "POST /tools/look HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n%sContent-Length: 99999999\r\n\r\n", (int)kept_port, key());
    CHECK(says(raw(more), 413, "bad_request"));
    Got g = raw("\r\n\r\n\r\n");
    CHECK(g.code == 0);
    k_free(g.all);
    char *deep = k_alloc(60001);
    memset(deep, '[', 60000), deep[60000] = 0;
    CHECK(says(ask("POST", "/tools/look", key(), deep), 400, "bad_json"));
    k_free(deep);
    CHECK(says(ask("GET", "/tools", key(), ""), 200, "tools")); /* still there */
}

/* ---- the protocol ---- */

static char *call(void *user, const char *line, const KJson *params) { (void)user, (void)line, (void)params; return NULL; }

static int told(const char *line, const char *words) {
    KBuf b = {0};
    char client[80] = "Agent";
    KArena a = {0};
    mcp_message(line, strlen(line), client, call, NULL, &b);
    char *s = k_buf_cstr(&b);
    int ok = words ? k_json_parse(&a, s, b.len) && strstr(s, words) : !b.len;
    if (!ok) printf("  got: %.300s\n", s);
    k_arena_free(&a);
    k_buf_free(&b);
    return ok;
}

static void protocol(void) {
    CHECK(told("{", "-32700"));
    CHECK(told("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", NULL));
    CHECK(told("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"resources/list\"}", "-32601"));
    CHECK(told("{\"jsonrpc\":\"2.0\",\"id\":\"x\\\"y\",\"method\":\"ping\"}", "\"id\":\"x\\\"y\",\"result\":{}"));
    CHECK(told("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\"}}", "\"protocolVersion\":\"2024-11-05\""));
    CHECK(told("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"1900-01-01\"}}", "\"protocolVersion\":\"2025-06-18\""));
    CHECK(told("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}", "\"look\""));
    CHECK(told("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"nothing\"}}", "-32602"));
    CHECK(told("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"look\"}}", "unavailable")); /* nobody there */
    CHECK(says(ask("POST", "/mcp", key(), "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"look\"}}"), 200, "\"isError\":false"));
    CHECK(says(ask("POST", "/mcp", key(), "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}"), 202, ""));
    CHECK(says(ask("GET", "/mcp", key(), ""), 405, "bad_request"));
}

/* ---- what is told of the tools is true ---- */

static char *load(const char *path) {
    FILE *f = fopen(path, "rb");
    KBuf b = {0};
    char part[4096];
    size_t n;
    if (!f) return NULL;
    while ((n = fread(part, 1, sizeof(part), f)) > 0) k_buf_append(&b, part, n);
    fclose(f);
    return k_buf_cstr(&b);
}

static void tools_told(void) {
    char *manual = load("docs/ai-mode-reference.md"), s[200];
    static const char *const sources[] = {"share.c", "share_args.c", "share_part.c", "share_text.c", "share_library.c", "serve.c", "http.c"};
    CHECK(manual != NULL);
    if (!manual) return;
    for (int i = 0; i < tool_count; i++) {
        KArena a = {0};
        const KJson *j = k_json_parse(&a, tools[i], strlen(tools[i])), *all = k_json_get(k_json_get(j, "inputSchema"), "properties");
        const char *name = k_json_str(j, "name", "?");
        CHECK(j != NULL);
        CHECK(strlen(k_json_str(j, "description", "")) < 2048); /* some programs cut there */
        const KJson *need = k_json_get(k_json_get(j, "inputSchema"), "required");
        for (const KJson *r = need ? need->child : NULL; r; r = r->next) CHECK(k_json_get(all, r->str) != NULL);
        snprintf(s, sizeof(s), "\n### `%s`\n", name);
        CHECK(strstr(manual, s) != NULL);
        char *part = strstr(manual, s), *next = part ? strstr(part + 5, "\n### `") : NULL;
        if (i == tool_first_part) CHECK(!strcmp(name, "listen"));
        for (const KJson *p = all ? all->child : NULL; p; p = p->next) { /* each one is accepted, and is in its part of the manual */
            Share q;
            KArena b = {0};
            memset(&q, 0, sizeof(q));
            snprintf(s, sizeof(s), "{\"%s\": null}", p->key);
            q.tool = name, q.args = k_json_parse(&b, s, strlen(s));
            CHECK(share_check(&q));
            k_buf_free(&q.text);
            k_arena_free(&b);
            snprintf(s, sizeof(s), "`%s`", p->key);
            char *at = part ? strstr(part, s) : NULL;
            if (!at || (next && at > next)) printf("  %s of %s is not in the manual\n", p->key, name);
            CHECK(at && (!next || at < next));
        }
        k_arena_free(&a);
    }
    for (int i = 0; i < K_COUNT(sources); i++) { /* and so is each error */
        snprintf(s, sizeof(s), "app/src/ai/%s", sources[i]);
        char *c = load(s);
        CHECK(c != NULL);
        for (char *p = c; p && (p = strstr(p, "refuse(")); p++) {
            char *q = strchr(p, '"'), *line = strchr(p, '\n'), word[80];
            if (!q || q > line) continue;
            if (q[1] >= '0' && q[1] <= '9') q = strchr(strchr(q + 1, '"') + 1, '"'); /* in http.c, its code goes first */
            snprintf(word, sizeof(word), "`%.*s`", (int)strcspn(q + 1, "\""), q + 1);
            if (!strstr(manual, word)) printf("  %s is not in the manual\n", word);
            CHECK(strstr(manual, word) != NULL);
        }
        k_free(c);
    }
    k_free(manual);
}

static void only_look(void) {
    on_ui(level_now, (void *)AI_LOOK);
    CHECK(says(ask("GET", "/", key(), ""), 200, "MODE: look."));
    for (int i = 1; i < tool_count; i++) {
        KArena a = {0};
        char path[80];
        const char *name = k_json_str(k_json_parse(&a, tools[i], strlen(tools[i])), "name", "?");
        snprintf(path, sizeof(path), "/tools/%s", name);
        if (strcmp(name, "wait_for_change")) CHECK(says(ask("POST", path, key(), ""), 200, i >= tool_first_part ? "look_only" : "secret"));
        k_arena_free(&a);
    }
    on_ui(level_now, (void *)AI_PART);
    CHECK(says(ask("GET", "/", key(), ""), 200, "MODE: take_part."));
}

/* ---- at the same time ---- */

typedef struct Try { const char *path, *body; char key[120]; Got g; ULONGLONG took; } Try;

static DWORD WINAPI trying(void *arg) {
    Try *t = arg;
    ULONGLONG at = GetTickCount64();
    t->g = ask("POST", t->path, t->key, t->body);
    t->took = GetTickCount64() - at;
    return 0;
}

static void start(Try *t, HANDLE *h, int n, const char *path, const char *body) {
    for (int i = 0; i < n; i++) {
        memset(&t[i], 0, sizeof(t[i]));
        t[i].path = path, t[i].body = body;
        k_strlcpy(t[i].key, key(), sizeof(t[i].key));
        h[i] = CreateThread(NULL, 0, trying, &t[i], 0, NULL);
    }
}

static ULONGLONG finish(HANDLE *h, int n) {
    ULONGLONG at = GetTickCount64();
    CHECK(WaitForMultipleObjects((DWORD)n, h, TRUE, 20000) == WAIT_OBJECT_0);
    for (int i = 0; i < n; i++) CloseHandle(h[i]);
    return GetTickCount64() - at;
}

static void together(void) {
    Try t[12];
    HANDLE h[12];
    start(t, h, 12, "/tools/look", "");
    finish(h, 12);
    for (int i = 0; i < 12; i++) CHECK(secret(t[i].g));
    /* a question wakes those who listen, and only it does */
    start(t, h, 4, "/tools/listen", "{\"seconds\": 15}");
    Sleep(400);
    CHECK(ai_agent() == AGENT_LISTENING);
    CHECK(WaitForMultipleObjects(4, h, FALSE, 0) == WAIT_TIMEOUT);
    talk_news = 1;
    CHECK(finish(h, 4) < 1500);
    talk_news = 0;
    for (int i = 0; i < 4; i++) CHECK(secret(t[i].g));
    CHECK(ai_agent() == AGENT_THINKING);
    /* between one listening and the next it is still said to listen, until it does something else */
    CHECK(secret(ask("POST", "/tools/listen", key(), "{\"seconds\": 1}")));
    Sleep(100);
    CHECK(ai_agent() == AGENT_LISTENING);
    CHECK(secret(ask("POST", "/tools/look", key(), "")));
    CHECK(ai_agent() == AGENT_THINKING);
    /* who waits for changes does not get questions */
    start(t, h, 1, "/tools/wait_for_change", "{\"seconds\": 1}");
    Sleep(300);
    CHECK(ai_agent() == AGENT_FOLLOWING);
    finish(h, 1);
    Sleep(100);
    CHECK(ai_agent() == AGENT_THINKING);
}

/* ---- how to connect ---- */

static void connecting(void) {
    KBuf b = {0};
    ai_connection(&b, CONNECT_TOML);
    const char *s = k_buf_cstr(&b), *command = strstr(s, "command = \""), *end = command ? strchr(command, 0x0A) : NULL;
    CHECK(!strncmp(s, "\n[mcp_servers.rida]\n", 20));
    CHECK(end && end[-1] == 0x22 && strstr(command, ":\\\\")); /* the bars of the path, twice */
    CHECK(strstr(s, "args = [\"--mcp\"") && strstr(s, "]\ntool_timeout_sec = 660\n"));
    k_buf_free(&b);
    ai_connection(&b, CONNECT_JSON);
    KArena a = {0};
    const KJson *j = k_json_get(k_json_get(k_json_parse(&a, k_buf_cstr(&b), b.len), "mcpServers"), "rida");
    CHECK(strstr(k_json_str(j, "command", ""), ".exe"));
    k_arena_free(&a);
    k_buf_free(&b);
}

/* ---- taking it back ---- */

static void taking_back(void) {
    Try t[6];
    HANDLE h[6];
    /* while they wait */
    start(t, h, 6, "/tools/listen", "{\"seconds\": 15}");
    Sleep(400);
    on_ui(level_now, (void *)AI_OFF);
    CHECK(finish(h, 6) < 1500);
    for (int i = 0; i < 6; i++) CHECK(!secret(t[i].g));
    for (int i = 0; i < 50 && http_port(); i++) Sleep(20);
    CHECK(reach() == INVALID_SOCKET);
    on_ui(level_now, (void *)AI_PART);
    CHECK(open_soon());
    CHECK(secret(ask("POST", "/tools/look", key(), "")));

    /* what was found out while it was allowed is not given: turned off, off and on
     * again, lowered, and with another password */
    for (int way = 0; way < 4; way++) {
        LONG before = answered;
        slow = 700;
        start(t, h, 3, "/tools/read_text", "");
        Sleep(300);
        if (way < 2) on_ui(level_now, (void *)AI_OFF);
        if (way == 1) on_ui(level_now, (void *)AI_PART);
        if (way == 2) on_ui(level_now, (void *)AI_LOOK);
        if (way == 3) on_ui(renew_now, NULL);
        finish(h, 3);
        slow = 0;
        CHECK(answered == before + 3); /* it was indeed being answered */
        for (int i = 0; i < 3; i++) CHECK(!secret(t[i].g));
        on_ui(level_now, (void *)AI_PART);
        for (int i = 0; i < 100 && !secret(ask("POST", "/tools/look", key(), "")); i++) Sleep(20);
    }
    char old[120];
    k_strlcpy(old, key(), sizeof(old));
    on_ui(renew_now, NULL);
    CHECK(strcmp(old, key()) != 0);
    CHECK(says(ask("GET", "/tools", old, ""), 401, "wrong_password"));
    CHECK(says(ask("GET", "/tools", key(), ""), 200, "tools"));
}

/* ---- the pipe of --mcp ---- */

static HANDLE knock(void) {
    wchar_t name[120];
    pipe_name(name, K_COUNT(name));
    for (int i = 0; i < 1000; i++) {
        HANDLE h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) return h;
        Sleep(20);
    }
    return INVALID_HANDLE_VALUE;
}

static char *by_pipe(const char *tool) {
    char line[300];
    size_t n;
    HANDLE h = knock();
    snprintf(line, sizeof(line), "{\"client\":\"Test\",\"call\":{\"params\":{\"name\":\"%s\"}}}", tool);
    char *r = pipe_write(h, line, strlen(line)) ? pipe_read(h, &n) : NULL;
    CloseHandle(h);
    return r;
}

static void pipes(void) {
    HANDLE mute[8];
    char *r = by_pipe("look");
    CHECK(r && strstr(r, "THE-TEXT"));
    k_free(r);
    HANDLE h = knock(); /* not even JSON */
    size_t n;
    CHECK(pipe_write(h, "???", 3));
    r = pipe_read(h, &n);
    CHECK(!r || !strstr(r, "THE-TEXT"));
    k_free(r);
    CloseHandle(h);
    /* as many as are attended at once, which come in and say nothing */
    for (int i = 0; i < 8; i++) CHECK((mute[i] = knock()) != INVALID_HANDLE_VALUE);
    Sleep(200);
    ULONGLONG at = GetTickCount64();
    r = by_pipe("look");
    at = GetTickCount64() - at;
    CHECK(r && strstr(r, "THE-TEXT"));
    CHECK(at < 14000);
    printf("with every place taken by silent clients, the next one waited %.1f s\n", (double)at / 1000);
    k_free(r);
    for (int i = 0; i < 8; i++) CloseHandle(mute[i]);
    on_ui(level_now, (void *)AI_OFF);
    Sleep(400);
    wchar_t name[120];
    pipe_name(name, K_COUNT(name));
    CHECK(CreateFileW(name, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE);
}

/* ---- the app closes while agents listen ---- */

static DWORD WINAPI listening_by_pipe(void *out) {
    *(char **)out = by_pipe("listen");
    return 0;
}

static void stop_now(void *took) {
    ULONGLONG at = GetTickCount64();
    ai_stop();
    *(volatile ULONGLONG *)took = GetTickCount64() - at + 1;
}

static void ending(void) {
    Try t[3];
    HANDLE h[4];
    char *r = NULL;
    volatile ULONGLONG took = 0;
    wchar_t name[120];
    on_ui(level_now, (void *)AI_PART);
    CHECK(open_soon());
    start(t, h, 3, "/tools/listen", "{\"seconds\": 60}");
    h[3] = CreateThread(NULL, 0, listening_by_pipe, &r, 0, NULL);
    Sleep(500);
    CHECK(ai_agent() == AGENT_LISTENING);
    on_ui(stop_now, (void *)&took);
    for (int i = 0; i < 300 && !took; i++) Sleep(10); /* ai_stop attends what is posted, so on_ui comes back before */
    CHECK(took < 1000);
    CHECK(finish(h, 4) < 1000);
    for (int i = 0; i < 3; i++) CHECK(says(t[i].g, 200, "has closed"));
    CHECK(r && strstr(r, "has closed"));
    k_free(r);
    CHECK(!http_busy() && !http_port());
    CHECK(reach() == INVALID_SOCKET);
    pipe_name(name, K_COUNT(name));
    CHECK(CreateFileW(name, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE);
    printf("with four listening, it closed in %d ms\n", (int)took);
}

int main(void) {
    WSADATA w;
    setvbuf(stdout, NULL, _IONBF, 0);
    WSAStartup(MAKEWORD(2, 2), &w);
    InitializeCriticalSection(&lock);
    posted = CreateEventW(NULL, FALSE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, ui_thread, NULL, 0, NULL));
    CHECK(reach() == INVALID_SOCKET); /* nothing is open until it is turned on */
    on_ui(level_now, (void *)AI_PART);
    CHECK(open_soon());
    if (http_port()) {
        kept_port = http_port();
        doors();
        malformed();
        protocol();
        tools_told();
        only_look();
        together();
        connecting();
        taking_back();
        pipes();
        ending();
    }
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
