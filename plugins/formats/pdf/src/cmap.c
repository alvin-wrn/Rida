#include "cmap.h"

#include <stdlib.h>

#define MAX_RANGES 200000

typedef struct Space {
    u8 lo[4], hi[4];
    int n;
} Space;

typedef struct Range {
    u32 lo, hi;
    u32 cid;       /* CID of lo; for text, unused */
    const u8 *utf; /* UTF-16BE of lo, or NULL */
    u32 utf_len;
} Range;

typedef struct Ranges {
    Range *v;
    int n, cap;
} Ranges;

struct CMap {
    CMapKind kind;
    KArena arena;
    int vertical;
    UINT codepage;
    Space *spaces;
    int nspaces, cspaces;
    Ranges cid, text;
};

/* ---- predefined --------------------------------------------------------- */

static int starts(const char *s, const char *prefix) { return !strncmp(s, prefix, strlen(prefix)); }

static CMap *predefined(const char *s) {
    static const struct { const char *prefix; UINT cp; } pages[] = {
        {"GB", 936},       {"B5pc", 950},    {"HKscs", 950}, {"ETen", 950},  {"83pv", 932},       {"90ms", 932},
        {"90pv", 932},     {"Add-RKSJ", 932}, {"Ext-RKSJ", 932}, {"EUC-", 20932}, {"KSC", 949}};
    size_t n = strlen(s);
    CMap *m = k_alloc(sizeof(*m));
    m->vertical = n && s[n - 1] == 'V';
    if (starts(s, "Identity")) {
        m->kind = CM_IDENTITY;
        return m;
    }
    if (starts(s, "Uni")) {
        m->kind = strstr(s, "UTF32") ? CM_UTF32 : CM_UTF16;
        return m;
    }
    for (int i = 0; i < K_COUNT(pages); i++) {
        if (!starts(s, pages[i].prefix)) continue;
        m->kind = CM_CODEPAGE;
        m->codepage = pages[i].cp;
        return m;
    }
    k_free(m);
    return NULL;
}

/* ---- parsing ------------------------------------------------------------ */

static u32 code_of(const Obj *o) {
    u32 v = 0;
    for (u32 i = 0; i < o->n && i < 4; i++) v = v << 8 | (u8)o->u.s[i];
    return v;
}

static void add_range(Ranges *r, u32 lo, u32 hi, u32 cid, const Obj *text) {
    if (r->n >= MAX_RANGES || hi < lo) return;
    Range q = {lo, hi, cid, NULL, 0};
    if (text) {
        q.utf = (const u8 *)text->u.s;
        q.utf_len = text->n;
    }
    K_PUSH(r->v, r->n, r->cap, q);
}

static CMap *load(Doc *d, const Obj *o, int depth);

/* Copies what another map defines; strings are copied too, so it can go. */
static void inherit(CMap *m, const CMap *base) {
    if (base->kind != CM_TABLES) { /* identity below the exceptions */
        if (base->kind == CM_IDENTITY) {
            Space s = {{0, 0, 0, 0}, {255, 255, 0, 0}, 2};
            K_PUSH(m->spaces, m->nspaces, m->cspaces, s);
            add_range(&m->cid, 0, 0xFFFF, 0, NULL);
        }
        return;
    }
    for (int i = 0; i < base->nspaces; i++) K_PUSH(m->spaces, m->nspaces, m->cspaces, base->spaces[i]);
    for (int i = 0; i < base->cid.n; i++) K_PUSH(m->cid.v, m->cid.n, m->cid.cap, base->cid.v[i]);
    for (int i = 0; i < base->text.n; i++) {
        Range r = base->text.v[i];
        if (r.utf) r.utf = (const u8 *)k_arena_strndup(&m->arena, (const char *)r.utf, r.utf_len);
        K_PUSH(m->text.v, m->text.n, m->text.cap, r);
    }
}

static void parse(Doc *d, CMap *m, const u8 *data, size_t n, int depth) {
    Lexer l;
    Obj t, prev = obj_null, a, b;
    lex_init(&l, &m->arena, data, n, 0);
    for (int budget = 2000000; budget > 0; budget--) {
        lex_next(&l, &t);
        if (t.type == O_EOF) return;
        if (t.type != O_KEYWORD) {
            if (prev.type == O_NAME && !strcmp(prev.u.s, "WMode") && t.type == O_INT) m->vertical = t.u.i == 1;
            prev = t;
            continue;
        }
        int spaces = !strcmp(t.u.s, "begincodespacerange"), cid = !strcmp(t.u.s, "begincidrange");
        int cid1 = !strcmp(t.u.s, "begincidchar"), bf = !strcmp(t.u.s, "beginbfrange"), bf1 = !strcmp(t.u.s, "beginbfchar");
        if (!strcmp(t.u.s, "usecmap") && prev.type == O_NAME) {
            CMap *base = load(d, &prev, depth + 1);
            if (base) inherit(m, base);
            cmap_free(base);
        }
        while (spaces | cid | cid1 | bf | bf1) {
            lex_next(&l, &a);
            if (a.type != O_STRING) break; /* the matching "end..." */
            b = a;
            if (!cid1 && !bf1) lex_next(&l, &b);
            if (b.type != O_STRING) break;
            u32 lo = code_of(&a), hi = code_of(&b);
            if (spaces) {
                Space s;
                s.n = (int)K_CLAMP(a.n, 1u, 4u);
                for (int i = 0; i < 4; i++) {
                    s.lo[i] = i < (int)a.n ? (u8)a.u.s[i] : 0;
                    s.hi[i] = i < (int)b.n ? (u8)b.u.s[i] : 0;
                }
                if (m->nspaces < 1000) K_PUSH(m->spaces, m->nspaces, m->cspaces, s);
                continue;
            }
            lex_next(&l, &t);
            if (t.type == O_KEYWORD || t.type == O_EOF) break;
            if (cid | cid1) {
                add_range(&m->cid, lo, hi, (u32)obj_int(&t, 0), NULL);
            } else if (t.type == O_STRING) {
                add_range(&m->text, lo, hi, 0, &t);
            } else if (t.type == O_ARRAY) {
                for (u32 i = 0; i < t.n && lo + i <= hi; i++)
                    if (t.u.a[i].type == O_STRING) add_range(&m->text, lo + i, lo + i, 0, &t.u.a[i]);
            }
        }
        prev = obj_null;
    }
}

static int by_low(const void *x, const void *y) {
    const Range *a = x, *b = y;
    if (a->lo != b->lo) return a->lo < b->lo ? -1 : 1;
    return a->hi > b->hi ? -1 : a->hi < b->hi; /* the narrowest last: it is found first */
}

static CMap *load(Doc *d, const Obj *o, int depth) {
    if (o->type == O_NAME) return predefined(o->u.s);
    if (o->type != O_STREAM || depth > 5) return NULL;
    CMap *m = k_alloc(sizeof(*m));
    KBuf b = {0};
    const Obj *use = get(d, o, "UseCMap");
    m->vertical = get_int(d, o, "WMode", 0) == 1;
    if (use->type == O_STREAM) { /* a named one is handled by the usecmap operator */
        CMap *base = load(d, use, depth + 1);
        if (base) inherit(m, base);
        cmap_free(base);
    }
    stream_decode(d, o, &b, (size_t)1 << 26, NULL, NULL);
    parse(d, m, b.data, b.len, depth);
    k_buf_free(&b);
    if (m->cid.n) qsort(m->cid.v, (size_t)m->cid.n, sizeof(Range), by_low);
    if (m->text.n) qsort(m->text.v, (size_t)m->text.n, sizeof(Range), by_low);
    return m;
}

CMap *cmap_load(Doc *d, const Obj *o) { return load(d, o, 0); }

void cmap_free(CMap *m) {
    if (!m) return;
    k_free(m->spaces);
    k_free(m->cid.v);
    k_free(m->text.v);
    k_arena_free(&m->arena);
    k_free(m);
}

size_t cmap_bytes(const CMap *m) {
    return m ? sizeof(*m) + m->arena.total + (size_t)(m->cid.cap + m->text.cap) * sizeof(Range) : 0;
}

CMapKind cmap_kind(const CMap *m) { return m->kind; }
int cmap_vertical(const CMap *m) { return m->vertical; }

/* ---- lookup ------------------------------------------------------------- */

static u32 read_code(const u8 *s, int n) {
    u32 v = 0;
    while (n--) v = v << 8 | *s++;
    return v;
}

int cmap_next(const CMap *m, const u8 *s, const u8 *end, u32 *code) {
    int left = (int)K_MIN(end - s, 4), n = 2;
    switch (m->kind) {
    case CM_IDENTITY: break;
    case CM_UTF16: n = left >= 4 && (s[0] & 0xFC) == 0xD8 ? 4 : 2; break;
    case CM_UTF32: n = 4; break;
    case CM_CODEPAGE:
        if (m->codepage == 20932) n = s[0] >= 0xA1 || s[0] == 0x8E ? 2 : 1;
        else n = IsDBCSLeadByteEx(m->codepage, s[0]) ? 2 : 1;
        break;
    case CM_TABLES: {
        int partial = 0; /* length of a range that matches only the first byte */
        for (n = 1; n <= left; n++) {
            for (int i = 0; i < m->nspaces; i++) {
                const Space *p = &m->spaces[i];
                if (p->n < n || s[0] < p->lo[0] || s[0] > p->hi[0]) continue;
                partial = p->n;
                if (p->n != n) continue;
                int k = 1;
                while (k < n && s[k] >= p->lo[k] && s[k] <= p->hi[k]) k++;
                if (k == n) {
                    *code = read_code(s, n);
                    return n;
                }
            }
        }
        n = partial ? partial : m->nspaces ? m->spaces[0].n : 2;
        break;
    }
    }
    n = K_MIN(n, left);
    *code = read_code(s, n);
    return n;
}

static const Range *find(const Ranges *r, u32 code) {
    int lo = 0, hi = r->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (r->v[mid].lo <= code) lo = mid + 1;
        else hi = mid;
    }
    /* ranges may overlap: exceptions on top of a wide one */
    for (int i = lo - 1; i >= 0 && i > lo - 64; i--)
        if (r->v[i].hi >= code) return &r->v[i];
    return lo && r->v[0].hi >= code ? &r->v[0] : NULL;
}

int cmap_cid(const CMap *m, u32 code, int bytes) {
    (void)bytes;
    if (m->kind == CM_IDENTITY) return (int)(code & 0xFFFF);
    if (m->kind != CM_TABLES) return -1;
    const Range *r = find(&m->cid, code);
    return r ? (int)((r->cid + (code - r->lo)) & 0xFFFF) : -1;
}

int cmap_text(const CMap *m, u32 code, int bytes, char *out, int size) {
    u32 cp;
    if (size < 8) return 0;
    switch (m->kind) {
    case CM_IDENTITY: return 0;
    case CM_UTF32: return k_utf8_put(out, code);
    case CM_UTF16:
        cp = bytes == 4 ? 0x10000 + ((code >> 16 & 0x3FF) << 10) + (code & 0x3FF) : code;
        return k_utf8_put(out, cp);
    case CM_CODEPAGE: {
        char s[4];
        wchar_t w[4];
        for (int i = 0; i < bytes; i++) s[i] = (char)(code >> (8 * (bytes - 1 - i)));
        int n = MultiByteToWideChar(m->codepage, 0, s, bytes, w, 4);
        return n > 0 && w[0] ? k_utf8_put(out, (u16)w[0]) : 0;
    }
    case CM_TABLES: break;
    }
    const Range *r = find(&m->text, code);
    if (!r || !r->utf_len) return 0;
    int len = 0;
    u32 step = code - r->lo;
    if (r->utf_len == 1) { /* out of spec, but found */
        return k_utf8_put(out, r->utf[0] + step);
    }
    for (u32 i = 0; i + 1 < r->utf_len && len + 4 < size; i += 2) {
        cp = k_be16(r->utf + i);
        if (cp >= 0xD800 && cp < 0xDC00 && i + 3 < r->utf_len) {
            cp = 0x10000 + ((cp & 0x3FF) << 10) + (k_be16(r->utf + i + 2) & 0x3FFu);
            i += 2;
        }
        if (i + 3 >= r->utf_len) cp += step; /* a range counts on its last character */
        if (cp) len += k_utf8_put(out + len, cp);
    }
    return len;
}
