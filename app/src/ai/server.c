/* AI Mode on and off, and the pipe of `--mcp`: a thread waits at it, and another
 * one attends each question. */
#include "ai/ai.h"
#include "ai/pipe.h"
#include "ai/serve.h"
#include "ai/talk.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "ui/ui.h"

#include <ntsecapi.h>
#include <objbase.h>
#include <sddl.h>
#include <stdio.h>

#define AT_ONCE 8

static volatile LONG on, running, attending, pass, ending;
static char password[40];

int ai_on(void) { return on != 0; }
AiLevel ai_level(void) { return (AiLevel)on; }
const char *ai_password(void) { return password; }
long ai_pass(void) { return pass; }
int ai_ending(void) { return ending != 0; }

/* ---- a question ---- */

static int there(void *pipe) { return PeekNamedPipe(pipe, NULL, 0, NULL, NULL, NULL) != 0; }

/* Reading and writing in a pipe wait for the other side: this cuts them. */
static void CALLBACK too_long(void *thread, BOOLEAN fired) { (void)fired, CancelSynchronousIo(thread); }

static HANDLE limit(HANDLE thread, DWORD ms) {
    HANDLE t = NULL;
    CreateTimerQueueTimer(&t, NULL, too_long, thread, ms, 200, WT_EXECUTEDEFAULT);
    return t;
}

static void limit_end(HANDLE t) {
    if (t) DeleteTimerQueueTimer(NULL, t, INVALID_HANDLE_VALUE);
}

static DWORD WINAPI visitor(void *arg) {
    HANDLE h = arg, me = OpenThread(THREAD_TERMINATE, FALSE, GetCurrentThreadId());
    size_t n;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HANDLE t = limit(me, 10000);
    char *line = pipe_read(h, &n);
    limit_end(t);
    if (line) {
        KBuf b = {0};
        KArena a = {0};
        Share s;
        const KJson *j = k_json_parse(&a, line, n), *params = k_json_get(k_json_get(j, "call"), "params");
        serve(&s, k_json_str(j, "client", "?"), k_json_str(params, "name", ""), k_json_get(params, "arguments"), there, h);
        mcp_result(&b, &s);
        serve_free(&s);
        t = limit(me, 30000);
        if (pipe_write(h, b.data, b.len)) FlushFileBuffers(h);
        limit_end(t);
        k_buf_free(&b);
        k_arena_free(&a);
        k_free(line);
    }
    DisconnectNamedPipe(h);
    CloseHandle(h);
    if (me) CloseHandle(me);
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

static void open_doors(void) {
    if (!*password) k_strlcpy(password, setting("ai.password", ""), sizeof(password));
    if (strlen(password) < 20) ai_new_password();
    if (*password) http_start();
    if (InterlockedExchange(&running, 1)) return;
    HANDLE t = CreateThread(NULL, 0, door, NULL, 0, NULL);
    if (t) CloseHandle(t);
    else InterlockedExchange(&running, 0);
    app_log("AI Mode: on");
}

void ai_start(void) {
    int level = K_CLAMP((int)setting_num("ai.on", 0), AI_OFF, AI_PART);
    if (!level) return;
    InterlockedExchange(&on, level);
    open_doors();
}

static void close_doors(void) {
    app_log("AI Mode: off");
    http_stop();
    wchar_t name[120]; /* somebody has to knock for the thread to see it */
    pipe_name(name, K_COUNT(name));
    HANDLE h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

void ai_stop(void) {
    ULONGLONG end = GetTickCount64() + 1500;
    if (!on) return;
    InterlockedExchange(&ending, 1);
    InterlockedExchange(&on, 0);
    close_doors();
    while ((running || attending || http_busy()) && GetTickCount64() < end) {
        ui_run_posted(); /* they may be waiting for this thread */
        Sleep(5);
    }
    app_log(running || attending || http_busy() ? "AI Mode: closed without waiting for all" : "AI Mode: closed");
}

void ai_set(AiLevel level) {
    int was = (int)on;
    if (was == (int)level) return;
    setting_set_num("ai.on", level);
    InterlockedExchange(&on, (LONG)level);
    if ((int)level < was) InterlockedIncrement(&pass);
    if (level && was) return; /* only what it can do has changed */
    if (level) {
        open_doors();
        return;
    }
    close_doors();
}

/* What the agent does also changes because time goes by, without anything to
 * draw it. */
static Agent seen;
static UINT_PTR looking;

static void CALLBACK look_again(HWND none, UINT message, UINT_PTR id, DWORD time) {
    (void)none, (void)message, (void)time;
    if (ai_agent() == seen && seen > AGENT_AWAY) return;
    KillTimer(NULL, id);
    looking = 0;
    ui_redraw();
}

void ai_step(void) {
    int busy;
    seen = ai_agent();
    if (seen > AGENT_AWAY && !looking) looking = SetTimer(NULL, 0, 1000, look_again);
    talk_step();
    if (!on) return;
    share_track();
    ai_guest(&busy);
    if (busy) ui.animating = 1;
}

/* ---- how to come in ---- */

/* Twenty letters and digits that cannot be mistaken for each other: 5 bits each. */
void ai_new_password(void) {
    static const char set[] = "abcdefghjkmnpqrstuvwxyz23456789A";
    u8 r[20];
    char s[sizeof(password)];
    int n = 0;
    if (!RtlGenRandom(r, sizeof(r))) return;
    for (int i = 0; i < K_COUNT(r); i++) {
        if (i && i % 5 == 0) s[n++] = '-';
        s[n++] = set[r[i] & 31];
    }
    s[n] = 0;
    memcpy(password, s, sizeof(password));
    InterlockedIncrement(&pass);
    setting_set("ai.password", password);
}

void ai_address(char *out, size_t n) {
    *out = 0;
    if (http_port()) snprintf(out, n, "http://127.0.0.1:%d", http_port());
}

void ai_prompt(KBuf *out) {
    char address[60], s[4000];
    ai_address(address, sizeof(address));
    k_buf_str(out, tr_fill(s, sizeof(s), on == AI_PART ? T(AI_PROMPT_PART) : T(AI_PROMPT_LOOK), address, password));
}

void ai_connection(KBuf *out, AiConnection how) {
    wchar_t exe[1024], own[1024];
    GetModuleFileNameW(NULL, exe, K_COUNT(exe));
    char *u = k_wide_to_utf8(exe), *dir = NULL;
    DWORD n = GetEnvironmentVariableW(L"APPDATA", own, K_COUNT(own) - 8);
    if (n && n < K_COUNT(own) - 8) wcscat(own, L"\\Rida");
    if (_wcsicmp(own, path_data_dir())) dir = k_wide_to_utf8(path_data_dir());
    if (how == CONNECT_TOML) { /* its strings between quotes are written as those of JSON */
        k_buf_str(out, "\n[mcp_servers.rida]\ncommand = ");
        k_json_quote(out, u);
        k_buf_str(out, "\nargs = [\"--mcp\"");
        if (dir) k_buf_str(out, ", \"--data\", "), k_json_quote(out, dir);
        k_buf_str(out, "]\ntool_timeout_sec = 660\n"); /* `listen` waits up to 600 */
    } else if (how == CONNECT_JSON) {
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
