/*
 * Checks of the compressed formats of the web: Brotli, WOFF 2 and WebP.
 * Usage: webfmt_test [damaged copies of each file]
 */
#include "kit/draw.h"
#include "kit/font.h"
#include "kit/io.h"
#include "webfmt_data.h"

#include <stdio.h>
#include <stdlib.h>

static int checks, bad;
#define CHECK(x)                                                    \
    do {                                                            \
        checks++;                                                   \
        if (!(x)) bad++, printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); \
    } while (0)

static void brotli(void) {
    static const char line[] = "The time of the information and the government of the United States; the government, The Time, and the time.\n";
    static const u8 empty[] = {0x06}, stored[] = {0x0B, 0x01, 0x80, 'a', 'b', 'c', 0x03};
    size_t n = sizeof(line) - 1;
    KBuf b = {0};
    CHECK(k_brotli(packed_text, sizeof(packed_text), &b, 0) && b.len == 2 * n);
    CHECK(b.len == 2 * n && !memcmp(b.data, line, n) && !memcmp(b.data + n, line, n));
    b.len = 0;
    CHECK(k_brotli(empty, sizeof(empty), &b, 0) && !b.len);
    CHECK(k_brotli(stored, sizeof(stored), &b, 0) && b.len == 3 && !memcmp(b.data, "abc", 3));
    b.len = 0;
    CHECK(!k_brotli(packed_text, sizeof(packed_text) - 8, &b, 0));
    b.len = 0;
    k_brotli(packed_text, sizeof(packed_text), &b, 50);
    CHECK(b.len <= 50);
    k_buf_free(&b);
}

static int same_glyphs(const KFont *a, const KFont *b) {
    int n = k_font_glyph_count(a), same = n == k_font_glyph_count(b);
    for (int g = 0; g < n && same; g++) {
        KPath p = {0}, q = {0};
        same = k_font_outline(a, g, &p) == k_font_outline(b, g, &q) && p.nverbs == q.nverbs && p.npts == q.npts &&
               !memcmp(p.verbs, q.verbs, (size_t)p.nverbs) && !memcmp(p.pts, q.pts, (size_t)p.npts * sizeof(*p.pts)) &&
               k_font_advance(a, g) == k_font_advance(b, g);
        k_path_free(&p);
        k_path_free(&q);
    }
    for (u32 c = 32; c < 128; c++) same = same && k_font_glyph(a, c) == k_font_glyph(b, c);
    return same;
}

static void fonts(void) {
    CHECK(!k_font_open(font_woff2, sizeof(font_woff2), 0, 0)); /* not asked for yet */
    k_font_use_woff2();
    KFont *plain = k_font_open(font_ttf, sizeof(font_ttf), 0, 0);
    KFont *packed = k_font_open(font_woff2, sizeof(font_woff2), 0, 0);
    KFont *first = k_font_open(fonts_woff2, sizeof(fonts_woff2), 0, 0);
    KFont *second = k_font_open(fonts_woff2, sizeof(fonts_woff2), 1, 0);
    CHECK(plain && k_font_glyph_count(plain) == 4 && k_font_glyph(plain, 'C') == 3);
    CHECK(plain && packed && same_glyphs(plain, packed));
    CHECK(plain && first && same_glyphs(plain, first));
    CHECK(plain && second && !same_glyphs(plain, second) && k_font_glyph_count(second) == 4);
    k_font_free(plain);
    k_font_free(packed);
    k_font_free(first);
    k_font_free(second);
}

static void images(void) {
    CHECK(!k_image_decode(pictures[0].data, pictures[0].size)); /* not asked for yet */
    k_image_use_webp();
    for (int i = 0; i < K_COUNT(pictures); i++) {
        int w = 0, h = 0;
        char hash[65] = "";
        CHECK(k_image_probe(pictures[i].data, pictures[i].size, &w, &h) && w == pictures[i].w && h == pictures[i].h);
        KImage *im = k_image_decode(pictures[i].data, pictures[i].size);
        CHECK(im && im->w == w && im->h == h);
        if (im) k_sha256_hex(im->px, (size_t)w * (size_t)h * sizeof(u32), hash);
        CHECK(!strcmp(hash, pictures[i].sha256));
        k_image_free(im);
    }
}

/* ---- damage ------------------------------------------------------------------- */

static u32 rnd(u32 n) {
    static u32 s = 0x9E3779B9;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s % n;
}

static size_t damage(u8 *d, const u8 *from, size_t n) {
    memcpy(d, from, n);
    for (u32 k = 1 + rnd(4); k--;) {
        size_t i = rnd((u32)n);
        switch (rnd(4)) {
        case 0: d[i] ^= (u8)(1 << rnd(8)); break;
        case 1: d[i] = (u8)rnd(256); break;
        case 2: d[i] = rnd(2) ? 255 : 0; break;
        default: d[rnd((u32)n)] = d[i];
        }
    }
    return rnd(4) ? n : rnd((u32)n + 1);
}

static void touch_font(const u8 *d, size_t n) {
    KFont *f = k_font_open(d, n, (int)rnd(2), 0);
    if (!f) return;
    int count = k_font_glyph_count(f);
    for (int g = 0; g < K_MIN(count, 8); g++) {
        KPath p = {0};
        k_font_outline(f, g, &p);
        k_font_advance(f, g);
        k_path_free(&p);
    }
    k_font_glyph(f, 'A');
    k_font_free(f);
}

static void damaged(int rounds) {
    u8 d[1024];
    KBuf b = {0};
    for (int r = 0; r < rounds; r++) {
        b.len = 0;
        k_brotli(d, damage(d, packed_text, sizeof(packed_text)), &b, 1 << 16);
        CHECK(b.len <= 1 << 16);
        touch_font(d, damage(d, font_woff2, sizeof(font_woff2)));
        touch_font(d, damage(d, fonts_woff2, sizeof(fonts_woff2)));
        for (int i = 0; i < K_COUNT(pictures); i++) {
            int w, h;
            size_t n = damage(d, pictures[i].data, pictures[i].size);
            if (!k_image_probe(d, n, &w, &h) || w * h > 1 << 20) continue; /* large ones only cost time */
            KImage *im = k_image_decode(d, n);
            k_image_free(im);
        }
    }
    k_buf_free(&b);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0); /* a crash must not take the messages with it */
    brotli();
    fonts();
    images();
    damaged(argc > 1 ? atoi(argv[1]) : 3000);
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
