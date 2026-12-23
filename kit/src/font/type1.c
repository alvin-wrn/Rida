/* Type 1 fonts (PFA / PFB): eexec, charstrings, flex, seac. */
#include "sfnt.h"

#include <math.h>

#define MAX_GLYPHS 65535
#define MAX_SUBRS 65536

typedef struct Code {
    const u8 *p;
    size_t n;
} Code;

typedef struct Type1 {
    KArena arena;
    KMat matrix;
    Code *subrs;
    int nsubrs;
    const char **names; /* glyph -> name */
    Code *chars;
    int nchars;
    const char *encoding[256];
    u16 codes[256];
} Type1;

/* ---- reading the file --------------------------------------------------- */

static int is_space(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || !c; }
static int is_special(int c) { return is_space(c) || strchr("()<>[]{}/%", c); }

static int hex(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    c |= 32;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Drops the segment headers of a PFB file. */
static void join_segments(const u8 *d, size_t n, KBuf *out) {
    size_t i = 0;
    while (i + 6 <= n && d[i] == 0x80 && (d[i + 1] == 1 || d[i + 1] == 2)) {
        size_t len = K_MIN((size_t)k_le32(d + i + 2), n - i - 6);
        k_buf_append(out, d + i + 6, len);
        i += 6 + len;
    }
}

static void decrypt(const u8 *s, size_t n, u32 key, int skip, u8 *out) {
    for (size_t i = 0; i < n; i++) {
        u8 v = (u8)(s[i] ^ key >> 8);
        key = ((s[i] + key) * 52845 + 22719) & 0xFFFF;
        if ((int)K_MIN(i, (size_t)1 << 20) >= skip) *out++ = v;
    }
}

typedef struct Scan {
    const u8 *p, *end;
} Scan;

/* Next token as a pointer and length; a name keeps its slash. */
static Code token(Scan *s) {
    Code t = {NULL, 0};
    for (;;) {
        while (s->p < s->end && is_space(*s->p)) s->p++;
        if (s->p < s->end && *s->p == '%') {
            while (s->p < s->end && *s->p != '\n' && *s->p != '\r') s->p++;
            continue;
        }
        break;
    }
    if (s->p >= s->end) return t;
    t.p = s->p++;
    if (*t.p == '(') { /* strings may contain anything */
        for (int depth = 1; s->p < s->end && depth; s->p++) {
            if (*s->p == '\\') s->p += s->p + 1 < s->end;
            else depth += (*s->p == '(') - (*s->p == ')');
        }
    } else if (*t.p == '/' || !is_special(*t.p)) {
        while (s->p < s->end && !is_special(*s->p)) s->p++;
    }
    t.n = (size_t)(s->p - t.p);
    return t;
}

static int is(Code t, const char *s) { return t.n == strlen(s) && !memcmp(t.p, s, t.n); }

static int integer(Code t, int *v) {
    size_t i = 0;
    int neg = 0, n = 0;
    if (t.n && (*t.p == '-' || *t.p == '+')) neg = t.p[i++] == '-';
    size_t from = i;
    for (; i < t.n && t.p[i] >= '0' && t.p[i] <= '9' && n < 100000000; i++) n = n * 10 + t.p[i] - '0';
    if (i == from) return 0;
    if (i < t.n && t.p[i] == '#') { /* 8#101 */
        int base = n;
        for (n = 0, i++; i < t.n && hex(t.p[i]) >= 0 && hex(t.p[i]) < base && n < 100000000; i++) n = n * base + hex(t.p[i]);
    }
    *v = neg ? -n : n;
    return i == t.n;
}

/* "len RD <bytes>": returns the decrypted charstring. */
static int binary(Type1 *t, Scan *s, int len_iv, Code *out) {
    int n;
    if (!integer(token(s), &n) || n < 0) return 0;
    token(s); /* RD or -| */
    if (s->p < s->end) s->p++;
    if ((size_t)n > (size_t)(s->end - s->p)) return 0;
    int skip = len_iv < 0 ? 0 : K_MIN(len_iv, n);
    u8 *d = k_arena_alloc(&t->arena, (size_t)(n - skip) + 1);
    if (len_iv < 0) memcpy(d, s->p, (size_t)n);
    else decrypt(s->p, (size_t)n, 4330, skip, d);
    out->p = d;
    out->n = (size_t)(n - skip);
    s->p += n;
    return 1;
}

static void read_clear(Type1 *t, const u8 *d, size_t n) {
    Scan s = {d, d + n};
    for (Code k = token(&s); k.p; k = token(&s)) {
        if (is(k, "/FontMatrix")) {
            double v[6];
            int i = 0;
            token(&s);
            for (; i < 6; i++) {
                Code q = token(&s);
                char num[32];
                if (!q.p || q.n >= sizeof(num)) break;
                memcpy(num, q.p, q.n);
                num[q.n] = 0;
                v[i] = k_strtod(num, NULL);
            }
            if (i == 6 && v[0] != 0 && v[3] != 0)
                t->matrix = k_mat((float)v[0], (float)v[1], (float)v[2], (float)v[3], (float)v[4], (float)v[5]);
        } else if (is(k, "/Encoding")) {
            k = token(&s);
            if (is(k, "StandardEncoding")) {
                for (int i = 0; i < 256; i++)
                    if (k_cff_standard_encoding[i]) t->encoding[i] = k_cff_standard_string(k_cff_standard_encoding[i]);
                continue;
            }
            /* dup 65 /A put ... readonly def */
            int budget = 4096;
            for (; k.p && budget-- > 0 && !is(k, "def") && !is(k, "readonly"); k = token(&s)) {
                int code;
                if (!is(k, "dup") || !integer(token(&s), &code)) continue;
                Code g = token(&s);
                if (g.p && *g.p == '/' && code >= 0 && code < 256)
                    t->encoding[code] = k_arena_strndup(&t->arena, (const char *)g.p + 1, g.n - 1);
            }
        }
    }
}

static void read_private(Type1 *t, const u8 *d, size_t n) {
    Scan s = {d, d + n};
    int len_iv = 4, count;
    for (Code k = token(&s); k.p; k = token(&s)) {
        if (is(k, "/lenIV")) {
            integer(token(&s), &len_iv);
        } else if (is(k, "/Subrs") && !t->subrs) {
            if (!integer(token(&s), &count) || count < 0 || count > MAX_SUBRS) continue;
            t->subrs = k_arena_alloc(&t->arena, (size_t)count * sizeof(Code) + 1);
            t->nsubrs = count;
            for (;;) {
                const u8 *before = s.p;
                k = token(&s);
                int i;
                if (!k.p) break;
                if (*k.p == '/') { /* the next entry of the dictionary */
                    s.p = before;
                    break;
                }
                Code c;
                if (!is(k, "dup")) continue;
                if (!integer(token(&s), &i) || !binary(t, &s, len_iv, &c)) break;
                if (i >= 0 && i < count) t->subrs[i] = c;
            }
        } else if (is(k, "/CharStrings") && !t->chars) {
            if (!integer(token(&s), &count) || count < 1) continue;
            count = K_MIN(count, MAX_GLYPHS) + 2; /* some fonts miscount */
            t->names = k_arena_alloc(&t->arena, (size_t)count * sizeof(*t->names));
            t->chars = k_arena_alloc(&t->arena, (size_t)count * sizeof(Code));
            t->nchars = 1; /* glyph 0 is always .notdef */
            t->names[0] = ".notdef";
            while (t->nchars < count) {
                k = token(&s);
                if (!k.p || is(k, "end")) break;
                if (*k.p != '/') continue;
                Code c;
                if (!binary(t, &s, len_iv, &c)) break;
                int g = is(k, "/.notdef") ? 0 : t->nchars++;
                if (g) t->names[g] = k_arena_strndup(&t->arena, (const char *)k.p + 1, k.n - 1);
                t->chars[g] = c;
            }
        }
    }
}

/* ---- charstrings -------------------------------------------------------- */

typedef struct Exec {
    const Type1 *t;
    KPath *out;
    KMat m;
    float st[48], ps[48]; /* operand stack, and results of othersubrs */
    int n, nps;
    float x, y, sbx, width;
    KPt flex[8];
    int in_flex, nflex;
    int open, depth, done, steps, in_accent;
} Exec;

static KPt here(const Exec *e) { return k_mat_apply(e->m, e->x, e->y); }

static void close(Exec *e) {
    if (e->open && e->out) k_path_close(e->out);
    e->open = 0;
}

static void move(Exec *e, float dx, float dy) {
    e->x += dx;
    e->y += dy;
    if (e->in_flex) {
        if (e->nflex < 8) e->flex[e->nflex++] = here(e);
        return;
    }
    close(e);
    if (!e->out) return;
    KPt p = here(e);
    k_path_move(e->out, p.x, p.y);
    e->open = 1;
}

static void line(Exec *e, float dx, float dy) {
    e->x += dx;
    e->y += dy;
    KPt p = here(e);
    if (e->out) k_path_line(e->out, p.x, p.y);
}

static void curve(Exec *e, float a, float b, float c, float d, float f, float g) {
    e->x += a, e->y += b;
    KPt p = here(e);
    e->x += c, e->y += d;
    KPt q = here(e);
    e->x += f, e->y += g;
    KPt r = here(e);
    if (e->out) k_path_cubic(e->out, p.x, p.y, q.x, q.y, r.x, r.y);
}

static int find_name(const Type1 *t, const char *name) {
    for (int g = 0; g < t->nchars; g++)
        if (t->names[g] && !strcmp(t->names[g], name)) return g;
    return 0;
}

static void run(Exec *e, Code c);

static void accent(Exec *e, float asb, float adx, float ady, int base, int mark) {
    const Type1 *t = e->t;
    float width = e->width, sbx = e->sbx;
    if (e->in_accent || !e->out) return; /* the parts may not be composites in turn */
    e->in_accent = 1;
    e->n = 0;
    run(e, t->chars[find_name(t, k_cff_standard_string(k_cff_standard_encoding[base & 255]))]);
    close(e);
    e->n = e->done = 0;
    KMat m = e->m;
    e->m = k_mat_mul(k_mat(1, 0, 0, 1, sbx - asb + adx, ady), m);
    run(e, t->chars[find_name(t, k_cff_standard_string(k_cff_standard_encoding[mark & 255]))]);
    close(e);
    e->m = m;
    e->in_accent = 0;
    e->width = width;
}

static void other_subr(Exec *e) {
    int which = (int)e->st[e->n - 1], args = (int)e->st[e->n - 2];
    e->n -= 2;
    args = K_CLAMP(args, 0, e->n);
    if (which == 1) {
        e->in_flex = 1;
        e->nflex = 0;
    } else if (which == 0 && e->in_flex) {
        /* the first of the seven points is only a reference for hinting */
        e->in_flex = 0;
        if (e->nflex >= 7 && e->out) {
            const KPt *p = e->flex;
            k_path_cubic(e->out, p[1].x, p[1].y, p[2].x, p[2].y, p[3].x, p[3].y);
            k_path_cubic(e->out, p[4].x, p[4].y, p[5].x, p[5].y, p[6].x, p[6].y);
        }
    }
    e->nps = 0;
    while (args-- > 0) e->ps[e->nps++] = e->st[--e->n];
}

static void run(Exec *e, Code c) {
    float *s = e->st;
    for (size_t i = 0; i < c.n && !e->done;) {
        if (++e->steps > 200000) {
            e->done = 1;
            return;
        }
        int b = c.p[i++], n = e->n;
        if (b >= 32) {
            float v;
            if (b <= 246) {
                v = (float)(b - 139);
            } else if (b <= 250) {
                v = (float)((b - 247) * 256 + (i < c.n ? c.p[i] : 0) + 108);
                i++;
            } else if (b <= 254) {
                v = (float)(-(b - 251) * 256 - (i < c.n ? c.p[i] : 0) - 108);
                i++;
            } else {
                v = i + 4 <= c.n ? (float)(i32)k_be32(c.p + i) : 0;
                i += 4;
            }
            if (n < 48) s[e->n++] = v;
            continue;
        }
        switch (b) {
        case 13: /* hsbw */
            if (n >= 2) e->sbx = e->x = s[0], e->y = 0, e->width = s[1];
            break;
        case 21:
            if (n >= 2) move(e, s[n - 2], s[n - 1]);
            break;
        case 22:
            if (n) move(e, s[n - 1], 0);
            break;
        case 4:
            if (n) move(e, 0, s[n - 1]);
            break;
        case 5:
            if (n >= 2) line(e, s[0], s[1]);
            break;
        case 6:
            if (n) line(e, s[0], 0);
            break;
        case 7:
            if (n) line(e, 0, s[0]);
            break;
        case 8:
            if (n >= 6) curve(e, s[0], s[1], s[2], s[3], s[4], s[5]);
            break;
        case 30:
            if (n >= 4) curve(e, 0, s[0], s[1], s[2], s[3], 0);
            break;
        case 31:
            if (n >= 4) curve(e, s[0], 0, s[1], s[2], 0, s[3]);
            break;
        case 9: close(e); break;
        case 10: {
            if (!n) break;
            int k = (int)s[--e->n];
            if (k >= 0 && k < e->t->nsubrs && e->depth < 11) {
                e->depth++;
                run(e, e->t->subrs[k]);
                e->depth--;
            }
            continue;
        }
        case 11: return;
        case 14: e->done = 1; return;
        case 12: {
            int op = i < c.n ? c.p[i++] : 0;
            if (op == 12) { /* div */
                if (n >= 2) s[n - 2] = s[n - 1] != 0 ? s[n - 2] / s[n - 1] : 0, e->n--;
                continue;
            }
            if (op == 16) {
                if (n >= 2) other_subr(e);
                continue;
            }
            if (op == 17) { /* pop */
                if (n < 48) s[e->n++] = e->nps ? e->ps[--e->nps] : 0;
                continue;
            }
            if (op == 6 && n >= 5) {
                accent(e, s[0], s[1], s[2], (int)s[3], (int)s[4]);
                e->done = 1;
                return;
            }
            if (op == 7 && n >= 4) e->sbx = e->x = s[0], e->y = s[1], e->width = s[2];
            break; /* 33, setcurrentpoint, only confirms where the flex ended */
        }
        default: break; /* hints */
        }
        e->n = 0;
    }
}

static int start(const KFont *f, int g, Exec *e, KPath *out) {
    const Type1 *t = f->impl;
    memset(e, 0, sizeof(*e));
    if (g < 0 || g >= t->nchars || !t->chars[g].n) return 0;
    e->t = t;
    e->out = out;
    e->m = t->matrix;
    run(e, t->chars[g]);
    close(e);
    return 1;
}

static int outline(const KFont *f, int g, KPath *out) {
    Exec e;
    int before = out->nverbs;
    return start(f, g, &e, out) && out->nverbs > before;
}

static float advance(const KFont *f, int g) {
    Exec e;
    return start(f, g, &e, NULL) ? e.width * e.m.a : 0;
}

static int by_name(const KFont *f, const char *name) { return find_name(f->impl, name); }
static int builtin(const KFont *f, int code) { return code >= 0 && code < 256 ? ((Type1 *)f->impl)->codes[code] : 0; }

static int name_of(const KFont *f, int g, char *buf, int size) {
    const Type1 *t = f->impl;
    if (g < 0 || g >= t->nchars || !t->names[g]) return 0;
    k_strlcpy(buf, t->names[g], (size_t)size);
    return 1;
}

static void type1_free(KFont *f) {
    Type1 *t = f->impl;
    k_arena_free(&t->arena);
    k_free(t);
}

KFont *k_type1_open(KFont *f, const u8 *data, size_t n) {
    KBuf joined = {0}, bin = {0};
    if (n > 6 && data[0] == 0x80) {
        join_segments(data, n, &joined);
        data = joined.data;
        n = joined.len;
    }
    size_t at = 0;
    while (at + 5 < n && memcmp(data + at, "eexec", 5)) at++;
    Type1 *t = NULL;
    if (at + 5 < n) {
        t = k_alloc(sizeof(*t));
        t->matrix = k_mat(0.001f, 0, 0, 0.001f, 0, 0);
        f->impl = t;
        f->ops.free = type1_free;
        read_clear(t, data, at);
        const u8 *p = data + at + 5, *end = data + n;
        while (p < end && is_space(*p)) p++;
        int text = end - p >= 4;
        for (int i = 0; text && i < 4; i++) text = hex(p[i]) >= 0;
        if (text) {
            for (int hi = -1; p < end; p++) {
                int h = hex(*p);
                if (h < 0) continue;
                if (hi < 0) hi = h;
                else k_buf_byte(&bin, (u8)(hi << 4 | h)), hi = -1;
            }
            p = bin.data;
            end = p + bin.len;
        }
        if (end - p > 4) {
            size_t len = (size_t)(end - p);
            u8 *plain = k_alloc(len);
            decrypt(p, len, 55665, 4, plain);
            read_private(t, plain, len - 4);
            k_free(plain);
        }
    }
    k_buf_free(&bin);
    k_buf_free(&joined);
    if (!t || t->nchars < 1) return NULL;
    for (int i = 0; i < 256; i++)
        if (t->encoding[i]) t->codes[i] = (u16)find_name(t, t->encoding[i]);
    f->glyphs = t->nchars;
    f->ops.outline = outline;
    f->ops.advance = advance;
    f->ops.by_name = by_name;
    f->ops.builtin = builtin;
    f->ops.name = name_of;
    return f;
}
