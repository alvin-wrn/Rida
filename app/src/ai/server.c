/* The side of the app: a thread waits at the pipe, and another one attends each question. */
#include "ai/ai.h"
#include "ai/pipe.h"
#include "ai/share.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "platform/window.h"
#include "ui/ui.h"

#include <objbase.h>
#include <sddl.h>

#define AT_ONCE 8

static volatile LONG on, running, attending;
static char guest[80];
static double guest_at = -100;

int ai_on(void) { return on != 0; }

const char *ai_guest(int *busy) {
    *busy = *guest && ui.time - guest_at < 2.5;
    return *guest ? guest : NULL;
}

/* ---- a question ---- */

typedef struct Question { Share s; HANDLE done; volatile LONG refs; } Question;

static void question_free(Question *q) {
    if (InterlockedDecrement(&q->refs)) return;
    if (q->s.doc) document_release_later(q->s.doc);
    k_buf_free(&q->s.text);
    k_free(q->s.image);
    CloseHandle(q->done);
    k_free(q);
}

static void on_ui(void *arg) {
    Question *q = arg;
    if (strcmp(guest, q->s.client)) app_log("AI Mode: %s is asking", q->s.client);
    k_strlcpy(guest, q->s.client, sizeof(guest));
    guest_at = ui.time;
    share_answer(&q->s);
    ui_redraw();
    SetEvent(q->done);
    question_free(q);
}

/* 2 = something is new, 1 = the time went by */
static int wait_change(const KJson *args) {
    long since = (long)k_json_num(args, "since", (double)share_moment());
    double seconds = K_CLAMP(k_json_num(args, "seconds", 20), 1, 25);
    ULONGLONG end = GetTickCount64() + (ULONGLONG)(seconds * 1000);
    while (on && share_moment() == since && GetTickCount64() < end) Sleep(100);
    return share_moment() == since ? 1 : 2;
}

static void base64(KBuf *b, const u8 *p, size_t n) {
    static const char set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    k_buf_reserve(b, n / 3 * 4 + 8);
    for (size_t i = 0; i < n; i += 3) {
        u32 v = (u32)p[i] << 16 | (i + 1 < n ? (u32)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        char c[4] = {set[v >> 18], set[v >> 12 & 63], i + 1 < n ? set[v >> 6 & 63] : '=', i + 2 < n ? set[v & 63] : '='};
        k_buf_append(b, c, 4);
    }
}

static void reply(KBuf *b, const char *text, int error, const u8 *image, size_t n, int jpeg) {
    k_buf_fmt(b, "{\"isError\":%s,\"content\":[{\"type\":\"text\",\"text\":", error ? "true" : "false");
    k_json_quote(b, text);
    k_buf_str(b, "}");
    if (image) {
        k_buf_fmt(b, ",{\"type\":\"image\",\"mimeType\":\"image/%s\",\"data\":\"", jpeg ? "jpeg" : "png");
        base64(b, image, n);
        k_buf_str(b, "\"}");
    }
    k_buf_str(b, "]}");
}

static void send_share(KBuf *out, Share *s) { reply(out, k_buf_cstr(&s->text), s->error, s->image, s->nimage, s->jpeg); }

static void send_error(KBuf *out, const char *code, const char *message) {
    Share s;
    memset(&s, 0, sizeof(s));
    share_refuse(&s, code, message);
    send_share(out, &s);
    k_buf_free(&s.text);
}

#define TRIES 40

static void attend(const char *line, size_t n, KBuf *out) {
    KArena a = {0};
    const KJson *j = k_json_parse(&a, line, n), *params = k_json_get(k_json_get(j, "call"), "params"), *args = k_json_get(params, "arguments");
    const char *tool = k_json_str(params, "name", "");
    int answered = 0, waited = 0;
    Share check;
    memset(&check, 0, sizeof(check));
    check.tool = tool, check.args = args;
    if (!share_check(&check)) {
        send_share(out, &check);
        k_buf_free(&check.text);
        k_arena_free(&a);
        return;
    }
    if (!strcmp(tool, "wait_for_change")) waited = wait_change(args);
    for (int i = 0; i < TRIES && on && !answered; i++) { /* the text of a page may take a moment to be read */
        Question *q = k_alloc(sizeof(*q));
        memset(q, 0, sizeof(*q));
        q->refs = 2;
        q->done = CreateEventW(NULL, TRUE, FALSE, NULL);
        q->s.tool = tool, q->s.args = args, q->s.waited = waited, q->s.last = i == TRIES - 1;
        k_strlcpy(q->s.client, k_json_str(j, "client", "?"), sizeof(q->s.client));
        ui_post(on_ui, q);
        while (WaitForSingleObject(q->done, 10000) != WAIT_OBJECT_0) {} /* it points to `a`, which has to stay */
        answered = !q->s.again || q->s.last;
        if (answered) {
            share_finish(&q->s);
            send_share(out, &q->s);
        }
        question_free(q);
        if (!answered) Sleep(70);
    }
    if (!answered) send_error(out, "unavailable", "The person has just turned AI Mode off. Do not insist: tell them that you can no longer see what they read.");
    k_arena_free(&a);
}
static DWORD WINAPI visitor(void *arg) {
    HANDLE h = arg;
    size_t n;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    char *line = pipe_read(h, &n);
    if (line) {
        KBuf b = {0};
        attend(line, n, &b);
        if (pipe_write(h, b.data, b.len)) FlushFileBuffers(h);
        k_buf_free(&b);
        k_free(line);
    }
    DisconnectNamedPipe(h);
    CloseHandle(h);
    CoUninitialize();
    InterlockedDecrement(&attending);
    return 0;
}

/* ---- the door ---- */

static DWORD WINAPI door(void *arg) {
    wchar_t name[120];
    PSECURITY_DESCRIPTOR sd = NULL;
    HANDLE next = NULL; /* there is always one waiting, so that nobody else can take the name */
    int first = 1;
    (void)arg;
    pipe_name(name, K_COUNT(name));
    /* only for whoever runs the app; by default everybody could read from it */
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;OW)", SDDL_REVISION_1, &sd, NULL)) goto end;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), sd, FALSE};
    while (on) {
        HANDLE h = next;
        next = NULL;
        if (!h) h = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0), PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, AT_ONCE + 2, 1 << 16, 1 << 16, 0, &sa);
        if (h == INVALID_HANDLE_VALUE) {
            app_log("AI Mode: the pipe could not be opened, error %lu", GetLastError());
            break;
        }
        first = 0;
        int came = ConnectNamedPipe(h, NULL) || GetLastError() == ERROR_PIPE_CONNECTED;
        if (!on || !came) {
            CloseHandle(h);
            continue;
        }
        next = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, AT_ONCE + 2, 1 << 16, 1 << 16, 0, &sa);
        if (next == INVALID_HANDLE_VALUE) next = NULL;
        while (attending >= AT_ONCE) Sleep(20);
        InterlockedIncrement(&attending);
        HANDLE t = CreateThread(NULL, 0, visitor, h, 0, NULL);
        if (t) CloseHandle(t);
        else InterlockedDecrement(&attending), CloseHandle(h);
    }
    if (next) CloseHandle(next);
end:
    LocalFree(sd);
    InterlockedExchange(&running, 0);
    if (on) { /* turned off and on again while this was ending */
        Sleep(200);
        if (!InterlockedExchange(&running, 1)) return door(NULL);
    }
    return 0;
}

static void open_door(void) {
    if (InterlockedExchange(&running, 1)) return;
    HANDLE t = CreateThread(NULL, 0, door, NULL, 0, NULL);
    if (t) CloseHandle(t);
    else InterlockedExchange(&running, 0);
    app_log("AI Mode: on");
}

void ai_start(void) {
    if (setting_num("ai.on", 0) == 0) return;
    InterlockedExchange(&on, 1);
    open_door();
}

void ai_set(int value) {
    if (ai_on() == !!value) return;
    setting_set_num("ai.on", value != 0);
    InterlockedExchange(&on, value != 0);
    *guest = 0;
    if (value) {
        open_door();
        return;
    }
    app_log("AI Mode: off");
    wchar_t name[120]; /* somebody has to knock for the thread to see it */
    pipe_name(name, K_COUNT(name));
    HANDLE h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

void ai_step(void) {
    int busy;
    if (!on) return;
    share_track();
    ai_guest(&busy);
    if (busy) ui.animating = 1;
}

void ai_connection(KBuf *out, int json) {
    wchar_t exe[1024], own[1024];
    GetModuleFileNameW(NULL, exe, K_COUNT(exe));
    char *u = k_wide_to_utf8(exe), *dir = NULL;
    DWORD n = GetEnvironmentVariableW(L"APPDATA", own, K_COUNT(own) - 8);
    if (n && n < K_COUNT(own) - 8) wcscat(own, L"\\Rida");
    if (_wcsicmp(own, path_data_dir())) dir = k_wide_to_utf8(path_data_dir());
    if (json) {
        k_buf_str(out, "{\n  \"mcpServers\": {\n    \"rida\": {\n      \"command\": ");
        k_json_quote(out, u);
        k_buf_str(out, ",\n      \"args\": [\"--mcp\"");
        if (dir) k_buf_str(out, ", \"--data\", "), k_json_quote(out, dir);
        k_buf_str(out, "]\n    }\n  }\n}\n");
    } else {
        k_buf_fmt(out, "claude mcp add --scope user rida -- \"%s\" --mcp", u);
        if (dir) k_buf_fmt(out, " --data \"%s\"", dir);
    }
    k_free(u);
    k_free(dir);
}
