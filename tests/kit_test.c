/* Checks of the kit that need no files besides the installed fonts. */
#include "kit/draw.h"
#include "kit/font.h"
#include "kit/io.h"
#include "kit/regex.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int checks, bad;
#define CHECK(x)                                                    \
    do {                                                            \
        checks++;                                                   \
        if (!(x)) bad++, printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); \
    } while (0)

static void hashes(void) {
    char h[65];
    k_sha256_hex("abc", 3, h);
    CHECK(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    k_sha256_hex("", 0, h);
    CHECK(!strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    k_sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h);
    CHECK(!strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
}

static void json(void) {
    KArena a = {0};
    const char *t = "{\"a\":[1,2.5,-3e2],\"s\":\"x\\u00e9\\ud83d\\ude00\\n\",\"b\":true,\"n\":null}";
    KJson *j = k_json_parse(&a, t, strlen(t));
    CHECK(j && k_json_get(j, "a")->count == 3);
    CHECK(j && k_json_get(j, "a")->child->next->next->num == -300);
    CHECK(j && !strcmp(k_json_str(j, "s", ""), "x\xC3\xA9\xF0\x9F\x98\x80\n"));
    CHECK(j && k_json_num(j, "b", 0) == 1);
    CHECK(!k_json_parse(&a, "{\"a\":1,}", 8));
    CHECK(!k_json_parse(&a, "[1 2]", 5));
    k_arena_free(&a);
}

/* "expression", "text", what it should find: groups joined by '|', NULL if nothing */
static int regex_gives(const char *re, const char *s, const char *want) {
    int at[2 * K_REGEX_GROUPS], ok;
    KRegex *r = k_regex_new(re, 1);
    KBuf b = {0};
    if (!r) return 0;
    ok = k_regex_find(r, s, at);
    for (int g = 0; ok && g < K_REGEX_GROUPS; g++)
        if (at[2 * g] >= 0) {
            k_buf_str(&b, g ? "|" : "");
            k_buf_append(&b, s + at[2 * g], (size_t)(at[2 * g + 1] - at[2 * g]));
        }
    char *got = k_buf_cstr(&b);
    int same = want ? ok && !strcmp(got, want) : !ok;
    if (!same) printf("  /%s/ in \"%s\": \"%s\"\n", re, s, got);
    k_free(got);
    k_regex_free(r);
    return same;
}

/* What someone types in a field is almost always half an expression. */
static void regex_any(void) {
    static const char *const odd[] = {"*", "+", "?", "(", ")", "[", "\\", "(?", "(?<", "(?<=a)b", "(?=a)", "[z-a]", "a{9999}", "|*", "(?P<", "[\\"};
    static const char *const part[] = {"a", "b", "(", ")", "[", "]", "*", "+", "?", "{2}", "{0,3}", "{500}", "|", "\\", "^", "$", ".", "(?:", "(?<n>", "\\b", "\\w", "-", "\xC3\xB1", "{", ","};
    int refused = 0, valid = 0, wrong = 0, at[2 * K_REGEX_GROUPS];
    u32 seed = 1;
    for (int i = 0; i < K_COUNT(odd); i++) {
        KRegex *r = k_regex_new(odd[i], 1);
        refused += !r;
        k_regex_free(r);
    }
    CHECK(refused == K_COUNT(odd));
    for (int i = 0; i < 20000; i++) {
        char s[128] = "";
        for (int k = 0; k < 1 + i % 12; k++) {
            seed = seed * 1664525u + 1013904223u;
            strcat(s, part[(seed >> 16) % K_COUNT(part)]);
        }
        KRegex *r = k_regex_new(s, i & 1);
        if (!r) continue;
        valid++;
        if (k_regex_find(r, "ab ba\xC3\xB1 aabb", at)) wrong += at[0] < 0 || at[1] < at[0] || at[1] > 12;
        k_regex_free(r);
    }
    CHECK(valid > 1000 && !wrong);
    CHECK(k_regex_new("(?:(?:(?:(?:){500}){500}){500}){500}", 0) == NULL);
}
static void regex(void) {
    static const char *const good[][3] = {
        {"abc", "xxABCx", "ABC"}, {"a.c", "abd aXc", "aXc"}, {"^b", "ab", NULL}, {"b$", "bab", "b"}, {"^$", "", ""},
        {"(\\w+) (\\w+)", "hello big world", "hello big|hello|big"}, {"a|ab", "ab", "a"}, {"ab|a", "ab", "ab"},
        {"a*", "aaab", "aaa"}, {"a*?b", "aab", "aab"}, {"<(.+?)>", "<a><b>", "<a>|a"}, {"<(.+)>", "<a><b>", "<a><b>|a><b"},
        {"a{2,3}", "aaaa", "aaa"}, {"a{2}$", "aaa", "aa"}, {"a{,2}", "xa{,2}", "a{,2}"}, {"[a-c]+", "xxBCAd", "BCA"},
        {"[^a-c]+", "abxyc", "xy"}, {"[]a]+", "x]a]", "]a]"}, {"[\\d-]+", "tel 12-34", "12-34"}, {"\\bcat\\b", "concat cat", "cat"},
        {"\\Bcat", "cat concat", "cat"}, {"(a)|(b)", "b", "b|b"}, {"(?:a|b)+c", "ababc", "ababc"}, {"(?<year>\\d{4})", "in 1984", "1984|1984"},
        {"\xC3\xB1" "and\xC3\xBA", "un \xC3\x91" "AND\xC3\x9A", "\xC3\x91" "AND\xC3\x9A"}, {"^\\w+$", "canci\xC3\xB3n", "canci\xC3\xB3n"},
        {"[\xC3\xA0-\xC3\xBC]", "x\xC3\x89", "\xC3\x89"}, {"(a*)*", "b", ""}, {"(a*)+b", "aaab", "aaab|aaa"}, {"x\\.y", "xay x.y", "x.y"}, {"\\u00e9", "\xC3\xA9", "\xC3\xA9"},
        {"(a|b)*c", "abac", "abac|a"}, {"\\S+$", "one two", "two"}};
    static const char *const wrong[] = {"(", ")", "a)", "[a", "*a", "a**b(", "\\", "[z-a]", "(?=a)", "a{3,2}", "\\1", "a{900}", "((((a{200}){200}))"};
    for (int i = 0; i < K_COUNT(good); i++) CHECK(regex_gives(good[i][0], good[i][1], good[i][2]));
    for (int i = 0; i < K_COUNT(wrong); i++) {
        KRegex *r = k_regex_new(wrong[i], 0);
        if (r) printf("  accepted: %s\n", wrong[i]);
        CHECK(!r);
        k_regex_free(r);
    }
    /* the ones that hang other engines */
    char a[4001];
    memset(a, 'a', 4000), a[4000] = 0;
    CHECK(regex_gives("(a+)+b", a, NULL));
    CHECK(regex_gives("(a|a)*c", a, NULL));
}

static void xml(void) {
    const char *t = "<?xml version='1.0'?><!DOCTYPE a [<!ENTITY x 'y'>]><a b='1 &amp; 2'><c/>t&#x41;<![CDATA[<z>]]></a>";
    KXml x;
    k_xml_init(&x, t, strlen(t));
    CHECK(k_xml_next(&x) == K_XML_OPEN && !strcmp(x.name, "a") && !strcmp(k_xml_attr(&x, "b"), "1 & 2"));
    CHECK(k_xml_next(&x) == K_XML_OPEN && !strcmp(x.name, "c"));
    CHECK(k_xml_next(&x) == K_XML_CLOSE && !strcmp(x.name, "c"));
    CHECK(k_xml_next(&x) == K_XML_TEXT && !strcmp(x.text, "tA"));
    CHECK(k_xml_next(&x) == K_XML_TEXT && !strcmp(x.text, "<z>"));
    CHECK(k_xml_next(&x) == K_XML_CLOSE && !strcmp(x.name, "a") && x.depth == 0);
    CHECK(k_xml_next(&x) == K_XML_EOF);
    k_xml_free(&x);
}

static void inflate(void) {
    static const u8 z[] = {0x78, 0xda, 0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0xc8, 0x40, 0x27, 0x01, 0x68, 0x03, 0x08, 0xb1};
    static const u8 stored[] = {1, 3, 0, 0xfc, 0xff, 'a', 'b', 'c'};
    KBuf b = {0};
    CHECK(k_zlib_inflate(z, sizeof(z), &b, 0) && b.len == 23 && !memcmp(b.data, "hello hello hello hello", 23));
    b.len = 0;
    CHECK(k_inflate(stored, sizeof(stored), &b, 0) && b.len == 3 && !memcmp(b.data, "abc", 3));
    b.len = 0;
    CHECK(!k_inflate(z + 2, 5, &b, 0));
    k_buf_free(&b);
}

static double area(const KPath *p, KMat m, int eo) {
    static u8 px[200 * 200];
    memset(px, 0, sizeof(px));
    k_raster_alpha(p, m, eo, px, 200, 200, 200);
    double s = 0;
    for (int i = 0; i < 200 * 200; i++) s += px[i] / 255.0;
    return s;
}

static void raster(void) {
    KPath p = {0};
    KMat id = k_mat_identity();
    k_path_rect(&p, 10.25f, 10.5f, 30.5f, 20.25f);
    CHECK(fabs(area(&p, id, 0) - 30.5 * 20.25) < 2);
    k_path_reset(&p);
    k_path_ellipse(&p, 100, 100, 60, 60);
    CHECK(fabs(area(&p, id, 0) - K_PI * 3600) < 15);
    k_path_ellipse(&p, 100, 100, 30, 30);
    CHECK(fabs(area(&p, id, 1) - K_PI * 2700) < 15); /* hole */
    CHECK(fabs(area(&p, id, 0) - K_PI * 3600) < 15); /* union */
    k_path_reset(&p);
    CHECK(k_path_svg(&p, "M20 20h40v40h-40z m100 0 a20 20 0 1 0 40 0 20 20 0 1 0-40 0"));
    CHECK(fabs(area(&p, id, 0) - (1600 + K_PI * 400)) < 10);
    KPath line = {0}, out = {0};
    k_path_move(&line, 20, 100);
    k_path_line(&line, 120, 100);
    KStroke s = {10, 0, K_CAP_BUTT, K_JOIN_MITER, NULL, 0, 0};
    k_path_stroke(&out, &line, &s, 1);
    CHECK(fabs(area(&out, id, 0) - 1000) < 2);
    float dash[2] = {10, 10};
    s.dash = dash;
    s.ndash = 2;
    k_path_reset(&out);
    k_path_stroke(&out, &line, &s, 1);
    CHECK(fabs(area(&out, id, 0) - 500) < 2);
    k_path_free(&p);
    k_path_free(&line);
    k_path_free(&out);
}

static void fonts(void) {
    KFont *f = k_sysfont("Segoe UI", 400, 0), *b = k_sysfont("Segoe UI", 700, 0);
    CHECK(f && b && f != b);
    if (!f || !b) return;
    CHECK(k_font_metrics(b)->weight == 700 && k_font_metrics(f)->weight == 400);
    int a = k_font_glyph(f, 'A'), v = k_font_glyph(f, 'V');
    CHECK(a && v && a != v);
    CHECK(k_font_kern(f, a, v) < 0);
    CHECK(fabsf(k_font_advance(f, k_font_glyph(f, ' ')) - 0.274f) < 0.01f);
    KPath p = {0};
    CHECK(k_font_outline(f, k_font_glyph(f, 0x12B), &p)); /* i macron: composite */
    float r[4];
    CHECK(k_path_bounds(&p, r) && r[3] > 0.6f && r[1] > -0.1f);
    k_path_free(&p);
    KFont *jp = k_sysfont_for_char(0x65E5, 400, 0);
    CHECK(jp && k_font_glyph(jp, 0x65E5));
    CHECK(k_sysfont("No Such Font", 400, 0) == NULL);
    /* the name read from a file must be one that finds it again */
    size_t bold_size;
    const u8 *bold = k_file_map(L"C:\\Windows\\Fonts\\arialbd.ttf", &bold_size);
    char family[80] = "";
    CHECK(bold && k_font_family_name(bold, bold_size, family, sizeof(family)) && !strcmp(family, "Arial"));
}

/* Random bytes must never crash a decoder. */
static void garbage(void) {
    static const char *const heads[] = {"\x89PNG\r\n\x1a\n", "\xFF\xD8\xFF\xC0", "GIF89a", "BM", "OTTO", "\0\1\0\0", "\1\0\4\1", "wOFF"};
    srand(7);
    for (int i = 0; i < 4000; i++) {
        u8 d[600];
        for (int k = 0; k < 600; k++) d[k] = (u8)(rand() >> 4 & (rand() & 1 ? 255 : 7));
        memcpy(d, heads[i % 8], 4);
        k_image_free(k_image_decode(d, 600));
        KFont *f = k_font_open(d, 600, 0, 0);
        if (f) {
            KPath p = {0};
            for (int g = 0; g < 5; g++) k_font_outline(f, g, &p), k_font_glyph(f, (u32)g * 77);
            k_path_free(&p);
            k_font_free(f);
        }
        KBuf b = {0};
        k_inflate(d, 600, &b, 1 << 20);
        k_buf_free(&b);
    }
    checks++;
}

int main(void) {
    hashes();
    json();
    regex();
    regex_any();
    xml();
    inflate();
    raster();
    fonts();
    garbage();
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
