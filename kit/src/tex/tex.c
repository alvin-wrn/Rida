/* From LaTeX to a tree. Nothing written makes it fail, but whatever is wrong in the
 * source, or left out of the tree, is told in the TexDoubt: a formula that says
 * something else is worse than one that is not drawn. */
#include "kit/tex.h"

/* in the tables, what is not said is 0 */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

#include "kit/font.h"

#define MAX_DEPTH 48
#define MAX_NODES 6000
#define MAX_COLUMNS 32 /* what is laid out: app/src/formula/layout.c */
#define MAX_ROWS 200
#define MAX_PARTS 12

typedef struct Parser {
    KArena *arena;
    const char *s, *end;
    int depth, nodes;
    int half;            /* depth of the row that is the lower part of an \over */
    TexDoubt *doubt;
    int variant;         /* alphabet: -1 the usual, BOLD_SYMBOL, or that of k_math_letter */
    int fences, tables;  /* open around */
    char name[40];       /* of the last command */
} Parser;
enum { BOLD_SYMBOL = 100 };

enum { UNTIL_BRACE = 1, UNTIL_BRACKET = 2, UNTIL_CELL = 4 };
enum { T_END, T_CHAR, T_COMMAND };

static TexNode *node(Parser *p, TexKind kind) {
    TexNode *n = k_arena_alloc(p->arena, sizeof(*n));
    n->kind = (u8)kind;
    n->style = -1;
    p->nodes++;
    return n;
}

static void add(TexNode *row, TexNode *n) {
    if (!n) return;
    if (row->last) row->last->next = n;
    else row->first = n;
    row->last = n;
}

/* ---- words of the language ---- */

static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static int blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
static void blanks(Parser *p) {
    while (p->s < p->end && blank(*p->s)) p->s++;
}

/* The next one, after the blanks. A command leaves its name in p->name. */
static int next(Parser *p, u32 *cp) {
    blanks(p);
    *cp = 0;
    if (p->s >= p->end || !*p->s) return T_END;
    if (*p->s != '\\' || p->s + 1 >= p->end) {
        *cp = k_utf8_next(&p->s, p->end);
        return T_CHAR;
    }
    const char *a = ++p->s;
    if (!letter(*a)) k_utf8_next(&p->s, p->end);
    else while (p->s < p->end && letter(*p->s)) p->s++;
    size_t n = K_MIN((size_t)(p->s - a), sizeof(p->name) - 1);
    memcpy(p->name, a, n);
    p->name[n] = 0;
    return T_COMMAND;
}

static int is(const Parser *p, const char *name) { return !strcmp(p->name, name); }

/* `what` is the culprit; NULL: nothing with a name. */
static void doubt(Parser *p, int broken, const char *what) {
    if (what && !p->doubt->what[0]) k_strlcpy(p->doubt->what, what, sizeof(p->doubt->what));
    if (broken) p->doubt->broken = 1;
    else p->doubt->unknown++;
}
static void doubt_command(Parser *p, int broken) {
    char s[sizeof(p->name) + 1] = "\\";
    k_strlcpy(s + 1, p->name, sizeof(s) - 1);
    doubt(p, broken, s);
}
static void doubt_char(Parser *p, u32 cp) {
    char s[2] = {(char)cp, 0};
    doubt(p, 1, cp > 32 && cp < 127 ? s : NULL);
}

/* What is between braces, as it is written. */
static const char *raw(Parser *p) {
    blanks(p);
    if (p->s >= p->end || *p->s != '{') {
        doubt(p, 1, NULL);
        return "";
    }
    const char *a = ++p->s;
    for (int deep = 1; p->s < p->end; p->s++) {
        if (*p->s == '\\' && p->s + 1 < p->end) p->s++;
        else if (*p->s == '{') deep++;
        else if (*p->s == '}' && !--deep) break;
    }
    const char *r = k_arena_strndup(p->arena, a, (size_t)(p->s - a));
    if (p->s < p->end) p->s++;
    else doubt(p, 1, "{");
    return r;
}

/* [..] of a command that has nothing to show with it. */
static void skip_option(Parser *p) {
    blanks(p);
    const char *z = p->s < p->end && *p->s == '[' ? memchr(p->s, ']', (size_t)(p->end - p->s)) : NULL;
    if (z) p->s = z + 1;
}

static float length(const char *s) { /* in em */
    const char *e;
    double v = k_strtod(s, &e);
    e += strspn(e, " ");
    v *= !strncmp(e, "mu", 2) ? 1 / 18.0 : !strncmp(e, "ex", 2) ? 0.45 : !strncmp(e, "pt", 2) ? 0.1 : !strncmp(e, "cm", 2) ? 2.8 : !strncmp(e, "mm", 2) ? 0.28 : 1;
    return (float)K_CLAMP(v, -5, 10);
}

/* ---- atoms ---- */

static TexNode *row(Parser *p, int until);
static TexNode *atom(Parser *p, int kind, u32 cp, int until);

static TexNode *glyph(Parser *p, u32 cp, TexClass cls, int large) {
    TexNode *n = node(p, N_GLYPH);
    int v = p->variant, latin = cp < 0x80 && letter((char)cp), small = (cp >= 0x3B1 && cp <= 0x3C9) || (cp >= 0x3D1 && cp <= 0x3F5), capital = cp >= 0x391 && cp <= 0x3A9;
    n->cls = (u8)cls;
    n->large = large > 0;
    n->limits = large == 2;
    n->cp2 = cp;
    if (cp == '-') cp = n->cp2 = 0x2212;
    else if (cp == '*') cp = n->cp2 = 0x2217;
    if (v == BOLD_SYMBOL) v = latin || small ? 3 : 1;
    else if (v < 0) v = latin || small ? 2 : 0;
    n->cp = latin || small || capital || (cp >= '0' && cp <= '9') || cp == 0x2202 || cp == 0x2207 ? k_math_letter(cp, v) : cp;
    return n;
}

static TexNode *space(Parser *p, float em) {
    TexNode *n = node(p, N_SPACE);
    n->size = em;
    return n;
}

static TexNode *words(Parser *p, const char *s, TexClass cls, u32 look) {
    TexNode *n = node(p, N_WORDS);
    n->text = s;
    n->cls = (u8)cls;
    n->cp = look;
    return n;
}

/* A group, or the only thing that comes. Never NULL. */
static TexNode *argument(Parser *p) {
    u32 cp;
    blanks(p);
    if (p->s < p->end && *p->s == '{') {
        p->s++;
        TexNode *r = row(p, UNTIL_BRACE);
        if (p->s < p->end && *p->s == '}') p->s++;
        else doubt(p, 1, "{");
        return r;
    }
    const char *at = p->s;
    int kind = next(p, &cp);
    TexNode *r = node(p, N_ROW);
    if (kind == T_END) {
        doubt(p, 1, NULL);
        return r;
    }
    if ((kind == T_CHAR && (cp == '}' || cp == '&' || cp == '$')) || (kind == T_COMMAND && (is(p, "right") || is(p, "end") || is(p, "\\") || is(p, "middle")))) {
        p->s = at; /* it belongs to what is around, and here there is nothing */
        doubt(p, 1, NULL);
        return r;
    }
    add(r, atom(p, kind, cp, 0));
    return r;
}

static TexNode *in_alphabet(Parser *p, int variant) {
    int was = p->variant;
    p->variant = variant;
    TexNode *n = argument(p);
    p->variant = was;
    return n;
}

/* [..], or NULL if it is not there. */
static TexNode *option(Parser *p) {
    blanks(p);
    if (p->s >= p->end || *p->s != '[') return NULL;
    p->s++;
    TexNode *r = row(p, UNTIL_BRACKET);
    if (p->s < p->end && *p->s == ']') p->s++;
    else doubt(p, 1, "[");
    return r;
}

/* The class of what a node amounts to. */
static TexClass class_of(const TexNode *n) {
    while (n && n->kind == N_ROW && n->first && n->first == n->last) n = n->first;
    return n ? (TexClass)n->cls : C_ORD;
}

/* \text{..}, which may have $..$ inside. */
static TexNode *text(Parser *p, TexClass cls, u32 look) {
    const char *s = raw(p);
    TexNode *r = node(p, N_ROW);
    KBuf b = {0};
    r->cls = (u8)cls;
    while (*s) {
        if (*s == '$' && p->depth < MAX_DEPTH) {
            const char *z = strchr(s + 1, '$'), *was = p->s, *end = p->end;
            if (!z) z = s + strlen(s), doubt(p, 1, "$");
            if (b.len) add(r, words(p, k_arena_strndup(p->arena, (char *)b.data, b.len), cls, look));
            b.len = 0;
            p->s = s + 1, p->end = z;
            add(r, row(p, 0));
            blanks(p);
            if (p->s < p->end) doubt(p, 1, NULL);
            p->s = was, p->end = end;
            s = *z ? z + 1 : z;
        } else if (*s == '\\' && s[1] && strchr("{}%$#&_ ,;:!", s[1])) {
            if (s[1] != '!') k_buf_byte(&b, strchr(",;:", s[1]) ? ' ' : (u8)s[1]);
            s += 2;
        } else {
            if (*s == '\\') { /* in a text there are other commands: this one stays as it is */
                char name[20] = "\\";
                int k = 1;
                do name[k] = s[k], k++;
                while (k < 19 && letter(s[k - 1]) && letter(s[k]));
                name[k] = 0;
                doubt(p, 0, name);
            }
            if (*s == '~') k_buf_byte(&b, ' ');
            else if (*s != '{' && *s != '}') k_buf_byte(&b, (u8)*s);
            s++;
        }
    }
    if (b.len) add(r, words(p, k_arena_strndup(p->arena, (char *)b.data, b.len), cls, look));
    k_buf_free(&b);
    return r;
}

/* What can be made as tall as wanted. */
static int stretches(u32 cp, int cls) {
    return cls == C_OPEN || cls == C_CLOSE || cp == '|' || cp == '/' || cp == '\\' || cp == 0x2016 || cp == 0x2223 || cp == 0x2225 || (cp >= 0x2191 && cp <= 0x2195 && cp != 0x2192 && cp != 0x2194) ||
           cp == 0x21D1 || cp == 0x21D3 || cp == 0x21D5;
}

static u32 delimiter(Parser *p) {
    u32 cp;
    const char *at = p->s;
    int kind = next(p, &cp), large;
    if (kind == T_COMMAND) {
        const TexSymbol *y = k_tex_symbol(p->name);
        if (y && stretches(y->cp, y->cls)) return y->cp;
        doubt_command(p, 1);
        p->s = at;
        return 0;
    }
    if (cp == '.') return 0;
    if (cp == '<' || cp == '>') return cp == '<' ? 0x27E8 : 0x27E9;
    if (cp == '{' || cp == '}' || cp == '!' || cp == '?' || !stretches(cp, k_tex_class(cp, &large))) {
        doubt_char(p, cp);
        p->s = at;
        return 0;
    }
    return cp;
}

static TexNode *fenced(Parser *p, u32 open, u32 close, TexNode *in) {
    TexNode *n = node(p, N_FENCE);
    n->cls = C_INNER;
    n->cp = open, n->cp2 = close;
    add(n, in);
    return n;
}

/* After \left. */
static TexNode *fence(Parser *p) {
    TexNode *n = fenced(p, delimiter(p), 0, NULL);
    u32 bar = 0, cp;
    p->fences++;
    for (int parts = 1;; parts++) {
        if (parts > MAX_PARTS) doubt(p, 1, "\\middle");
        TexNode *part = row(p, 0);
        part->cp = bar;
        add(n, part);
        const char *at = p->s;
        if (next(p, &cp) != T_COMMAND || (!is(p, "right") && !is(p, "middle"))) {
            p->s = at; /* it was never closed */
            doubt(p, 1, "\\left");
            break;
        }
        int middle = is(p, "middle");
        bar = delimiter(p);
        if (middle) continue;
        n->cp2 = bar;
        break;
    }
    p->fences--;
    return n;
}

static TexNode *fraction(Parser *p, TexNode *a, TexNode *b, int bare, int style) {
    TexNode *n = node(p, N_FRAC);
    n->cls = C_INNER;
    n->a = a, n->b = b;
    n->bare = (u8)bare;
    n->style = (signed char)style;
    return bare ? fenced(p, '(', ')', n) : n;
}

/* ---- tables ---- */

/* [2pt], and not the start of what comes: [a,b]. Its length, 0 if it is not one. */
static int height(const char *s, const char *end) {
    const char *z = s + 1, *e;
    if (s >= end || *s != '[') return 0;
    e = z += strspn(z, " ");
    e += strspn(e, "+-.0123456789");
    if (e == z) return 0;
    e += strspn(e, " ");
    e += strspn(e, "\\abcdefghijklmnopqrstuvwxyz");
    return e < end && *e == ']' && letter(e[-1]) ? (int)(e - s) + 1 : 0;
}

/* Rows and cells until \end or, in a group, its brace. */
static void cells(Parser *p, TexNode *t, int until, int style) {
    TexNode *r = node(p, N_ROW);
    u32 cp;
    int rows = 1;
    p->tables++;
    for (int column = 0;; column++) {
        if (column == MAX_COLUMNS || rows > MAX_ROWS) doubt(p, 1, NULL);
        TexNode *in = row(p, UNTIL_CELL | until), *cell = in;
        if (t->paired && column % 2) { /* the space of a sign that starts it */
            cell = node(p, N_ROW);
            add(cell, node(p, N_ROW));
            for (TexNode *q = in->first, *after; q; q = after) after = q->next, q->next = NULL, add(cell, q);
        }
        if (style >= 0) {
            TexNode *y = node(p, N_STYLE);
            y->style = (signed char)style, y->a = cell;
            cell = node(p, N_ROW);
            add(cell, y);
        }
        cell->bare = !in->first; /* empty */
        add(r, cell);
        const char *at = p->s;
        int kind = next(p, &cp);
        if (kind == T_CHAR && cp == '&' && p->nodes < MAX_NODES) continue;
        add(t, r);
        if (kind != T_COMMAND || (!is(p, "\\") && !is(p, "cr") && !is(p, "newline")) || p->nodes >= MAX_NODES) {
            p->s = at;
            break;
        }
        if (p->s < p->end && *p->s == '*') p->s++;
        p->s += height(p->s, p->end);
        r = node(p, N_ROW);
        rows++;
        column = -1;
        for (;;) { /* lines between rows */
            at = p->s;
            if (next(p, &cp) == T_COMMAND && (is(p, "hline") || is(p, "midrule") || is(p, "toprule") || is(p, "bottomrule"))) r->rule = 1;
            else break;
        }
        p->s = at;
    }
    p->tables--;
    /* a \\ at the end does not start another */
    TexNode *q = t->first;
    if (q != t->last && t->last->first == t->last->last && t->last->first->bare) {
        while (q->next != t->last) q = q->next;
        t->bare = t->last->rule; /* a line below */
        q->next = NULL;
        t->last = q;
    }
}

static TexNode *only_cell(TexNode *t) { return t->first == t->last && t->first->first == t->first->last && !t->bare && !t->first->rule ? t->first->first : t; }

/* {cc|c}, also {*{3}{c}|c}: from the column n. Returns the next one. */
static int columns(TexNode *t, const char *spec, const char *end, int n) {
    for (; spec < end && n < (int)sizeof(t->align) - 1; spec++) {
        const char *a = memchr(spec, '{', (size_t)(end - spec)), *b = a ? memchr(a, '}', (size_t)(end - a)) : NULL;
        if (*spec == '|') {
            t->bars |= 1u << n;
        } else if (*spec == 'l' || *spec == 'c' || *spec == 'r') {
            t->align[n++] = *spec;
        } else if (*spec == '*' && b && b + 1 < end && b[1] == '{') {
            const char *from = b + 2, *z = memchr(from, '}', (size_t)(end - from));
            int times = (int)k_strtod(a + 1, &a);
            if (!z) break;
            for (; times > 0 && n < (int)sizeof(t->align) - 1 && z > from; times--) n = columns(t, from, z, n);
            spec = z;
        } else if (strchr("@pmb><!", *spec)) {
            if (strchr("pmb", *spec)) t->align[n++] = 'l';
            if (b) spec = b;
        }
    }
    return n;
}

static TexNode *environment(Parser *p) {
    char name[40], full[40];
    k_strlcpy(name, raw(p), sizeof(name));
    memcpy(full, name, sizeof(full));
    size_t n = strlen(name);
    int star = n && name[n - 1] == '*';
    if (star) name[--n] = 0;
    TexNode *t = node(p, N_TABLE);
    u32 open = 0, close = 0, cp;
    int style = -1, pairs = 0, single = 0;
    strcpy(t->align, "c");
    if (!strcmp(name, "array") || !strcmp(name, "tabular")) {
        skip_option(p);
        const char *spec = raw(p);
        t->align[0] = 0;
        if (!columns(t, spec, spec + strlen(spec), 0)) strcpy(t->align, "c");
    } else if (!strcmp(name, "cases") || !strcmp(name, "dcases")) {
        open = '{';
        strcpy(t->align, "l");
        style = name[0] == 'd' ? ST_DISPLAY : ST_TEXT;
    } else if (!strcmp(name, "rcases") || !strcmp(name, "drcases")) {
        close = '}';
        strcpy(t->align, "l");
        if (name[0] == 'd') style = ST_DISPLAY;
    } else if (!strcmp(name, "eqnarray")) {
        strcpy(t->align, "rcl");
        style = ST_DISPLAY;
    } else if (strstr(name, "align") || !strcmp(name, "split")) {
        if (strstr(name, "alignat") || strstr(name, "alignedat")) raw(p);
        else if (!strcmp(name, "aligned")) skip_option(p);
        strcpy(t->align, "rl");
        style = ST_DISPLAY;
        pairs = single = 1;
    } else if (strstr(name, "gather") || !strcmp(name, "equation") || !strcmp(name, "multline") || !strcmp(name, "multlined") || !strcmp(name, "displaymath") || !strcmp(name, "math")) {
        if (!strcmp(name, "gathered") || !strcmp(name, "multlined")) skip_option(p);
        style = ST_DISPLAY;
        single = 1;
    } else if (n > 6 && !strcmp(name + n - 6, "matrix") && n == 7) {
        open = name[0] == 'p' ? '(' : name[0] == 'b' ? '[' : name[0] == 'B' ? '{' : name[0] == 'v' ? '|' : name[0] == 'V' ? 0x2016 : 0;
        close = open == '(' ? ')' : open == '[' ? ']' : open == '{' ? '}' : open;
    } else if (!strcmp(name, "smallmatrix")) {
        style = ST_SCRIPT;
        t->tight = 1;
    } else if (strcmp(name, "matrix")) {
        doubt(p, 1, full);
    }
    if (star && strstr(name, "matrix")) { /* pmatrix*[r] */
        blanks(p);
        if (p->s + 2 < p->end && p->s[0] == '[' && p->s[2] == ']') t->align[0] = p->s[1], p->s += 3;
    }
    t->paired = (u8)pairs;
    const char *at = p->s;
    if (next(p, &cp) == T_COMMAND && (is(p, "hline") || is(p, "toprule"))) pairs = 2;
    else p->s = at;
    cells(p, t, 0, style);
    if (pairs == 2) t->first->rule = 1;
    at = p->s;
    if (next(p, &cp) != T_COMMAND || !is(p, "end")) p->s = at, doubt(p, 1, "\\begin");
    else if (strcmp(raw(p), full)) doubt(p, 1, "\\end");
    if (single) t = only_cell(t);
    t->cls = open || close ? C_INNER : C_ORD;
    return open || close ? fenced(p, open, close, t) : t;
}

/* ---- commands ---- */

static TexNode *accent(Parser *p, u32 cp, int wide, int under) {
    TexNode *n = node(p, N_ACCENT);
    n->cp = cp;
    n->wide = (u8)wide, n->under = (u8)under;
    n->a = argument(p);
    return n;
}

static TexNode *scripts(Parser *p, TexNode *base, TexNode *below, TexNode *above, int limits) {
    TexNode *n = node(p, N_SCRIPTS);
    n->a = base, n->b = below, n->c = above;
    n->cls = (u8)class_of(base);
    n->limits = (u8)limits;
    return n;
}

static TexNode *wrap(Parser *p, TexKind kind) {
    TexNode *n = node(p, kind);
    n->a = argument(p);
    return n;
}

static const char *const upright[] = {"sin", "cos", "tan", "cot", "sec", "csc", "arcsin", "arccos", "arctan", "sinh", "cosh", "tanh", "coth", "ln", "log", "lg", "exp",
                                      "arg", "deg", "dim", "hom", "ker", "sen", "tg", "tr", "rank", "sgn", "erf", "diag", "span", "grad", "rot", "curl"};
static const char *const upright_limits[] = {"lim", "max", "min", "sup", "inf", "det", "gcd", "Pr", "limsup", "liminf", "argmax", "argmin", "mcd", "mcm"};

static const struct { const char *name; signed char variant; } alphabets[] = {
    {"mathrm", 0}, {"mathnormal", -1}, {"mathbf", 1}, {"mathit", 2}, {"mathcal", 5}, {"mathscr", 5}, {"mathfrak", 7}, {"mathbb", 4}, {"mathbbm", 4}, {"mathds", 4}, {"mathsf", 9}, {"mathtt", 13},
    {"boldsymbol", BOLD_SYMBOL}, {"bm", BOLD_SYMBOL}, {"pmb", BOLD_SYMBOL}, {"rm", 0}, {"bf", 1}, {"it", 2}, {"cal", 5}};
static const struct { const char *name; u16 cp; u8 wide, under; } accents[] = {
    {"hat", 0x302}, {"widehat", 0x302, 1}, {"tilde", 0x303}, {"widetilde", 0x303, 1}, {"bar", 0x304}, {"vec", 0x20D7}, {"dot", 0x307}, {"ddot", 0x308}, {"dddot", 0x20DB}, {"check", 0x30C},
    {"breve", 0x306}, {"acute", 0x301}, {"grave", 0x300}, {"mathring", 0x30A}, {"overline", '_', 1}, {"underline", '_', 1, 1}, {"overrightarrow", 0x2192, 1}, {"overleftarrow", 0x2190, 1},
    {"overleftrightarrow", 0x2194, 1}, {"underrightarrow", 0x2192, 1, 1}, {"underleftarrow", 0x2190, 1, 1}, {"overbrace", 0x23DE, 1}, {"underbrace", 0x23DF, 1, 1}, {"overbracket", 0x23B4, 1}, {"underbracket", 0x23B5, 1, 1}};
static const struct { const char *name; float em; } spaces[] = {
    {",", 3 / 18.0f}, {"thinspace", 3 / 18.0f}, {":", 4 / 18.0f}, {">", 4 / 18.0f}, {"medspace", 4 / 18.0f}, {";", 5 / 18.0f}, {"thickspace", 5 / 18.0f}, {"!", -3 / 18.0f}, {"negthinspace", -3 / 18.0f},
    {" ", 0.25f}, {"\n", 0.25f}, {"space", 0.25f}, {"quad", 1}, {"qquad", 2}, {"enspace", 0.5f}, {"/", 0}};
static const struct { const char *name; u16 cp; } arrows[] = {
    {"xrightarrow", 0x2192}, {"xleftarrow", 0x2190}, {"xleftrightarrow", 0x2194}, {"xRightarrow", 0x21D2}, {"xLeftarrow", 0x21D0}, {"xLeftrightarrow", 0x21D4}, {"xmapsto", 0x21A6}, {"xrightleftharpoons", 0x21CC}, {"xlongequal", '='}};
static const char *const classes[] = {"mathord", "mathop", "mathbin", "mathrel", "mathopen", "mathclose", "mathpunct", "mathinner"};
static const char *const styles[] = {"displaystyle", "textstyle", "scriptstyle", "scriptscriptstyle"};

static int among(const char *const *v, int n, const char *name) {
    for (int i = 0; i < n; i++)
        if (!strcmp(v[i], name)) return i;
    return -1;
}

static TexNode *not(Parser *p) {
    static const struct { u16 from, to; } pairs[] = {{'=', 0x2260}, {0x2208, 0x2209}, {0x2261, 0x2262}, {0x2282, 0x2284}, {0x2286, 0x2288}, {'<', 0x226E}, {'>', 0x226F}, {0x2264, 0x2270},
                                                     {0x2265, 0x2271}, {0x2203, 0x2204}, {0x2223, 0x2224}, {0x2225, 0x2226}, {0x223C, 0x2241}, {0x2248, 0x2249}, {0x2245, 0x2247}};
    TexNode *a = argument(p), *in = a->first;
    for (int i = 0; in && in == a->last && in->kind == N_GLYPH && i < K_COUNT(pairs); i++)
        if (pairs[i].from == in->cp) {
            in->cp = in->cp2 = pairs[i].to;
            return in;
        }
    TexNode *n = node(p, N_STRUCK);
    n->cls = (u8)class_of(a);
    n->a = a;
    return n;
}

static TexNode *command(Parser *p, int until) {
    char name[40];
    int i;
    memcpy(name, p->name, sizeof(name));
    if (is(p, "frac") || is(p, "dfrac") || is(p, "tfrac") || is(p, "cfrac") || is(p, "binom") || is(p, "dbinom") || is(p, "tbinom")) {
        TexNode *a = argument(p), *b = argument(p);
        return fraction(p, a, b, strstr(name, "binom") != NULL, name[0] == 'd' || name[0] == 'c' ? ST_DISPLAY : name[0] == 't' ? ST_TEXT : -1);
    }
    if (is(p, "sqrt")) {
        TexNode *n = node(p, N_ROOT);
        n->b = option(p);
        n->a = argument(p);
        return n;
    }
    if (is(p, "left")) return fence(p);
    if (is(p, "begin")) return environment(p);
    const TexSymbol *y = k_tex_symbol(name);
    if (y && y->name[0] == '|') return glyph(p, y->cp, C_ORD, 0);
    if (y) return glyph(p, y->cp, (TexClass)y->cls, y->large);
    for (i = 0; i < K_COUNT(spaces); i++)
        if (is(p, spaces[i].name)) return space(p, spaces[i].em);
    for (i = 0; i < K_COUNT(alphabets); i++)
        if (is(p, alphabets[i].name)) {
            if (strlen(name) > 3 || is(p, "bm") || is(p, "pmb")) return in_alphabet(p, alphabets[i].variant);
            p->variant = alphabets[i].variant; /* {\bf ..}: up to the end of the group */
            return NULL;
        }
    for (i = 0; i < K_COUNT(accents); i++)
        if (is(p, accents[i].name)) {
            TexNode *n = accent(p, accents[i].cp, accents[i].wide, accents[i].under);
            if (n->cp >= 0x23B4 && n->cp <= 0x23DF) n->limits = 2;
            return n;
        }
    for (i = 0; i < K_COUNT(arrows); i++)
        if (is(p, arrows[i].name)) {
            TexNode *n = node(p, N_ARROW);
            n->cls = C_REL;
            n->cp = arrows[i].cp;
            n->b = option(p);
            n->c = argument(p);
            return n;
        }
    if (among(upright, K_COUNT(upright), name) >= 0) return words(p, k_arena_strdup(p->arena, name), C_OP, 0);
    if (among(upright_limits, K_COUNT(upright_limits), name) >= 0) {
        TexNode *n = words(p, !strcmp(name, "limsup") ? "lim sup" : !strcmp(name, "liminf") ? "lim inf" : !strcmp(name, "argmax") ? "arg max" : !strcmp(name, "argmin") ? "arg min" : k_arena_strdup(p->arena, name), C_OP, 0);
        n->limits = 1;
        return n;
    }
    if (is(p, "bra") || is(p, "ket") || is(p, "abs") || is(p, "norm")) { /* what everybody writes, though it is of other packages */
        TexNode *in = argument(p);
        return fenced(p, name[0] == 'b' ? 0x27E8 : name[0] == 'n' ? 0x2016 : '|', name[0] == 'k' ? 0x27E9 : name[0] == 'n' ? 0x2016 : '|', in);
    }
    if (is(p, "operatorname")) {
        int star = p->s < p->end && *p->s == '*';
        p->s += star;
        TexNode *n = text(p, C_OP, 0);
        n->limits = (u8)star;
        return n;
    }
    if (is(p, "text") || is(p, "textrm") || is(p, "textnormal") || is(p, "mbox") || is(p, "hbox") || is(p, "textsf") || is(p, "texttt")) return text(p, C_ORD, 0);
    if (is(p, "textbf")) return text(p, C_ORD, 1);
    if (is(p, "textit") || is(p, "emph")) return text(p, C_ORD, 2);
    if ((i = among(classes, K_COUNT(classes), name)) >= 0) {
        TexNode *n = argument(p);
        n->cls = (u8)i;
        n->limits = i == C_OP;
        return n;
    }
    if ((i = among(styles, K_COUNT(styles), name)) >= 0) {
        TexNode *n = node(p, N_STYLE); /* all that is left of the group */
        n->style = (signed char)i;
        n->a = row(p, until);
        return n;
    }
    if (!strncmp(name, "big", 3) || !strncmp(name, "Big", 3)) {
        const char *e = name + 3;
        int g = *e == 'g';
        e += g;
        if (!*e || (!e[1] && strchr("lrm", *e))) {
            TexNode *n = node(p, N_DELIM);
            n->size = name[0] == 'b' ? (g ? 2.4f : 1.2f) : (g ? 3.0f : 1.8f);
            n->cls = *e == 'l' ? C_OPEN : *e == 'r' ? C_CLOSE : *e == 'm' ? C_REL : C_ORD;
            n->cp = delimiter(p);
            return n;
        }
    }
    if (is(p, "overset") || is(p, "stackrel") || is(p, "underset")) {
        TexNode *a = argument(p), *b = argument(p);
        return scripts(p, b, name[0] == 'u' ? a : NULL, name[0] == 'u' ? NULL : a, 2);
    }
    if (is(p, "substack")) {
        TexNode *t = node(p, N_TABLE);
        strcpy(t->align, "c");
        t->tight = 1;
        blanks(p);
        if (p->s < p->end && *p->s == '{') {
            p->s++;
            cells(p, t, UNTIL_BRACE, -1);
            if (p->s < p->end && *p->s == '}') p->s++;
            else doubt(p, 1, "{");
        } else {
            doubt(p, 1, "\\substack");
        }
        return t->first ? t : NULL;
    }
    if (is(p, "boxed") || is(p, "fbox")) return wrap(p, N_BOXED);
    if (is(p, "cancel") || is(p, "bcancel") || is(p, "xcancel")) return wrap(p, N_STRUCK);
    if (is(p, "phantom") || is(p, "hphantom") || is(p, "vphantom")) {
        TexNode *n = wrap(p, N_PHANTOM);
        n->size = name[0] == 'h' ? 1 : name[0] == 'v' ? 2 : 0;
        return n;
    }
    if (is(p, "not")) return not(p);
    if (is(p, "bmod")) return words(p, "mod", C_BIN, 0);
    if (is(p, "pmod") || is(p, "mod")) {
        TexNode *r = node(p, N_ROW), *in = argument(p);
        add(r, space(p, 0.6f));
        if (name[0] == 'p') add(r, glyph(p, '(', C_OPEN, 0));
        add(r, words(p, "mod", C_ORD, 0));
        add(r, space(p, 0.3f));
        add(r, in);
        if (name[0] == 'p') add(r, glyph(p, ')', C_CLOSE, 0));
        return r;
    }
    if (is(p, "tag")) {
        TexNode *r = node(p, N_ROW);
        add(r, space(p, 1.5f));
        add(r, words(p, "(", C_ORD, 0));
        add(r, text(p, C_ORD, 0));
        add(r, words(p, ")", C_ORD, 0));
        return r;
    }
    if (is(p, "hspace") || is(p, "mspace")) {
        if (p->s < p->end && *p->s == '*') p->s++;
        return space(p, length(raw(p)));
    }
    if (is(p, "textcolor") || is(p, "colorbox")) { /* the colours are those of the theme */
        skip_option(p);
        raw(p);
        return argument(p);
    }
    if (is(p, "color") || is(p, "label") || is(p, "vspace")) {
        skip_option(p);
        raw(p);
        return NULL;
    }
    if (is(p, "smash") || is(p, "mathstrut") || is(p, "ensuremath")) return is(p, "mathstrut") ? NULL : argument(p);
    if (is(p, "end") || is(p, "right") || is(p, "middle") || is(p, "\\") || is(p, "cr") || is(p, "newline") || !name[0]) { /* out of place: two lines would become one */
        doubt_command(p, 1);
        return NULL;
    }
    if (is(p, "nonumber") || is(p, "notag") || is(p, "limits") || is(p, "nolimits") || is(p, "hline") ||
        is(p, "allowbreak") || is(p, "nobreak") || is(p, "displaylimits") || is(p, "(") || is(p, ")") || is(p, "[") || is(p, "]") || is(p, "-") || is(p, "noindent") || is(p, "centering"))
        return NULL; /* nothing to show */
    /* not known: as it was written, with what it is given */
    doubt_command(p, 0);
    const char *z = p->s;
    for (;;) {
        const char *e = z;
        while (e < p->end && blank(*e)) e++;
        if (e >= p->end || (*e != '{' && (*e != '[' || e > z))) break;
        char open = *e, close = open == '{' ? '}' : ']';
        int deep = 0;
        for (; e < p->end; e++) {
            if (*e == '\\' && e + 1 < p->end) e++;
            else if (*e == open) deep++;
            else if (*e == close && !--deep) break;
        }
        if (e >= p->end) break; /* it is never closed: whoever reads it next says so */
        z = e + 1;
    }
    KBuf b = {0};
    k_buf_byte(&b, '\\');
    k_buf_str(&b, name);
    k_buf_append(&b, p->s, (size_t)(z - p->s));
    TexNode *n = words(p, k_arena_strndup(p->arena, (char *)b.data, b.len), C_ORD, 0);
    k_buf_free(&b);
    p->s = z;
    return n;
}

static TexNode *atom(Parser *p, int kind, u32 cp, int until) {
    TexNode *n = NULL;
    int large;
    if (p->depth >= MAX_DEPTH || p->nodes >= MAX_NODES) {
        doubt(p, 1, NULL);
        return NULL;
    }
    p->depth++;
    if (kind == T_COMMAND) {
        n = command(p, until);
    } else if (cp == '{') {
        int was = p->variant;
        n = row(p, UNTIL_BRACE);
        p->variant = was;
        if (p->s < p->end && *p->s == '}') p->s++;
        else doubt(p, 1, "{");
    } else if (cp == '~') {
        n = space(p, 0.25f);
    } else if (cp != '}' && cp != '$' && cp != '&' && cp != '^' && cp != '_' && cp >= 32) {
        const char *before = p->s - 2, *after = p->s; /* 3,14 */
        TexClass cls = k_tex_class(cp, &large);
        if (cp == ',' && after < p->end && *after >= '0' && *after <= '9' && *before >= '0' && *before <= '9') cls = C_ORD;
        n = glyph(p, cp, cls, large);
    } else {
        doubt_char(p, cp);
    }
    p->depth--;
    return n;
}

/* The scripts after a nucleus, in any order. */
static TexNode *with_scripts(Parser *p, TexNode *n) {
    TexNode *below = NULL, *above = NULL;
    int limits = n ? n->limits : 0;
    for (;;) {
        const char *at = p->s;
        u32 cp;
        int kind = next(p, &cp);
        if (kind == T_CHAR && (cp == '^' || cp == '_')) {
            TexNode *a = argument(p), **to = cp == '^' ? &above : &below;
            const TexNode *q = *to ? (*to)->first : NULL;
            while (q && q->kind == N_GLYPH && q->cp == 0x2032) q = q->next; /* f'^2 is right */
            if (q || (*to && cp == '_')) doubt_char(p, cp); /* x^a^b: which one? */
            if (*to) add(*to, a);
            else *to = a;
        } else if (kind == T_CHAR && (cp == '\'' || cp == 0x2019)) {
            if (!above) above = node(p, N_ROW);
            else if (above->last && (above->last->kind != N_GLYPH || above->last->cp != 0x2032)) doubt_char(p, '\'');
            add(above, glyph(p, 0x2032, C_ORD, 0));
        } else if (kind == T_COMMAND && (is(p, "limits") || is(p, "nolimits"))) {
            limits = p->name[0] == 'l' ? 2 : 0;
        } else {
            p->s = at;
            break;
        }
        if (p->nodes >= MAX_NODES) break;
    }
    if (!below && !above) {
        if (n) n->limits = (u8)limits;
        return n;
    }
    return scripts(p, n ? n : node(p, N_ROW), below, above, limits);
}

static TexNode *row(Parser *p, int until) {
    TexNode *r = node(p, N_ROW);
    int variant = p->variant;
    if (p->depth >= MAX_DEPTH) { /* the rest is not read */
        doubt(p, 1, NULL);
        p->s = p->end;
        return r;
    }
    p->depth++;
    while (p->nodes < MAX_NODES) {
        const char *at = p->s;
        u32 cp;
        int kind = next(p, &cp);
        if (kind == T_END) break;
        if ((kind == T_CHAR && ((cp == '}' && until & UNTIL_BRACE) || (cp == ']' && until & UNTIL_BRACKET) || (cp == '&' && until & UNTIL_CELL))) ||
            (kind == T_COMMAND && ((p->fences && (is(p, "right") || is(p, "middle"))) || (p->tables > 0 && is(p, "end")) ||
                                   (until & UNTIL_CELL && (is(p, "\\") || is(p, "cr") || is(p, "newline")))))) {
            p->s = at;
            break;
        }
        if (kind == T_COMMAND && (is(p, "over") || is(p, "choose") || is(p, "atop"))) { /* all that came before, over all that comes */
            TexNode *a = node(p, N_ROW);
            if (p->half == p->depth) doubt_command(p, 1); /* a \over b \over c */
            int was = p->half;
            p->half = p->depth + 1;
            int bare = !is(p, "over"), round = is(p, "choose");
            a->first = r->first, a->last = r->last;
            r->first = r->last = NULL;
            TexNode *n = fraction(p, a, row(p, until), bare, -1);
            p->half = was;
            add(r, bare && !round ? n->first : n);
            continue;
        }
        if (kind == T_CHAR && (cp == '^' || cp == '_' || cp == '\'')) p->s = at; /* scripts of nothing */
        TexNode *n = kind == T_CHAR && (cp == '^' || cp == '_' || cp == '\'') ? NULL : atom(p, kind, cp, until);
        add(r, with_scripts(p, n));
    }
    p->variant = variant;
    p->depth--;
    return r;
}

/* A command that starts with f, t, b or r. */
static int known(const char *name) {
    static const char *const more[] = {"frac", "fbox", "text", "textrm", "textbf", "textit", "textsf", "texttt", "textnormal", "textcolor", "tfrac", "tbinom", "tag", "begin", "binom", "boxed", "bmod", "bcancel",
                                       "big", "bigl", "bigr", "bigm", "bigg", "biggl", "biggr", "right", "ref"};
    if (k_tex_symbol(name) || among(more, K_COUNT(more), name) >= 0 || among(upright, K_COUNT(upright), name) >= 0 || among(styles, K_COUNT(styles), name) >= 0) return 1;
    for (int i = 0; i < K_COUNT(accents); i++)
        if (!strcmp(accents[i].name, name)) return 1;
    for (int i = 0; i < K_COUNT(alphabets); i++)
        if (!strcmp(alphabets[i].name, name)) return 1;
    return !strcmp(name, "thinspace") || !strcmp(name, "thickspace");
}

/* \f, \t, \b and \r that somebody took for those of JSON: \frac, \text, \beta, \right.
 * A tab may also be just that, before a letter: only what makes a command counts. */
static char taken(const char *s, const char *end, int first) {
    char was = *s == '\f' ? 'f' : *s == '\b' ? 'b' : *s == '\t' ? 't' : *s == '\r' ? 'r' : 0, name[24];
    int n = 1;
    if (!was) return 0;
    name[0] = was;
    for (s++; s < end && letter(*s) && n < 23; s++) name[n++] = *s;
    name[n] = 0;
    return n > (first && was == 't' ? 3 : 1) && known(name) ? was : 0; /* at the start of a line it is more likely a tab */
}

TexNode *k_tex_read(KArena *a, const char *s, size_t n, TexDoubt *found) {
    KBuf b = {0};
    memset(found, 0, sizeof(*found));
    k_buf_byte(&b, ' '); /* so that there is always something before */
    for (size_t i = 0; i < n; i++) {
        char c = s[i], was = taken(s + i, s + n, i && s[i - 1] == '\n');
        if (was) k_buf_byte(&b, '\\'), c = was;
        k_buf_byte(&b, (u8)c);
    }
    k_buf_byte(&b, 0);
    Parser p = {a, (char *)b.data, (char *)b.data + b.len - 1, 0, 0, 0, found, -1, 0, -1, ""};
    TexNode *t = node(&p, N_TABLE);
    strcpy(t->align, "c");
    /* rows without anything around them are taken as well */
    for (const char *q = p.s; q < p.end; q++) {
        if (*q == '\\') {
            if (q + 6 <= p.end && !strncmp(q, "\\begin", 6)) break;
            q++;
        } else if (*q == '&') {
            strcpy(t->align, "rl");
            t->paired = 1;
            break;
        }
    }
    cells(&p, t, 0, -1);
    blanks(&p);
    if (p.s < p.end || p.nodes >= MAX_NODES) doubt(&p, 1, NULL); /* something was not read */
    k_buf_free(&b);
    return only_cell(t);
}
