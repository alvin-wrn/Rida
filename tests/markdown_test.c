/*
 * Checks of the Markdown converter: small texts and the HTML they give.
 * Usage: markdown_test [fuzz rounds]
 */
#include "plugins/formats/markdown/src/block.c"
#include "plugins/formats/markdown/src/inline.c"
#include "plugins/formats/markdown/src/math.c"

#include <stdio.h>
#include <stdlib.h>

static int checks, bad;

static char *convert(const char *s, size_t n, KArena *a, FlowInput *in) {
    KBuf o = {0};
    memset(in, 0, sizeof(*in));
    in->text = s;
    in->size = n;
    in->arena = a;
    md_convert(in, &o);
    return k_buf_cstr(&o);
}

static void is(const char *md, const char *wanted) {
    KArena a = {0};
    FlowInput in;
    char *r = convert(md, strlen(md), &a, &in);
    for (char *t; (t = strstr(r, " alttext=\"")) != NULL;) memmove(t, strchr(t + 10, '"') + 1, strlen(strchr(t + 10, '"') + 1) + 1);
    size_t n = strlen(r);
    while (n && r[n - 1] == '\n') r[--n] = 0;
    checks++;
    if (strcmp(r, wanted)) bad++, printf("FAIL\n%s\n-- gives\n%s\n-- not\n%s\n\n", md, r, wanted);
    k_free(r);
    k_arena_free(&a);
}

static void emphasis_and_code(void) {
    is("a *b* **c** ***d*** _e_ __f__", "<p>a <em>b</em> <strong>c</strong> <em><strong>d</strong></em> <em>e</em> <strong>f</strong></p>");
    is("snake_case_name and 2 * 3 * 4", "<p>snake_case_name and 2 * 3 * 4</p>");
    is("*foo**bar**baz*", "<p><em>foo<strong>bar</strong>baz</em></p>");
    is("**foo*bar*baz**", "<p><strong>foo<em>bar</em>baz</strong></p>");
    is("*foo**bar*", "<p><em>foo**bar</em></p>");
    is("**a", "<p>**a</p>");
    is("~~old~~ ~x~ ~~~no~~~", "<p><del>old</del> <del>x</del> ~~~no~~~</p>");
    is("`a*b*` ``x`y`` `open", "<p><code>a*b*</code> <code>x`y</code> `open</p>");
    is("\\*no\\* \\a", "<p>*no* \\a</p>");
    is("a < b & c &copy; &x", "<p>a &lt; b &amp; c &copy; &amp;x</p>");
    is("one  \ntwo\\\nthree\nfour", "<p>one<br>\ntwo<br>\nthree\nfour</p>");
    is("x<b class=\"q\">y</b> <3", "<p>x<b class=\"q\">y</b> &lt;3</p>");
}

static void links(void) {
    is("[a](b.md \"t\") ![p *q*](<c d.png>)", "<p><a href=\"b.md\" title=\"t\">a</a> <img src=\"c%20d.png\" alt=\"p q\"></p>");
    is("[a](x(y)z) [b]() [c](d", "<p><a href=\"x(y)z\">a</a> <a href=\"\">b</a> [c](d</p>");
    is("[one][R] [r][] [r] [none]\n\n[r]: /u 'T'", "<p><a href=\"/u\" title=\"T\">one</a> <a href=\"/u\" title=\"T\">r</a> <a href=\"/u\" title=\"T\">r</a> [none]</p>");
    is("[a [b](c) d](e)", "<p>[a <a href=\"c\">b</a> d](e)</p>");
    is("[![i](p.png)](u)", "<p><a href=\"u\"><img src=\"p.png\" alt=\"i\"></a></p>");
    is("*[a*](b)", "<p>*<a href=\"b\">a*</a></p>");
    is("<https://a.b/c?d=1&e> <me@x.org>", "<p><a href=\"https://a.b/c?d=1&amp;e\">https://a.b/c?d=1&amp;e</a> <a href=\"mailto:me@x.org\">me@x.org</a></p>");
    is("see https://a.b/c. (www.x.org)", "<p>see <a href=\"https://a.b/c\">https://a.b/c</a>. (<a href=\"http://www.x.org\">www.x.org</a>)</p>");
}

static void structure(void) {
    is("# A *b* #\n\n## A b\n### A b", "<h1 id=\"a-b\">A <em>b</em></h1>\n<h2 id=\"a-b-1\">A b</h2>\n<h3 id=\"a-b-2\">A b</h3>");
    is("\xC2\xBFQu\xC3\xA9 es, \xC3\x89L?\n===\n#no", "<h1 id=\"qu\xC3\xA9-es-\xC3\xA9l\">\xC2\xBFQu\xC3\xA9 es, \xC3\x89L?</h1>\n<p>#no</p>");
    is("a\n---\n\n---\n* * *", "<h2 id=\"a\">a</h2>\n<hr>\n<hr>");
    is("```c\n<a>\n  *b*\n```\nafter", "<pre><code>&lt;a&gt;\n  *b*\n</code></pre>\n<p>after</p>");
    is("~~~\n```\nnever closed", "<pre><code>```\nnever closed\n</code></pre>");
    is("\tone\n\n\t\ttwo\nout", "<pre><code>one\n\n    two\n</code></pre>\n<p>out</p>");
    is("> a\nb\n>\n> > c", "<blockquote>\n<p>a\nb</p>\n<blockquote>\n<p>c</p>\n</blockquote>\n</blockquote>");
    is("> [!TIP]\n> x", "<blockquote class=\"alert\"><p><strong>Tip</strong></p>\n<p>x</p>\n</blockquote>");
    is("<div>\n*a*\n\n*b*\n</div>", "<div>\n*a*\n<p><em>b</em></p>\n</div>");
    is("<!-- a\n\n*b* -->\nc", "<!-- a\n\n*b* -->\n<p>c</p>");
    is("| a | b |\n|:-:|--:|\n| 1 \\| 2 | `x` |\n| 3 |\n\nz",
       "<table><thead>\n<tr><th style=\"text-align:center\">a</th><th style=\"text-align:right\">b</th></tr>\n</thead><tbody>\n"
       "<tr><td style=\"text-align:center\">1 | 2</td><td style=\"text-align:right\"><code>x</code></td></tr>\n"
       "<tr><td style=\"text-align:center\">3</td><td style=\"text-align:right\"></td></tr>\n</tbody></table>\n<p>z</p>");
    is("a | b\nnot a table", "<p>a | b\nnot a table</p>");
}

static void lists(void) {
    is("- a\n- b\n  - c\n- d", "<ul>\n<li>a\n</li>\n<li>b\n<ul>\n<li>c\n</li>\n</ul>\n</li>\n<li>d\n</li>\n</ul>");
    is("- a\n\n- b", "<ul>\n<li><p>a</p>\n</li>\n<li><p>b</p>\n</li>\n</ul>");
    is("3. a\n4. b\n\n   c", "<ol start=\"3\">\n<li><p>a</p>\n</li>\n<li><p>b</p>\n<p>c</p>\n</li>\n</ol>");
    is("- a\n+ b", "<ul>\n<li>a\n</li>\n</ul>\n<ul>\n<li>b\n</li>\n</ul>");
    is("- a\nlazy\n\nout", "<ul>\n<li>a\nlazy\n</li>\n</ul>\n<p>out</p>");
    is("- [ ] a\n- [x] b", "<ul>\n<li class=\"task\"><span class=\"box\">\xE2\x98\x90</span> a\n</li>\n<li class=\"task\"><span class=\"box\">\xE2\x98\x91</span> b\n</li>\n</ul>");
    is("1. a\n\n   ```\n   x\n\n   y\n   ```", "<ol>\n<li><p>a</p>\n<pre><code>x\n\ny\n</code></pre>\n</li>\n</ol>");
    is("in 1986. No\n1986. list", "<p>in 1986. No\n1986. list</p>");
}

static void has(const char *md, const char *one, const char *other) {
    KArena a = {0};
    FlowInput in;
    char *s = convert(md, strlen(md), &a, &in);
    checks++;
    if (!strstr(s, one) || !strstr(s, other)) bad++, printf("%s\n  gives %s\n", md, s);
    k_free(s);
    k_arena_free(&a);
}
#define M(in)"<p><math><mrow>" in "</mrow></math></p>"
static void formulas(void) {
    is("$x_1$", M("<msub><mi>x</mi><mrow><mn>1</mn></mrow></msub>"));
    is("$3.14+a$", M("<mn>3.14</mn><mo>+</mo><mi>a</mi>"));
    is("$`a`$ and \\(b\\)", "<p><math><mrow><mi>a</mi></mrow></math> and <math><mrow><mi>b</mi></mrow></math></p>");
    is("*a $b*c$ d*", "<p><em>a <math><mrow><mi>b</mi><mo>\xE2\x88\x97</mo><mi>c</mi></mrow></math> d</em></p>");
    is("$a<b$", M("<mi>a</mi><mo>&lt;</mo><mi>b</mi>"));
    is("$3{,}1$", M("<mn>3</mn><mo stretchy=\"false\" lspace=\"0em\" rspace=\"0em\">,</mo><mn>1</mn>"));
    is("$f'$", M("<mrow><mi>f</mi><mo lspace=\"0em\" rspace=\"0em\">\xE2\x80\xB2</mo></mrow>"));
    is("$\\mathbf{v}$ $\\text{a b}$", "<p><math><mrow><mrow><mi mathvariant=\"bold\">v</mi></mrow></mrow></math> <math><mrow><mrow><mtext>a\xC2\xA0" "b</mtext></mrow></mrow></math></p>");
    has("$$\na<\\frac{1}{2}\n+b\n$$", "alttext=\"a&lt;\\frac{1}{2} +b\"", "");
    /* what is not certain is said */
    has("$\\foo{a}$", "<mtext>\\foo{a}</mtext></mrow></math><a class=\"doubt\" href=\"#formulas\">", "<p id=\"formulas\" class=\"notes\">");
    has("$x^a^b$", "<p><code>$x^a^b$</code><a class=\"doubt\"", "<p id=\"formulas\"");
    has("$$\n\\frac{a\n$$", "<pre><code>\\frac{a</code></pre><p class=\"doubt\">", "id=\"formulas\"");
    /* on lines of their own, whatever these start with */
    is("$$\na\n= b\n- c\n$$\nafter", "<math display=\"block\"><mrow><mi>a</mi><mo>=</mo><mi>b</mi><mo>\xE2\x88\x92</mo><mi>c</mi></mrow></math>\n<p>after</p>");
    is("so\n$$x$$", "<p>so</p>\n<math display=\"block\"><mrow><mi>x</mi></mrow></math>");
    is("- a\n\n  \\[y=1\\]", "<ul>\n<li><p>a</p>\n<math display=\"block\"><mrow><mi>y</mi><mo>=</mo><mn>1</mn></mrow></math>\n</li>\n</ul>");
    is("```math\nx\n```", "<math display=\"block\"><mrow><mi>x</mi></mrow></math>");
    is("|a|b|\n|-|-|\n|$|x|$|`$`|", "<table><thead>\n<tr><th>a</th><th>b</th></tr>\n</thead><tbody>\n<tr><td><math><mrow><mo stretchy=\"false\">|</mo><mi>x</mi>"
       "<mo stretchy=\"false\">|</mo></mrow></math></td><td><code>$</code></td></tr>\n</tbody></table>");
    /* and what is not one */
    is("$5 and $10, US$6, 7$ or 8$", "<p>$5 and $10, US$6, 7$ or 8$</p>");
    is("$HOME/$USER \\$x\\$ $a", "<p>$HOME/$USER $x$ $a</p>");
    is("`$x$` and $a `b$ c`", "<p><code>$x$</code> and $a <code>b$ c</code></p>");
    is("```\n$x$\n```", "<pre><code>$x$\n</code></pre>");
    is("see \\[1\\] and \\(note\\)", "<p>see [1] and (note)</p>");
    is("$$\nnever\n\nclosed", "<p>$$\nnever</p>\n<p>closed</p>");
    is("\\begin{itemize}\n\\end{itemize}", "<p>\\begin{itemize}\n\\end{itemize}</p>");
}

static void rest(void) {
    is("a[^n] b[^n] [^no]\n\n[^n]: The *note*.\n\nend",
       "<p>a<sup class=\"note\"><a href=\"#note-1\" id=\"mention-1\">1</a></sup> b<sup class=\"note\"><a href=\"#note-1\">1</a></sup> [^no]</p>\n<p>end</p>\n"
       "<hr><ol class=\"notes\">\n<li id=\"note-1\"><p>The <em>note</em>.</p>\n<a href=\"#mention-1\">\xE2\x86\xA9</a></li>\n</ol>");
    is("```\n[r]: /u\n```\n[r]", "<pre><code>[r]: /u\n</code></pre>\n<p>[r]</p>");
    KArena a = {0};
    FlowInput in;
    const char *s = "---\ntitle: \"My book\"\nauthor: Me\n---\nx\r\ny";
    char *r = convert(s, strlen(s), &a, &in);
    checks += 3;
    bad += !in.title || strcmp(in.title, "My book");
    bad += !in.author || strcmp(in.author, "Me");
    bad += strcmp(r, "<p>x\ny</p>\n") != 0;
    k_free(r);
    k_arena_free(&a);
}

/* Random signs, and long rows of the same one: it must end, and soon. */
static void fuzz(int rounds) {
    static const char *const bits[] = {"*", "_", "~", "`", "[", "]", "(", ")", "!", "<", ">", "#", "-", "+", "1.", "|", "\n", "\n\n", "  ", "    ", "\t", "a", "b ",
                                       "\\", "&", ":", "\"", "=", "```", "[^a]", "[a]:", "<!--", "http://", "\xC3\xA9", "\xFF", "---\n", "*a_ ", "[a](", "> ", "- ",
                                       "$", "", "\\(", "\\)", "\\[", "\\]", "^{", "}", "\\frac", "\\begin{align}", "\\end{align}", "&", "\\\\", "$\\$", "\n", "\\[\n", "|"};
    u32 seed = 7;
    for (int i = 0; i < rounds; i++) {
        KBuf b = {0};
        KArena a = {0};
        FlowInput in;
        seed = seed * 1664525u + 1013904223u;
        for (u32 n = seed >> 16 & 127; n; n--) {
            seed = seed * 1664525u + 1013904223u;
            k_buf_str(&b, bits[(seed >> 16) % (u32)K_COUNT(bits)]);
        }
        k_free(convert(k_buf_cstr(&b), b.len, &a, &in));
        k_arena_free(&a);
        k_buf_free(&b);
        checks++;
    }
    for (int k = 0; k < K_COUNT(bits); k++) {
        KBuf b = {0};
        KArena a = {0};
        FlowInput in;
        for (int i = 0; i < 20000; i++) k_buf_str(&b, bits[k]);
        ULONGLONG t = GetTickCount64();
        k_free(convert(k_buf_cstr(&b), b.len, &a, &in));
        t = GetTickCount64() - t;
        checks++;
        if (t > 1500) bad++, printf("FAIL 20000 times \"%s\": %d ms\n", bits[k], (int)t);
        k_arena_free(&a);
        k_buf_free(&b);
    }
}

int main(int argc, char **argv) {
    emphasis_and_code();
    links();
    structure();
    lists();
    formulas();
    rest();
    fuzz(argc > 1 ? atoi(argv[1]) : 20000);
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
