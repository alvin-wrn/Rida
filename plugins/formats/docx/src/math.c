/* Equations: from the language of Word (OMML) to MathML. */
#include "docx.h"

static void math(KBuf *o, const Node *n, int depth, int columns);

/* The contents of a child as one element, there or not. */
static void part(KBuf *o, const Node *n, const char *name, int depth) {
    const Node *k = kid(n, name);
    k_buf_str(o, "<mrow>");
    if (k) math(o, k->first, depth + 1, 0);
    k_buf_str(o, "</mrow>");
}

static int on(const Node *pr, const char *name) { return kid(pr, name) && (!attr(kid(pr, name), "val") || is_on(attr(kid(pr, name), "val"))); }

static void sign(KBuf *o, const char *text, const char *attrs) {
    k_buf_fmt(o, "<mo%s>", attrs);
    write_text(o, text);
    k_buf_str(o, "</mo>");
}

static int is_letter(u32 c) {
    return (c | 32) - 'a' < 26 || (c >= 0xC0 && c < 0x250 && c != 0xD7 && c != 0xF7) || (c >= 0x370 && c < 0x530) || (c >= 0x5D0 && c < 0x5EB) || (c >= 0x2100 && c < 0x2150) ||
           (c >= 0x1D400 && c < 0x1D7CE);
}
static int is_digit(u32 c) { return c - '0' < 10 || (c >= 0x1D7CE && c < 0x1D800); }

/* A text is cut in numbers, letters and signs. `columns`: & marks where the
 * lines of a system are aligned. */
static void run(KBuf *o, const Node *r, int columns) {
    static const char *const scripts[][2] = {{"script", "script"}, {"fraktur", "fraktur"}, {"double-struck", "double-struck"}, {"sans-serif", "sans-serif"}, {"monospace", "monospace"}};
    const char *sty = NULL, *scr = NULL, *variant = NULL;
    int normal = 0;
    u32 rgb = 0;
    int colored = 0;
    for (const Node *p = r->first; p; p = p->next) { /* one of the equation, one of Word */
        if (!is(p, "rPr")) continue;
        if (kid(p, "sty")) sty = kid_val(p, "sty");
        if (kid(p, "scr")) scr = kid_val(p, "scr");
        normal |= on(p, "nor");
        colored |= hex_color(kid_val(p, "color"), &rgb);
    }
    for (int i = 0; scr && i < K_COUNT(scripts); i++)
        if (!strcmp(scr, scripts[i][0])) variant = scripts[i][1];
    int upright = sty && !strcmp(sty, "p"), bold = sty && *sty == 'b';
    if (!variant && sty) variant = upright ? "normal" : !strcmp(sty, "b") ? "bold" : !strcmp(sty, "bi") ? "bold-italic" : NULL;
    if (colored) k_buf_fmt(o, "<mstyle mathcolor=\"#%06x\">", rgb & 0xFFFFFF);
    for (const Node *t = r->first; t; t = t->next) {
        if (!is(t, "t") || !t->first || !t->first->text) continue;
        const char *s = t->first->text, *end = s + strlen(s);
        if (normal) {
            k_buf_str(o, "<mtext>");
            for (; *s; s++) {
                char one[2] = {*s, 0};
                if (*s == ' ') k_buf_str(o, "\xC2\xA0"); /* those at the ends count */
                else write_text(o, one);
            }
            k_buf_str(o, "</mtext>");
            continue;
        }
        while (s < end) {
            const char *from = s, *next;
            u32 c = k_utf8_next(&s, end);
            char word[128];
            if (c == ' ' || c == 0xA0) {
                k_buf_str(o, "<mspace width=\".25em\"/>");
                continue;
            }
            if (c == '&') {
                if (columns) k_buf_str(o, "</mtd><mtd>");
                continue;
            }
            int number = is_digit(c), letter = is_letter(c);
            while (s < end && s - from < 100 && (number || (letter && (upright || (variant && !bold))))) {
                next = s;
                u32 k = k_utf8_next(&next, end);
                if (number ? !is_digit(k) && !((k == '.' || k == ',') && next < end && is_digit((u8)*next)) : !is_letter(k)) break;
                s = next;
            }
            snprintf(word, sizeof(word), "%.*s", (int)(s - from), from);
            const char *tag = number ? "mn" : letter ? "mi" : c >= 0x2E80 && c < 0xFB00 ? "mtext" : "mo";
            k_buf_fmt(o, "<%s", tag);
            if (variant && *tag == 'm' && (number || letter)) k_buf_fmt(o, " mathvariant=\"%s\"", number && !strcmp(variant, "bold-italic") ? "bold" : variant);
            k_buf_byte(o, '>');
            write_text(o, word);
            k_buf_fmt(o, "</%s>", tag);
        }
    }
    if (colored) k_buf_str(o, "</mstyle>");
}

static void matrix(KBuf *o, const Node *n, int depth) {
    int system = is(n, "eqArr");
    k_buf_str(o, system ? "<mtable displaystyle=\"true\" columnalign=\"right left right left right left\" columnspacing=\"0\"" : "<mtable");
    const Node *mcs = system ? NULL : at(n, "mPr/mcs");
    if (mcs) {
        k_buf_str(o, " columnalign=\"");
        for (const Node *m = mcs->first; m; m = m->next) {
            const char *jc = kid_val(kid(m, "mcPr"), "mcJc"), *count = kid_val(kid(m, "mcPr"), "count");
            for (int k = (int)K_CLAMP(num(count, 1), 1, 64); k > 0 && is(m, "mc"); k--) k_buf_fmt(o, "%s ", jc && (!strcmp(jc, "left") || !strcmp(jc, "right")) ? jc : "center");
        }
        k_buf_byte(o, '"');
    }
    k_buf_byte(o, '>');
    for (const Node *r = n->first; r; r = r->next) {
        if (!is(r, system ? "e" : "mr")) continue;
        k_buf_str(o, "<mtr>");
        for (const Node *e = system ? r : r->first; e; e = system ? NULL : e->next) {
            if (!is(e, "e")) continue;
            int aligned = 0;
            for (const Node *k = e->first; k && system; k = k->next)
                for (const Node *t = is(k, "r") ? k->first : NULL; t; t = t->next) aligned |= is(t, "t") && t->first && t->first->text && strchr(t->first->text, '&');
            k_buf_str(o, system && !aligned ? "<mtd columnalign=\"left\" columnspan=\"2\">" : "<mtd>");
            math(o, e->first, depth + 1, system);
            k_buf_str(o, "</mtd>");
        }
        k_buf_str(o, "</mtr>");
    }
    k_buf_str(o, "</mtable>");
}

static void delimiters(KBuf *o, const Node *n, int depth) {
    const Node *pr = kid(n, "dPr");
    const char *a = kid_val(pr, "begChr"), *z = kid_val(pr, "endChr"), *sep = kid_val(pr, "sepChr");
    int first = 1, fixed = kid(pr, "grow") && !on(pr, "grow");
    k_buf_str(o, "<mrow>");
    if (!kid(pr, "begChr") || (a && *a)) sign(o, a ? a : "(", fixed ? " form=\"prefix\" stretchy=\"false\"" : " form=\"prefix\" fence=\"true\" stretchy=\"true\"");
    for (const Node *e = n->first; e; e = e->next) {
        if (!is(e, "e")) continue;
        if (!first && (!sep || *sep)) sign(o, sep ? sep : "|", fixed ? "" : " stretchy=\"true\"");
        first = 0;
        k_buf_str(o, "<mrow>");
        math(o, e->first, depth + 1, 0);
        k_buf_str(o, "</mrow>");
    }
    if (!kid(pr, "endChr") || (z && *z)) sign(o, z ? z : ")", fixed ? " form=\"postfix\" stretchy=\"false\"" : " form=\"postfix\" fence=\"true\" stretchy=\"true\"");
    k_buf_str(o, "</mrow>");
}

static void sum(KBuf *o, const Node *n, int depth) {
    const Node *pr = kid(n, "naryPr");
    const char *chr = kid_val(pr, "chr"), *where = kid_val(pr, "limLoc");
    int over = where ? !strcmp(where, "undOvr") : chr != NULL, sub = !on(pr, "subHide") && kid(n, "sub"), sup = !on(pr, "supHide") && kid(n, "sup");
    const char *tag = sub && sup ? (over ? "munderover" : "msubsup") : sub ? (over ? "munder" : "msub") : over ? "mover" : "msup";
    k_buf_str(o, "<mrow>");
    if (sub || sup) k_buf_fmt(o, "<%s>", tag);
    sign(o, chr && *chr ? chr : "\xE2\x88\xAB", " largeop=\"true\" movablelimits=\"false\"");
    if (sub) part(o, n, "sub", depth);
    if (sup) part(o, n, "sup", depth);
    if (sub || sup) k_buf_fmt(o, "</%s>", tag);
    part(o, n, "e", depth);
    k_buf_str(o, "</mrow>");
}

static void framed(KBuf *o, const Node *n, int depth) {
    static const char *const parts[][3] = {{"hideTop", "top", ""}, {"hideBot", "bottom", ""}, {"hideLeft", "left", ""}, {"hideRight", "right", ""},
        {"strikeH", "horizontalstrike", "x"}, {"strikeV", "verticalstrike", "x"}, {"strikeBLTR", "updiagonalstrike", "x"}, {"strikeTLBR", "downdiagonalstrike", "x"}};
    const Node *pr = kid(n, "borderBoxPr");
    k_buf_str(o, "<menclose notation=\"");
    for (int i = 0; i < K_COUNT(parts); i++)
        if (on(pr, parts[i][0]) == (*parts[i][2] != 0)) k_buf_fmt(o, "%s ", parts[i][1]);
    k_buf_str(o, "\">");
    part(o, n, "e", depth);
    k_buf_str(o, "</menclose>");
}

/* A sign over or under: accents, bars, braces. */
static void covered(KBuf *o, const Node *n, const char *chr, int under, int accent, int depth) {
    const char *tag = under ? "munder" : "mover";
    k_buf_fmt(o, "<%s>", tag);
    part(o, n, "e", depth);
    sign(o, chr, accent ? " accent=\"true\" stretchy=\"false\"" : " accent=\"true\" stretchy=\"true\"");
    k_buf_fmt(o, "</%s>", tag);
}

static void math(KBuf *o, const Node *n, int depth, int columns) {
    static const struct { const char *name, *tag, *v[3]; } plain[] = {
        {"sSup", "msup", {"e", "sup", NULL}}, {"sSub", "msub", {"e", "sub", NULL}}, {"sSubSup", "msubsup", {"e", "sub", "sup"}},
        {"limLow", "munder", {"e", "lim", NULL}}, {"limUpp", "mover", {"e", "lim", NULL}}};
    for (; n && depth <= MAX_DEPTH; n = n->next) {
        size_t k = n->name ? strlen(n->name) : 0;
        int i = 0;
        if (!k || (k > 2 && !strcmp(n->name + k - 2, "Pr")) || is(n, "del") || is(n, "moveFrom")) continue;
        while (i < K_COUNT(plain) && !is(n, plain[i].name)) i++;
        if (i < K_COUNT(plain)) {
            k_buf_fmt(o, "<%s>", plain[i].tag);
            for (int j = 0; j < 3 && plain[i].v[j]; j++) part(o, n, plain[i].v[j], depth);
            k_buf_fmt(o, "</%s>", plain[i].tag);
        } else if (is(n, "r")) {
            run(o, n, columns);
        } else if (is(n, "f")) {
            const char *type = kid_val(kid(n, "fPr"), "type");
            int flat = type && (!strcmp(type, "lin") || !strcmp(type, "skw"));
            k_buf_str(o, flat ? "<mrow>" : type && !strcmp(type, "noBar") ? "<mfrac linethickness=\"0\">" : "<mfrac>");
            part(o, n, "num", depth);
            if (flat) k_buf_str(o, "<mo>/</mo>");
            part(o, n, "den", depth);
            k_buf_str(o, flat ? "</mrow>" : "</mfrac>");
        } else if (is(n, "sPre")) {
            k_buf_str(o, "<mmultiscripts>");
            part(o, n, "e", depth);
            k_buf_str(o, "<mprescripts/>");
            part(o, n, "sub", depth);
            part(o, n, "sup", depth);
            k_buf_str(o, "</mmultiscripts>");
        } else if (is(n, "rad")) {
            const Node *deg = kid(n, "deg");
            int root = deg && deg->first && !on(kid(n, "radPr"), "degHide");
            k_buf_str(o, root ? "<mroot>" : "<msqrt>");
            part(o, n, "e", depth);
            if (root) part(o, n, "deg", depth);
            k_buf_str(o, root ? "</mroot>" : "</msqrt>");
        } else if (is(n, "d")) {
            delimiters(o, n, depth);
        } else if (is(n, "nary")) {
            sum(o, n, depth);
        } else if (is(n, "m") || is(n, "eqArr")) {
            matrix(o, n, depth);
        } else if (is(n, "func")) {
            part(o, n, "fName", depth);
            k_buf_str(o, "<mo>\xE2\x81\xA1</mo><mspace width=\".17em\"/>");
            part(o, n, "e", depth);
        } else if (is(n, "acc")) {
            const char *chr = kid_val(kid(n, "accPr"), "chr");
            covered(o, n, chr && *chr ? chr : "\xCC\x82", 0, 1, depth);
        } else if (is(n, "bar")) {
            const char *pos = kid_val(kid(n, "barPr"), "pos");
            covered(o, n, "\xC2\xAF", !pos || strcmp(pos, "top"), 0, depth);
        } else if (is(n, "groupChr")) {
            const char *chr = kid_val(kid(n, "groupChrPr"), "chr"), *pos = kid_val(kid(n, "groupChrPr"), "pos");
            covered(o, n, chr && *chr ? chr : "\xE2\x8F\x9F", !pos || strcmp(pos, "top"), 0, depth);
        } else if (is(n, "borderBox")) {
            framed(o, n, depth);
        } else if (is(n, "phant") && kid(kid(n, "phantPr"), "show") && !on(kid(n, "phantPr"), "show")) {
            k_buf_str(o, "<mphantom>");
            part(o, n, "e", depth);
            k_buf_str(o, "</mphantom>");
        } else {
            math(o, n->first, depth + 1, columns);
        }
    }
}

void write_math(Ctx *c, const Node *n) {
    if (!is(n, "oMathPara")) {
        k_buf_str(c->out, "<math>");
        math(c->out, n->first, 0, 0);
        k_buf_str(c->out, "</math>");
        return;
    }
    const char *jc = kid_val(kid(n, "oMathParaPr"), "jc");
    for (const Node *m = n->first; m; m = m->next) {
        if (!is(m, "oMath")) continue;
        k_buf_fmt(c->out, "<math display=\"block\" style=\"text-align:%s\">", jc && (!strcmp(jc, "left") || !strcmp(jc, "right")) ? jc : "center");
        math(c->out, m->first, 0, 0);
        k_buf_str(c->out, "</math>");
    }
}
