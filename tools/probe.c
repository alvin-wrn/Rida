/*
 * Loads a format plugin the way the app does and exercises it from a console.
 *
 *   probe <plugin.dll> <document> [options]
 *     -p A[-B]     pages to use, from 1 (default 1)
 *     -s SCALE     device pixels per CSS pixel (default 1)
 *     -o PREFIX    write PREFIX-<page>.png
 *     -y Y -h H    only the strip [Y, Y+H) of the page, in device pixels
 *     -w WIDTH     layout width for reflowable formats (default 800)
 *     -f SCALE     font scale for reflowable formats
 *     --dark --text --outline --links --password X
 *     --threads N  render the pages N times at once, checking they agree
 */
#include "kit/base.h"
#include "kit/io.h"
#include "rida/format.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <stdio.h>
#include <stdlib.h>

static double now(void) {
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return (double)c.QuadPart * 1000 / (double)f.QuadPart;
}

static u32 crc_table[256];

static u32 crc(u32 c, const u8 *p, size_t n) {
    if (!crc_table[1])
        for (u32 i = 0; i < 256; i++) {
            u32 v = i;
            for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ v >> 1 : v >> 1;
            crc_table[i] = v;
        }
    while (n--) c = crc_table[(c ^ *p++) & 255] ^ c >> 8;
    return c;
}

static void be32(KBuf *b, u32 v) {
    for (int i = 24; i >= 0; i -= 8) k_buf_byte(b, (u8)(v >> i));
}

static void chunk(KBuf *b, const char *type, const u8 *d, size_t n) {
    be32(b, (u32)n);
    size_t at = b->len;
    k_buf_append(b, type, 4);
    k_buf_append(b, d, n);
    be32(b, ~crc(~0u, b->data + at, n + 4));
}

/* Uncompressed PNG: big, but every viewer opens it. */
static void write_png(const wchar_t *path, const u32 *px, int w, int h) {
    KBuf z = {0}, raw = {0}, out = {0};
    for (int y = 0; y < h; y++) {
        k_buf_byte(&raw, 0);
        for (int x = 0; x < w; x++) {
            u32 c = px[(size_t)y * (size_t)w + (size_t)x];
            u8 q[3] = {(u8)(c >> 16), (u8)(c >> 8), (u8)c};
            k_buf_append(&raw, q, 3);
        }
    }
    u32 a = 1, b = 0;
    for (size_t i = 0; i < raw.len; i++) a = (a + raw.data[i]) % 65521, b = (b + a) % 65521;
    k_buf_append(&z, "\x78\x01", 2);
    for (size_t i = 0; i < raw.len;) {
        size_t n = K_MIN(raw.len - i, 65535u);
        u8 hd[5] = {i + n == raw.len, (u8)n, (u8)(n >> 8), (u8)~n, (u8)(~n >> 8)};
        k_buf_append(&z, hd, 5);
        k_buf_append(&z, raw.data + i, n);
        i += n;
    }
    be32(&z, b << 16 | a);
    KBuf hdr = {0};
    be32(&hdr, (u32)w);
    be32(&hdr, (u32)h);
    k_buf_append(&hdr, "\x08\x02\0\0\0", 5);
    k_buf_append(&out, "\x89PNG\r\n\x1a\n", 8);
    chunk(&out, "IHDR", hdr.data, hdr.len);
    chunk(&out, "IDAT", z.data, z.len);
    chunk(&out, "IEND", NULL, 0);
    if (!k_file_save(path, out.data, out.len)) printf("cannot write the PNG\n");
    k_buf_free(&z), k_buf_free(&raw), k_buf_free(&out), k_buf_free(&hdr);
}

static void on_log(void *c, const char *s) {
    (void)c;
    printf("log: %s\n", s);
}
static int on_text(void *u, const RidaTextRun *r) {
    (void)u;
    printf("[%.0f,%.0f %.0fx%.0f] %s%s", r->x, r->y, r->w, r->h, r->utf8, r->line_end ? "\n" : " | ");
    return 1;
}
static int on_outline(void *u, const RidaOutlineItem *i) {
    (void)u;
    printf("%*s%s  -> page %d y %.0f\n", i->level * 2, "", i->title, i->page + 1, i->y);
    return 1;
}
static int on_link(void *u, const RidaLink *l) {
    (void)u;
    printf("link [%.0f,%.0f %.0fx%.0f] page %d uri %s\n", l->x, l->y, l->w, l->h, l->page + 1, l->uri ? l->uri : "-");
    return 1;
}

typedef struct Work {
    const RidaFormat *f;
    RidaDoc *d;
    int a, b;
    float scale;
    u64 hash;
} Work;

static u32 *render(const RidaFormat *f, RidaDoc *d, int page, float scale, int y0, int hmax, int *w, int *h, int *status) {
    RidaPageInfo pi = {0, 0, 0};
    f->page_info(d, page, &pi);
    *w = (int)(pi.width * scale + 0.5f);
    *h = (int)(pi.height * scale + 0.5f) - y0;
    if (hmax > 0 && *h > hmax) *h = hmax;
    if (*w < 1 || *h < 1 || (double)*w * *h > 2e8) {
        *status = -1;
        return NULL;
    }
    u32 *px = k_alloc((size_t)*w * (size_t)*h * 4);
    for (size_t i = 0; i < (size_t)*w * (size_t)*h; i++) px[i] = 0xFFFFFFFF;
    RidaTile t = {scale, 0, y0, *w, *h, px, *w, NULL};
    *status = f->render(d, page, &t);
    return px;
}

static DWORD WINAPI worker(void *arg) {
    Work *k = arg;
    for (int p = k->a; p <= k->b; p++) {
        int w, h, st;
        if (k->f->prepare_page) k->f->prepare_page(k->d, p);
        u32 *px = render(k->f, k->d, p, k->scale, 0, 4000, &w, &h, &st);
        if (px) k->hash = k_hash(px, (size_t)w * (size_t)h * 4, k->hash);
        k_free(px);
    }
    return 0;
}

int main(void) {
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    SetConsoleOutputCP(65001);
    if (argc < 3) {
        puts("usage: probe <plugin.dll> <document> [-p A-B] [-s scale] [-o prefix] [--text] [--outline] [--links] [--threads N]");
        return 2;
    }
    int a = 1, b = 1, y0 = 0, strip = 0, text = 0, outline = 0, links = 0, threads = 0;
    float scale = 1;
    const wchar_t *prefix = NULL;
    char *password = NULL;
    RidaLayout lay;
    memset(&lay, 0, sizeof(lay));
    lay.struct_size = sizeof(lay);
    lay.width = 800, lay.height = 1000, lay.font_scale = 1;
    lay.fg = 0xFF1A1A1A, lay.bg = 0xFFFFFFFF, lay.link = 0xFF0B57D0;
    for (int i = 3; i < argc; i++) {
        const wchar_t *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : L"";
        if (!wcscmp(o, L"-p")) {
            a = b = _wtoi(v);
            const wchar_t *dash = wcschr(v, L'-');
            if (dash) b = _wtoi(dash + 1);
            i++;
        } else if (!wcscmp(o, L"-s")) scale = (float)_wtof(v), i++;
        else if (!wcscmp(o, L"-o")) prefix = v, i++;
        else if (!wcscmp(o, L"-y")) y0 = _wtoi(v), i++;
        else if (!wcscmp(o, L"-h")) strip = _wtoi(v), i++;
        else if (!wcscmp(o, L"-w")) lay.width = (float)_wtof(v), i++;
        else if (!wcscmp(o, L"-f")) lay.font_scale = (float)_wtof(v), i++;
        else if (!wcscmp(o, L"--threads")) threads = _wtoi(v), i++;
        else if (!wcscmp(o, L"--password")) password = k_wide_to_utf8(v), i++;
        else if (!wcscmp(o, L"--dark")) lay.dark = 1, lay.fg = 0xFFE4DED8, lay.bg = 0xFF1C1A19, lay.link = 0xFFE09A70;
        else if (!wcscmp(o, L"--text")) text = 1;
        else if (!wcscmp(o, L"--outline")) outline = 1;
        else if (!wcscmp(o, L"--links")) links = 1;
    }
    wchar_t full[1024];
    GetFullPathNameW(argv[1], 1024, full, NULL);
    HMODULE m = LoadLibraryW(full);
    RidaFormatEntry entry = m ? (RidaFormatEntry)(void (*)(void))GetProcAddress(m, RIDA_FORMAT_ENTRY_NAME) : NULL;
    const RidaFormat *f = entry ? entry(RIDA_FORMAT_ABI) : NULL;
    if (!f) {
        printf("not a format plugin (error %lu)\n", GetLastError());
        return 2;
    }
    RidaHost host = {RIDA_FORMAT_ABI, sizeof(host), NULL, on_log};
    RidaDoc *d = NULL;
    double t = now();
    int st = f->open(&host, argv[2], password, &lay, &d);
    printf("open: status %d, %.1f ms\n", st, now() - t);
    if (st) return 1;
    int n = f->page_count(d);
    char buf[256] = "";
    if (f->metadata) f->metadata(d, "title", buf, sizeof(buf));
    printf("pages: %d  title: %s\n", n, buf);
    if (outline && f->outline) f->outline(d, on_outline, NULL);
    b = K_MIN(b, n);
    if (threads > 0) {
        Work w[64];
        HANDLE h[64];
        threads = K_MIN(threads, 64);
        t = now();
        for (int i = 0; i < threads; i++) {
            Work k = {f, d, a - 1, b - 1, scale, 0};
            w[i] = k;
            h[i] = CreateThread(NULL, 0, worker, &w[i], 0, NULL);
        }
        WaitForMultipleObjects((DWORD)threads, h, TRUE, INFINITE);
        int same = 1;
        for (int i = 1; i < threads; i++) same &= w[i].hash == w[0].hash;
        printf("%d threads: %.0f ms, results %s\n", threads, now() - t, same ? "agree" : "DIFFER");
        f->close(d);
        return !same;
    }
    int errors = 0;
    double total = 0, worst = 0;
    int worst_page = 0;
    for (int p = a; p <= b; p++) {
        RidaPageInfo pi = {0, 0, 0};
        double t0 = now(), t1;
        if (f->prepare_page) f->prepare_page(d, p - 1);
        t1 = now();
        f->page_info(d, p - 1, &pi);
        int w, h;
        u32 *px = render(f, d, p - 1, scale, y0, strip, &w, &h, &st);
        double t2 = now();
        total += t2 - t0;
        if (t2 - t0 > worst) worst = t2 - t0, worst_page = p;
        if (st) errors++;
        if (b - a < 12 || st)
            printf("page %d: %.0fx%.0f flags %u  prepare %.1f ms  render %.1f ms  status %d\n", p, pi.width, pi.height, pi.flags,
                   t1 - t0, t2 - t1, st);
        if (px && prefix) {
            wchar_t name[1024];
            swprintf(name, 1024, L"%ls-%d.png", prefix, p);
            write_png(name, px, w, h);
        }
        k_free(px);
        if (text && f->text) f->text(d, p - 1, on_text, NULL);
        if (links && f->links) f->links(d, p - 1, on_link, NULL);
    }
    if (b > a) printf("total %.0f ms, mean %.1f ms, worst %.0f ms (page %d), %d errors\n", total, total / (b - a + 1), worst, worst_page, errors);
    f->close(d);
    return errors != 0;
}
