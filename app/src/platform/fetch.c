#include "platform/fetch.h"

#include "app_version.h"
#include "core/log.h"
#include "kit/io.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

static HINTERNET session(void) {
    static SRWLOCK lock = SRWLOCK_INIT;
    static HINTERNET s;
    AcquireSRWLockExclusive(&lock);
    if (!s) {
        s = WinHttpOpen(L"Rida/" APP_VERSION_W, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (s) {
            DWORD gzip = WINHTTP_DECOMPRESSION_FLAG_ALL;
            WinHttpSetTimeouts(s, 8000, 8000, 15000, 20000);
            WinHttpSetOption(s, WINHTTP_OPTION_DECOMPRESSION, &gzip, sizeof(gzip));
        }
    }
    ReleaseSRWLockExclusive(&lock);
    return s;
}

static int fetch_http(const char *url, KBuf *out, size_t limit, volatile long *received) {
    wchar_t *w = k_utf8_to_wide(url), host[256], path[2048];
    URL_COMPONENTS u;
    HINTERNET c = NULL, r = NULL;
    int ok = 0;
    memset(&u, 0, sizeof(u));
    u.dwStructSize = sizeof(u);
    u.lpszHostName = host;
    u.dwHostNameLength = K_COUNT(host);
    u.lpszUrlPath = path;
    u.dwUrlPathLength = K_COUNT(path);
    if (!session() || !WinHttpCrackUrl(w, 0, 0, &u)) goto done;
    int secure = u.nScheme == INTERNET_SCHEME_HTTPS;
    if (!secure && wcscmp(host, L"127.0.0.1") && wcscmp(host, L"localhost")) goto done;
    c = WinHttpConnect(session(), host, u.nPort, 0);
    if (c) r = WinHttpOpenRequest(c, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0);
    if (!r) goto done;
    /* a redirect may never go from https to http */
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    if (!WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(r, NULL))
        goto done;
    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        app_log("fetch: HTTP %lu", status);
        goto done;
    }
    for (;;) {
        DWORD got = 0;
        k_buf_reserve(out, 65536);
        if (!WinHttpReadData(r, out->data + out->len, 65536, &got)) goto done;
        if (!got) break;
        out->len += got;
        if (received) InterlockedExchangeAdd(received, (LONG)got);
        if (out->len > limit) goto done;
    }
    ok = 1;
done:
    if (!ok) app_log("fetch failed (error %lu)", GetLastError());
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    k_free(w);
    return ok;
}

int fetch(const char *loc, KBuf *out, size_t limit, volatile long *received) {
    if (strstr(loc, "://")) return fetch_http(loc, out, limit, received);
    wchar_t *w = k_utf8_to_wide(loc);
    size_t n;
    u8 *d = k_file_load(w, &n);
    int ok = d && n <= limit;
    if (ok) k_buf_append(out, d, n);
    if (ok && received) InterlockedExchangeAdd(received, (LONG)n);
    k_free(d);
    k_free(w);
    return ok;
}

char *fetch_resolve(const char *base, const char *ref) {
    if (strstr(ref, "://")) return k_strdup(ref);
    size_t n = strlen(base);
    while (n && base[n - 1] != '/' && base[n - 1] != '\\') n--;
    KBuf b = {0};
    k_buf_append(&b, base, n);
    k_buf_str(&b, ref);
    return k_buf_cstr(&b);
}
