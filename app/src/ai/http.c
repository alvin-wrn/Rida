/*
 * The server that agents reach with any tool that makes HTTP requests.
 *
 * Only this computer can connect, and nothing is answered without the password.
 * A page open in a browser is in this computer too: it cannot know the password,
 * and what comes from one (Origin), or through another name (Host), is refused
 * even with it.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>

#include "ai/ai.h"
#include "ai/mcp_tools.h"
#include "ai/serve.h"
#include "core/log.h"
#include "core/jobs.h"
#include "core/settings.h"

#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>

#define FIRST_PORT 47320
#define HEAD 16384
#define BODY (1u << 20)
#define AT_ONCE 16
#define PICTURES 8
#define PATIENCE 15000 /* ms that somebody may be silent */

static volatile LONG on, running, port, attending;
static volatile SOCKET door = INVALID_SOCKET;
static int wanted;

int http_port(void) { return (int)port; }

/* ---- pictures, to be fetched apart ---- */

static struct { int no; u8 *data; size_t n; int jpeg; } pictures[PICTURES];
static SRWLOCK pictures_lock = SRWLOCK_INIT;
static int picture_no;

static int keep_picture(Share *s) {
    AcquireSRWLockExclusive(&pictures_lock);
    int no = ++picture_no, i = no % PICTURES;
    k_free(pictures[i].data);
    pictures[i].no = no, pictures[i].data = s->image, pictures[i].n = s->nimage, pictures[i].jpeg = s->jpeg;
    s->image = NULL;
    ReleaseSRWLockExclusive(&pictures_lock);
    return no;
}

static void drop_pictures(void) {
    AcquireSRWLockExclusive(&pictures_lock);
    for (int i = 0; i < PICTURES; i++) k_free(pictures[i].data), pictures[i].data = NULL, pictures[i].no = 0;
    ReleaseSRWLockExclusive(&pictures_lock);
}

/* ---- a request ---- */

typedef struct Request {
    SOCKET s;
    char *head;            /* the headers, one after another, each ending in 0 */
    char method[8], path[200];
    char *body;
    size_t nbody;
    char password[64];     /* what was good when it came */
} Request;

static int send_all(SOCKET s, const void *data, size_t n) {
    for (const char *p = data; n;) {
        int did = send(s, p, (int)K_MIN(n, (size_t)1 << 20), 0);
        if (did <= 0) return 0;
        p += did, n -= (size_t)did;
    }
    return 1;
}

static void answer(Request *q, const char *status, const char *type, const void *data, size_t n) {
    char h[400];
    int k = snprintf(h, sizeof(h), "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %llu\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n",
                     status, type, (unsigned long long)n);
    if (send_all(q->s, h, (size_t)k) && n) send_all(q->s, data, n);
}

#define JSON "application/json; charset=utf-8"

static void refuse(Request *q, const char *status, const char *code, const char *message) {
    Share s;
    memset(&s, 0, sizeof(s));
    share_refuse(&s, code, message);
    k_buf_byte(&s.text, '\n');
    answer(q, status, JSON, s.text.data, s.text.len);
    k_buf_free(&s.text);
}

static const char *header(const Request *q, const char *name) {
    size_t n = strlen(name);
    for (const char *p = q->head; *p; p += strlen(p) + 1)
        if (!k_strnicmp(p, name, n) && p[n] == ':') {
            p += n + 1;
            while (*p == ' ' || *p == '\t') p++;
            return p;
        }
    return NULL;
}

/* 1 = there it is, 0 = answered, or nobody there. */
static int receive(Request *q) {
    KBuf b = {0};
    char part[4096];
    size_t end = 0;
    ULONGLONG late = GetTickCount64() + 2 * PATIENCE; /* for whoever sends a letter at a time */
    while (!end) {
        int n = recv(q->s, part, sizeof(part), 0);
        if (n <= 0 || GetTickCount64() > late || b.len + (size_t)n > HEAD + BODY) goto bad;
        size_t from = b.len > 3 ? b.len - 3 : 0;
        k_buf_append(&b, part, (size_t)n);
        for (size_t i = from; i + 4 <= b.len && !end; i++)
            if (!memcmp(b.data + i, "\r\n\r\n", 4)) end = i + 4;
        if (!end && b.len > HEAD) goto bad;
    }
    q->head = k_alloc(end + 2);
    size_t o = 0;
    int first = 1;
    for (size_t i = 0; i + 2 < end;) {
        size_t k = i;
        while (b.data[k] != '\r' && k + 1 < end) k++;
        if (first) {
            char line[260];
            size_t n = K_MIN(k - i, sizeof(line) - 1);
            memcpy(line, b.data + i, n);
            line[n] = 0;
            if (sscanf(line, "%7s %199s", q->method, q->path) != 2) goto bad;
            first = 0;
        } else if (k > i) {
            memcpy(q->head + o, b.data + i, k - i);
            o += k - i;
            q->head[o++] = 0;
        }
        i = k + 2;
    }
    q->head[o] = 0;
    const char *length = header(q, "Content-Length"), *expect = header(q, "Expect");
    if (header(q, "Transfer-Encoding")) {
        refuse(q, "411 Length Required", "bad_request", "Send the body with Content-Length, not in chunks.");
        goto bad;
    }
    unsigned long want = length ? strtoul(length, NULL, 10) : 0;
    if (want > BODY) {
        refuse(q, "413 Payload Too Large", "bad_request", "The body is too long.");
        goto bad;
    }
    if (expect && b.len - end < want) send_all(q->s, "HTTP/1.1 100 Continue\r\n\r\n", 25);
    while (b.len - end < want) {
        int n = recv(q->s, part, sizeof(part), 0);
        if (n <= 0 || GetTickCount64() > late) goto bad;
        k_buf_append(&b, part, (size_t)n);
    }
    q->nbody = want;
    q->body = k_alloc(want + 1);
    memcpy(q->body, b.data + end, want);
    q->body[want] = 0;
    k_buf_free(&b);
    return 1;
bad:
    k_buf_free(&b);
    return 0;
}

/* It takes the same time wherever the first difference is. */
static int same(const char *a, const char *b) {
    size_t n = strlen(a), m = strlen(b);
    unsigned d = n != m;
    for (size_t i = 0; i < n; i++) d |= (unsigned)(u8)a[i] ^ (unsigned)(u8)(m ? b[i % m] : 0);
    return !d;
}

static int allowed(Request *q) {
    const char *host = header(q, "Host"), *who = header(q, "Authorization"), *plain = header(q, "X-Password");
    char a[40], b[40];
    snprintf(a, sizeof(a), "127.0.0.1:%ld", port);
    snprintf(b, sizeof(b), "localhost:%ld", port);
    if (header(q, "Origin") || !host || (k_stricmp(host, a) && k_stricmp(host, b))) {
        refuse(q, "403 Forbidden", "forbidden", "Only programs of this computer can ask, at 127.0.0.1, and never web pages.");
        return 0;
    }
    if (who && !k_strnicmp(who, "Bearer ", 7)) plain = who + 7;
    if (plain && *q->password && same(plain, q->password)) return 1;
    Sleep(300);
    refuse(q, "401 Unauthorized", "wrong_password", "Every request needs the header `Authorization: Bearer PASSWORD`. The person finds the password in R\xC4\xAB" "d\xC4\x81, in Settings > AI Mode; it may have been renewed. Ask them for it.");
    return 0;
}

/* Still connected, and nobody has renewed the password. */
static int alive(void *user) {
    Request *q = user;
    char c;
    fd_set set;
    struct timeval none = {0, 0};
    if (!on || strcmp(q->password, ai_password())) return 0;
    FD_ZERO(&set);
    FD_SET(q->s, &set);
    if (select(0, &set, NULL, NULL, &none) <= 0) return 1;
    return recv(q->s, &c, 1, MSG_PEEK) > 0;
}

/* ---- what can be asked ---- */

static void agent_name(const Request *q, char out[80]) {
    const char *name = header(q, "Agent");
    size_t n = 0;
    for (; name && *name && n < 40; name++)
        if ((u8)*name >= ' ') out[n++] = *name;
    while (n && ((u8)out[n - 1] & 0x80) && name && ((u8)*name & 0xC0) == 0x80) n--; /* cut in the middle of a letter */
    out[n] = 0;
    if (!n) k_strlcpy(out, "Agent", 80);
}

static void tool(Request *q, const char *name) {
    KArena a = {0};
    const KJson *args = NULL;
    char client[80];
    const char *body = q->body;
    size_t n = q->nbody;
    Share s;
    if (n >= 3 && !memcmp(body, "\xEF\xBB\xBF", 3)) body += 3, n -= 3;
    agent_name(q, client);
    if (!mcp_has_tool(name)) {
        refuse(q, "404 Not Found", "not_found", "There is no such tool. GET /tools lists them.");
        return;
    }
    if (n) args = k_json_parse(&a, body, n);
    if (n && (!args || args->type != K_JSON_OBJECT)) {
        refuse(q, "400 Bad Request", "bad_json", "The body has to be a JSON object in UTF-8 with the arguments, such as {\"page\": 3}, or nothing.");
        k_arena_free(&a);
        return;
    }
    if (!strcmp(name, "guide")) {
        KBuf b = {0};
        mcp_guide(&b);
        answer(q, "200 OK", "text/markdown; charset=utf-8", b.data, b.len);
        k_buf_free(&b);
    } else {
        serve(&s, client, name, args, alive, q);
        if (s.image && s.text.len && s.text.data[s.text.len - 1] == '}') {
            s.text.len--;
            k_buf_fmt(&s.text, ", \"image_url\": \"http://127.0.0.1:%ld/images/%d.%s\"}", port, keep_picture(&s), s.jpeg ? "jpg" : "png");
        }
        k_buf_byte(&s.text, '\n');
        answer(q, "200 OK", JSON, s.text.data, s.text.len);
        serve_free(&s);
    }
    k_arena_free(&a);
}

static void picture(Request *q, int no) {
    u8 *data = NULL;
    size_t n = 0;
    int jpeg = 0;
    AcquireSRWLockShared(&pictures_lock);
    for (int i = 0; i < PICTURES; i++)
        if (no > 0 && pictures[i].no == no) {
            n = pictures[i].n, jpeg = pictures[i].jpeg;
            data = k_alloc(n);
            memcpy(data, pictures[i].data, n);
        }
    ReleaseSRWLockShared(&pictures_lock);
    if (data) answer(q, "200 OK", jpeg ? "image/jpeg" : "image/png", data, n);
    else refuse(q, "404 Not Found", "not_found", "That picture is no longer kept: only the last 8 are. Call `see` again.");
    k_free(data);
}

static void welcome(Request *q) {
    KBuf b = {0};
    char client[80];
    Share s;
    agent_name(q, client);
    k_buf_fmt(&b, ai_level() == AI_PART ? welcome_part : welcome_look, port);
    serve(&s, client, "look", NULL, alive, q);
    k_buf_str(&b, "\n\nWHAT THEY HAVE IN FRONT OF THEM NOW (the answer of `look`)\n");
    k_buf_append(&b, s.text.data, s.text.len);
    k_buf_byte(&b, '\n');
    serve_free(&s);
    answer(q, "200 OK", "text/plain; charset=utf-8", b.data, b.len);
    k_buf_free(&b);
}

typedef struct Caller { Request *q; char *client; } Caller;

static char *call(void *user, const char *line, const KJson *params) {
    Caller *c = user;
    Share s;
    KBuf b = {0};
    (void)line;
    serve(&s, c->client, k_json_str(params, "name", ""), k_json_get(params, "arguments"), alive, c->q);
    mcp_result(&b, &s);
    serve_free(&s);
    return k_buf_cstr(&b);
}

/* The same protocol of `--mcp`, for programs that take the address of a server. */
static void mcp(Request *q) {
    static char last[80] = "Agent"; /* a name is only given on connecting */
    static SRWLOCK lock = SRWLOCK_INIT;
    char client[80];
    KBuf b = {0};
    AcquireSRWLockShared(&lock);
    memcpy(client, last, sizeof(client));
    ReleaseSRWLockShared(&lock);
    if (header(q, "Agent")) agent_name(q, client);
    Caller c = {q, client};
    mcp_message(q->body, q->nbody, client, call, &c, &b);
    AcquireSRWLockExclusive(&lock);
    memcpy(last, client, sizeof(last));
    ReleaseSRWLockExclusive(&lock);
    if (b.len) answer(q, "200 OK", "application/json", b.data, b.len);
    else answer(q, "202 Accepted", "application/json", "", 0);
    k_buf_free(&b);
}

static void route(Request *q) {
    int post = !strcmp(q->method, "POST"), get = !strcmp(q->method, "GET");
    char *p = q->path;
    size_t n = strlen(p);
    if (!get && !post) {
        refuse(q, "405 Method Not Allowed", "bad_request", "Use GET or POST.");
        return;
    }
    if (strchr(p, '?')) {
        refuse(q, "400 Bad Request", "bad_request", "Arguments go in the body of a POST, as JSON, not in the address.");
        return;
    }
    if (n > 1 && p[n - 1] == '/') p[n - 1] = 0;
    if (!strcmp(p, "/mcp")) {
        if (post) mcp(q);
        else refuse(q, "405 Method Not Allowed", "bad_request", "This address is for MCP clients, with POST.");
    } else if (!strcmp(p, "/")) {
        welcome(q);
    } else if (!strcmp(p, "/guide")) {
        tool(q, "guide");
    } else if (!strcmp(p, "/tools")) {
        KBuf b = {0};
        for (int i = 0; i < tool_count; i++) k_buf_str(&b, i ? ",\n" : "{\"tools\":[\n"), k_buf_str(&b, tools[i]);
        k_buf_str(&b, "\n]}\n");
        answer(q, "200 OK", JSON, b.data, b.len);
        k_buf_free(&b);
    } else if (!strncmp(p, "/tools/", 7)) {
        tool(q, p + 7);
    } else if (!strncmp(p, "/images/", 8)) {
        picture(q, atoi(p + 8));
    } else {
        refuse(q, "404 Not Found", "not_found", "There is GET / (start here), GET /guide (the manual), GET /tools, POST /tools/NAME, GET /images/N and POST /mcp.");
    }
}

static DWORD WINAPI visitor(void *arg) {
    Request q;
    DWORD patience = PATIENCE;
    memset(&q, 0, sizeof(q));
    q.s = (SOCKET)(uintptr_t)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    setsockopt(q.s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&patience, sizeof(patience));
    setsockopt(q.s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&patience, sizeof(patience));
    k_strlcpy(q.password, ai_password(), sizeof(q.password));
    if (receive(&q) && on && allowed(&q)) route(&q);
    shutdown(q.s, SD_SEND);
    closesocket(q.s);
    k_free(q.head);
    k_free(q.body);
    CoUninitialize();
    InterlockedDecrement(&attending);
    return 0;
}

/* ---- the door ---- */

static void opened(void *arg) {
    if (arg) setting_set_num("ai.port", (double)(intptr_t)arg);
}

static SOCKET listen_at(int p) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a;
    int yes = 1;
    if (s == INVALID_SOCKET) return s;
    SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&yes, sizeof(yes));
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)p);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!bind(s, (struct sockaddr *)&a, sizeof(a)) && !listen(s, 16)) return s;
    closesocket(s);
    return INVALID_SOCKET;
}

static DWORD WINAPI keeper(void *arg) {
    WSADATA w;
    (void)arg;
    if (WSAStartup(MAKEWORD(2, 2), &w)) goto end;
    while (on) {
        SOCKET s = listen_at(wanted);
        for (int i = 0; i < 40 && s == INVALID_SOCKET; i++)
            if ((s = listen_at(FIRST_PORT + i)) != INVALID_SOCKET) wanted = FIRST_PORT + i;
        if (s == INVALID_SOCKET) {
            app_log("AI Mode: no port could be opened, error %d", WSAGetLastError());
            break;
        }
        door = s;
        InterlockedExchange(&port, wanted);
        ui_post(opened, (void *)(intptr_t)wanted);
        app_log("AI Mode: listening at 127.0.0.1:%d", wanted);
        while (on) {
            SOCKET c = accept(s, NULL, NULL);
            if (c == INVALID_SOCKET) break;
            SetHandleInformation((HANDLE)c, HANDLE_FLAG_INHERIT, 0);
            if (!on || attending >= AT_ONCE) {
                closesocket(c);
                continue;
            }
            InterlockedIncrement(&attending);
            HANDLE t = CreateThread(NULL, 0, visitor, (void *)(uintptr_t)c, 0, NULL);
            if (t) CloseHandle(t);
            else InterlockedDecrement(&attending), closesocket(c);
        }
        InterlockedExchange(&port, 0);
        if (InterlockedExchangePointer((void *volatile *)&door, (void *)INVALID_SOCKET) == (void *)s) closesocket(s);
        if (on) Sleep(300);
    }
    while (attending > 0) Sleep(20);
    WSACleanup();
end:
    InterlockedExchange(&port, 0);
    InterlockedExchange(&running, 0);
    if (on && !InterlockedExchange(&running, 1)) return keeper(NULL); /* turned on again meanwhile */
    return 0;
}

void http_start(void) {
    InterlockedExchange(&on, 1);
    if (InterlockedExchange(&running, 1)) return;
    wanted = K_CLAMP((int)setting_num("ai.port", FIRST_PORT), 1024, 65535);
    HANDLE t = CreateThread(NULL, 0, keeper, NULL, 0, NULL);
    if (t) CloseHandle(t);
    else InterlockedExchange(&running, 0);
}

int http_busy(void) { return running || attending; }

void http_stop(void) {
    InterlockedExchange(&on, 0);
    SOCKET s = (SOCKET)InterlockedExchangePointer((void *volatile *)&door, (void *)INVALID_SOCKET);
    if (s != INVALID_SOCKET) closesocket(s); /* accept gives up */
    drop_pictures();
}
