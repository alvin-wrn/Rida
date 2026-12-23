/* Lexer and parser for PDF objects (ISO 32000-1, 7.2 and 7.3). */
#include "obj.h"

#define MAX_DEPTH 48
#define SORT_FROM 16 /* dictionaries this big are sorted for lookup */

const Obj obj_null = {O_NULL, 0, {0}};

/* 1 = white space, 2 = delimiter */
static const u8 kinds[256] = {
    [0] = 1, ['\t'] = 1, ['\n'] = 1, ['\f'] = 1, ['\r'] = 1, [' '] = 1,
    ['('] = 2, [')'] = 2, ['<'] = 2, ['>'] = 2, ['['] = 2, [']'] = 2, ['{'] = 2, ['}'] = 2, ['/'] = 2, ['%'] = 2};

int lex_is_space(int c) { return kinds[c & 255] == 1; }
int lex_is_delim(int c) { return kinds[c & 255] == 2; }

void lex_init(Lexer *l, KArena *a, const void *data, size_t n, int refs) {
    memset(l, 0, sizeof(*l));
    l->start = l->p = data;
    l->end = l->p + n;
    l->arena = a;
    l->refs = refs;
    l->budget = 4000000;
}

void lex_skip_space(Lexer *l) {
    const u8 *p = l->p, *end = l->end;
    for (;;) {
        while (p < end && kinds[*p] == 1) p++;
        if (p >= end || *p != '%') break;
        while (p < end && *p != '\r' && *p != '\n') p++;
    }
    l->p = p;
}

static int hex(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    c |= 32;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Accepts what broken producers write: "--5", "1.2.3", "5-3", ".", "-". */
static int number(Lexer *l, Obj *o) {
    const u8 *p = l->p, *end = l->end;
    int neg = 0, digits = 0, dot = 0;
    while (p < end && (*p == '+' || *p == '-')) neg |= *p++ == '-';
    double v = 0, scale = 1;
    i64 iv = 0;
    for (; p < end; p++) {
        if (*p >= '0' && *p <= '9') {
            digits++;
            if (dot) {
                if (scale < 1e15) scale *= 10, v = v * 10 + (*p - '0');
            } else {
                v = v * 10 + (*p - '0');
                if (iv < (i64)1 << 58) iv = iv * 10 + (*p - '0');
            }
        } else if (*p == '.') {
            if (dot++) break;
        } else {
            break;
        }
    }
    if (!digits && !dot) return 0;
    while (p < end && !kinds[*p]) { /* garbage glued to a number */
        if (!((*p >= '0' && *p <= '9') || *p == '.' || *p == '-')) {
            if (!digits) return 0;
            break;
        }
        p++;
    }
    if (p == end) l->truncated = 1;
    l->p = p;
    if (dot) {
        o->type = O_REAL;
        o->u.r = (neg ? -v : v) / scale;
    } else {
        o->type = O_INT;
        o->u.i = neg ? -iv : iv;
    }
    return 1;
}

static void name(Lexer *l, Obj *o) {
    const u8 *s = ++l->p, *p = s;
    while (p < l->end && !kinds[*p]) p++;
    if (p == l->end) l->truncated = 1;
    l->p = p;
    char *d = k_arena_alloc(l->arena, (size_t)(p - s) + 1);
    u32 n = 0;
    for (; s < p; s++) {
        if (*s == '#' && p - s > 2 && hex(s[1]) >= 0 && hex(s[2]) >= 0 && (hex(s[1]) | hex(s[2]))) {
            d[n++] = (char)(hex(s[1]) << 4 | hex(s[2]));
            s += 2;
        } else {
            d[n++] = (char)*s;
        }
    }
    o->type = O_NAME;
    o->n = n;
    o->u.s = d;
}

static void finish_string(Lexer *l, Obj *o, u8 *d, size_t n) {
    if (l->filter) n = l->filter(l->filter_ctx, d, n);
    d[n] = 0;
    o->type = O_STRING;
    o->n = (u32)n;
    o->u.s = (const char *)d;
}

static void literal(Lexer *l, Obj *o) {
    const u8 *p = ++l->p, *end = l->end;
    int depth = 1;
    const u8 *q = p;
    for (; q < end; q++) { /* the raw length bounds the decoded one */
        if (*q == '\\') q++;
        else if (*q == '(') depth++;
        else if (*q == ')' && !--depth) break;
    }
    if (q >= end) {
        l->truncated = 1;
        q = end;
    }
    u8 *d = k_arena_alloc(l->arena, (size_t)(q - p) + 1);
    size_t n = 0;
    while (p < q) {
        int c = *p++;
        if (c == '\r') { /* every end of line reads as \n */
            if (p < q && *p == '\n') p++;
            c = '\n';
        } else if (c == '\\' && p < q) {
            c = *p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case '\r':
                if (p < q && *p == '\n') p++;
                continue;
            case '\n': continue;
            default:
                if (c >= '0' && c <= '7') {
                    c -= '0';
                    for (int i = 0; i < 2 && p < q && *p >= '0' && *p <= '7'; i++) c = c * 8 + *p++ - '0';
                }
            }
        }
        d[n++] = (u8)c;
    }
    l->p = q < end ? q + 1 : end;
    finish_string(l, o, d, n);
}

static void hex_string(Lexer *l, Obj *o) {
    const u8 *p = ++l->p, *q = p;
    while (q < l->end && *q != '>') q++;
    if (q == l->end) l->truncated = 1;
    u8 *d = k_arena_alloc(l->arena, (size_t)(q - p) / 2 + 2);
    size_t n = 0;
    int hi = -1;
    for (; p < q; p++) {
        int h = hex(*p);
        if (h < 0) continue;
        if (hi < 0) {
            hi = h;
        } else {
            d[n++] = (u8)(hi << 4 | h);
            hi = -1;
        }
    }
    if (hi >= 0) d[n++] = (u8)(hi << 4);
    l->p = q < l->end ? q + 1 : q;
    finish_string(l, o, d, n);
}

static int by_key(const void *a, const void *b) { return strcmp(((const Entry *)a)->key, ((const Entry *)b)->key); }

/* Merge sort: qsort is not stable, and the last of two equal keys must win. */
static void sort_entries(Entry *v, Entry *tmp, u32 n) {
    if (n < 2) return;
    u32 h = n / 2, i = 0, j = h, k = 0;
    sort_entries(v, tmp, h);
    sort_entries(v + h, tmp, n - h);
    while (i < h && j < n) tmp[k++] = by_key(&v[j], &v[i]) < 0 ? v[j++] : v[i++];
    while (i < h) tmp[k++] = v[i++];
    while (j < n) tmp[k++] = v[j++];
    memcpy(v, tmp, n * sizeof(*v));
}

static void parse(Lexer *l, Obj *o, int depth);

static void array(Lexer *l, Obj *o, int depth) {
    Obj fixed[16], *v = fixed;
    int n = 0, cap = 16;
    l->p++;
    for (;;) {
        Obj e;
        if (l->budget-- <= 0) break;
        parse(l, &e, depth + 1);
        if (e.type == O_EOF) {
            l->truncated = 1;
            break;
        }
        if (e.type == O_KEYWORD) {
            if (e.u.s[0] == ']') break;
            if (e.u.s[0] == '>' || !strcmp(e.u.s, "endobj")) break;
            continue;
        }
        if (n == cap) {
            Obj *w = k_alloc((size_t)cap * 2 * sizeof(Obj));
            memcpy(w, v, (size_t)n * sizeof(Obj));
            if (v != fixed) k_free(v);
            v = w;
            cap *= 2;
        }
        v[n++] = e;
    }
    Obj *a = k_arena_alloc(l->arena, (size_t)n * sizeof(Obj));
    memcpy(a, v, (size_t)n * sizeof(Obj));
    if (v != fixed) k_free(v);
    o->type = O_ARRAY;
    o->n = (u32)n;
    o->u.a = a;
}

static void dict(Lexer *l, Obj *o, int depth) {
    Entry fixed[12], *v = fixed;
    int n = 0, cap = 12;
    l->p += 2;
    for (;;) {
        Obj k;
        Entry e;
        if (l->budget-- <= 0) break;
        parse(l, &k, depth + 1);
        if (k.type == O_EOF) {
            l->truncated = 1;
            break;
        }
        if (k.type == O_KEYWORD) {
            if (k.u.s[0] == '>') break;
            if (!strcmp(k.u.s, "endobj") || !strcmp(k.u.s, "stream")) {
                l->p -= k.n; /* unterminated: let the caller see it */
                break;
            }
            continue;
        }
        if (k.type != O_NAME) continue;
        const u8 *before = l->p;
        parse(l, &e.val, depth + 1);
        if (e.val.type == O_KEYWORD || e.val.type == O_EOF) { /* key without a value */
            l->p = before;
            e.val = obj_null;
        }
        e.key = k.u.s;
        if (n == cap) {
            Entry *w = k_alloc((size_t)cap * 2 * sizeof(Entry));
            memcpy(w, v, (size_t)n * sizeof(Entry));
            if (v != fixed) k_free(v);
            v = w;
            cap *= 2;
        }
        v[n++] = e;
    }
    Entry *d = k_arena_alloc(l->arena, (size_t)n * sizeof(Entry));
    if (n > SORT_FROM) {
        Entry *tmp = k_alloc((size_t)n * sizeof(Entry));
        sort_entries(v, tmp, (u32)n);
        k_free(tmp);
    }
    memcpy(d, v, (size_t)n * sizeof(Entry));
    if (v != fixed) k_free(v);
    o->type = O_DICT;
    o->n = (u32)n;
    o->u.d = d;
}

static void keyword(Lexer *l, Obj *o, size_t n) {
    o->type = O_KEYWORD;
    o->n = (u32)n;
    memcpy(l->word, l->p, n);
    l->word[n] = 0;
    o->u.s = l->word;
    l->p += n;
}

/* After an integer: is this "N G R"? */
static int reference(Lexer *l, Obj *o) {
    const u8 *p = l->p, *end = l->end;
    int gen = 0, digits = 0;
    if (o->u.i < 0 || o->u.i > 0x7fffffff) return 0;
    while (p < end && kinds[*p] == 1) p++;
    for (; p < end && *p >= '0' && *p <= '9' && digits < 6; p++, digits++) gen = gen * 10 + *p - '0';
    if (p >= end) l->truncated = 1;
    if (!digits || p >= end || kinds[*p] != 1) return 0;
    while (p < end && kinds[*p] == 1) p++;
    if (p >= end) {
        l->truncated = 1;
        return 0;
    }
    if (*p != 'R' || (p + 1 < end && !kinds[p[1]])) return 0;
    o->type = O_REF;
    o->n = (u32)gen;
    l->p = p + 1;
    return 1;
}

static void parse(Lexer *l, Obj *o, int depth) {
    lex_skip_space(l);
    memset(o, 0, sizeof(*o));
    if (l->p >= l->end) {
        o->type = O_EOF;
        return;
    }
    int c = *l->p, next = l->p + 1 < l->end ? l->p[1] : -1;
    switch (c) {
    case '/': name(l, o); return;
    case '(': literal(l, o); return;
    case '[':
        if (depth < MAX_DEPTH) array(l, o, depth);
        else l->p++;
        return;
    case '<':
        if (next != '<') hex_string(l, o);
        else if (depth < MAX_DEPTH) dict(l, o, depth);
        else l->p += 2;
        return;
    case '>': keyword(l, o, next == '>' ? 2 : 1); return;
    case ']': case ')': case '{': case '}': keyword(l, o, 1); return;
    default: break;
    }
    if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.') {
        if (number(l, o)) {
            if (l->refs && o->type == O_INT) reference(l, o);
            return;
        }
    }
    const u8 *p = l->p;
    while (p < l->end && !kinds[*p]) p++;
    if (p == l->end) l->truncated = 1;
    size_t n = (size_t)(p - l->p);
    if (n == 4 && !memcmp(l->p, "true", 4)) {
        o->type = O_BOOL;
        o->u.i = 1;
    } else if (n == 5 && !memcmp(l->p, "false", 5)) {
        o->type = O_BOOL;
    } else if (n != 4 || memcmp(l->p, "null", 4)) {
        keyword(l, o, K_MIN(n, sizeof(l->word) - 1));
        l->p = p;
        return;
    }
    l->p = p;
}

void lex_next(Lexer *l, Obj *out) { parse(l, out, 0); }

/* ---- accessors ---------------------------------------------------------- */

int obj_is_num(const Obj *o) { return o->type == O_INT || o->type == O_REAL; }

double obj_num(const Obj *o, double fallback) {
    return o->type == O_REAL ? o->u.r : o->type == O_INT ? (double)o->u.i : fallback;
}

i64 obj_int(const Obj *o, i64 fallback) {
    if (o->type == O_INT) return o->u.i;
    if (o->type == O_REAL && o->u.r > -9e15 && o->u.r < 9e15) return (i64)o->u.r;
    return fallback;
}

int obj_is_name(const Obj *o, const char *s) { return o->type == O_NAME && !strcmp(o->u.s, s); }
int obj_is_keyword(const Obj *o, const char *s) { return o->type == O_KEYWORD && !strcmp(o->u.s, s); }
const char *obj_name(const Obj *o) { return o->type == O_NAME ? o->u.s : ""; }

const Obj *obj_raw(const Obj *o, const char *key) {
    if (o->type == O_STREAM) o = &o->u.st->dict;
    if (o->type != O_DICT) return &obj_null;
    const Entry *d = o->u.d;
    if (o->n > SORT_FROM) {
        u32 lo = 0, hi = o->n; /* finds the last of equal keys */
        while (lo < hi) {
            u32 mid = (lo + hi) / 2;
            if (strcmp(d[mid].key, key) <= 0) lo = mid + 1;
            else hi = mid;
        }
        return lo && !strcmp(d[lo - 1].key, key) ? &d[lo - 1].val : &obj_null;
    }
    for (u32 i = o->n; i-- > 0;)
        if (!strcmp(d[i].key, key)) return &d[i].val;
    return &obj_null;
}
