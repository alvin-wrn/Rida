/* Formulas in LaTeX: the tree that the kit reads, written as MathML, which is what
 * the pages know how to lay out. */
#include "markdown.h"

#include "kit/font.h"
#include "kit/tex.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Around { float before, after; int movable; } Around; /* of a large operator: its spaces, and whether its limits may go beside it */

static void write_node(KBuf *o, const TexNode *n, const Around *op);

static int digit(u32 c) { return c >= '0' && c <= '9'; }

static void write_char(KBuf *o, u32 cp) {
    KBuf b = {0};
    k_buf_utf8(&b, cp);
    flow_escape(o, (char *)b.data, b.len);
    k_buf_free(&b);
}

/* ---- letters and signs ---- */

/* The alphabet that the reader chose for a letter; the letter itself is written
 * plain, so that it can be searched and copied. */
static int alphabet(const TexNode *n) {
    if (n->cp == n->cp2) return 0;
    for (int v = 1; v < 14; v++)
        if (k_math_letter(n->cp2, v) == n->cp) return v;
    return 0;
}

static const char *alphabet_name(int v) {
    static const char *const names[] = {"normal", "bold", "italic", "bold-italic", "double-struck", "script", "bold-script", "fraktur", "bold-fraktur",
                                        "sans-serif", "bold-sans-serif", "sans-serif-italic", "sans-serif-bold-italic", "monospace"};
    return names[v];
}

/* Those that MathML makes as tall as their neighbours if nobody says otherwise. */
static int would_grow(const TexNode *n) {
    u32 c = n->cp;
    return n->cls == C_OPEN || n->cls == C_CLOSE || c == '|' || c == 0x2016 || c == 0x2191 || c == 0x2193 || c == 0x2195 || c == 0x21D1 || c == 0x21D3 || c == 0x21D5;
}

static void write_around(KBuf *o, const Around *op) {
    if (op) k_buf_fmt(o, " lspace=\"%.3fem\" rspace=\"%.3fem\" movablelimits=\"%s\"", op->before, op->after, op->movable ? "true" : "false");
}

static void write_glyph(KBuf *o, const TexNode *n, const Around *op) {
    int v = alphabet(n), sign = n->cls != C_ORD || n->cp == '|' || n->cp == 0x2016 || n->cp == '/' || n->cp == '!' || n->cp == 0x2032;
    if (!sign) {
        k_buf_str(o, digit(n->cp2) ? "<mn" : "<mi");
        if (digit(n->cp2) ? v : v != 2) k_buf_fmt(o, " mathvariant=\"%s\"", alphabet_name(v));
        k_buf_byte(o, '>');
        write_char(o, n->cp2);
        k_buf_str(o, digit(n->cp2) ? "</mn>" : "</mi>");
        return;
    }
    k_buf_str(o, "<mo");
    if (would_grow(n)) k_buf_str(o, " stretchy=\"false\"");
    if (n->cls == C_OP) write_around(o, op);
    else if (n->cls == C_PUNCT && n->cp != ',' && n->cp != ';') k_buf_str(o, " lspace=\"0em\" rspace=\"0.167em\"");
    k_buf_byte(o, '>');
    write_char(o, n->cp);
    k_buf_str(o, "</mo>");
}

/* 3.14 is one number. Returns the last of its figures. */
static const TexNode *write_number(KBuf *o, const TexNode *n) {
    int v = alphabet(n);
    k_buf_str(o, "<mn");
    if (v) k_buf_fmt(o, " mathvariant=\"%s\"", alphabet_name(v));
    k_buf_byte(o, '>');
    for (;; n = n->next) {
        const TexNode *q = n->next;
        write_char(o, n->cp2);
        if (!q || q->kind != N_GLYPH || q->cls != C_ORD || alphabet(q) != (digit(q->cp2) ? v : 0)) break;
        if (!digit(q->cp2) && !((q->cp == '.' || q->cp == ',') && q->next && q->next->kind == N_GLYPH && digit(q->next->cp2))) break;
    }
    k_buf_str(o, "</mn>");
    return n;
}

static void write_words(KBuf *o, const TexNode *n, const Around *op) {
    const char *tag = n->cls == C_OP || n->cls == C_BIN ? "mo" : "mtext";
    k_buf_fmt(o, "<%s", tag);
    if (n->cp) k_buf_fmt(o, " mathvariant=\"%s\"", alphabet_name((int)n->cp));
    if (n->cls == C_OP) write_around(o, op);
    k_buf_byte(o, '>');
    for (const char *s = n->text; *s; s++) {
        if (*s == ' ') k_buf_str(o, "\xC2\xA0"); /* the others are taken away at the sides */
        else flow_escape(o, s, 1);
    }
    k_buf_fmt(o, "</%s>", tag);
}

/* ---- rows ---- */

static void write_children(KBuf *o, const TexNode *row) {
    int left = -1; /* the class of what comes before */
    for (const TexNode *n = row->first; n; n = n->next) {
        if (n->kind == N_GLYPH && n->cls == C_ORD && digit(n->cp2)) {
            n = write_number(o, n);
            left = C_ORD;
            continue;
        }
        if (n->kind == N_ROW && n->cls == C_ORD && n->first && n->first == n->last && n->first->kind == N_GLYPH && n->first->cls != C_ORD) { /* {,}: the sign without its space */
            k_buf_str(o, "<mo stretchy=\"false\" lspace=\"0em\" rspace=\"0em\">");
            write_char(o, n->first->cp);
            k_buf_str(o, "</mo>");
            left = C_ORD;
            continue;
        }
        const TexNode *after = n->next;
        while (after && after->kind == N_SPACE) after = after->next;
        if (n->cls == C_OP) { /* next to a sign that has its own space, or to a bracket, none */
            Around op = {left == C_ORD || left == C_CLOSE || left == C_INNER || left == C_OP ? 1 / 6.0f : 0,
                         after && (after->cls == C_ORD || after->cls == C_INNER) ? 1 / 6.0f : 0, 1};
            write_node(o, n, &op);
        } else {
            write_node(o, n, NULL);
        }
        if (n->kind != N_SPACE) left = n->cls;
    }
}

static void write_row(KBuf *o, const TexNode *n) {
    k_buf_str(o, "<mrow>");
    if (n) write_children(o, n);
    k_buf_str(o, "</mrow>");
}

/* As the only child of something: a row, unless it is one element already. */
static void write_part(KBuf *o, const TexNode *n, const Around *op) {
    if (!n || n->kind == N_ROW) write_row(o, n);
    else write_node(o, n, op);
}

/* ---- scripts ---- */

static void write_scripts(KBuf *o, const TexNode *n, const Around *op) {
    int primes = n->c && n->c->first && !n->limits;
    for (const TexNode *q = n->c ? n->c->first : NULL; q; q = q->next) primes &= q->kind == N_GLYPH && q->cp == 0x2032;
    if (primes && !n->b) { /* they are high in the font already */
        k_buf_str(o, "<mrow>");
        write_part(o, n->a, op);
        for (const TexNode *q = n->c->first; q; q = q->next) k_buf_str(o, "<mo lspace=\"0em\" rspace=\"0em\">\xE2\x80\xB2</mo>");
        k_buf_str(o, "</mrow>");
        return;
    }
    const char *tag = n->limits ? n->b && n->c ? "munderover" : n->b ? "munder" : "mover" : n->b && n->c ? "msubsup" : n->b ? "msub" : "msup";
    Around own = {0, 0, 0};
    if (op) own = *op;
    own.movable = n->limits == 1;
    k_buf_fmt(o, "<%s>", tag);
    write_part(o, n->a, n->cls == C_OP ? &own : NULL);
    if (n->b) write_row(o, n->b);
    if (n->c) write_row(o, n->c);
    k_buf_fmt(o, "</%s>", tag);
}

static void write_accent(KBuf *o, const TexNode *n) {
    const char *tag = n->under ? "munder" : "mover";
    k_buf_fmt(o, "<%s accent%s=\"true\">", tag, n->under ? "under" : "");
    write_part(o, n->a, NULL);
    k_buf_fmt(o, "<mo stretchy=\"%s\">", n->wide ? "true" : "false");
    write_char(o, n->cp == '_' ? 0xAF : n->cp);
    k_buf_fmt(o, "</mo></%s>", tag);
}

static void write_arrow(KBuf *o, const TexNode *n) {
    const TexNode *part[2] = {n->b, n->c};
    k_buf_str(o, "<munderover><mo stretchy=\"true\">");
    write_char(o, n->cp);
    k_buf_str(o, "</mo>");
    for (int i = 0; i < 2; i++) { /* longer than what it carries */
        if (part[i] && part[i]->first) k_buf_str(o, "<mpadded width=\"+0.8em\" lspace=\"0.4em\">");
        write_row(o, part[i]);
        if (part[i] && part[i]->first) k_buf_str(o, "</mpadded>");
    }
    k_buf_str(o, "</munderover>");
}

/* ---- brackets ---- */

static void write_bracket(KBuf *o, u32 cp, const char *how) {
    if (!cp) return;
    k_buf_fmt(o, "<mo stretchy=\"true\" symmetric=\"true\" %s>", how);
    write_char(o, cp);
    k_buf_str(o, "</mo>");
}

static void write_fence(KBuf *o, const TexNode *n) {
    k_buf_str(o, "<mrow>");
    write_bracket(o, n->cp, "fence=\"true\" form=\"prefix\" lspace=\"0em\" rspace=\"0em\"");
    for (const TexNode *q = n->first; q; q = q->next) {
        if (q != n->first) write_bracket(o, q->cp, "lspace=\"0.1em\" rspace=\"0.1em\"");
        write_part(o, q, NULL);
    }
    write_bracket(o, n->cp2, "fence=\"true\" form=\"postfix\" lspace=\"0em\" rspace=\"0em\"");
    k_buf_str(o, "</mrow>");
}

/* ---- tables ---- */

static void write_table(KBuf *o, const TexNode *n) {
    int cols = 0, letters = (int)strlen(n->align), lines = 0;
    for (const TexNode *r = n->first; r; r = r->next) {
        int i = 0;
        for (const TexNode *c = r->first; c; c = c->next) i++;
        cols = K_MAX(cols, i);
        lines |= r != n->first && r->rule;
    }
    cols = K_MIN(cols, 100);
    int left = n->bars & 1, right = cols > 0 && cols < 32 && n->bars >> cols & 1, top = n->first && n->first->rule, around = left || right || top || n->bare;
    if (around) k_buf_fmt(o, "<menclose notation=\"%s%s%s%s\">", left ? "left " : "", right ? "right " : "", top ? "top " : "", n->bare ? "bottom" : "");
    k_buf_str(o, "<mtable columnalign=\"");
    for (int i = 0; i < cols; i++) {
        char to = !letters ? 'c' : n->align[i < letters ? i : n->paired ? i % 2 : letters - 1];
        k_buf_str(o, to == 'l' ? "left " : to == 'r' ? "right " : "center ");
    }
    k_buf_fmt(o, "\" columnspacing=\"%s\" rowspacing=\"%s\"", n->paired ? "0em" : n->tight ? "0.5em" : "0.9em", n->tight ? "0.12em" : "0.45em");
    if (n->bars & ~1u) {
        k_buf_str(o, " columnlines=\"");
        for (int i = 1; i < cols; i++) k_buf_str(o, i < 32 && n->bars >> i & 1 ? "solid " : "none ");
        k_buf_byte(o, '"');
    }
    if (lines) {
        k_buf_str(o, " rowlines=\"");
        for (const TexNode *r = n->first->next; r; r = r->next) k_buf_str(o, r->rule ? "solid " : "none ");
        k_buf_byte(o, '"');
    }
    k_buf_byte(o, '>');
    for (const TexNode *r = n->first; r; r = r->next) {
        int i = 0;
        k_buf_str(o, "<mtr>");
        for (const TexNode *c = r->first; c && i < cols; c = c->next, i++) {
            k_buf_str(o, "<mtd>");
            if (n->paired && i && i % 2 == 0) k_buf_str(o, "<mspace width=\"1.6em\"></mspace>"); /* from one pair to the next */
            write_children(o, c);
            k_buf_str(o, "</mtd>");
        }
        k_buf_str(o, "</mtr>");
    }
    k_buf_str(o, around ? "</mtable></menclose>" : "</mtable>");
}

/* ---- all of them ---- */

static void open_style(KBuf *o, int style) {
    k_buf_fmt(o, "<mstyle displaystyle=\"%s\" scriptlevel=\"%d\">", style == ST_DISPLAY ? "true" : "false", style <= ST_TEXT ? 0 : style - ST_TEXT);
}

static void write_node(KBuf *o, const TexNode *n, const Around *op) {
    switch (n->kind) {
    case N_ROW:
        if (n->first && n->first == n->last && n->cls == C_OP) write_part(o, n->first, op); /* \operatorname */
        else write_row(o, n);
        break;
    case N_GLYPH: write_glyph(o, n, op); break;
    case N_WORDS: write_words(o, n, op); break;
    case N_FRAC:
        if (n->style >= 0) open_style(o, n->style);
        k_buf_str(o, n->bare ? "<mfrac linethickness=\"0\">" : "<mfrac>");
        write_row(o, n->a);
        write_row(o, n->b);
        k_buf_str(o, n->style >= 0 ? "</mfrac></mstyle>" : "</mfrac>");
        break;
    case N_ROOT:
        k_buf_str(o, n->b ? "<mroot>" : "<msqrt>");
        write_row(o, n->a);
        if (n->b) write_row(o, n->b);
        k_buf_str(o, n->b ? "</mroot>" : "</msqrt>");
        break;
    case N_SCRIPTS: write_scripts(o, n, op); break;
    case N_ACCENT: write_accent(o, n); break;
    case N_ARROW: write_arrow(o, n); break;
    case N_FENCE: write_fence(o, n); break;
    case N_DELIM:
        if (!n->cp) break;
        k_buf_fmt(o, "<mo stretchy=\"true\" symmetric=\"true\" minsize=\"%.1fem\" maxsize=\"%.1fem\"%s>", n->size, n->size,
                  n->cls == C_REL ? "" : " lspace=\"0em\" rspace=\"0em\"");
        write_char(o, n->cp);
        k_buf_str(o, "</mo>");
        break;
    case N_TABLE: write_table(o, n); break;
    case N_SPACE: k_buf_fmt(o, "<mspace width=\"%.3fem\"></mspace>", n->size); break;
    case N_STYLE:
        open_style(o, K_MAX(n->style, 0));
        write_part(o, n->a, NULL);
        k_buf_str(o, "</mstyle>");
        break;
    case N_BOXED: case N_STRUCK:
        k_buf_fmt(o, "<menclose notation=\"%s\">", n->kind == N_BOXED ? "box" : "updiagonalstrike");
        write_part(o, n->a, NULL);
        k_buf_str(o, "</menclose>");
        break;
    case N_PHANTOM:
        k_buf_str(o, n->size == 1 ? "<mpadded height=\"0\" depth=\"0\"><mphantom>" : n->size == 2 ? "<mpadded width=\"0\"><mphantom>" : "<mphantom>");
        write_part(o, n->a, NULL);
        k_buf_str(o, n->size ? "</mphantom></mpadded>" : "</mphantom>");
        break;
    default: break;
    }
}

/* A discreet mark that leads to the explanation at the end of the document. */
#define MARK "<a class=\"doubt\" href=\"#formulas\"><svg viewBox=\"0 0 24 24\"><path d=\"M12 4.5l8.500 15h-17zM12 10v4.500M12 17h.1\"/></svg></a>"

static void remember(Md *m, const char *what) {
    m->doubts++;
    if (!*what) return;
    for (int i = 0; i < m->nunknown; i++)
        if (!strcmp(m->unknown[i], what)) return;
    if (m->nunknown < K_COUNT(m->unknown)) m->unknown[m->nunknown++] = k_arena_strdup(m->a, what);
}

/* What is not certain is not drawn as if it were: a broken formula is shown as it
 * was written, and one with something unknown has a mark. */
void md_math(Md *m, KBuf *o, const char *s, size_t n, int display) {
    KArena a = {0};
    TexDoubt doubt;
    while (n && (*s == ' ' || *s == '\n')) s++, n--;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\n')) n--;
    const TexNode *t = k_tex_read(&a, s, n, &doubt);
    if (doubt.broken) {
        k_buf_str(o, display ? "<pre><code>" : "<code>$");
        flow_escape(o, s, n);
        k_buf_str(o, display ? "</code></pre>" : "$</code>");
    } else {
        k_buf_str(o, display ? "<math display=\"block\" alttext=\"" : "<math alttext=\"");
        for (size_t i = 0; i < n; i++) flow_escape(o, s[i] == '\n' ? " " : s + i, 1);
        k_buf_str(o, "\">");
        write_part(o, t, NULL);
        k_buf_str(o, "</math>");
    }
    if (doubt.broken || doubt.unknown) {
        remember(m, doubt.broken ? "" : doubt.what);
        k_buf_str(o, display ? "<p class=\"doubt\">" MARK "</p>" : MARK);
    }
    k_arena_free(&a);
}

/* Rida tells Windows its language; an older one does not, and then it is that of Windows. */
static int spanish(void) {
    wchar_t w[256];
    ULONG n = 0, size = K_COUNT(w);
    if (GetProcessPreferredUILanguages(MUI_LANGUAGE_NAME, &n, w, &size) && n) return w[0] == 'e' && w[1] == 's';
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_SPANISH;
}

void md_doubts(const Md *m, KBuf *o) {
    int es = spanish();
    if (!m->doubts) return;
    k_buf_str(o, "<p id=\"formulas\" class=\"notes\">" MARK " ");
    k_buf_str(o, es ? "Las f\xC3\xB3rmulas con esta marca muestran una parte, o todo, tal como est\xC3\xA1 escrito: su LaTeX est\xC3\xA1 incompleto o usa algo que R\xC4\xAB" "d\xC4\x81 no conoce. Compru\xC3\xA9" "balas."
                    : "The formulas with this mark show a part, or all, as it was written: their LaTeX is not complete, or it uses something that R\xC4\xAB" "d\xC4\x81 does not know. Check them.");
    for (int i = 0; i < m->nunknown; i++) {
        k_buf_str(o, i ? ", <code>" : " <code>");
        flow_escape(o, m->unknown[i], strlen(m->unknown[i]));
        k_buf_str(o, "</code>");
    }
    k_buf_str(o, "</p>\n");
}

/* ---- where they are ---- */

/* \( and \[ also mean a bracket that starts no link: \[1\]. */
static int looks_like_math(const char *a, const char *b, int apart) {
    int letters = 0, others = 0;
    for (const char *s = a; s < b; s++) {
        int c = *s | 32, letter = c >= 'a' && c <= 'z';
        if (*s == '^' || *s == '=' || (*s == '_' && s > a && s + 1 < b && s[1] == '{')) return 1;
        if (*s == '\\' && s + 1 < b && (s[1] | 32) >= 'a' && (s[1] | 32) <= 'z') return 1;
        letters += letter;
        others += !letter && *s != ' ';
    }
    return !apart && letters == 1 && !others; /* \(x\) */
}

int md_find_math(const char *s, int n, int i, const char **a, const char **b, int *display) {
    const char *z = k_tex_find(s + i, s + n, a, b, display);
    if (!z) return 0;
    if (s[i] == '\\') return (s[i + 1] == 'b' || looks_like_math(*a, *b, *display)) ? (int)(z - s) : 0;
    if (!*display) { /* as part of a word they are something else: $HOME/$USER */
        int before = i ? (u8)s[i - 1] : ' ', after = z < s + n ? (u8)*z : ' ';
        if ((before >= '0' && before <= '9') || ((before | 32) >= 'a' && (before | 32) <= 'z') || (after >= '0' && after <= '9') || ((after | 32) >= 'a' && (after | 32) <= 'z')) return 0;
    }
    if (*b - *a > 2 && **a == '`' && (*b)[-1] == '`') ++*a, --*b; /* $`x`$, as GitHub has it */
    if (memchr(*a, '`', (size_t)(*b - *a))) return 0; /* code comes first */
    for (const char *p = *a; p < *b; p++)
        if (*p != ' ' && *p != '\n' && *p != '\t') return (int)(z - s);
    return 0;
}
