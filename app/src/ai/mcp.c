/*
 * The Model Context Protocol, message by message, and `Rida.exe --mcp`, which
 * takes them from standard input, one in each line, and asks the app, which may
 * be closed or have the mode off. The other way in is http.c.
 */
#include "ai/ai.h"
#include "ai/mcp_tools.h"
#include "ai/pipe.h"
#include "ai/serve.h"
#include "app_version.h"

#include <stdio.h>

static void begin(KBuf *b, const KJson *id) {
    k_buf_str(b, "{\"jsonrpc\":\"2.0\",\"id\":");
    if (id && id->type == K_JSON_STRING) k_json_quote(b, id->str);
    else if (id && id->type == K_JSON_NUMBER) k_buf_fmt(b, "%.15g", id->num);
    else k_buf_str(b, "null");
}

static void answer(KBuf *b, const KJson *id, const char *result) {
    begin(b, id);
    k_buf_str(b, ",\"result\":");
    k_buf_str(b, result);
    k_buf_str(b, "}");
}

static void fail(KBuf *b, const KJson *id, int code, const char *why) {
    begin(b, id);
    k_buf_fmt(b, ",\"error\":{\"code\":%d,\"message\":", code);
    k_json_quote(b, why);
    k_buf_str(b, "}}");
}

static void initialize(KBuf *out, const KJson *id, const KJson *params, char client[80]) {
    static const char *const known[] = {"2025-06-18", "2025-03-26", "2024-11-05"};
    const char *asked = k_json_str(params, "protocolVersion", ""), *version = known[0];
    KBuf b = {0};
    k_strlcpy(client, k_json_str(k_json_get(params, "clientInfo"), "name", "Agent"), 80);
    for (int i = 0; i < K_COUNT(known); i++)
        if (!strcmp(asked, known[i])) version = known[i];
    k_buf_fmt(&b, "{\"protocolVersion\":\"%s\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"rida\",\"title\":\"R\xC4\xAB" "d\xC4\x81\",\"version\":\"%s\"},\"instructions\":", version, APP_VERSION);
    k_json_quote(&b, mcp_instructions);
    k_buf_str(&b, "}");
    answer(out, id, k_buf_cstr(&b));
    k_buf_free(&b);
}

/* ---- results ---- */

static void base64(KBuf *b, const u8 *p, size_t n) {
    static const char set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    k_buf_reserve(b, n / 3 * 4 + 8);
    for (size_t i = 0; i < n; i += 3) {
        u32 v = (u32)p[i] << 16 | (i + 1 < n ? (u32)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        char c[4] = {set[v >> 18], set[v >> 12 & 63], i + 1 < n ? set[v >> 6 & 63] : '=', i + 2 < n ? set[v & 63] : '='};
        k_buf_append(b, c, 4);
    }
}

void mcp_result(KBuf *b, const Share *s) {
    KBuf t = {0};
    k_buf_append(&t, s->text.data, s->text.len);
    k_buf_fmt(b, "{\"isError\":%s,\"content\":[{\"type\":\"text\",\"text\":", s->error ? "true" : "false");
    k_json_quote(b, k_buf_cstr(&t));
    k_buf_str(b, "}");
    if (s->image) {
        k_buf_fmt(b, ",{\"type\":\"image\",\"mimeType\":\"image/%s\",\"data\":\"", s->jpeg ? "jpeg" : "png");
        base64(b, s->image, s->nimage);
        k_buf_str(b, "\"}");
    }
    k_buf_str(b, "]}");
    k_buf_free(&t);
}

int mcp_guide(KBuf *out) {
    HRSRC r = FindResourceW(NULL, L"AI_GUIDE", MAKEINTRESOURCEW(10));
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    const char *p = g ? LockResource(g) : NULL;
    if (p) k_buf_append(out, p, SizeofResource(NULL, r));
    return p != NULL;
}

int mcp_has_tool(const char *name) {
    char start[80];
    snprintf(start, sizeof(start), "{\"name\":\"%.60s\",", name);
    for (int i = 0; i < tool_count; i++)
        if (!strncmp(tools[i], start, strlen(start))) return 1;
    return 0;
}

/* ---- messages ---- */

static void call_tool(KBuf *out, const KJson *id, const KJson *params, const char *line, McpCall call, void *user) {
    const char *tool = k_json_str(params, "name", "");
    if (!mcp_has_tool(tool)) {
        fail(out, id, -32602, "There is no such tool");
    } else if (!strcmp(tool, "guide")) {
        Share s;
        KBuf b = {0};
        memset(&s, 0, sizeof(s));
        mcp_guide(&s.text);
        mcp_result(&b, &s);
        answer(out, id, k_buf_cstr(&b));
        k_buf_free(&b);
        k_buf_free(&s.text);
    } else {
        char *s = call(user, line, params);
        answer(out, id, s ? s : "{\"isError\":true,\"content\":[{\"type\":\"text\",\"text\":\"{\\\"error\\\": \\\"unavailable\\\", \\\"message\\\": \\\"The app is closed, or its AI Mode is off. "
                                "Tell the person to open R\xC4\xAB" "d\xC4\x81 and turn on Settings > AI Mode, and call again when they say it is done.\\\"}\"}]}");
        k_free(s);
    }
}

void mcp_message(const char *line, size_t n, char client[80], McpCall call, void *user, KBuf *out) {
    KArena a = {0};
    const KJson *j = k_json_parse(&a, line, n), *id = k_json_get(j, "id"), *params = k_json_get(j, "params");
    const char *method = k_json_str(j, "method", "");
    if (!j) {
        fail(out, NULL, -32700, "That is not JSON");
    } else if (!id) {
        /* a notification: nothing to say */
    } else if (!strcmp(method, "initialize")) {
        initialize(out, id, params, client);
    } else if (!strcmp(method, "ping")) {
        answer(out, id, "{}");
    } else if (!strcmp(method, "tools/list")) {
        KBuf b = {0};
        for (int i = 0; i < tool_count; i++) k_buf_str(&b, i ? "," : "{\"tools\":["), k_buf_str(&b, tools[i]);
        k_buf_str(&b, "]}");
        answer(out, id, k_buf_cstr(&b));
        k_buf_free(&b);
    } else if (!strcmp(method, "tools/call")) {
        call_tool(out, id, params, line, call, user);
    } else if (*method) {
        fail(out, id, -32601, "Unknown method");
    }
    k_arena_free(&a);
}

/* ---- `--mcp` ---- */

/* The answer of the app, or NULL if there is nobody there. */
static char *ask(void *client, const char *line, const KJson *params) {
    wchar_t name[120];
    KBuf b = {0};
    char *r = NULL;
    size_t n;
    (void)params;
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

static void message(HANDLE out, char client[80], const char *line, size_t n) {
    KBuf b = {0};
    mcp_message(line, n, client, ask, client, &b);
    if (b.len) k_buf_byte(&b, '\n');
    for (size_t at = 0; at < b.len;) {
        DWORD did = 0;
        if (!WriteFile(out, b.data + at, (DWORD)K_MIN(b.len - at, 1u << 20), &did, NULL) || !did) break;
        at += did;
    }
    k_buf_free(&b);
}

int ai_bridge(void) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    KBuf b = {0};
    char part[8192], client[80] = "Agent";
    DWORD n;
    size_t seen = 0;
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
            if (len) message(out, client, line, len);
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
