/* Formulas: what is read, how it is laid out, and that nothing written breaks it.
 *   formula_test                    the checks
 *   formula_test --picture FILE.bmp one sheet with samples, to look at */
#include "formula/formula.h"
#include "kit/tex.h"
#include "kit/draw.h"
#include "../kit/src/tex/symbols.c" /* its table */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int checks, bad;
#define CHECK(x) (checks++, (x) ? 0 : (bad++, printf("FAIL %d: %s\n", __LINE__, #x)))

static Formula *made(const char *s, int display) { return formula_make(s, strlen(s), 20, display); }

typedef struct Size { float w, asc, desc; int n, unknown, broken; } Size;
static Size size_of(const char *s, int display) {
    Formula *f = made(s, display);
    Size z = {f->w, f->asc, f->desc, f->n, f->doubt.unknown, f->doubt.broken};
    formula_free(f);
    return z;
}

static int bars(const char *s) {
    Formula *f = made(s, 1);
    int n = 0;
    for (int i = 0; i < f->n; i++) n += !f->v[i].font;
    formula_free(f);
    return n;
}

/* The glyph `i` is that character. */
static int shows(const char *s, int i, u32 cp) {
    Formula *f = made(s, 0);
    int ok = i < f->n && f->v[i].font && k_font_glyph(f->v[i].font, cp) == f->v[i].glyph;
    formula_free(f);
    return ok;
}

static int same(const char *a, const char *b) {
    Formula *f = made(a, 1), *g = made(b, 1);
    int ok = f->n == g->n && fabsf(f->w - g->w) < 0.01f && fabsf(f->asc - g->asc) < 0.01f;
    for (int i = 0; i < f->n && ok; i++) ok = f->v[i].glyph == g->v[i].glyph && fabsf(f->v[i].x - g->v[i].x) < 0.01f && fabsf(f->v[i].y - g->v[i].y) < 0.01f;
    formula_free(f);
    formula_free(g);
    return ok;
}

static void reading(void) {
    CHECK(size_of("", 1).n == 0 && size_of("   ", 0).n == 0);
    CHECK(shows("x", 0, 0x1D465) && shows("\\mathrm{x}", 0, 'x') && shows("\\mathbf{x}", 0, 0x1D431) && shows("\\mathbb{R}", 0, 0x211D) && shows("h", 0, 0x210E));
    CHECK(shows("\\alpha", 0, 0x1D6FC) && shows("\xCE\xB1", 0, 0x1D6FC) && shows("\\Omega", 0, 0x3A9) && shows("7", 0, '7') && shows("-", 0, 0x2212));
    CHECK(shows("\\not=", 0, 0x2260) && shows("\\not\\in", 0, 0x2209) && shows("\\leq", 0, 0x2264));
    CHECK(size_of("\\frac{a}{b}", 1).n == 3 && bars("\\frac{a}{b}") == 1 && bars("\\binom{n}{k}") == 0 && bars("\\boxed{x}") == 4 && bars("\\overline{x}") == 1);
    CHECK(same("\\frac12", "\\frac{1}{2}") && same("x^2", "x^{2}") && same("x_i^2", "x^2_i") && same("{a \\over b}", "\\frac{a}{b}") && same("\\sqrt2", "\\sqrt{2}"));
    CHECK(same("a  +\n b", "a+b") && same("\\left(x\\right)", "\\left( x \\right)") && same("f'", "f^{\\prime}"));
    CHECK(same("\\text{a b}", "\\mathrm{a}\\ \\mathrm{b}") || size_of("\\text{a b}", 0).w > size_of("\\mathrm{ab}", 0).w);
    CHECK(size_of("x \\label{eq:1} \\nonumber", 1).n == 1);
    /* what is not known is seen, and the rest goes on */
    Size u = size_of("\\foo{x}+1", 0);
    CHECK(u.unknown == 1 && !u.broken && u.n == 7 + 2 && size_of("\\frac{\\sin x}{\\cos x}", 0).unknown == 0);
    CHECK(size_of("\\foo[2]{a}{b}c", 0).n == 13 + 1 && size_of("\\text{a \\emph b}", 0).unknown == 1);
    /* escapes of JSON that were not written twice */
    CHECK(same("\frac{a}{b}", "\\frac{a}{b}") && same("\theta+\beta", "\\theta+\\beta"));
    CHECK(same("a\n\tx=1", "a x=1") && same("a\tn", "a n") && same("a\n\tan", "a an") && same("a+\tan x", "a+\\tan x")); /* and a tab that is a tab */
    CHECK(size_of("a\\\\[b,c]", 1).n == 6 && size_of("a\\\\[2pt]b", 1).n == 2 && size_of("a\\\\[-.5 em]b", 1).n == 2);
    CHECK(same("\\begin{array}{*{3}{c}|c}1&2&3&4\\end{array}", "\\begin{array}{ccc|c}1&2&3&4\\end{array}") && same("\\begin{pmatrix*}[r]a\\end{pmatrix*}", "\\begin{pmatrix}a\\end{pmatrix}"));
    static const char *const known[] = {
        "\\begin{aligned} \\nabla\\cdot\\mathbf{E} &= \\frac{\\rho}{\\varepsilon_0} \\\\ \\nabla\\times\\mathbf{B} &= \\mu_0\\mathbf{J}+\\mu_0\\varepsilon_0\\frac{\\partial\\mathbf{E}}{\\partial t}\\end{aligned}",
        "\\int_{-\\infty}^{\\infty} e^{-x^2}\\,dx=\\sqrt{\\pi}", "\\lim_{x\\to 0}\\frac{\\sin x}{x}=1", "f(x)=\\begin{cases}x^2 & \\text{if } x>0\\\\ 0 & \\text{otherwise}\\end{cases}",
        "\\left[\\begin{array}{cc|c}1&0&a\\\\ \\hline 0&1&b\\end{array}\\right]", "\\hat{x}\\,\\vec{v}\\,\\dot{q}\\,\\widehat{abc}\\,\\overbrace{a+b}^{n}\\,\\underbrace{c}_{m}",
        "A\\xrightarrow[T]{\\ k\\ }B", "\\sum_{\\substack{i<n\\\\ j<m}} a_{ij}", "\\big(\\Big[\\bigg\\{\\Bigg|", "a\\equiv b\\pmod{n}", "\\operatorname{Tr}(\\rho)\\qquad\\operatorname*{arg\\,max}_x", "\\cancel{x}\\not\\sim\\phantom{y}",
        "\\mathcal{L}\\{f\\}(s)", "\\textcolor{red}{x}\\tag{3}", "\\displaystyle\\sum_{i}\\limits i", "\\sqrt[3]{x+1}", "\\left.\\frac{dy}{dx}\\right|_{x=0}", "\\left\\{x\\middle|x>0\\right\\}"};
    for (int i = 0; i < K_COUNT(known); i++) {
        Size z = size_of(known[i], 1);
        if (z.unknown || z.n < 3) printf("%s: %d unknown\n", known[i], z.unknown);
        CHECK(!z.unknown && z.n >= 3 && z.w > 10 && z.asc > 0);
    }
}

static int doubted(const char *s) {
    Size z = size_of(s, 1);
    return z.broken ? 2 : z.unknown > 0;
}

/* What cannot be understood without guessing has to be said: a formula that says
 * something else is worse than none. */
static void doubts(void) {
    static const char *const wrong[] = {"\\frac{a}{b", "\\frac{1}", "\\frac", "\\sqrt{x", "\\sqrt[3{x}", "x^", "x_", "x^a^b", "x_a_b", "x^2'", "x^^2", "\\left(x", "\\left(x\\right", "\\left x\\right)", "\\left{x\\right}", "a \\right) b", "\\middle|",
        "a}b", "{a", "a$b", "{a&b}", "{a\\\\b}", "\\left(a\\\\b\\right)", "\\left(a&b\\right)", "\\begin{pmatrix}1&2\\\\3&4", "\\end{x} y", "\\begin{pmatrix}a\\end{bmatrix}", "\\begin{tikzpicture}a\\end{tikzpicture}", "a\\over b\\over c",
        "\\text{a", "\\text{$x}", "\\text{$\\right$}", "\\operatorname x", "\\big x", "\\substack{a", "\\hat", "\\boxed{x"};
    for (int i = 0; i < K_COUNT(wrong); i++) {
        if (doubted(wrong[i]) != 2) printf("not told: %s\n", wrong[i]);
        CHECK(doubted(wrong[i]) == 2);
    }
    static const char *const right[] = {"f'^2", "f''_i", "x_i'", "{}_a^b X", "x^\\prime", "\\sum\\limits_{i}^n", "\\left.x\\right|", "\\left\\|x\\right\\|", "\\left\\lfloor x\\right\\rfloor", "\\left\\uparrow x\\right\\downarrow", "\\left[0,1\\right)",
        "{a\\over b}+{c\\over d}", "{{a\\over b}\\over c}", "\\begin{align*}a&=b\\end{align*}", "a&=b\\\\&=c", "\\begin{gathered}[t]a\\end{gathered}", "\\begin{equation}\\begin{split}a&=b\\end{split}\\end{equation}", "10^\\text{th}", "50\\%", "50%",
        "\\text{100\\% of $x_{1}$, and so}", "\\ket{\\psi}\\bra{\\phi}", "\\norm{x}=\\abs{y}", "\\textcolor[rgb]{1,0,0}{x}", "\\begin{pmatrix}a\\\\\\end{pmatrix}", "\\begin{cases}a\\\\b\\end{cases}", "\\not\\in\\not A"};
    for (int i = 0; i < K_COUNT(right); i++) {
        if (doubted(right[i])) printf("told without a reason: %s\n", right[i]);
        CHECK(!doubted(right[i]));
    }
    /* what is beyond what is laid out: 32 columns, 200 rows, 12 parts, 48 levels, 6000 pieces */
    static const struct { const char *start, *each, *end; int most; } limits[] = {{"\\begin{matrix}a", "&a", "\\end{matrix}", 31}, {"\\begin{matrix}a", "\\\\a", "\\end{matrix}", 199}, {"\\left(a", "\\middle|a", "\\right)", 11}, {"", "xy", "", 2900}};
    for (int i = 0; i < K_COUNT(limits); i++)
        for (int more = 0; more < 2; more++) {
            KBuf b = {0};
            k_buf_str(&b, limits[i].start);
            for (int k = 0; k < limits[i].most * (1 + more * (i == 3)) + more; k++) k_buf_str(&b, limits[i].each);
            k_buf_str(&b, limits[i].end);
            CHECK(doubted(k_buf_cstr(&b)) == 2 * more);
            k_buf_free(&b);
        }
    KBuf deep = {0};
    for (int k = 0; k < 60; k++) k_buf_str(&deep, "{");
    k_buf_str(&deep, "x");
    for (int k = 0; k < 60; k++) k_buf_str(&deep, "}");
    CHECK(doubted(k_buf_cstr(&deep)) == 2);
    k_buf_free(&deep);
    /* every symbol has its sign in some font of Windows */
    for (int i = 0; i < K_COUNT(symbols); i++) {
        char s[40];
        snprintf(s, sizeof(s), "\\%s", symbols[i].name);
        if (doubted(s) || size_of(s, 0).n < 1) printf("no sign: %s\n", s);
        CHECK(!doubted(s) && size_of(s, 0).n >= 1 && k_tex_symbol(symbols[i].name) == &symbols[i]); /* and is there once */
    }
}

static void layouts(void) {
    CHECK(size_of("\\sum_{i=1}^n", 1).asc > size_of("\\sum_{i=1}^n", 0).asc + 3 && size_of("\\sum_{i=1}^n", 0).w > size_of("\\sum", 0).w + 5);
    CHECK(size_of("\\frac{a}{b}", 1).asc > size_of("\\frac{a}{b}", 0).asc && size_of("x^2", 0).asc > size_of("x", 0).asc + 2 && size_of("x_2", 0).desc > 2);
    CHECK(size_of("\\left(\\frac{a}{b}\\right)", 1).asc >= size_of("(", 1).asc + 3);
    CHECK(size_of("a+b", 0).w > size_of("a", 0).w + size_of("+", 0).w + size_of("b", 0).w + 6); /* the space of an operation */
    CHECK(size_of("3{,}14", 0).w <= size_of("3,14", 0).w + 0.1f && size_of("3,14", 0).w < size_of("3, 14", 0).w - 2);
    CHECK(size_of("a\\\\b", 1).asc + size_of("a\\\\b", 1).desc > 30);
    CHECK(fabsf(size_of("\\begin{pmatrix}a\\\\b\\end{pmatrix}", 1).asc - size_of("\\begin{pmatrix}a\\\\b\\end{pmatrix}", 1).desc) < 16);
    Formula *f = made("\\begin{aligned}a&=b\\\\ccc&=d\\end{aligned}", 1); /* the signs, one under the other */
    float x[2] = {-1, -2};
    int k = 0;
    for (int i = 0; i < f->n; i++)
        if (f->v[i].font && f->v[i].glyph == k_font_glyph(f->v[i].font, '=') && k < 2) x[k++] = f->v[i].x;
    CHECK(k == 2 && fabsf(x[0] - x[1]) < 0.01f);
    formula_free(f);
    CHECK(formula_get("x+1", 3, 20, 0) == formula_get("x+1", 3, 20, 0) && formula_get("x+1", 3, 20, 0) != formula_get("x+1", 3, 20, 1));
}

static int found(const char *s, const char *want, int display) {
    const char *a, *b, *end = s + strlen(s), *z;
    int d = 0;
    z = k_tex_find(s, end, &a, &b, &d);
    if (!z) return want == NULL;
    return want && z <= end && (size_t)(b - a) == strlen(want) && !strncmp(a, want, strlen(want)) && d == display;
}

static void finding(void) {
    CHECK(found("$x$", "x", 0) && found("$x$, y", "x", 0) && found("$$x$$", "x", 1) && found("\\(x\\)", "x", 0) && found("\\[x\\]", "x", 1) && found("$a \\$ b$", "a \\$ b", 0));
    CHECK(found("$5 and $10", NULL, 0) && found("$5, US$10", NULL, 0) && found("$ x$", NULL, 0) && found("$x", NULL, 0) && found("$$", NULL, 0) && found("$$$$", NULL, 0) && found("$x\n\ny$", NULL, 0));
    CHECK(found("$\\text{if $y$}$ z", "\\text{if $y$}", 0) && found("\\frac", NULL, 0) && found("$", NULL, 0) && found("\\(x", NULL, 0));
    CHECK(found("\\begin{align}a\\\\b\\end{align} c", "\\begin{align}a\\\\b\\end{align}", 1) && found("\\begin{align}a", NULL, 1));
    CHECK(found("\\begin{matrix}\\begin{matrix}a\\end{matrix}\\end{matrix}", "\\begin{matrix}\\begin{matrix}a\\end{matrix}\\end{matrix}", 1));
}

static u32 seed = 12345;
static u32 rnd(u32 n) { return (seed = seed * 1664525u + 1013904223u) % 65521 % n; }

/* Pieces in any order, and cut anywhere. */
static void broken(int rounds) {
    static const char *const bits[] = {"{", "}", "^", "_", "&", "\\\\", "\\frac", "\\sqrt", "[", "]", "\\left(", "\\right)", "\\left\\{", "\\right.", "\\middle|", "\\begin{pmatrix}", "\\end{pmatrix}", "\\begin{aligned}",
                                       "\\end{aligned}", "\\begin{array}{c|c}", "\\end{array}", "\\begin{cases}", "\\end{cases}", "x", "y+1", "\\sum", "\\int", "\\text{a $b$ c}", "\\text{", "$", "'", "\\hat", "\\overbrace", "\\binom",
                                       "\\over", "\\displaystyle", "\\mathbf", "\\bf", "\\big", "\\not", "\\xrightarrow", "\\substack{", "\\hline", "\\limits", "\\cancel", "\\operatorname*", "\\hspace{1e9em}", "\\hspace{", "\\", "\\foo",
                                       "\xCF\x80", "\xE2\x88\x91", "\xFF", "\\phantom", "\\pmod", "\\tag", "\\color{red}", "\\[", "\\choose", "%", "\\boxed", "\\!", "\\left", "\\right", "\\end", "\\begin"};
    int fine = 1;
    for (int r = 0; r < rounds && fine; r++) {
        KBuf b = {0};
        for (int k = 1 + (int)rnd(40); k > 0; k--) k_buf_str(&b, bits[rnd(K_COUNT(bits))]);
        char *own = k_alloc(b.len ? b.len : 1); /* its exact size: whoever reads beyond is seen */
        size_t n = b.len - rnd(3) % (b.len ? b.len : 1);
        memcpy(own, b.data, n);
        Formula *f = formula_make(own, n, 16, (int)rnd(2));
        fine = f->n >= 0 && f->w >= 0 && f->w < 1e6f && f->asc > -1e6f && f->asc < 1e6f && f->desc < 1e6f;
        for (int i = 0; i < f->n && fine; i++) fine = fabsf(f->v[i].x) < 1e6f && fabsf(f->v[i].y) < 1e6f;
        if (!fine) printf("odd: %.*s\n", (int)n, own);
        formula_free(f);
        k_free(own);
        k_buf_free(&b);
    }
    CHECK(fine);
    static const char *const deep[] = {"{", "\\frac{", "\\sqrt", "\\hat", "\\left(", "\\begin{matrix}", "x^", "x_{", "\\text{$", "\\over ", "\\substack{", "\\displaystyle ", "\\frac", "&", "\\\\", "'", "\\left(\\begin{pmatrix}"};
    for (int i = 0; i < K_COUNT(deep); i++) {
        KBuf b = {0};
        for (int k = 0; k < 4000; k++) k_buf_str(&b, deep[i]);
        Formula *f = formula_make((char *)b.data, b.len, 16, 1);
        CHECK(f->w < 1e7f);
        formula_free(f);
        k_buf_free(&b);
    }
}

/* ---- the sheet ---- */

static void picture(const char *file) {
    static const char *const v[] = {
        "x=\\frac{-b\\pm\\sqrt{b^2-4ac}}{2a}\\qquad e^{i\\pi}+1=0\\qquad f'(x)=\\lim_{h\\to0}\\frac{f(x+h)-f(x)}{h}",
        "\\begin{aligned}\\nabla\\cdot\\mathbf{E}&=\\frac{\\rho}{\\varepsilon_0}&\\nabla\\times\\mathbf{E}&=-\\frac{\\partial\\mathbf{B}}{\\partial t}\\\\ \\nabla\\cdot\\mathbf{B}&=0&\\nabla\\times\\mathbf{B}&=\\mu_0\\mathbf{J}+\\mu_0\\varepsilon_0\\frac{\\partial\\mathbf{E}}{\\partial t}\\end{aligned}",
        "\\int_{-\\infty}^{\\infty}e^{-x^2}\\,dx=\\sqrt{\\pi}\\qquad\\sum_{n=1}^{\\infty}\\frac{1}{n^2}=\\frac{\\pi^2}{6}\\qquad\\prod_{p}\\frac{1}{1-p^{-s}}\\qquad\\oint_C\\vec{F}\\cdot d\\vec{r}",
        "A=\\begin{pmatrix}a_{11}&\\cdots&a_{1n}\\\\ \\vdots&\\ddots&\\vdots\\\\ a_{m1}&\\cdots&a_{mn}\\end{pmatrix}\\qquad\\left[\\begin{array}{cc|c}1&0&a\\\\0&1&b\\end{array}\\right]\\qquad\\begin{vmatrix}a&b\\\\c&d\\end{vmatrix}=ad-bc",
        "|x|=\\begin{cases}x&\\text{si }x\\ge0\\\\-x&\\text{si }x<0\\end{cases}\\qquad\\binom{n}{k}=\\frac{n!}{k!(n-k)!}\\qquad\\sqrt[3]{1+\\sqrt{1+x}}",
        "\\hat{x}\\ \\bar{y}\\ \\vec{v}\\ \\dot{q}\\ \\ddot{q}\\ \\tilde{n}\\ \\widehat{abc}\\ \\overline{AB}\\ \\underline{u}\\ \\overrightarrow{AB}\\ \\overbrace{a+b+c}^{3}\\ \\underbrace{x+y}_{2}\\ \\boxed{E=mc^2}\\ \\cancel{xy}",
        "\\left.\\frac{\\partial^2 u}{\\partial x^2}\\right|_{x=0}\\quad\\left\\{x\\in\\mathbb{R}\\middle|\\frac{x}{2}>1\\right\\}\\quad A\\xrightarrow[T]{k_1+k_2}B\\quad\\mathcal{L}\\{f\\}\\quad f^{(n)}_i\\quad\\mathfrak{g}\\quad\\Big(\\bigg(\\Bigg(",
        "X_k=\\sum_{n=0}^{N-1}x_n\\,e^{-\\frac{2\\pi i}{N}kn}\\qquad\\iint_{\\substack{x>0\\\\y>0}}\\quad\\sin^2\\theta+\\cos^2\\theta=1\\quad a\\equiv b\\pmod{n}\\quad\\log_2 3{,}5\\quad\\foo{x}"};
    enum { W = 1100, H = 1000 };
    u32 *px = k_alloc(W * H * 4);
    KCanvas c;
    KPaint white = k_solid(0xFFFFFFFF), ink = k_solid(0xFF202020);
    k_canvas_init(&c, px, W, 0, 0, W, H);
    k_canvas_fill_rect(&c, (KRect){0, 0, W, H}, &white);
    float y = 24;
    for (int i = 0; i < K_COUNT(v); i++) {
        Formula *f = formula_make(v[i], strlen(v[i]), 25, 1);
        float base = floorf(y + f->asc);
        for (int k = 0; k < f->n; k++) {
            const FormulaMark *m = &f->v[k];
            if (m->font) {
                k_canvas_glyph(&c, m->font, m->glyph, k_mat(m->size, 0, 0, -m->size, 24 + m->x, base + m->y), &ink);
            } else {
                KPath p = {0};
                k_path_rect(&p, 24 + m->x, base + m->y, m->w, m->h);
                k_canvas_fill_path(&c, &p, k_mat_identity(), 0, &ink);
                k_path_free(&p);
            }
        }
        y += f->asc + f->desc + 30;
        formula_free(f);
    }
    k_canvas_done(&c);
    FILE *o = fopen(file, "wb");
    if (o) {
        u32 head[13] = {54 + W * H * 4, 0, 54, 40, W, (u32)-H, 1 | 32 << 16, 0, W * H * 4, 0, 0, 0, 0};
        fwrite("BM", 1, 2, o);
        fwrite(head, 4, 13, o);
        fwrite(px, 4, W * H, o);
        fclose(o);
    }
    k_free(px);
}

int main(int argc, char **argv) {
    if (argc > 2 && !strcmp(argv[1], "--picture")) {
        picture(argv[2]);
        return 0;
    }
    reading();
    doubts();
    layouts();
    finding();
    broken(argc > 1 ? atoi(argv[1]) : 20000);
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
