/*
 * `Rida.exe --mcp`: the Model Context Protocol by standard input and output, a
 * JSON message in each line. It knows which tools there are; what they answer
 * comes from the app, which may be closed or have the mode off.
 */
#include "ai/ai.h"
#include "ai/mcp_tools.h"
#include "ai/pipe.h"
#include "app_version.h"
#include "kit/io.h"

#include <stdio.h>

static HANDLE out;
static char client[80] = "?";

static void send_line(KBuf *b) {
    k_buf_byte(b, '\n');
    for (size_t at = 0; at < b->len;) {
        DWORD did = 0;
        if (!WriteFile(out, b->data + at, (DWORD)K_MIN(b->len - at, 1u << 20), &did, NULL) || !did) break;
        at += did;
    }
    k_buf_free(b);
}

static void begin(KBuf *b, const KJson *id) {
    k_buf_str(b, "{\"jsonrpc\":\"2.0\",\"id\":");
    if (id && id->type == K_JSON_STRING) k_json_quote(b, id->str);
    else if (id && id->type == K_JSON_NUMBER) k_buf_fmt(b, "%.15g", id->num);
    else k_buf_str(b, "null");
}

static void answer(const KJson *id, const char *result) {
    KBuf b = {0};
    begin(&b, id);
    k_buf_str(&b, ",\"result\":");
    k_buf_str(&b, result);
    k_buf_str(&b, "}");
    send_line(&b);
}

static void fail(const KJson *id, int code, const char *why) {
    KBuf b = {0};
    begin(&b, id);
    k_buf_fmt(&b, ",\"error\":{\"code\":%d,\"message\":", code);
    k_json_quote(&b, why);
    k_buf_str(&b, "}}");
    send_line(&b);
}

static void initialize(const KJson *id, const KJson *params) {
    static const char *const known[] = {"2025-06-18", "2025-03-26", "2024-11-05"};
    const char *asked = k_json_str(params, "protocolVersion", ""), *version = known[0];
    KBuf b = {0};
    k_strlcpy(client, k_json_str(k_json_get(params, "clientInfo"), "name", "?"), sizeof(client));
    for (int i = 0; i < K_COUNT(known); i++)
        if (!strcmp(asked, known[i])) version = known[i];
    k_buf_fmt(&b, "{\"protocolVersion\":\"%s\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"rida\",\"title\":\"R\xC4\xAB" "d\xC4\x81\",\"version\":\"%s\"},\"instructions\":", version, APP_VERSION);
    k_json_quote(&b, instructions);
    k_buf_str(&b, "}");
    char *s = k_buf_cstr(&b);
    answer(id, s);
    k_free(s);
}

/* The answer of the app, or NULL if there is nobody there. */
static char *ask(const char *line) {
    wchar_t name[120];
    KBuf b = {0};
    char *r = NULL;
    size_t n;
    HANDLE h = INVALID_HANDLE_VALUE;
    pipe_name(name, K_COUNT(name));
    for (int i = 0; i < 20 && h == INVALID_HANDLE_VALUE; i++) {
        /* anonymous: whoever is there cannot act in the name of this process */
        h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, NULL);
        if (h == INVALID_HANDLE_VALUE && GetLastError() != ERROR_PIPE_BUSY) return NULL;
        if (h == INVALID_HANDLE_VALUE) WaitNamedPipeW(name, 200);
    }
    if (h == INVALID_HANDLE_VALUE) return NULL;
    k_buf_str(&b, "{\"client\":");
    k_json_quote(&b, client);
    k_buf_str(&b, ",\"call\":");
    k_buf_str(&b, line);
    k_buf_str(&b, "}");
    if (pipe_write(h, b.data, b.len)) r = pipe_read(h, &n);
    k_buf_free(&b);
    CloseHandle(h);
    return r;
}

/* docs/ai-mode-reference.md, inside the program. */
static void guide(const KJson *id) {
    HRSRC r = FindResourceW(NULL, L"AI_GUIDE", MAKEINTRESOURCEW(10));
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    const char *p = g ? LockResource(g) : NULL;
    KBuf t = {0}, b = {0};
    if (p) k_buf_append(&t, p, SizeofResource(NULL, r));
    k_buf_str(&b, "{\"isError\":false,\"content\":[{\"type\":\"text\",\"text\":");
    k_json_quote(&b, k_buf_cstr(&t));
    k_buf_str(&b, "}]}");
    answer(id, k_buf_cstr(&b));
    k_buf_free(&t);
    k_buf_free(&b);
}

static void message(const char *line, size_t n) {
    KArena a = {0};
    const KJson *j = k_json_parse(&a, line, n), *id = k_json_get(j, "id"), *params = k_json_get(j, "params");
    const char *method = k_json_str(j, "method", "");
    if (!j) {
        fail(NULL, -32700, "That is not JSON");
    } else if (!id) {
        /* a notification: nothing to say */
    } else if (!strcmp(method, "initialize")) {
        initialize(id, params);
    } else if (!strcmp(method, "ping")) {
        answer(id, "{}");
    } else if (!strcmp(method, "tools/list")) {
        KBuf b = {0};
        for (int i = 0; i < K_COUNT(tools); i++) k_buf_str(&b, i ? "," : "{\"tools\":["), k_buf_str(&b, tools[i]);
        k_buf_str(&b, "]}");
        answer(id, k_buf_cstr(&b));
        k_buf_free(&b);
    } else if (!strcmp(method, "tools/call")) {
        const char *tool = k_json_str(params, "name", "");
        char start[80];
        int there = 0;
        snprintf(start, sizeof(start), "{\"name\":\"%.60s\",", tool);
        for (int i = 0; i < K_COUNT(tools); i++) there |= !strncmp(tools[i], start, strlen(start));
        if (!there) {
            fail(id, -32602, "There is no such tool");
        } else if (!strcmp(tool, "guide")) {
            guide(id);
        } else {
            char *s = ask(line);
            answer(id, s ? s : "{\"isError\":true,\"content\":[{\"type\":\"text\",\"text\":\"{\\\"error\\\": \\\"unavailable\\\", \\\"message\\\": \\\"The app is closed, or its AI Mode is off. "
                               "Tell the person to open R\xC4\xAB" "d\xC4\x81 and turn on Settings > AI Mode, and call again when they say it is done.\\\"}\"}]}");
            k_free(s);
        }
    } else if (*method) {
        fail(id, -32601, "Unknown method");
    }
    k_arena_free(&a);
}

int ai_bridge(void) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    KBuf b = {0};
    char part[8192];
    DWORD n;
    size_t seen = 0;
    out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!in || in == INVALID_HANDLE_VALUE || !out || out == INVALID_HANDLE_VALUE) return 1;
    while (ReadFile(in, part, sizeof(part), &n, NULL) && n) {
        k_buf_append(&b, part, n);
        size_t start = 0;
        for (; seen < b.len; seen++) {
            if (b.data[seen] != '\n') continue;
            b.data[seen] = 0;
            size_t len = seen - start;
            char *line = (char *)b.data + start;
            if (len && line[len - 1] == '\r') line[--len] = 0;
            if (len) message(line, len);
            start = seen + 1;
        }
        memmove(b.data, b.data + start, b.len - start);
        b.len -= start;
        seen = b.len;
        if (b.len > PIPE_MOST) break;
    }
    k_buf_free(&b);
    return 0;
}
