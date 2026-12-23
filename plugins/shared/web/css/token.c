/* CSS Syntax Level 3 tokenizer. White space becomes a flag on the next token. */
#include "web/css/css.h"

static const char *const units[] = {"", "px", "pt", "pc", "in", "cm", "mm", "q", "em", "rem", "ex", "ch", "ic", "lh", "rlh", "vw",
                                    "vh", "vmin", "vmax", "deg", "rad", "grad", "turn", "dpi", "dpcm", "dppx", "fr", "s", "ms",
                                    "cqw", "cqh", "cqmin", "cqmax"};

static u8 unit_id(const char *s) {
    static const struct { const char *name; u8 u; } more[] = {
        {"x", U_DPPX}, {"vi", U_VW}, {"vb", U_VH}, {"svw", U_VW}, {"lvw", U_VW}, {"dvw", U_VW}, {"svh", U_VH}, {"lvh", U_VH},
        {"dvh", U_VH}, {"cqi", U_CQW}, {"cqb", U_CQH}, {"svmin", U_VMIN}, {"svmax", U_VMAX}, {"lvmin", U_VMIN},
        {"lvmax", U_VMAX}, {"dvmin", U_VMIN}, {"dvmax", U_VMAX}, {"rex", U_REX}, {"rch", U_REX}, {"ric", U_REM}, {"cap", U_CAP}};
    for (int i = 1; i < K_COUNT(units); i++)
        if (!k_stricmp(units[i], s)) return (u8)i;
    for (int i = 0; i < K_COUNT(more); i++)
        if (!k_stricmp(more[i].name, s)) return more[i].u;
    return U_UNKNOWN;
}

static int is_space(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static int is_digit(int c) { return c >= '0' && c <= '9'; }
static int is_hex(int c) { return is_digit(c) || ((c | 32) >= 'a' && (c | 32) <= 'f'); }
static int is_start(int c) { return ((c | 32) >= 'a' && (c | 32) <= 'z') || c == '_' || (c & 0x80); }
static int is_name(int c) { return is_start(c) || is_digit(c) || c == '-'; }

typedef struct Lexer {
    const char *p, *end;
    KBuf buf;
    KArena *a;
} Lexer;

static int at(const Lexer *l, int i) { return l->end - l->p > i ? (u8)l->p[i] : 0; }

static int starts_ident(const Lexer *l, int i) {
    int c = at(l, i);
    if (c == '-') return is_start(at(l, i + 1)) || at(l, i + 1) == '-' || (at(l, i + 1) == '\\' && at(l, i + 2) != '\n');
    return is_start(c) || (c == '\\' && at(l, i + 1) != '\n' && at(l, i + 1));
}

static int starts_number(const Lexer *l) {
    int i = at(l, 0) == '+' || at(l, 0) == '-';
    return is_digit(at(l, i)) || (at(l, i) == '.' && is_digit(at(l, i + 1)));
}

/* After a backslash. */
static void escape(Lexer *l) {
    u32 cp = 0;
    int n = 0;
    for (; n < 6 && is_hex(at(l, 0)); n++, l->p++) cp = cp * 16 + (u32)(is_digit(*l->p) ? *l->p - '0' : (*l->p | 32) - 'a' + 10);
    if (n) {
        if (at(l, 0) == '\r' && at(l, 1) == '\n') l->p++;
        if (is_space(at(l, 0))) l->p++;
        k_buf_utf8(&l->buf, cp ? cp : 0xFFFD);
    } else if (l->p < l->end) {
        k_buf_byte(&l->buf, (u8)*l->p++);
    }
}

static const char *finish(Lexer *l) { return k_arena_strndup(l->a, (const char *)k_buf_cstr(&l->buf), l->buf.len); }

static const char *name(Lexer *l) {
    l->buf.len = 0;
    while (l->p < l->end) {
        if (is_name((u8)*l->p)) k_buf_byte(&l->buf, (u8)*l->p++);
        else if (*l->p == '\\' && at(l, 1) && at(l, 1) != '\n') l->p++, escape(l);
        else break;
    }
    return finish(l);
}

static const char *string(Lexer *l) {
    char q = *l->p++;
    l->buf.len = 0;
    while (l->p < l->end && *l->p != q) {
        if (*l->p == '\n') break; /* unterminated: ends at the line, as the spec says */
        if (*l->p != '\\') {
            k_buf_byte(&l->buf, (u8)*l->p++);
            continue;
        }
        l->p++;
        if (at(l, 0) == '\r') l->p++;
        if (at(l, 0) == '\n') l->p++;
        else escape(l);
    }
    if (l->p < l->end && *l->p == q) l->p++;
    return finish(l);
}

static const char *address(KArena *a, const char *base, const char *ref) {
    if (!base || ref[0] == '#' || !ref[0]) return ref;
    char *u = web_url_resolve(base, ref);
    const char *r = k_arena_strdup(a, u);
    k_free(u);
    return r;
}

static int url_token(Lexer *l, CssTok *t, const char *base) {
    while (is_space(at(l, 0))) l->p++;
    const char *s;
    if (at(l, 0) == '"' || at(l, 0) == '\'') {
        s = string(l);
    } else {
        l->buf.len = 0;
        while (l->p < l->end && *l->p != ')' && !is_space((u8)*l->p)) {
            if (*l->p == '\\') l->p++, escape(l);
            else k_buf_byte(&l->buf, (u8)*l->p++);
        }
        s = finish(l);
    }
    while (l->p < l->end && *l->p != ')') l->p++;
    if (l->p < l->end) l->p++;
    t->type = T_URL;
    t->s = address(l->a, base, s);
    return 1;
}

CssTok *css_tokenize(KArena *a, const char *text, size_t n, const char *base, int *count) {
    Lexer l = {text, text + n, {NULL, 0, 0}, a};
    CssTok *v = NULL;
    int nv = 0, cap = 0, ws = 0;
    while (l.p < l.end) {
        int c = (u8)*l.p;
        if (is_space(c)) {
            l.p++;
            ws = 1;
            continue;
        }
        if (c == '/' && at(&l, 1) == '*') {
            l.p += 2;
            while (l.p < l.end && !(*l.p == '*' && at(&l, 1) == '/')) l.p++;
            l.p = l.end - l.p >= 2 ? l.p + 2 : l.end;
            continue;
        }
        if (c == '<' && l.end - l.p >= 4 && !memcmp(l.p, "<!--", 4)) {
            l.p += 4;
            continue;
        }
        if (c == '-' && l.end - l.p >= 3 && !memcmp(l.p, "-->", 3)) {
            l.p += 3;
            continue;
        }
        CssTok t = {T_DELIM, (u8)ws, 0, (char)c, 0, ""};
        ws = 0;
        int value = nv && (v[nv - 1].type == T_COLON || v[nv - 1].type == T_COMMA);
        if ((c | 32) == 'u' && value && at(&l, 1) == '+' && (is_hex(at(&l, 2)) || at(&l, 2) == '?')) {
            /* unicode-range: kept whole, digits such as 4E00 are not numbers */
            const char *s = l.p;
            while (l.p < l.end && (is_hex((u8)*l.p) || strchr("uU+-?", *l.p))) l.p++;
            t.type = T_IDENT;
            t.s = k_arena_strndup(a, s, (size_t)(l.p - s));
        } else if (c == '"' || c == '\'') {
            t.type = T_STRING;
            t.s = string(&l);
        } else if (starts_number(&l)) {
            char num[48];
            int k = 0;
            const char *q = l.p, *e;
            while (q < l.end && k < 47 && (is_digit(*q) || *q == '.' || *q == '+' || *q == '-' || (*q | 32) == 'e')) {
                /* "1em" is a unit, "1e3" an exponent; "1-2" ends at the sign */
                if ((*q | 32) == 'e' && !(q + 1 < l.end && (is_digit(q[1]) || ((q[1] == '-' || q[1] == '+') && q + 2 < l.end && is_digit(q[2]))))) break;
                if ((*q == '+' || *q == '-') && q > l.p && (q[-1] | 32) != 'e') break;
                num[k++] = *q++;
            }
            num[k] = 0;
            t.num = (float)k_strtod(num, &e);
            l.p += e - num ? e - num : 1;
            t.type = T_NUMBER;
            if (at(&l, 0) == '%') {
                l.p++;
                t.type = T_PERCENT;
            } else if (starts_ident(&l, 0)) {
                t.type = T_DIM;
                t.s = name(&l);
                t.unit = unit_id(t.s);
            }
        } else if (starts_ident(&l, 0)) {
            t.s = name(&l);
            t.type = T_IDENT;
            if (at(&l, 0) == '(') {
                l.p++;
                t.type = T_FUNC;
                if (!k_stricmp(t.s, "url")) url_token(&l, &t, base);
            }
        } else if (c == '#' && (is_name(at(&l, 1)) || at(&l, 1) == '\\')) {
            l.p++;
            t.type = T_HASH;
            t.s = name(&l);
        } else if (c == '@' && starts_ident(&l, 1)) {
            l.p++;
            t.type = T_AT;
            t.s = name(&l);
        } else {
            static const char punct[] = ":;,[](){}";
            const char *f = strchr(punct, c);
            if (f && c) t.type = (u8)(T_COLON + (f - punct));
            l.p++;
        }
        K_PUSH(v, nv, cap, t);
    }
    k_buf_free(&l.buf);
    CssTok *out = k_arena_alloc(a, (size_t)(nv + 1) * sizeof(*out));
    if (nv) memcpy(out, v, (size_t)nv * sizeof(*out));
    out[nv].s = "";
    k_free(v);
    *count = nv;
    return out;
}

int css_is(const CssTok *t, const char *ident) { return t->type == T_IDENT && !k_stricmp(t->s, ident); }
int css_func(const CssTok *t, const char *f) { return t->type == T_FUNC && !k_stricmp(t->s, f); }

int css_skip(const CssTok *t, int n, int i) {
    int depth = 0;
    for (; i < n; i++) {
        switch (t[i].type) {
        case T_FUNC: case T_LPAREN: case T_LBRACK: case T_LBRACE: depth++; break;
        case T_RPAREN: case T_RBRACK: case T_RBRACE: depth--; break;
        }
        if (depth <= 0) return i + 1;
    }
    return n;
}

int css_comma(const CssTok *t, int n, int i) {
    while (i < n && t[i].type != T_COMMA) i = css_skip(t, n, i);
    return i;
}
