/*
 * Checks of the HTML + CSS engine with small documents written here. Geometry
 * is read back from the pixels: every box of interest has a colour of its own.
 * Usage: web_test [fuzz rounds]
 */
#include "web/web.h"
#include "kit/font.h"
#include "web/layout/math.h"
#include "web/text/text.h"
#include "kit/io.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, bad;
#define CHECK(x)                                                    \
    do {                                                            \
        checks++;                                                   \
        if (!(x)) bad++, printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); \
    } while (0)

/* ---- a page ------------------------------------------------------------------- */

enum { MAX_H = 3000 };

typedef struct Page {
    WebEnv *env;
    WebDoc *doc;
    u32 *px;
    int w, h;
} Page;

typedef struct Rect { int x, y, w, h; } Rect;

static u8 *load(void *ctx, const char *url, size_t *size) {
    static const struct { const char *url, *data; } files[] = {
        {"extra.css", "@import 'loop.css'; .imported{background:#010203;width:33px;height:5px}"},
        {"loop.css", "@import 'extra.css'; .loop{color:red}"},
        {"dot.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><rect width='10' height='10' fill='#0a0b0c'/></svg>"},
        {"self.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><image href='self.svg' width='10' height='10'/></svg>"}};
    (void)ctx;
    for (int i = 0; i < K_COUNT(files); i++)
        if (!strcmp(files[i].url, url)) {
            *size = strlen(files[i].data);
            return (u8 *)k_strdup(files[i].data);
        }
    return NULL;
}

static WebView plain_view(float width) {
    WebView v;
    memset(&v, 0, sizeof(v));
    v.width = width;
    v.height = 1000;
    v.font_scale = 1;
    v.fg = 0xFF000000;
    v.bg = 0xFFFFFFFF;
    v.link = 0xFF0000FF;
    return v;
}

static Page open_page(const char *url, const char *html, size_t n, const WebView *v) {
    static const WebLoader loader = {NULL, load};
    Page p;
    float w, h;
    p.env = web_env_new(&loader, 1 << 24);
    p.doc = web_doc_open(p.env, url, (const u8 *)html, n, v);
    web_doc_size(p.doc, &w, &h);
    p.w = (int)K_CLAMP(ceilf(w), 1, 2000);
    p.h = (int)K_CLAMP(ceilf(h), 1, MAX_H);
    p.px = k_alloc((size_t)p.w * (size_t)p.h * 4);
    for (int i = 0; i < p.w * p.h; i++) p.px[i] = v->bg;
    KCanvas c;
    k_canvas_init(&c, p.px, p.w, 0, 0, p.w, p.h);
    web_doc_paint(p.doc, &c, k_mat_identity(), NULL);
    k_canvas_done(&c);
    return p;
}

static void close_page(Page *p) {
    web_doc_free(p->doc);
    web_env_free(p->env);
    k_free(p->px);
}

/* A body without margins, 400 pixels wide, set in Arial 20/24. */
static Page show_with(const char *body, const WebView *v) {
    KBuf b = {0};
    k_buf_str(&b, "<!DOCTYPE html><style>body{margin:0;font:20px/24px Arial}</style><body>");
    k_buf_str(&b, body);
    Page p = open_page("test.html", k_buf_cstr(&b), b.len, v);
    k_buf_free(&b);
    return p;
}

static Page show(const char *body) {
    WebView v = plain_view(400);
    return show_with(body, &v);
}

/* Bounds of a colour. */
static Rect find(const Page *p, u32 rgb) {
    int x0 = p->w, y0 = p->h, x1 = 0, y1 = 0;
    for (int y = 0; y < p->h; y++)
        for (int x = 0; x < p->w; x++)
            if ((p->px[y * p->w + x] & 0xFFFFFF) == rgb) {
                x0 = K_MIN(x0, x), x1 = K_MAX(x1, x + 1);
                y0 = K_MIN(y0, y), y1 = K_MAX(y1, y + 1);
            }
    Rect none = {-1, -1, 0, 0}, r = {x0, y0, x1 - x0, y1 - y0};
    return x1 ? r : none;
}

static int is(const Page *p, u32 rgb, int x, int y, int w, int h) {
    Rect r = find(p, rgb);
    int ok = r.x == x && r.y == y && r.w == w && r.h == h;
    if (!ok) printf("  #%06X is at %d,%d %dx%d, expected %d,%d %dx%d\n", rgb, r.x, r.y, r.w, r.h, x, y, w, h);
    return ok;
}

static u32 at(const Page *p, int x, int y) { return x < p->w && y < p->h ? p->px[y * p->w + x] & 0xFFFFFF : 0xBAD0BAD; }

typedef struct Text {
    KBuf all;
    const char *want;
    float x, y, w, h;
    int found, lines;
} Text;

static int on_text(void *user, const char *s, float x, float y, float w, float h, int line_end) {
    Text *t = user;
    k_buf_str(&t->all, s);
    if (line_end) k_buf_byte(&t->all, '|');
    t->lines += line_end;
    if (t->want && !t->found && !strncmp(s, t->want, strlen(t->want))) {
        t->found = 1;
        t->x = x, t->y = y, t->w = w, t->h = h;
    }
    return 1;
}

static Text word(const Page *p, const char *want) {
    Text t;
    memset(&t, 0, sizeof(t));
    t.want = want;
    web_doc_text(p->doc, on_text, &t);
    k_buf_free(&t.all);
    return t;
}

/* All the text, with | at the end of each line. */
static int reads(const Page *p, const char *expected) {
    Text t;
    memset(&t, 0, sizeof(t));
    web_doc_text(p->doc, on_text, &t);
    int ok = !strcmp(k_buf_cstr(&t.all), expected);
    if (!ok) printf("  text is \"%s\", expected \"%s\"\n", k_buf_cstr(&t.all), expected);
    k_buf_free(&t.all);
    return ok;
}

#define PAGE(html) Page p = show(html)
#define DONE close_page(&p)

/* ---- boxes ---------------------------------------------------------------------- */

static void blocks(void) {
    {
        PAGE("<div style='width:100px;height:20px;padding:5px;border:3px solid #111213;margin:10px;background:#a0b0c0'></div>");
        CHECK(is(&p, 0x111213, 10, 10, 116, 36));
        CHECK(is(&p, 0xA0B0C0, 13, 13, 110, 30));
        DONE;
    }
    {
        PAGE("<div style='box-sizing:border-box;width:50%;height:40px;padding:5px;border:3px solid #111213;margin:0 auto'></div>");
        CHECK(is(&p, 0x111213, 100, 0, 200, 40));
        DONE;
    }
    { /* margins collapse between siblings and out of a parent; borders stop them */
        PAGE("<div style='background:#010101'><p style='margin:20px 0;height:10px;background:#020202'></p></div>"
             "<p style='margin:30px 0 0;height:10px;background:#030303'></p>"
             "<div style='border:1px solid #040404'><p style='margin:7px 0;height:10px;background:#050505'></p></div>");
        CHECK(is(&p, 0x020202, 0, 20, 400, 10));
        CHECK(is(&p, 0x030303, 0, 60, 400, 10));
        CHECK(is(&p, 0x050505, 1, 78, 398, 10));
        CHECK(is(&p, 0x040404, 0, 70, 400, 26));
        DONE;
    }
    {
        PAGE("<div style='width:300px;max-width:120px;min-height:15px;background:#010101'></div>"
             "<div style='width:calc(50% - 20px + 1em);height:min(30px,2em);background:#020202'></div>"
             "<div style='width:clamp(10px,50%,60px);aspect-ratio:3/1;background:#030303'></div>");
        CHECK(is(&p, 0x010101, 0, 0, 120, 15));
        CHECK(is(&p, 0x020202, 0, 15, 200, 30));
        CHECK(is(&p, 0x030303, 0, 45, 60, 20));
        DONE;
    }
    { /* an anonymous block has no border of its own */
        PAGE("<div style='height:10px;background:#010101'></div><span style='display:inline-block;width:20px;height:24px;background:#020202;vertical-align:top'></span>"
             "<div style='height:10px;background:#030303'></div>");
        CHECK(is(&p, 0x020202, 0, 10, 20, 24));
        CHECK(is(&p, 0x030303, 0, 34, 400, 10));
        DONE;
    }
}

static void floats(void) {
    {
        PAGE("<div style='float:left;width:100px;height:50px;background:#010101'></div><div style='float:right;width:60px;height:30px;background:#020202'></div>"
             "<div style='float:left;width:300px;height:10px;background:#030303'></div>"
             "<div style='overflow:hidden;height:5px;background:#040404'></div><div style='clear:both;height:5px;background:#050505'></div>");
        CHECK(is(&p, 0x010101, 0, 0, 100, 50));
        CHECK(is(&p, 0x020202, 340, 0, 60, 30));
        CHECK(is(&p, 0x030303, 100, 30, 300, 10)); /* no room before the right one ends */
        CHECK(is(&p, 0x040404, 100, 0, 240, 5)); /* a new context fits between them */
        CHECK(is(&p, 0x050505, 0, 50, 400, 5));
        DONE;
    }
    {
        PAGE("<div style='float:left;width:100px;height:24px'></div>one<br>two");
        CHECK(word(&p, "one").x == 100 && word(&p, "two").x == 0);
        DONE;
    }
}

static void positions(void) {
    {
        PAGE("<div style='position:relative;height:100px;margin-left:50px'>"
             "<div style='position:absolute;right:10px;bottom:20px;width:30px;height:15px;background:#010101'></div>"
             "<div style='position:absolute;left:5px;right:5px;top:0;height:4px;background:#020202'></div>"
             "<div style='position:relative;left:7px;top:9px;width:20px;height:20px;background:#030303'></div></div>");
        CHECK(is(&p, 0x010101, 360, 65, 30, 15));
        CHECK(is(&p, 0x020202, 55, 0, 340, 4));
        CHECK(is(&p, 0x030303, 57, 9, 20, 20));
        DONE;
    }
    { /* the order of painting */
        PAGE("<div style='position:absolute;z-index:2;width:20px;height:20px;background:#010101'></div>"
             "<div style='position:absolute;z-index:1;width:20px;height:20px;background:#020202'></div>"
             "<div style='width:40px;height:20px;background:#030303'></div>"
             "<div style='position:absolute;z-index:-1;top:0;width:60px;height:20px;background:#040404'></div>");
        CHECK(at(&p, 5, 5) == 0x010101 && at(&p, 30, 5) == 0x030303 && at(&p, 50, 5) == 0x040404);
        DONE;
    }
    { /* an inline box takes its text along */
        PAGE("<p style='margin:0'>a <span style='position:relative;top:6px;left:3px'>moved</span> b</p>");
        CHECK(fabsf(word(&p, "moved").y - word(&p, "a").y - 6) < 0.01f);
        CHECK(fabsf(word(&p, "b").y - word(&p, "a").y) < 0.01f);
        DONE;
    }
    {
        PAGE("<div style='width:50px;height:20px;overflow:hidden'><div style='width:90px;height:90px;background:#010101'></div></div>"
             "<div style='width:20px;height:10px;transform:translate(30px,5px) scale(2);transform-origin:0 0;background:#020202'></div><div style='height:50px'></div>");
        CHECK(is(&p, 0x010101, 0, 0, 50, 20));
        CHECK(is(&p, 0x020202, 30, 25, 40, 20));
        DONE;
    }
}

static void flex_and_grid(void) {
    {
        PAGE("<div style='display:flex;gap:10px'><div style='flex:1;height:10px;background:#010101'></div>"
             "<div style='flex:3;background:#020202'></div><div style='width:30px;order:-1;background:#030303'></div></div>");
        CHECK(is(&p, 0x030303, 0, 0, 30, 10));
        Rect one = find(&p, 0x010101); /* 87.5 */
        CHECK(one.x == 40 && (one.w == 87 || one.w == 88));
        CHECK(find(&p, 0x020202).x + find(&p, 0x020202).w == 400);
        DONE;
    }
    {
        PAGE("<div style='display:flex;justify-content:space-between;align-items:center;height:50px'><i style='width:20px;height:10px;background:#010101'></i>"
             "<i style='width:20px;height:30px;background:#020202'></i><i style='width:20px;align-self:stretch;background:#030303'></i></div>"
             "<div style='display:flex;flex-wrap:wrap;width:100px'><i style='width:60px;height:10px;background:#040404'></i><i style='width:60px;height:10px;background:#050505'></i></div>");
        CHECK(is(&p, 0x010101, 0, 20, 20, 10));
        CHECK(is(&p, 0x020202, 190, 10, 20, 30));
        CHECK(is(&p, 0x030303, 380, 0, 20, 50));
        CHECK(is(&p, 0x040404, 0, 50, 60, 10));
        CHECK(is(&p, 0x050505, 0, 60, 60, 10));
        DONE;
    }
    {
        PAGE("<div style='display:grid;grid-template-columns:100px 1fr 2fr;gap:10px;grid-auto-rows:20px'><i style='background:#010101'></i>"
             "<i style='grid-column:span 2;background:#020202'></i><i style='grid-column:3;background:#030303'></i><i style='grid-row:2/4;grid-column:1;background:#040404'></i></div>");
        CHECK(is(&p, 0x010101, 0, 0, 100, 20));
        CHECK(is(&p, 0x020202, 110, 0, 290, 20));
        CHECK(is(&p, 0x030303, 213, 30, 187, 20));
        CHECK(is(&p, 0x040404, 0, 30, 100, 50));
        DONE;
    }
}

static void tables(void) {
    {
        PAGE("<table style='border-spacing:4px'><tr><td style='width:50px;height:20px;padding:0;background:#010101'><td rowspan=2 style='width:30px;padding:0;background:#020202'>"
             "<tr><td style='height:10px;padding:0;background:#030303'></table>");
        CHECK(is(&p, 0x010101, 4, 4, 50, 20));
        CHECK(is(&p, 0x020202, 58, 4, 30, 34));
        CHECK(is(&p, 0x030303, 4, 28, 50, 10));
        DONE;
    }
    { /* collapsed: one line between neighbours, on the four sides of each cell */
        PAGE("<table style='border-collapse:collapse'><tr><td style='border:2px solid #010101;width:40px;height:20px;padding:0'><td style='border:2px solid #010101;width:40px;padding:0'></table>");
        CHECK(is(&p, 0x010101, 0, 0, 86, 24));
        CHECK(at(&p, 20, 0) == 0x010101 && at(&p, 20, 23) == 0x010101 && at(&p, 42, 12) == 0x010101 && at(&p, 20, 12) == 0xFFFFFF);
        DONE;
    }
    {
        PAGE("<table style='table-layout:fixed;width:200px;border-spacing:0'><tr><td style='width:50px;height:10px;padding:0;background:#010101'><td style='padding:0;background:#020202'></table>");
        CHECK(is(&p, 0x010101, 0, 0, 50, 10));
        CHECK(is(&p, 0x020202, 50, 0, 150, 10));
        DONE;
    }
}

/* ---- text -------------------------------------------------------------------------- */

static void text(void) {
    {
        PAGE("<p style='margin:0'>  one\n two  <b>three</b> </p><p style='margin:0'>f&eacute;e &amp; &#x41;</p><pre style='margin:0'>a  b\nc</pre>");
        CHECK(reads(&p, "one two three|f\xC3\xA9" "e & A|a  b|c|"));
        DONE;
    }
    {
        PAGE("<div style='text-align:right'>end</div><div style='text-align:center'>mid</div><div style='text-indent:2em'>in</div>");
        Text e = word(&p, "end"), m = word(&p, "mid");
        CHECK(fabsf(e.x + e.w - 400) < 0.1f && fabsf(m.x + m.w / 2 - 200) < 0.1f);
        CHECK(word(&p, "in").x == 40);
        CHECK(fabsf(m.y - e.y - 24) < 0.01f);
        DONE;
    }
    { /* a justified line reaches the edge, the last one does not */
        PAGE("<p style='margin:0;width:200px;text-align:justify'>some words that need more than one line zz</p>");
        Text z = word(&p, "zz"), s = word(&p, "some");
        CHECK(z.x + z.w < 199 && s.x == 0 && z.y > s.y);
        DONE;
    }
    {
        PAGE("<p style='margin:0;width:75px'>hyphen&shy;ation</p><p style='margin:0;width:75px;hyphens:none'>hyphen&shy;ation</p>"
             "<p style='margin:0;width:60px;overflow-wrap:anywhere'>unbreakable</p>");
        /* a word broken at a soft hyphen reads as one: no end of line inside */
        CHECK(reads(&p, "hyphenation|hyphenation|unbre|akable|"));
        DONE;
    }
    { /* Japanese: closing punctuation never starts a line, opening never ends it */
        PAGE("<p style='margin:0;width:100px;font-family:Yu Gothic,MS Gothic,Meiryo'>\xE3\x81\x82\xE3\x81\x84\xE3\x81\x86\xE3\x81\x88\xE3\x81\x8A\xE3\x80\x82\xE3\x81\x8B\xE3\x81\x8D\xE3\x80\x8C\xE3\x81\x8F</p>");
        Text full = word(&p, "\xE3\x80\x82");
        CHECK(!full.found || full.x > 0);
        DONE;
    }
    { /* the reading of a ruby pair is above its base, and both are found by a search */
        PAGE("<p style='margin:40px 0'><ruby>\xE6\xBC\xA2<rp>(</rp><rt>kan</rt><rp>)</rp></ruby>x</p>");
        Text b = word(&p, "\xE6\xBC\xA2"), r = word(&p, "kan");
        CHECK(b.found && r.found && r.y < b.y && r.h < b.h && !word(&p, "(").found);
        DONE;
    }
    {
        PAGE("<style>.c{counter-reset:n}.c i{counter-increment:n}.c i::before{content:counter(n,upper-roman) '. '}</style>"
             "<div class=c><i>a</i> <i>b</i></div><ol start=4 style='margin:0'><li>four</ol><div style='text-transform:uppercase'>up</div>");
        CHECK(word(&p, "II.").found && word(&p, "4.").found && word(&p, "up").found);
        DONE;
    }
    {
        PAGE("<p dir=rtl style='margin:0'>\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D ab</p>");
        Text h = word(&p, "\xD7\xA9"), l = word(&p, "ab");
        CHECK(h.found && l.found && fabsf(h.x + h.w - 400) < 0.5f && l.x < h.x);
        DONE;
    }
    { /* vertical writing starts at the right and goes down */
        PAGE("<style>html{writing-mode:vertical-rl}</style><p style='margin:0'>\xE4\xB8\x80\xE4\xBA\x8C</p><p style='margin:0'>\xE4\xB8\x89</p>");
        Text a = word(&p, "\xE4\xB8\x80"), c = word(&p, "\xE4\xB8\x89");
        CHECK(a.found && c.found && a.x > 360 && c.x < a.x && a.h > a.w);
        DONE;
    }
}

/* ---- cascade ---------------------------------------------------------------------------- */

static void cascade(void) {
    static const struct { const char *css, *body; int hit; } rules[] = {
        {"p.a{%}", "<p class='x a' id=t>", 1},
        {"div p,#none{%}", "<div><b><p id=t>", 1},
        {"div>p{%}", "<div><section><p id=t>", 0},
        {"h1+p{%}", "<h1></h1><p id=t>", 1},
        {"h1~p{%}", "<h1></h1><h2></h2><p id=t>", 1},
        {"p:nth-child(2n+1){%}", "<h1></h1><p></p><p id=t>", 1},
        {"p:nth-last-child(1){%}", "<p id=t></p><b></b>", 0},
        {"p:nth-of-type(2){%}", "<p></p><b></b><p id=t>", 1},
        {"p:not(.a):not(.b){%}", "<p class=c id=t>", 1},
        {":is(h1,.a,p){%}", "<p id=t>", 1},
        {"p:lang(es){%}", "<div lang=es-PE><p id=t>", 1},
        {"[data-x~='two']{%}", "<p data-x='one two' id=t>", 1},
        {"[data-x$='wo'][data-x^='one']{%}", "<p data-x='one two' id=t>", 1},
        {"p:empty{%}", "<p id=t>x", 0},
        {"p{%;}p:made-up{background:red}", "<p id=t>", 1},
        {"p{%!important}#t{background:red}", "<p id=t>", 1},
        {"@media screen and (min-width:300px){p{%}}", "<p id=t>", 1},
        {"@media print{p{%}}", "<p id=t>", 0},
        {"@media (prefers-color-scheme:dark){p{%}}", "<p id=t>", 0},
        {"@supports (display:grid) and (not (display:nonsense)){p{%}}", "<p id=t>", 1},
        {"p{color:red;;{} ;@x;}p{%}", "<p id=t>", 1},
        {"/* } */ p{%}", "<p id=t>", 1},
        /* :has() */
        {"p:has(b){%}", "<p id=t><i><b>x</b></i>", 1},
        {"p:has(> b){%}", "<p id=t><i><b>x</b></i>", 0},
        {"p:has(+ h1){%}", "<p id=t></p><h1></h1>", 1},
        {"p:has(+ h1){%}", "<p id=t></p><b></b><h1></h1>", 0},
        {"p:has(~ h1 b){%}", "<p id=t></p><i></i><h1><b></b></h1>", 1},
        {"div:has(> .a .b) p{%}", "<div><i class=a><b class=b></b></i><p id=t></div>", 1},
        {"p:not(:has(img,b)){%}", "<p id=t><i>x</i>", 1},
        {"p:has(b){%}.a{background:red}", "<p class=a id=t><b>x</b>", 0},
        {"p:has(#none){background:red}p{%}", "<p id=t><b>x</b>", 1},
        /* nesting */
        {"div{color:red;p{%}}", "<div><p id=t></div>", 1},
        {"div{& > p{%}}", "<div><b><p id=t></p></b></div>", 0},
        {"div{> p{%}}", "<div><p id=t></div>", 1},
        {".a{&.b{%}}", "<p class='a b' id=t>", 1},
        {".a{.b &{%}}", "<div class=b><p class=a id=t></div>", 1},
        {"p{b:hover{} ;%;i{color:red}}", "<p id=t>", 1},
        {"p{@media (min-width:100px){%}}", "<p id=t>", 1},
        {"p{@media (min-width:1000px){%}}", "<p id=t>", 0},
        {"p{i{color:red} %}", "<p id=t>", 1},
        {"#none,p{&{%}}p.a.b{background:red}", "<p class='a b' id=t>", 1}, /* & weighs as the heaviest of its list */
        {"div{p{&.a{%}}}", "<div><p class=a id=t></div>", 1},
        /* layers */
        {"@layer x{#t{background:red}}p{%}", "<p id=t>", 1},
        {"@layer x,y;@layer y{p{%}}@layer x{#t{background:red}}", "<p id=t>", 1},
        {"@layer x{p{background:red}@layer in{#t{background:red}}p{%}}", "<p id=t>", 1},
        {"@layer x{p{%!important}}#t{background:red!important}", "<p id=t>", 1},
        {"@layer x.y{p{color:red}}@layer x{@layer y{p{background:red}}@layer z;}@layer x.z{p{%}}@layer x.y{#t{background:red}}", "<p id=t>", 1},
        {"@layer x{p{%}}@layer y{p{background:revert-layer}}", "<p id=t>", 1},
        {"p{%}@media print{@layer x{p{background:red}}}", "<p id=t>", 1},
        /* scope */
        /* the rest */
        {"p:nth-child(2 of .a){%}", "<b></b><p class=a></p><i></i><p class=a id=t>", 1},
        {"p:nth-child(2 of .a){%}", "<b></b><p class=a></p><p class=b id=t>", 0},
        {"p{background:red;all:unset;display:block;%}", "<p id=t>", 1},
        {"@supports selector(:has(b)) and (width:round(up,3px,2px)){p{%}}", "<p id=t>", 1},
    };
    for (int i = 0; i < K_COUNT(rules); i++) {
        KBuf b = {0};
        k_buf_str(&b, "<style>#t{height:10px;margin:0}");
        const char *mark = strchr(rules[i].css, '%');
        k_buf_append(&b, rules[i].css, (size_t)(mark - rules[i].css));
        k_buf_str(&b, "background:#010203");
        k_buf_str(&b, mark + 1);
        k_buf_str(&b, "</style><main>"); /* the sheet itself must not count as a sibling */
        k_buf_str(&b, rules[i].body);
        Page p = show(k_buf_cstr(&b));
        checks++;
        if ((find(&p, 0x010203).w > 0) != rules[i].hit) bad++, printf("FAIL rule %s\n", rules[i].css);
        DONE;
        k_buf_free(&b);
    }
    {
        PAGE("<style>:root{--a:#010101;--b:var(--a)}p{margin:0;height:10px;width:10px}</style><p style='background:var(--b)'><p style='background:var(--no,#020202)'>"
             "<p style='--c:var(--d);--d:var(--c);background:var(--c)'><div style='color:#030303;border-top:5px solid'></div>"
             "<div style='background:#040404'><p style='background:inherit;margin-left:50px'></div>");
        CHECK(is(&p, 0x010101, 0, 0, 10, 10));
        CHECK(is(&p, 0x020202, 0, 10, 10, 10));
        CHECK(is(&p, 0x030303, 0, 30, 400, 5));
        CHECK(is(&p, 0x040404, 0, 35, 400, 10));
        DONE;
    }
    { /* ours and the element's own come back */
        PAGE("<style>b{font-weight:revert}h1{margin:0;font-size:revert}div{display:inline}div{display:revert;height:5px;background:#010101}</style><div></div><h1>x</h1>");
        CHECK(at(&p, 390, 2) == 0x010101 && at(&p, 390, 6) == 0xFFFFFF);
        CHECK(word(&p, "x").h > 30);
        DONE;
    }
    {
        static const struct { const char *css; int w; } sizes[] = {
            {"round(37px,10px)", 40}, {"round(down,37px,10px)", 30}, {"mod(37px,10px)", 7}, {"rem(-37px,10px) + 20px", 13},
            {"100px*sin(90deg)", 100}, {"100px*cos(60deg)", 50}, {"10px*pow(2,3)", 80}, {"10px*sqrt(16)", 40}, {"hypot(30px,40px)", 50},
            {"100px*sign(-3px) + 150px", 50}, {"abs(-20px)", 20}, {"100px*tan(atan(.5))", 50}, {"10px*exp(0)", 10}, {"10px*log(8,2)", 30},
            {"100px*sin(pi/2)", 100}, {"min(50%,3em)", 60}, {"10px*(90deg/45deg)", 20}};
        for (int i = 0; i < K_COUNT(sizes); i++) {
            char html[200];
            snprintf(html, sizeof(html), "<div style='height:10px;background:#010101;width:calc(%s)'></div>", sizes[i].css);
            Page p = show(html);
            checks++;
            if (find(&p, 0x010101).w != sizes[i].w) bad++, printf("FAIL size %s is %d\n", sizes[i].css, find(&p, 0x010101).w);
            DONE;
        }
    }
    {
        PAGE("<style>@counter-style a{system:cyclic;symbols:X Y;suffix:') ';prefix:'('}@counter-style n{system:numeric;symbols:o i;pad:4 o}"
             "@counter-style r{system:additive;additive-symbols:5 V,1 I;range:1 8;fallback:n}@counter-style f{system:fixed 3;symbols:p q}"
             "@counter-style e{system:extends decimal;negative:m;suffix:' '}ol{margin:0}</style>"
             "<ol style='list-style:a'><li><li><li></ol><ol style='list-style:n' start=5><li></ol><ol style='list-style:r' start=8><li><li></ol>"
             "<ol style='list-style:f' start=4><li><li></ol><ol style='list-style:e' start=-7><li></ol><ol style=\"list-style:symbols(alphabetic '*' '+')\" start=3><li></ol>");
        CHECK(word(&p, "(X)").found && word(&p, "(Y)").found && word(&p, "oioi.").found && word(&p, "VIII.").found && word(&p, "ioio.").found == 0);
        CHECK(word(&p, "ioo").found && word(&p, "q.").found && word(&p, "5.").found && word(&p, "m7").found && word(&p, "**").found);
        DONE;
    }
    { /* "none" is the image or the type, whichever is not said */
        PAGE("<ul style='list-style:none'><li>aa</ul><ul><li style='list-style:none inside'>bb</ul>");
        CHECK(word(&p, "aa").found && word(&p, "bb").found && !word(&p, "\xE2\x80\xA2").found);
        DONE;
    }
    {
        PAGE("<ul style='list-style:none disc'><li>aa</ul>");
        CHECK(word(&p, "\xE2\x80\xA2").found);
        DONE;
    }
    { /* boxes across the columns, however deep; positioned boxes stay in theirs */
        PAGE("<style>i{display:block;break-inside:avoid;height:20px;width:30px}</style><div style='columns:2;column-gap:0'>"
             "<i style='background:#010101'></i><i style='background:#020202;position:relative'></i>"
             "<section style='border-left:4px solid #0a0a0a;padding-top:6px'><i style='background:#030303'></i><h1 style='column-span:all;margin:0;height:10px;background:#040404'></h1>"
             "<i style='background:#050505'></i><i style='background:#060606'></i></section></div>");
        CHECK(is(&p, 0x010101, 0, 0, 30, 20) && is(&p, 0x020202, 0, 20, 30, 20));
        CHECK(is(&p, 0x030303, 204, 6, 30, 20));
        CHECK(is(&p, 0x040404, 0, 40, 400, 10));
        CHECK(is(&p, 0x050505, 4, 50, 30, 20) && is(&p, 0x060606, 204, 50, 30, 20));
        DONE;
    }
    { /* filling and balancing a given height; from right to left */
        PAGE("<style>i{display:block;break-inside:avoid;height:20px;width:30px}div{columns:2;column-gap:0;height:60px}</style>"
             "<div style='column-fill:auto'><i></i><i></i><i></i><i style='background:#010101'></i></div><div><i></i><i></i><i style='background:#020202'></i><i></i></div>"
             "<div dir=rtl style='height:auto'><i style='background:#030303'></i><i style='background:#040404'></i></div>");
        CHECK(is(&p, 0x010101, 200, 0, 30, 20) && is(&p, 0x020202, 200, 60, 30, 20));
        CHECK(is(&p, 0x030303, 370, 120, 30, 20) && is(&p, 0x040404, 170, 120, 30, 20));
        DONE;
    }
    { /* columns that go on over several pages */
        WebView v = plain_view(400);
        v.page_height = 100;
        Page p = show_with("<style>i{display:block;break-inside:avoid;height:30px;width:30px}</style><p style='height:40px;margin:0'></p><div style='columns:2;column-gap:0'><i></i><i style='background:#010101'></i>"
                           "<i></i><i></i><i style='background:#020202'></i><i></i><i style='background:#030303'></i></div><b style='background:#040404;display:block;height:9px'></b>", &v);
        CHECK(is(&p, 0x010101, 0, 70, 30, 30) || is(&p, 0x010101, 200, 40, 30, 30));
        CHECK(is(&p, 0x020202, 0, 100, 30, 30) && is(&p, 0x030303, 200, 100, 30, 30));
        CHECK(is(&p, 0x040404, 0, 160, 400, 9));
        DONE;
    }
    { /* embeddings, isolates and logical sides */
        PAGE("<style>p{margin:0}</style><p>a <bdo dir=rtl>bcd</bdo> e<p dir=rtl>\xD7\x91 <span>123</span>.<p>x <bdi>\xD7\x90 1</bdi>, 2<p>\xE2\x80\xAE" "fgh\xE2\x80\xAC"
             "<div dir=rtl style='border-inline-start:9px solid #c01122;margin-inline:20px 40px;height:5px'></div>"
             "<div dir=auto style='padding-inline-start:30px;height:5px'>\xD7\x90<b style='float:right;width:5px;height:5px;background:#22c011'></b></div>");
        CHECK(word(&p, "\xD7\x91").x > word(&p, "123").x && word(&p, "a").x < word(&p, "bcd").x);
        CHECK(is(&p, 0xC01122, 371, 96, 9, 5));
        CHECK(is(&p, 0x22C011, 365, 101, 5, 5));
        CHECK(word(&p, ", ").x > word(&p, "x").x + 10 && word(&p, "2").x > word(&p, "x").x);
        DONE;
    }
    { /* shaping: letters that join are narrower, marks take no room, vowels move */
        PAGE("<style>p{margin:0;font:40px 'Segoe UI';float:left;clear:left}.n{font-family:'Nirmala UI'}.t{font-family:'Leelawadee UI'}</style>"
             "<p id=a style='background:#010055'>\xD8\xA8\xD8\xA8\xD8\xA8<p id=b style='background:#020055'>\xD8\xA8\xE2\x80\x8C\xD8\xA8\xE2\x80\x8C\xD8\xA8<p style='background:#030055'>\xD8\xA8\xD9\x8E\xD8\xA8\xD9\x90\xD8\xA8\xD9\x8F"
             "<p class=n style='background:#040055'>\xE0\xA4\x95\xE0\xA5\x8D\xE0\xA4\xB7\xE0\xA4\xBF<p class=n style='background:#050055'>\xE0\xA4\x95\xE0\xA4\xB7<p style='background:#060055'>e\xCC\x81<p style='background:#070055'>\xC3\xA9");
        int w[8];
        for (int i = 1; i < 8; i++) w[i] = find(&p, (u32)i << 16 | 0x55).w;
        CHECK(w[1] && w[1] < w[2] * 0.95f);
        CHECK(abs(w[3] - w[1]) <= 1);
        CHECK(w[4] && w[4] < w[5]); /* a conjunct and its vowel against two letters */
        CHECK(w[6] && w[6] == w[7]);
        DONE;
    }
    { /* Thai has no spaces, and lines still end between words */
        PAGE("<div style=\"width:120px;font:20px 'Leelawadee UI'\">\xE0\xB8\xA0\xE0\xB8\xB2\xE0\xB8\xA9\xE0\xB8\xB2\xE0\xB9\x84\xE0\xB8\x97\xE0\xB8\xA2\xE0\xB9\x80\xE0\xB8\x9B\xE0\xB9\x87\xE0\xB8\x99"
             "\xE0\xB8\xA0\xE0\xB8\xB2\xE0\xB8\xA9\xE0\xB8\xB2\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB8\xA1\xE0\xB8\xB5</div>");
        CHECK(word(&p, "").lines >= 2 && word(&p, "\xE0").w <= 120);
        DONE;
    }
    { /* automatic hyphens: rules for Spanish, patterns for the rest */
        u32 w[] = {'t', 'r', 'a', 'n', 's', 'p', 'o', 'r', 't', 'a', 'r'}, e[] = {'h', 'y', 'p', 'h', 'e', 'n'};
        CHECK(web_hyphens("es", w, 11) == (1 << 5 | 1 << 8)); /* trans-por-tar */
        CHECK(web_hyphens("xx", e, 6) == 0);
        static const char pat[] = "% comment\n\\patterns{hy3ph he2n hena4 hen5at}\n\\hyphenation{ta-ble}";
        web_hyphen_patterns("qq", pat, sizeof(pat) - 1);
        u32 t[] = {'t', 'a', 'b', 'l', 'e'};
        CHECK(web_hyphens("qq-us", e, 6) == 1 << 2 && web_hyphens("qq", t, 5) == 1 << 2);
        PAGE("<p lang=es style='width:90px;hyphens:auto;background:#22c011'>transportar transportar</p><p style='width:90px;hyphens:auto'>transportar</p>");
        CHECK(find(&p, 0x22C011).h == 72 && reads(&p, "transportar transportar|transportar|")); /* cut, but still one word to search for */
        DONE;
    }
    { /* a sheet that imports itself through another */
        PAGE("<link rel=stylesheet href=extra.css><div class=imported></div>");
        CHECK(is(&p, 0x010203, 0, 0, 33, 5));
        DONE;
    }
    {
        static const struct { const char *css; u32 rgb; } colors[] = {
            {"rgb(1 2 3)", 0x010203}, {"rgba(1,2,3,1)", 0x010203}, {"#123", 0x112233}, {"rebeccapurple", 0x663399},
            {"hsl(120,100%,25%)", 0x008000}, {"hwb(0 0% 0%)", 0xFF0000}, {"rgb(0 0 0/50%)", 0x7F7F7F}, {"color(nonsense)", 0xFFFFFF},
            {"color-mix(in srgb,red,blue)", 0x800080}, {"color-mix(in srgb,red 25%,blue)", 0x4000BF}, {"color-mix(in oklab,white,black)", 0x636363},
            {"color-mix(in hsl,red,lime)", 0xFFFF00}, {"color-mix(in hsl longer hue,red,lime)", 0x0000FF}, {"color-mix(in srgb,red 50%,transparent)", 0xFF7F7F},
            {"light-dark(#010203,red)", 0x010203}, {"color(srgb 1 .5 0)", 0xFF8000}, {"color(display-p3 1 1 1)", 0xFFFFFF},
            {"color(srgb-linear .5 .5 .5)", 0xBCBCBC}, {"color(xyz .4124 .2126 .0193)", 0xFF0000}, {"color(prophoto-rgb 1 1 1)", 0xFFFFFF},
            {"color(rec2020 .5 .5 .5)", 0x8B8B8B}};
        for (int i = 0; i < K_COUNT(colors); i++) {
            char html[200];
            snprintf(html, sizeof(html), "<div style='height:10px;background:%s'></div>", colors[i].css);
            Page p = show(html);
            u32 c = at(&p, 5, 5);
            int far = 0;
            for (int k = 0; k < 24; k += 8) far = K_MAX(far, abs((int)(c >> k & 255) - (int)(colors[i].rgb >> k & 255)));
            checks++;
            if (far > 1) bad++, printf("FAIL color %s gives %06X\n", colors[i].css, c);
            DONE;
        }
    }
}

/* ---- paint, pictures, pages ------------------------------------------------------------------ */

static void pictures(void) {
    {
        PAGE("<div style='width:40px;height:20px;background:url(dot.svg) no-repeat right bottom'></div>"
             "<div style='width:40px;height:20px;background:url(dot.svg)'></div>");
        CHECK(at(&p, 35, 15) == 0x0A0B0C && at(&p, 25, 15) == 0xFFFFFF && at(&p, 35, 5) == 0xFFFFFF);
        CHECK(at(&p, 1, 21) == 0x0A0B0C && at(&p, 39, 39) == 0x0A0B0C);
        DONE;
    }
    {
        PAGE("<img src=dot.svg style='display:block;width:30px'><img src=self.svg><img src=none.png alt=lost>"
             "<svg style='display:block' width=100 height=50 viewBox='0 0 10 10'><defs><rect id=r width=5 height=5 /></defs><use href='#r' fill='#c01010'/>"
             "<use href='#r' x=5 y=5 fill='#10c010'/></svg>");
        CHECK(is(&p, 0x0A0B0C, 0, 0, 30, 30));
        Rect a = find(&p, 0xC01010), b = find(&p, 0x10C010);
        CHECK(a.x == 25 && a.w == 25 && a.h == 25 && b.x == 50 && b.y == a.y + 25);
        DONE;
    }
    {
        PAGE("<div style='height:20px;width:100px;background:linear-gradient(to right,#000,#fff)'></div><div style='width:40px;height:40px;border-radius:50%;background:#010101'></div>");
        CHECK((at(&p, 2, 5) & 255) < 12 && (at(&p, 97, 5) & 255) > 243 && abs((int)(at(&p, 50, 5) & 255) - 128) < 5);
        CHECK(at(&p, 20, 40) == 0x010101 && at(&p, 1, 21) == 0xFFFFFF);
        DONE;
    }
    { /* a picture taller than the screen is reduced, both sides alike */
        WebView v = plain_view(400);
        v.height = 200;
        Page p = show_with("<img src=dot.svg style='width:400px;height:auto'>", &v);
        Rect r = find(&p, 0x0A0B0C);
        CHECK(r.h <= 200 && r.h > 150 && abs(r.w - r.h) <= 1 && abs(2 * r.x + r.w - 400) <= 1);
        DONE;
    }
    { /* dark pages: default and author colours stay readable */
        WebView v = plain_view(400);
        v.dark = 1;
        v.fg = 0xFFE0E0E0;
        v.bg = 0xFF101010;
        Page p = show_with("<div style='background:#fff;height:30px'></div><div style='border-top:10px solid #000'></div>", &v);
        CHECK((at(&p, 5, 5) & 255) < 80 && (at(&p, 5, 35) & 255) > 150);
        DONE;
        /* a drawing with a ground of its own is left as it is, one in ink or on white is not */
#define DRAWING(ground) "<svg style='display:block' width=40 height=20 viewBox='0 0 40 20'><title>t</title>" ground "<rect width=10 height=10 /></svg>"
        p = show_with(DRAWING("<g><rect width='100%' height=20 fill='#24424a'/></g>") DRAWING("") DRAWING("<rect width=40 height=20 fill=white />")
                      "<p style='margin:0;height:9px;background:#000'></p>", &v);
        CHECK(at(&p, 30, 10) == 0x24424A && at(&p, 5, 5) == 0);
        CHECK((at(&p, 5, 25) & 255) > 150 && (at(&p, 5, 45) & 255) > 150 && (at(&p, 30, 50) & 255) < 80 && (at(&p, 5, 65) & 255) > 150);
        DONE;
        /* the size only in the viewBox, the colour from a class, a group or a path; and what is not a ground */
#define COVER(ground) "<svg style='display:block;width:40px;height:20px' viewBox='0 0 40 20'>" ground "<rect width=10 height=10 /></svg>"
        p = show_with("<style>.k{fill:#24424a}.w{fill:#fff}.o{opacity:.5}</style>" COVER("<rect width=40 height=20 fill='#24424a'/>") COVER("<rect class=k width=40 height=20 />")
                      COVER("<path d='M0 0H40V20H0z' fill='#24424a'/>") COVER("<g fill='#24424a'><rect width=40 height=20 /></g>")
                      COVER("<rect class=w width=40 height=20 />") COVER("<path d='M0 0H40L0 20z' fill='#24424a'/>") COVER("<rect class='k o' width=40 height=20 />"), &v);
        for (int i = 0; i < 4; i++) CHECK(at(&p, 30, 20 * i + 15) == 0x24424A && at(&p, 5, 20 * i + 5) == 0);
        for (int i = 4; i < 7; i++) CHECK((at(&p, 5, 20 * i + 5) & 255) > 150);
        DONE;
    }
}

/* A font and a picture in the compressed formats, by what they are and not by
 * what is said of them. Both come from webfmt_data.h. */
static void web_formats(void) {
    static const char font[] =
        "d09GMgABAAAAAAFEAAoAAAAAApQAAAD8AAEAAAAAAAAAAAAAAAAAAAAAAAAAAAAABmAANAqBCHsBNgIkQxAJCwoABCAFFAcgG8UB+K8KeDI0XgRVrSoMAj"
        "7vy003K8L5hHj4Osz3/+6VlFZBgxU0ZonAmaVUsHQ74LNYZrYLeKwUDZ5bJdnpxMnRdvM33eyAkf1wHJ4vv5DzEweR0wOupSkRI8Z82BPxWgAELthBo5JL"
        "DHRUKoBTF85d4q4fJAoWFYFF1S6qKnDZGs5ba28CQAV9VMxhG7OYBCFFaxVjrqkluqlineb49dp9GjxZXHlfeb+2ZD7djo2tn8Pp1km0wLHAjAynvWsWFl"
        "t1PTeBYCPyC/4JjH+4OereyuwMt06RICi7DTmy+L8zFACAWlCEzqccCVQ9aUqRACAFwrwiqgQhcaUA";
    static const char picture[] =
        "UklGRhYBAABXRUJQVlA4IAoBAABQCACdASotACUAPslYoUynpaMiNVqtUPAZCWwAnTKz/Ae2cWNvZBQdI/SYlB0yszclFV0NYBXe/oDcwTFfba554Ebpia"
        "WBjowScQAA/uRls1b98QZ3v/zhi7m/V970GXIl/8SP3wwWwgZfV7oJtgDeOed1hJawX75pwOcV/a6y6OhkWEAhND1F8LTiv6ub/RXSvgn7d9SLLfX7kYIN"
        "9r/Ed3hSrTX4PGVj8aXZQMUCYflC+0U4/nb9Tv0RZQXaBO+L8Gk1bWYsaU0XYuCyXSGH7H+Sxu9uTrchxgZXeelK+Tee7c3ki+n/NbANIsSu93V8JZzsh/"
        "8DccFdbf4lHdXwqNTo/x2T/QAAAA==";
    KBuf b = {0};
    k_font_use_woff2();
    k_buf_fmt(&b, "<style>@font-face{font-family:T;src:url(none.woff2) format('woff2'),url(data:font/ttf;base64,%s) format('woff2')}</style>"
                  "<img style='display:block' src='data:image/png;base64,%s'><div style='background:#010203;height:5px;width:9px'></div>"
                  "<span style='display:inline-block;background:#0a0b0c;color:#fff;font:100px/1 T'>ABC</span>", font, picture);
    PAGE(k_buf_cstr(&b));
    CHECK(is(&p, 0x010203, 0, 37, 9, 5) && at(&p, 20, 20) != 0xFFFFFF && at(&p, 46, 20) == 0xFFFFFF);
    CHECK(find(&p, 0x0A0B0C).w == 210); /* 0.65 + 0.7 + 0.75 */
    DONE;
    k_buf_free(&b);
}

static void pages(void) {
    WebView v = plain_view(400);
    v.page_height = 100;
    {
        Page p = show_with("<div style='height:60px;background:#010101'></div><div style='height:60px;break-inside:avoid;background:#020202'></div>"
                           "<div style='break-before:page;height:10px;background:#030303'></div>", &v);
        CHECK(web_doc_page_count(p.doc) == 3);
        CHECK(is(&p, 0x020202, 0, 100, 400, 60));
        CHECK(is(&p, 0x030303, 0, 200, 400, 10));
        DONE;
    }
    { /* no line is cut by the end of a page */
        KBuf b = {0};
        for (int i = 0; i < 40; i++) k_buf_str(&b, "word word word word word word word word word word ");
        Page p = show_with(k_buf_cstr(&b), &v);
        CHECK(web_doc_page_count(p.doc) > 5);
        for (int y = 100; y < p.h; y += 100)
            for (int x = 0; x < 400; x += 1)
                if (at(&p, x, y - 1) != 0xFFFFFF) {
                    CHECK(!"ink on the last row of a page");
                    x = y = 1 << 20;
                }
        k_buf_free(&b);
        DONE;
    }
}

static void preferences(void) {
    static const char html[] = "<h1 style='margin:0;font-size:20px'>head</h1><p style='margin:0'>one two three four five six seven eight nine ten eleven</p>"
                               "<p style='margin:0;text-align:center'>mid</p>";
    WebView v = plain_view(200);
    Page p = show_with(html, &v);
    float before = word(&p, "mid").y;
    DONE;
    v.line_height = 2;
    p = show_with(html, &v);
    CHECK(word(&p, "mid").y > before + 20);
    DONE;
    v = plain_view(200);
    v.margin_x = 30;
    v.align = 2;
    v.word_spacing = 0.5f;
    p = show_with(html, &v);
    Text m = word(&p, "mid"), o = word(&p, "one");
    CHECK(o.x == 30 && fabsf(m.x + m.w / 2 - 100) < 0.1f);
    DONE;
}

/* ---- links, anchors, XHTML, addresses --------------------------------------------------------------- */

static int on_link(void *user, const char *href, float x, float y, float w, float h) {
    (void)x, (void)y;
    if (w > 0 && h > 0) k_buf_str(user, href), k_buf_byte(user, ' ');
    return 1;
}

static void structure(void) {
    static const char x[] = "<?xml version='1.0' encoding='utf-8'?><!DOCTYPE html [<!ENTITY own 'mine'>]><html xmlns='http://www.w3.org/1999/xhtml'><head><title/>"
                            "<style><![CDATA[p>b{color:#010101}]]></style></head><body style='margin:0'><p>a<br/><a id='k' href='../o%20p.xhtml#f'>b&nbsp;</a><![CDATA[<c>]]></p>"
                            "<div id='low' style='margin-top:50px'>d <a href='https://example.org/'>e</a></div></body></html>";
    WebView v = plain_view(400);
    Page p = open_page("t/x.xhtml", x, sizeof(x) - 1, &v);
    KBuf links = {0};
    float y = -1;
    web_doc_links(p.doc, on_link, &links);
    CHECK(!strcmp(k_buf_cstr(&links), "o p.xhtml#f https://example.org/ "));
    CHECK(web_doc_anchor(p.doc, "low", &y) && y > 50);
    CHECK(!web_doc_anchor(p.doc, "nowhere", &y));
    CHECK(reads(&p, "a|b\xC2\xA0<c>|d e|"));
    k_buf_free(&links);
    DONE;

    static const struct { const char *base, *ref, *want; } urls[] = {
        {"a/b.html", "../c%20d.png#x", "c d.png#x"}, {"a/b.html", "#x", "a/b.html#x"}, {"b.html", "../../x", "x"},
        {"a/b.html", "/r/./s", "r/s"}, {"a/b.html", "http://h/p", "http://h/p"}, {"a/b/c.html", "", "a/b/c.html"}};
    for (int i = 0; i < K_COUNT(urls); i++) {
        char *u = web_url_resolve(urls[i].base, urls[i].ref);
        checks++;
        if (strcmp(u, urls[i].want)) bad++, printf("FAIL url %s + %s = %s\n", urls[i].base, urls[i].ref, u);
        k_free(u);
    }
}

#include "web_effects.h"
#include "web_math.h"

/* ---- hostile input --------------------------------------------------------------------------------------- */

static u32 seed = 20250101;
static u32 rnd(u32 n) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % n;
}

static void repaired(void) {
    static const struct { const char *in, *bold; } v[] = { /* what is inside <b>, in order */
        {"<p><b>x</p><p>y</b>z</p>", "xy"}, {"<b>1<p>2</b>3</p>4", "12"}, {"<b>1<i>2</b>3</i>4", "12"},
        {"<table><tr><td><b>x<td>y</table>z", "x"}, {"<b><table><tr><td>x</b>y</table>z</b>w", "xyz"}, {"<b><b><b><b>1<p>2</p>3", "123"},
        {"<div><b>1</div>2</b>3", "12"}, {"<b>1<i><u><p>2</b>3</p>", "12"}};
    for (int i = 0; i < K_COUNT(v); i++) {
        KArena a = {0};
        KBuf got = {0};
        WebNode *root = web_parse_html(&a, v[i].in, strlen(v[i].in));
        for (WebNode *n = root; n; n = web_next_node(n, root))
            for (const WebNode *q = n; q && !n->name; q = q->parent)
                if (q->name && !strcmp(q->name, "b")) {
                    k_buf_append(&got, n->text, n->text_len);
                    break;
                }
        checks++;
        if (strcmp(k_buf_cstr(&got), v[i].bold)) bad++, printf("FAIL %s: bold is \"%s\"\n", v[i].in, k_buf_cstr(&got));
        k_buf_free(&got);
        k_arena_free(&a);
    }
}

static void nesting(void) {
    static const char *const units[] = {"<div>", "<b>", "<table><tr><td>", "<ul><li>", "<ruby>", "<div style='display:flex'>", "<div style='float:left'>",
                                        "<div style='columns:2'>", "<svg><g>", "<span style='display:inline-block'>", "<div style='position:absolute'>", "<div style='display:grid'>", "<div style='display:flex;flex-direction:column'>a", "<div style='display:grid'>a",
                                        "<b><p>", "<a><i></a>", "<ruby>a<rtc>b"};
    for (int i = 0; i < K_COUNT(units); i++) {
        KBuf b = {0};
        for (int k = 0; k < 20000; k++) k_buf_str(&b, units[i]);
        k_buf_str(&b, "x");
        Page p = show(k_buf_cstr(&b));
        CHECK(p.h > 0);
        DONE;
        k_buf_free(&b);
    }
    { /* long selectors, calc nested deep, variables that grow */
        KBuf b = {0};
        k_buf_str(&b, "<style>");
        for (int k = 0; k < 5000; k++) k_buf_str(&b, ":not(");
        k_buf_str(&b, "{}p{width:");
        for (int k = 0; k < 5000; k++) k_buf_str(&b, "calc(1px + ");
        k_buf_str(&b, "}p{--a0:xxxxxxxxxxxxxxxx;");
        for (int k = 1; k < 60; k++) {
            char s[80];
            snprintf(s, sizeof(s), "--a%d:var(--a%d) var(--a%d);", k, k - 1, k - 1);
            k_buf_str(&b, s);
        }
        k_buf_str(&b, "font-family:var(--a59)}</style><p>x");
        Page p = show(k_buf_cstr(&b));
        CHECK(p.h > 0);
        DONE;
        k_buf_free(&b);
    }
}

static void fuzz(int rounds) {
    static const char *const bits[] = {
        "<table><tr><td rowspan=3 colspan=2>a<td>b<tr><td>c</table>", "<div style='display:flex;flex-wrap:wrap;gap:1em'><p>a</p><p>b</p></div>",
        "<div style='display:grid;grid-template-columns:repeat(3,1fr) 20px;grid-auto-flow:dense'><i style='grid-row:span 2'>a</i><b>b</b></div>",
        "<p style='float:left;width:30%'>float</p>", "<p style='columns:3;column-gap:5px'>many words in some columns of text</p>",
        "<ruby>\xE6\xBC\xA2\xE5\xAD\x97<rt>kanji</rt></ruby>", "<span style='position:absolute;left:10%;z-index:-3'>abs</span>",
        "<svg viewBox='0 0 10 10' width=50><path d='M0 0L10 10C1 2 3 4 5 6A3 3 0 1 0 9 9Z' fill='url(#g)' stroke='red'/><use href='#s'/><g id=s><circle r=3 /></g></svg>",
        "<style>p::before{content:counter(x) attr(id)}p:nth-child(2n+1){margin:-10px 5%}@media (max-width:900px){b{font:italic 2em/1 serif}}</style>",
        "<ol type=i start=99999><li value=-4>x<li>y</ol>", "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D (abc) 123", "<img src=dot.svg style='object-fit:cover;width:1e9px;height:3px'>",
        "<div style='writing-mode:vertical-rl;height:50px'>\xE7\xB8\xA6\xE6\x9B\xB8</div>", "<div style='transform:rotate(30deg) scale(0);opacity:.5;border-radius:9px'>t</div>",
        "<div style='background:radial-gradient(circle at 10% 0,red,blue 50%,lime),url(dot.svg) space;padding:9px'>bg</div>", "<!-- c --><![CDATA[x]]>&#0;&#x110000;&notit;",
        "<p style='width:calc(1px/0);height:-5px;margin:1e30px;line-height:1e20'>big</p>", "<table style='border-collapse:collapse;width:100%'><caption>c<col span=1000><td style='border:9px double'>"};
    static const char *const more[] = {
        "<style>div{&:has(> p,~ b){color:red}@layer a.b{p{top:1px}}:scope{left:0}& i{all:revert}}@layer c;@import 'x' layer(d);</style>",
        "<style>p:nth-child(2n of .a,b){order:1}@container (width>9px){p{top:1px}}@scope (p){b{top:1px}}</style>",
        "<style>@counter-style q{system:additive;additive-symbols:9 a,1 b;range:2 7,infinite 0;pad:9 z;fallback:q;negative:( )}ol{list-style:q}</style>",
        "<p style='width:round(up,mod(9px,4px),2px);rotate:1deg;color:color-mix(in oklch longer hue,red 20%,light-dark(blue,#fff0));height:calc(1px*atan2(1,0)/1deg)'>m</p>",
        "<p style=\"font-family:'Nirmala UI'\">\xE0\xA4\xB0\xE0\xA5\x8D\xE0\xA4\x95\xE0\xA4\xBF\xE0\xA6\x95\xE0\xA7\x8D\xE0\xA6\xB7\xE0\xA7\x8C\xE0\xB5\x8A\xE0\xB4\x95\xE0\xB5\x8D\xE0\xB4\xB0\xE2\x80\x8D\xE0\xA5\x8D</p>",
        "<p lang=ur dir=auto>\xD9\x84\xD8\xA7\xD9\x91\xD9\x8E \xE2\x80\xAB(\xD7\xA9\xD7\xB8\xD7\x81) 12-3%\xE2\x81\xA8 a\xE2\x80\xAC</p><bdo dir=rtl>]x[<bdi>1</bdo></bdi>",
        "<p lang=es style='hyphens:auto;width:9px;font-variant:small-caps oldstyle-nums;font-feature-settings:\"ss01\" 2,\"liga\" off'>transporte \xE0\xB8\x81\xE0\xB9\x89\xE0\xB8\xB3\xE1\x9E\x80\xE1\x9F\x92\xE1\x9E\x9A\xE1\x9E\xBE\xE1\x80\x84\xE1\x80\xBA\xE1\x80\xB9\xE1\x80\x82</p>"};
    static const char junk[] = "<>/='\"{};:()&#!-%,.*+ \n\t0123456789eapx\xFF\xC3\x80\xF0";
    int laid = 0;
    for (int r = 0; r < rounds; r++) {
        KBuf b = {0};
        for (int k = 3 + (int)rnd(6); k > 0; k--) {
            u32 i = rnd(K_COUNT(bits) + K_COUNT(more) + K_COUNT(effect_bits) + K_COUNT(math_bits)), m = i - K_COUNT(bits), e = m - K_COUNT(more);
            k_buf_str(&b, i < K_COUNT(bits) ? bits[i] : m < K_COUNT(more) ? more[m] : e < K_COUNT(effect_bits) ? effect_bits[e] : math_bits[e - K_COUNT(effect_bits)]);
        }
        for (int k = (int)rnd(14); k > 0 && b.len > 20; k--) {
            size_t i = rnd((u32)b.len);
            switch (rnd(4)) {
            case 0: b.data[i] = (u8)junk[rnd(sizeof(junk) - 1)]; break;
            case 1: b.data[i] = (u8)rnd(256); break;
            case 2: { /* a piece goes missing */
                size_t n = rnd(12) + 1;
                n = K_MIN(n, b.len - i);
                memmove(b.data + i, b.data + i + n, b.len - i - n);
                b.len -= n;
                break;
            }
            default: { /* or is written over another place */
                size_t j = rnd((u32)b.len), n = rnd(40);
                n = K_MIN(n, b.len - K_MAX(i, j));
                memmove(b.data + i, b.data + j, n);
            }
            }
        }
        WebView v = plain_view((float)(1 + rnd(500)));
        v.dark = rnd(4) == 0;
        v.page_height = rnd(3) ? 0 : (float)(20 + rnd(300));
        v.align = (int)rnd(3);
        size_t n = b.len;
        char *html = k_buf_cstr(&b);
        Page p = open_page(rnd(5) ? "f.html" : "f.xhtml", html, n, &v);
        Text t;
        memset(&t, 0, sizeof(t));
        web_doc_text(p.doc, on_text, &t);
        k_buf_free(&t.all);
        laid += p.h > 0;
        DONE;
        k_buf_free(&b);
    }
    CHECK(laid == rounds);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0); /* a crash must not take the messages with it */
    blocks();
    floats();
    positions();
    flex_and_grid();
    tables();
    text();
    cascade();
    pictures();
    web_formats();
    pages();
    preferences();
    structure();
    shapes();
    painted_effects();
    drawings();
    repaired();
    grids();
    directions();
    equations();
    nesting();
    fuzz(argc > 1 ? atoi(argv[1]) : 1500);
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
