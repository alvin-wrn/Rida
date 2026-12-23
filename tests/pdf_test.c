/*
 * Checks of the PDF plugin on small documents built here: features first, then
 * the same documents cut short and damaged.
 *
 *   pdf_test [path of pdf.dll] [rounds of damage]
 */
#include "kit/base.h"
#include "rida/format.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static int checks, bad;
#define CHECK(x)                                                    \
    do {                                                            \
        checks++;                                                   \
        if (!(x)) bad++, printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); \
    } while (0)

static const RidaFormat *fmt;
static wchar_t file_path[MAX_PATH];

/* ---- building documents -------------------------------------------------- */

typedef struct Builder {
    KBuf b;
    size_t offset[64];
    int count;
} Builder;

static void put(KBuf *b, const char *format, ...) {
    char t[4096];
    va_list ap;
    va_start(ap, format);
    int n = vsnprintf(t, sizeof(t), format, ap);
    va_end(ap);
    k_buf_append(b, t, (size_t)n);
}

static void object(Builder *w, int num, const char *body) {
    w->offset[num] = w->b.len;
    w->count = K_MAX(w->count, num + 1);
    put(&w->b, "%d 0 obj\n", num);
    k_buf_append(&w->b, body, strlen(body));
    put(&w->b, "\nendobj\n");
}

static void stream(Builder *w, int num, const char *dict, const char *data) {
    KBuf t = {0};
    put(&t, "<<%s/Length %d>>stream\n", dict, (int)strlen(data));
    k_buf_append(&t, data, strlen(data));
    put(&t, "\nendstream");
    object(w, num, k_buf_cstr(&t));
    k_buf_free(&t);
}

static void finish(Builder *w, const char *trailer) {
    size_t at = w->b.len;
    put(&w->b, "xref\n0 %d\n0000000000 65535 f \n", w->count);
    for (int i = 1; i < w->count; i++) put(&w->b, "%010d 00000 %c \n", (int)w->offset[i], w->offset[i] ? 'n' : 'f');
    put(&w->b, "trailer<</Size %d/Root 1 0 R%s>>\nstartxref\n%d\n%%%%EOF\n", w->count, trailer, (int)at);
}

/* Two pages that use a bit of everything. */
static void sample(Builder *w) {
    memset(w, 0, sizeof(*w));
    put(&w->b, "%%PDF-1.7\n");
    object(w, 1, "<</Type/Catalog/Pages 2 0 R/Lang(es-EC)/Outlines 20 0 R/Names<</Dests<</Names[(there) [4 0 R/XYZ 0 100 0]]>>>>"
                 "/OCProperties<</OCGs[30 0 R]/D<</OFF[30 0 R]>>>>>>");
    object(w, 2, "<</Type/Pages/Count 2/Kids[3 0 R 4 0 R]/MediaBox[0 0 300 300]/Resources 5 0 R>>");
    object(w, 3, "<</Type/Page/Parent 2 0 R/Contents[6 0 R 7 0 R]/Annots[<</Subtype/Link/Rect[10 10 50 30]/A<</S/URI/URI(http://x.test/)>>>>"
                 "<</Subtype/Link/Rect[60 10 90 30]/Dest(there)>><</Subtype/Stamp/Rect[250 0 300 50]/AP<</N 12 0 R>>>>]>>");
    object(w, 4, "<</Type/Page/Parent 2 0 R/Contents 8 0 R/Rotate 90/CropBox[0 0 300 150]>>");
    object(w, 5, "<</Font<</F<</Type/Font/Subtype/Type1/BaseFont/Helvetica/Encoding/WinAnsiEncoding>>/T 9 0 R>>/XObject<</I 11 0 R/X 12 0 R/G 13 0 R>>"
                 "/ExtGState<</H<</ca .5>>/S<</SMask<</S/Luminosity/G 14 0 R>>>>/M<</BM/Multiply>>>>/Shading<</A 15 0 R/R 16 0 R/P 17 0 R>>"
                 "/Pattern<</T 18 0 R>>/Properties<</O 30 0 R>>/ColorSpace<</S[/Separation/Ink/DeviceRGB 19 0 R]>>>>");
    stream(w, 6, "", "1 0 0 rg 0 200 100 100 re f q 0 0 1 rg 100 200 100 100 re W n 0 0 300 300 re f Q /OC /O BDC 0 g 0 0 300 300 re f EMC "
                     "0 1 0 rg 200 200 100 100");
    stream(w, 7, "", " re f BT /F 20 Tf 10 150 Td (Hello wor) Tj (ld) Tj 0 -30 Td (Second l\\355ne) Tj ET /X Do q 40 0 0 40 150 100 cm /I Do Q");
    stream(w, 8, "", "/A sh q /H gs 0 g 0 0 50 50 re f /G Do Q /S gs 1 0 1 rg 100 0 50 50 re f /Pattern cs /T scn 150 0 50 50 re f "
                     "/M gs /S cs 1 scn 200 0 50 50 re f BT /T 20 Tf 10 100 Td (aa) Tj ET /R sh /P sh");
    object(w, 9, "<</Type/Font/Subtype/Type3/FontBBox[0 0 1 1]/FontMatrix[1 0 0 1 0 0]/FirstChar 97/LastChar 97/Widths[1]"
                 "/Encoding<</Differences[97/a]>>/CharProcs<</a 10 0 R>>/Resources<<>>>>");
    stream(w, 10, "", "1 0 0 0 1 1 d1 0 0 .8 .8 re f");
    stream(w, 11, "/Subtype/Image/Width 2/Height 2/BitsPerComponent 8/ColorSpace/DeviceGray/Filter/ASCIIHexDecode", "00FF FF00>");
    stream(w, 12, "/Subtype/Form/BBox[0 0 10 10]/Matrix[1 0 0 1 250 0]", "0 1 1 rg 0 0 300 300 re f");
    stream(w, 13, "/Subtype/Form/BBox[0 0 300 300]/Group<</S/Transparency/I true>>", "1 0 0 rg 50 0 30 30 re f 60 0 30 30 re f /G Do");
    stream(w, 14, "/Subtype/Form/BBox[0 0 300 300]/Group<</S/Transparency/CS/DeviceGray>>", "1 g 100 0 25 50 re f");
    object(w, 15, "<</ShadingType 2/ColorSpace/DeviceRGB/Coords[0 0 300 0]/Extend[true true]/Function 19 0 R/BBox[0 50 300 100]>>");
    object(w, 16, "<</ShadingType 3/ColorSpace/DeviceRGB/Coords[50 120 0 50 120 20]/Function 19 0 R>>");
    stream(w, 17, "/ShadingType 4/ColorSpace/DeviceRGB/BitsPerCoordinate 8/BitsPerComponent 8/BitsPerFlag 8/Decode[0 255 0 255 0 1 0 1 0 1]"
                  "/Filter/ASCIIHexDecode", "00 A0 60 FF0000 00 F0 60 00FF00 00 C0 90 0000FF>");
    stream(w, 18, "/PatternType 1/PaintType 1/TilingType 1/BBox[0 0 5 5]/XStep 5/YStep 5/Resources<<>>", "0 .5 0 rg 0 0 5 5 re f");
    object(w, 19, "<</FunctionType 2/Domain[0 1]/C0[1 1 1]/C1[0 0 1]/N 1>>");
    object(w, 20, "<</First 21 0 R/Last 22 0 R/Count 2>>");
    object(w, 21, "<</Title(One)/Parent 20 0 R/Next 22 0 R/Dest[3 0 R/Fit]/First 23 0 R/Last 23 0 R/Count 1>>");
    object(w, 22, "<</Title<FEFF00440073>/Parent 20 0 R/A<</S/GoTo/D(there)>>/Next 21 0 R>>");
    object(w, 23, "<</Title(Sub)/Parent 21 0 R/Dest[1/Fit]>>");
    object(w, 24, "<</Title(A \\(small\\) test)/Author(Nobody)/CreationDate(D:20200229101112Z)>>");
    object(w, 30, "<</Type/OCG/Name(Off)>>");
    finish(w, "/Info 24 0 R");
}

/* ---- using them ---------------------------------------------------------- */

static int open_bytes(const void *data, size_t n, const char *password, RidaDoc **d) {
    RidaHost host = {RIDA_FORMAT_ABI, sizeof(host), NULL, NULL};
    RidaLayout lay;
    memset(&lay, 0, sizeof(lay));
    lay.struct_size = sizeof(lay);
    lay.width = 800;
    FILE *f = _wfopen(file_path, L"wb");
    if (!f) exit(2);
    fwrite(data, 1, n, f);
    fclose(f);
    *d = NULL;
    return fmt->open(&host, file_path, password, &lay, d);
}

static uint32_t *draw(RidaDoc *d, int page, int w, int h) {
    uint32_t *px = malloc((size_t)w * (size_t)h * 4);
    RidaTile t;
    for (int i = 0; i < w * h; i++) px[i] = 0xFFFFFFFFu;
    memset(&t, 0, sizeof(t));
    t.scale = 0.75f; /* one pixel per point */
    t.w = w;
    t.h = h;
    t.stride = w;
    t.pixels = px;
    fmt->render(d, page, &t);
    return px;
}

static int on_text(void *user, const RidaTextRun *r) {
    KBuf *b = user;
    k_buf_append(b, r->utf8, strlen(r->utf8));
    if (r->line_end) k_buf_byte(b, '\n');
    return 1;
}

static int on_outline(void *user, const RidaOutlineItem *o) {
    put(user, "%d%s@%d ", o->level, o->title, o->page);
    return 1;
}

static int on_link(void *user, const RidaLink *l) {
    put(user, "%s@%d ", l->uri ? l->uri : "", l->page);
    return 1;
}

static int near_color(uint32_t a, uint32_t b) {
    for (int i = 0; i < 24; i += 8)
        if (abs((int)(a >> i & 255) - (int)(b >> i & 255)) > 12) return 0;
    return 1;
}

static void features(void) {
    Builder w;
    RidaDoc *d;
    RidaPageInfo pi;
    char s[128];
    sample(&w);
    CHECK(open_bytes(w.b.data, w.b.len, NULL, &d) == RIDA_OK && d);
    if (!d) return;
    CHECK(fmt->page_count(d) == 2);
    CHECK(fmt->page_info(d, 0, &pi) == RIDA_OK && pi.width == 400 && pi.height == 400);
    CHECK(fmt->prepare_page(d, 1) == RIDA_OK && fmt->page_info(d, 1, &pi) == RIDA_OK && pi.width == 200 && pi.height == 400);
    CHECK(fmt->page_info(d, 2, &pi) != RIDA_OK && fmt->prepare_page(d, -1) != RIDA_OK);

    uint32_t *px = draw(d, 0, 300, 300);
#define AT(x, y) px[(299 - (y)) * W + (x)] /* in points, from the bottom */
#define W 300
    CHECK(near_color(AT(50, 250), 0xFF0000) && near_color(AT(150, 250), 0x0000FF) && near_color(AT(250, 250), 0x00FF00));
    CHECK(near_color(AT(120, 20), 0xFFFFFF)); /* hidden layer */
    CHECK(near_color(AT(152, 138), 0x000000) && near_color(AT(188, 138), 0xFFFFFF));
    CHECK(near_color(AT(255, 5), 0x00FFFF) && near_color(AT(290, 45), 0x00FFFF)); /* form, then stamp */
    int ink = 0;
    for (int y = 150; y < 165; y++)
        for (int x = 10; x < 110; x++) ink += (AT(x, y) & 255) < 100;
    CHECK(ink > 100 && ink < 1000);
#undef W
    free(px);

    /* Turned clockwise: the bottom left corner of the page is at the top left. */
    px = draw(d, 1, 150, 300);
#define TURNED(x, y) px[(x) * 150 + (y)]
    CHECK(near_color(TURNED(150, 75), 0x7F7FFF));                                             /* axial shading */
    CHECK(near_color(TURNED(20, 20), 0x7F7F7F) && near_color(TURNED(65, 10), 0xFF7F7F));      /* half opaque */
    CHECK(near_color(TURNED(110, 20), 0xFF00FF) && near_color(TURNED(140, 20), 0xFFFFFF));    /* soft mask */
    free(px);

    KBuf b = {0};
    CHECK(fmt->text(d, 0, on_text, &b) == RIDA_OK && !strcmp(k_buf_cstr(&b), "Hello world\nSecond l\xC3\xADne\n"));
    b.len = 0;
    CHECK(fmt->outline(d, on_outline, &b) == RIDA_OK && !strcmp(k_buf_cstr(&b), "0One@0 1Sub@1 0Ds@1 "));
    b.len = 0;
    CHECK(fmt->links(d, 0, on_link, &b) == RIDA_OK && strstr(k_buf_cstr(&b), "http://x.test/") && strstr((char *)b.data, "@1 "));
    k_buf_free(&b);
    CHECK(fmt->metadata(d, "title", s, sizeof(s)) == 14 && !strcmp(s, "A (small) test"));
    CHECK(fmt->metadata(d, "date", s, sizeof(s)) && !strcmp(s, "2020-02-29"));
    CHECK(fmt->metadata(d, "language", s, sizeof(s)) && !strcmp(s, "es-EC"));
    CHECK(!fmt->metadata(d, "publisher", s, sizeof(s)) && !*s);
    CHECK(fmt->metadata(d, "title", s, 4) == 3 && !strcmp(s, "A ("));
    fmt->close(d);

    /* without its index the document is rebuilt from the objects */
    size_t cut = w.b.len - 700;
    CHECK(open_bytes(w.b.data, cut, NULL, &d) == RIDA_OK && d && fmt->page_count(d) == 2);
    if (d) fmt->close(d);
    CHECK(open_bytes("hello", 5, NULL, &d) != RIDA_OK && !d);
    CHECK(open_bytes("", 0, NULL, &d) != RIDA_OK && !d);
    k_buf_free(&w.b);
}

/* Made for this test: one red page; the passwords are "user" and "owner". */
static const unsigned char aes256[] = {
    37, 80, 68, 70, 45, 49, 46, 55, 10, 37, 194, 181, 194, 182, 10, 37, 32, 87, 114, 105, 116, 116, 101, 110, 32, 98, 121, 32,
    77, 117, 80, 68, 70, 32, 49, 46, 50, 56, 46, 54, 10, 10, 49, 32, 48, 32, 111, 98, 106, 10, 60, 60, 47, 84, 121, 112,
    101, 47, 67, 97, 116, 97, 108, 111, 103, 47, 80, 97, 103, 101, 115, 32, 50, 32, 48, 32, 82, 47, 73, 110, 102, 111, 60, 60,
    47, 80, 114, 111, 100, 117, 99, 101, 114, 60, 67, 49, 66, 54, 48, 55, 65, 65, 50, 67, 69, 57, 66, 48, 55, 67, 56, 56,
    67, 54, 67, 68, 57, 48, 65, 54, 67, 50, 69, 57, 50, 57, 65, 48, 66, 57, 54, 65, 54, 56, 52, 54, 65, 56, 49, 70,
    57, 69, 67, 56, 56, 69, 70, 69, 55, 52, 51, 49, 50, 66, 53, 52, 50, 69, 62, 62, 62, 62, 62, 10, 101, 110, 100, 111,
    98, 106, 10, 10, 50, 32, 48, 32, 111, 98, 106, 10, 60, 60, 47, 84, 121, 112, 101, 47, 80, 97, 103, 101, 115, 47, 67, 111,
    117, 110, 116, 32, 49, 47, 75, 105, 100, 115, 91, 52, 32, 48, 32, 82, 93, 62, 62, 10, 101, 110, 100, 111, 98, 106, 10, 10,
    51, 32, 48, 32, 111, 98, 106, 10, 60, 60, 62, 62, 10, 101, 110, 100, 111, 98, 106, 10, 10, 52, 32, 48, 32, 111, 98, 106,
    10, 60, 60, 47, 84, 121, 112, 101, 47, 80, 97, 103, 101, 47, 77, 101, 100, 105, 97, 66, 111, 120, 91, 48, 32, 48, 32, 49,
    48, 48, 32, 49, 48, 48, 93, 47, 82, 111, 116, 97, 116, 101, 32, 48, 47, 82, 101, 115, 111, 117, 114, 99, 101, 115, 32, 51,
    32, 48, 32, 82, 47, 80, 97, 114, 101, 110, 116, 32, 50, 32, 48, 32, 82, 47, 67, 111, 110, 116, 101, 110, 116, 115, 91, 53,
    32, 48, 32, 82, 93, 62, 62, 10, 101, 110, 100, 111, 98, 106, 10, 10, 53, 32, 48, 32, 111, 98, 106, 10, 60, 60, 47, 76,
    101, 110, 103, 116, 104, 32, 54, 52, 47, 70, 105, 108, 116, 101, 114, 47, 70, 108, 97, 116, 101, 68, 101, 99, 111, 100, 101, 62,
    62, 10, 115, 116, 114, 101, 97, 109, 10, 20, 251, 167, 115, 43, 112, 233, 14, 75, 75, 36, 71, 155, 222, 43, 24, 58, 174, 158,
    22, 63, 7, 109, 172, 78, 174, 29, 154, 205, 185, 107, 48, 153, 181, 35, 34, 212, 67, 84, 25, 201, 194, 136, 27, 5, 252, 240,
    154, 68, 160, 59, 28, 228, 196, 254, 222, 104, 235, 196, 109, 177, 207, 134, 215, 10, 101, 110, 100, 115, 116, 114, 101, 97, 109, 10,
    101, 110, 100, 111, 98, 106, 10, 10, 120, 114, 101, 102, 10, 48, 32, 54, 10, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 32,
    54, 53, 53, 51, 53, 32, 102, 32, 10, 48, 48, 48, 48, 48, 48, 48, 48, 52, 50, 32, 48, 48, 48, 48, 48, 32, 110, 32,
    10, 48, 48, 48, 48, 48, 48, 48, 49, 55, 50, 32, 48, 48, 48, 48, 48, 32, 110, 32, 10, 48, 48, 48, 48, 48, 48, 48,
    50, 50, 52, 32, 48, 48, 48, 48, 48, 32, 110, 32, 10, 48, 48, 48, 48, 48, 48, 48, 50, 52, 53, 32, 48, 48, 48, 48,
    48, 32, 110, 32, 10, 48, 48, 48, 48, 48, 48, 48, 51, 53, 50, 32, 48, 48, 48, 48, 48, 32, 110, 32, 10, 10, 116, 114,
    97, 105, 108, 101, 114, 10, 60, 60, 47, 83, 105, 122, 101, 32, 54, 47, 82, 111, 111, 116, 32, 49, 32, 48, 32, 82, 47, 73,
    68, 91, 60, 67, 51, 65, 51, 67, 50, 57, 54, 67, 51, 57, 68, 67, 50, 57, 67, 51, 56, 67, 51, 66, 52, 52, 55, 51,
    50, 67, 51, 65, 67, 54, 55, 62, 60, 68, 56, 56, 67, 68, 68, 51, 50, 51, 65, 67, 56, 51, 51, 53, 66, 67, 54, 55,
    66, 65, 70, 70, 57, 70, 54, 48, 51, 50, 52, 56, 67, 62, 93, 47, 69, 110, 99, 114, 121, 112, 116, 60, 60, 47, 70, 105,
    108, 116, 101, 114, 47, 83, 116, 97, 110, 100, 97, 114, 100, 47, 82, 32, 54, 47, 86, 32, 53, 47, 76, 101, 110, 103, 116, 104,
    32, 50, 53, 54, 47, 80, 32, 45, 52, 47, 69, 110, 99, 114, 121, 112, 116, 77, 101, 116, 97, 100, 97, 116, 97, 32, 116, 114,
    117, 101, 47, 83, 116, 109, 70, 47, 83, 116, 100, 67, 70, 47, 83, 116, 114, 70, 47, 83, 116, 100, 67, 70, 47, 67, 70, 60,
    60, 47, 83, 116, 100, 67, 70, 60, 60, 47, 65, 117, 116, 104, 69, 118, 101, 110, 116, 47, 68, 111, 99, 79, 112, 101, 110, 47,
    67, 70, 77, 47, 65, 69, 83, 86, 51, 47, 76, 101, 110, 103, 116, 104, 32, 51, 50, 62, 62, 62, 62, 47, 79, 60, 49, 53,
    52, 56, 69, 50, 70, 52, 69, 66, 65, 53, 49, 49, 55, 50, 51, 56, 68, 54, 68, 57, 54, 57, 49, 66, 49, 66, 53, 54,
    70, 50, 54, 66, 50, 53, 65, 52, 70, 50, 50, 52, 66, 56, 68, 50, 65, 49, 69, 69, 53, 51, 66, 55, 50, 70, 56, 69,
    48, 65, 69, 68, 67, 48, 48, 66, 56, 50, 70, 57, 50, 49, 53, 48, 66, 53, 48, 57, 68, 48, 57, 51, 53, 51, 49, 54,
    52, 67, 70, 68, 57, 53, 49, 69, 51, 67, 62, 47, 85, 60, 66, 51, 49, 57, 51, 52, 53, 49, 52, 65, 54, 54, 49, 69,
    52, 56, 53, 49, 55, 52, 69, 52, 70, 49, 50, 54, 50, 68, 50, 49, 49, 69, 55, 57, 57, 69, 56, 54, 48, 68, 48, 48,
    68, 66, 68, 52, 56, 53, 48, 68, 53, 52, 50, 48, 55, 54, 57, 55, 51, 50, 53, 69, 70, 70, 67, 53, 53, 52, 49, 57,
    70, 48, 56, 48, 68, 56, 65, 53, 65, 52, 70, 53, 48, 56, 69, 53, 67, 65, 67, 52, 70, 53, 70, 66, 70, 67, 62, 47,
    79, 69, 60, 53, 70, 67, 49, 54, 50, 53, 48, 66, 57, 49, 53, 68, 52, 69, 70, 51, 57, 57, 69, 57, 49, 66, 56, 67,
    56, 55, 54, 70, 68, 52, 50, 56, 66, 53, 65, 67, 65, 68, 48, 53, 50, 67, 51, 65, 52, 53, 66, 68, 53, 66, 48, 54,
    53, 56, 67, 52, 51, 52, 65, 49, 50, 51, 66, 62, 47, 85, 69, 60, 50, 53, 57, 52, 51, 57, 54, 70, 53, 50, 57, 67,
    51, 53, 52, 49, 49, 49, 50, 70, 52, 48, 68, 67, 55, 68, 54, 48, 66, 67, 56, 66, 70, 51, 48, 65, 57, 70, 50, 56,
    53, 57, 70, 56, 54, 51, 65, 53, 70, 56, 55, 52, 54, 48, 49, 67, 51, 53, 67, 69, 57, 68, 49, 54, 62, 47, 80, 101,
    114, 109, 115, 60, 66, 65, 70, 66, 48, 53, 68, 50, 69, 56, 51, 56, 67, 53, 54, 53, 53, 51, 57, 50, 70, 57, 49, 67,
    50, 56, 52, 53, 68, 69, 68, 56, 62, 62, 62, 62, 62, 10, 115, 116, 97, 114, 116, 120, 114, 101, 102, 10, 52, 56, 52, 10,
    37, 37, 69, 79, 70, 10,
};
static const unsigned char rc4[] = {
    37, 80, 68, 70, 45, 49, 46, 55, 10, 37, 194, 181, 194, 182, 10, 37, 32, 87, 114, 105, 116, 116, 101, 110, 32, 98, 121, 32,
    77, 117, 80, 68, 70, 32, 49, 46, 50, 56, 46, 54, 10, 10, 49, 32, 48, 32, 111, 98, 106, 10, 60, 60, 47, 84, 121, 112,
    101, 47, 67, 97, 116, 97, 108, 111, 103, 47, 80, 97, 103, 101, 115, 32, 50, 32, 48, 32, 82, 47, 73, 110, 102, 111, 60, 60,
    47, 80, 114, 111, 100, 117, 99, 101, 114, 60, 65, 70, 66, 53, 51, 50, 55, 55, 51, 66, 53, 66, 49, 67, 48, 65, 56, 54,
    48, 50, 69, 52, 55, 51, 62, 62, 62, 62, 62, 10, 101, 110, 100, 111, 98, 106, 10, 10, 50, 32, 48, 32, 111, 98, 106, 10,
    60, 60, 47, 84, 121, 112, 101, 47, 80, 97, 103, 101, 115, 47, 67, 111, 117, 110, 116, 32, 49, 47, 75, 105, 100, 115, 91, 52,
    32, 48, 32, 82, 93, 62, 62, 10, 101, 110, 100, 111, 98, 106, 10, 10, 51, 32, 48, 32, 111, 98, 106, 10, 60, 60, 62, 62,
    10, 101, 110, 100, 111, 98, 106, 10, 10, 52, 32, 48, 32, 111, 98, 106, 10, 60, 60, 47, 84, 121, 112, 101, 47, 80, 97, 103,
    101, 47, 77, 101, 100, 105, 97, 66, 111, 120, 91, 48, 32, 48, 32, 49, 48, 48, 32, 49, 48, 48, 93, 47, 82, 111, 116, 97,
    116, 101, 32, 48, 47, 82, 101, 115, 111, 117, 114, 99, 101, 115, 32, 51, 32, 48, 32, 82, 47, 80, 97, 114, 101, 110, 116, 32,
    50, 32, 48, 32, 82, 47, 67, 111, 110, 116, 101, 110, 116, 115, 91, 53, 32, 48, 32, 82, 93, 62, 62, 10, 101, 110, 100, 111,
    98, 106, 10, 10, 53, 32, 48, 32, 111, 98, 106, 10, 60, 60, 47, 76, 101, 110, 103, 116, 104, 32, 51, 52, 47, 70, 105, 108,
    116, 101, 114, 47, 70, 108, 97, 116, 101, 68, 101, 99, 111, 100, 101, 62, 62, 10, 115, 116, 114, 101, 97, 109, 10, 147, 108, 19,
    204, 34, 50, 210, 252, 225, 222, 130, 230, 165, 110, 146, 100, 243, 199, 48, 24, 109, 93, 75, 11, 66, 56, 194, 59, 121, 155, 235,
    241, 136, 215, 10, 101, 110, 100, 115, 116, 114, 101, 97, 109, 10, 101, 110, 100, 111, 98, 106, 10, 10, 120, 114, 101, 102, 10, 48,
    32, 54, 10, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 32, 54, 53, 53, 51, 53, 32, 102, 32, 10, 48, 48, 48, 48, 48,
    48, 48, 48, 52, 50, 32, 48, 48, 48, 48, 48, 32, 110, 32, 10, 48, 48, 48, 48, 48, 48, 48, 49, 51, 50, 32, 48, 48,
    48, 48, 48, 32, 110, 32, 10, 48, 48, 48, 48, 48, 48, 48, 49, 56, 52, 32, 48, 48, 48, 48, 48, 32, 110, 32, 10, 48,
    48, 48, 48, 48, 48, 48, 50, 48, 53, 32, 48, 48, 48, 48, 48, 32, 110, 32, 10, 48, 48, 48, 48, 48, 48, 48, 51, 49,
    50, 32, 48, 48, 48, 48, 48, 32, 110, 32, 10, 10, 116, 114, 97, 105, 108, 101, 114, 10, 60, 60, 47, 83, 105, 122, 101, 32,
    54, 47, 82, 111, 111, 116, 32, 49, 32, 48, 32, 82, 47, 73, 68, 91, 60, 67, 51, 65, 51, 67, 50, 57, 54, 67, 51, 57,
    68, 67, 50, 57, 67, 51, 56, 67, 51, 66, 52, 52, 55, 51, 50, 67, 51, 65, 67, 54, 55, 62, 60, 68, 67, 54, 70, 49,
    68, 52, 48, 65, 69, 51, 56, 49, 53, 68, 49, 52, 57, 55, 49, 69, 55, 49, 55, 68, 65, 66, 48, 54, 65, 55, 57, 62,
    93, 47, 69, 110, 99, 114, 121, 112, 116, 60, 60, 47, 70, 105, 108, 116, 101, 114, 47, 83, 116, 97, 110, 100, 97, 114, 100, 47,
    82, 32, 51, 47, 86, 32, 50, 47, 76, 101, 110, 103, 116, 104, 32, 49, 50, 56, 47, 80, 32, 45, 52, 47, 69, 110, 99, 114,
    121, 112, 116, 77, 101, 116, 97, 100, 97, 116, 97, 32, 116, 114, 117, 101, 47, 79, 60, 48, 66, 65, 51, 56, 51, 53, 70, 56,
    56, 70, 57, 48, 51, 56, 56, 69, 55, 52, 69, 53, 52, 53, 56, 52, 49, 50, 53, 67, 69, 49, 52, 50, 66, 69, 48, 68,
    69, 50, 52, 67, 54, 66, 48, 68, 51, 55, 55, 52, 54, 69, 48, 55, 53, 66, 56, 57, 49, 55, 53, 54, 54, 55, 49, 62,
    47, 85, 60, 67, 48, 70, 51, 51, 48, 69, 55, 70, 68, 66, 49, 50, 68, 56, 53, 70, 48, 54, 65, 56, 69, 66, 67, 65,
    49, 69, 68, 50, 55, 66, 55, 50, 56, 66, 70, 52, 69, 53, 69, 52, 69, 55, 53, 56, 65, 52, 49, 54, 52, 48, 48, 52,
    69, 53, 54, 70, 70, 70, 65, 48, 49, 48, 56, 62, 62, 62, 62, 62, 10, 115, 116, 97, 114, 116, 120, 114, 101, 102, 10, 52,
    49, 52, 10, 37, 37, 69, 79, 70, 10,
};

static void encryption(void) {
    static const struct { const unsigned char *p; size_t n; } files[] = {{aes256, sizeof(aes256)}, {rc4, sizeof(rc4)}};
    for (int i = 0; i < K_COUNT(files); i++) {
        RidaDoc *d;
        CHECK(open_bytes(files[i].p, files[i].n, NULL, &d) == RIDA_ERR_PASSWORD && !d);
        CHECK(open_bytes(files[i].p, files[i].n, "no", &d) == RIDA_ERR_PASSWORD && !d);
        for (int k = 0; k < 2; k++) {
            CHECK(open_bytes(files[i].p, files[i].n, k ? "owner" : "user", &d) == RIDA_OK && d);
            if (!d) continue;
            uint32_t *px = draw(d, 0, 100, 100);
            CHECK(near_color(px[50 * 100 + 50], 0xFF0000));
            free(px);
            fmt->close(d);
        }
    }
}

/* ---- damage -------------------------------------------------------------- */

static volatile LONG64 started;
static volatile LONG seed_now;

static DWORD WINAPI watchdog(LPVOID p) {
    (void)p;
    for (;;) {
        Sleep(500);
        LONG64 t = started;
        if (t && (LONG64)GetTickCount64() - t > 20000) {
            printf("FAIL stuck on case %ld\n", (long)seed_now);
            fflush(stdout);
            ExitProcess(3);
        }
    }
}

static void exercise(const u8 *data, size_t n, const char *password) {
    RidaDoc *d;
    KBuf b = {0};
    char s[64];
    started = (LONG64)GetTickCount64();
    if (open_bytes(data, n, password, &d) == RIDA_OK && d) {
        RidaPageInfo pi;
        int pages = fmt->page_count(d);
        for (int i = 0; i < K_MIN(pages, 3); i++) {
            fmt->page_info(d, i, &pi);
            free(draw(d, i, 200, 200));
            fmt->text(d, i, on_text, &b);
            fmt->links(d, i, on_link, &b);
        }
        fmt->outline(d, on_outline, &b);
        fmt->metadata(d, "title", s, sizeof(s));
        fmt->close(d);
    }
    k_buf_free(&b);
    started = 0;
}

static u32 rnd(u32 *s) {
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return *s;
}

static void damage(int rounds) {
    static const char *const junk[] = {"-1", "99999999999", "0", "[", "<<", ">>", "R", "1 0 R", "3 0 R", "13 0 R", "(", "null", "/", "1e30", "endobj", "q ", "%"};
    Builder w;
    sample(&w);
    CreateThread(NULL, 0, watchdog, NULL, 0, NULL);
    for (size_t n = 0; n < w.b.len; n += 97) exercise(w.b.data, n, NULL);
    u8 *copy = malloc(w.b.len + 64);
    for (int i = 1; i <= rounds; i++) {
        u32 s = (u32)i * 2654435761u;
        const u8 *from = i % 8 == 7 ? aes256 : w.b.data;
        size_t n = i % 8 == 7 ? sizeof(aes256) : w.b.len;
        seed_now = i;
        memcpy(copy, from, n);
        for (u32 k = 1 + rnd(&s) % 12; k--;) {
            size_t at = rnd(&s) % n;
            if (i & 1) {
                copy[at] = (u8)rnd(&s);
            } else {
                /* tokens where numbers were do more harm than noise */
                while (at < n && !(copy[at] >= '0' && copy[at] <= '9')) at++;
                const char *j = junk[rnd(&s) % K_COUNT(junk)];
                size_t len = strlen(j);
                if (at + len < n) memcpy(copy + at, j, len);
            }
        }
        exercise(copy, n, "user");
    }
    free(copy);
    k_buf_free(&w.b);
}

int main(void) {
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    wchar_t dll[MAX_PATH];
    if (argc > 1) {
        wcsncpy(dll, argv[1], MAX_PATH - 1);
        dll[MAX_PATH - 1] = 0;
    } else {
        DWORD n = GetModuleFileNameW(NULL, dll, MAX_PATH - 32);
        while (n && dll[n - 1] != '\\') n--;
        wcscpy(dll + n, L"..\\plugins\\pdf\\pdf.dll");
    }
    HMODULE m = LoadLibraryW(dll);
    RidaFormatEntry entry = m ? (RidaFormatEntry)(void (*)(void))GetProcAddress(m, RIDA_FORMAT_ENTRY_NAME) : NULL;
    fmt = entry ? entry(RIDA_FORMAT_ABI) : NULL;
    if (!fmt) {
        puts("cannot load pdf.dll");
        return 2;
    }
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"rpt", 0, file_path);
    features();
    encryption();
    damage(argc > 2 ? _wtoi(argv[2]) : 600);
    DeleteFileW(file_path);
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}