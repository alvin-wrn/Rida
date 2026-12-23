/* Cross-reference tables and streams (ISO 32000-1, 7.5.4 to 7.5.8). */
#include "doc.h"

#include <stdlib.h>

#define MAX_OBJECTS (1 << 23) /* the limit in annex C */
#define MAX_SECTIONS 4096

XrefEntry *xref_slot(Xref *x, i64 num) {
    if (num < 0 || num >= MAX_OBJECTS) return NULL;
    if (num >= x->n) {
        /* callers go upwards, so grow geometrically */
        int n = (int)K_MIN(K_MAX(num + 1, (i64)x->n * 3 / 2 + 64), (i64)MAX_OBJECTS);
        x->v = k_realloc(x->v, (size_t)n * sizeof(*x->v));
        memset(x->v + x->n, 0, (size_t)(n - x->n) * sizeof(*x->v));
        x->n = n;
    }
    return &x->v[num];
}

void xref_free(Xref *x) {
    k_free(x->v);
    memset(x, 0, sizeof(*x));
}

/* Sections are read from the newest to the oldest, so the first entry wins. */
static void set(Xref *x, i64 num, XrefKind kind, u64 where, u32 gen) {
    XrefEntry *e = xref_slot(x, num);
    if (!e || e->kind != X_UNSET) return;
    e->kind = (u8)kind;
    e->at = where;
    e->gen = gen;
}

static u64 digits(const u8 **p, const u8 *end, int *count) {
    u64 v = 0;
    *count = 0;
    while (*p < end && lex_is_space(**p)) (*p)++;
    for (; *p < end && **p >= '0' && **p <= '9'; (*p)++, (*count)++)
        if (v < (u64)1 << 58) v = v * 10 + (u64)(**p - '0');
    return v;
}

/* Reads the entries of a table. Returns the position after them, or NULL when
 * the window ends first. With `x` NULL it only looks for that position. */
static const u8 *table_entries(Xref *x, const u8 *p, const u8 *end) {
    for (;;) {
        int n;
        const u8 *q = p;
        while (q < end && lex_is_space(*q)) q++;
        if (q >= end) return NULL;
        if (*q < '0' || *q > '9') return q;
        i64 first = (i64)digits(&q, end, &n), count = (i64)digits(&q, end, &n);
        if (!n) return q;
        for (i64 i = 0; i < count; i++) {
            const u8 *was = q;
            int a, b;
            u64 offset = digits(&q, end, &a);
            u32 gen = (u32)digits(&q, end, &b);
            while (q < end && lex_is_space(*q)) q++;
            if (q >= end) return NULL;
            if (!a || !b || (*q != 'n' && *q != 'f')) { /* fewer entries than announced */
                q = was;
                break;
            }
            int free_entry = *q++ == 'f';
            /* some writers number the table from 1 although it starts at 0 */
            if (!i && first == 1 && free_entry && gen == 65535 && !offset) first = 0;
            if (x) set(x, first + i, free_entry || !offset ? X_FREE : X_PLAIN, offset, gen);
        }
        p = q;
    }
}

static u64 be_field(const u8 *p, int w) {
    u64 v = 0;
    while (w--) v = v << 8 | *p++;
    return v;
}

static int read_stream_section(Doc *d, Xref *x, u64 offset, Obj *trailer) {
    Obj o;
    int num = -1, gen;
    float w[3];
    if (!parse_object_at(d, &d->arena, NULL, offset, &num, &gen, &o) || o.type != O_STREAM) return 0;
    if (!obj_is_name(obj_raw(&o, "Type"), "XRef") || get_floats(d, obj_raw(&o, "W"), w, 3) < 3) return 0;
    int wi[3], width = 0;
    for (int i = 0; i < 3; i++) {
        if (w[i] < 0 || w[i] > 8) return 0;
        wi[i] = (int)w[i];
        width += wi[i];
    }
    if (!width) return 0;
    KBuf b = {0};
    stream_decode(d, &o, &b, (size_t)1 << 28, NULL, NULL);
    const u8 *p = b.data, *end = b.data + b.len;
    const Obj *index = obj_raw(&o, "Index");
    u32 pairs = index->type == O_ARRAY ? index->n / 2 : 1;
    for (u32 k = 0; k < pairs; k++) {
        i64 first = index->type == O_ARRAY ? obj_int(&index->u.a[k * 2], 0) : 0;
        i64 count = index->type == O_ARRAY ? obj_int(&index->u.a[k * 2 + 1], 0) : obj_int(obj_raw(&o, "Size"), MAX_OBJECTS);
        for (i64 i = 0; i < count && end - p >= width; i++, p += width) {
            u64 t = wi[0] ? be_field(p, wi[0]) : 1, f2 = be_field(p + wi[0], wi[1]);
            u32 f3 = (u32)be_field(p + wi[0] + wi[1], wi[2]);
            if (t <= 2) set(x, first + i, t == 1 ? X_PLAIN : t == 2 ? X_PACKED : X_FREE, f2, f3);
        }
    }
    int ok = b.len >= (size_t)width;
    k_buf_free(&b);
    *trailer = o.u.st->dict;
    return ok;
}

static int read_table_section(Doc *d, Xref *x, u64 offset, Obj *trailer) {
    for (size_t n = 65536;; n *= 8) {
        size_t left = (size_t)K_MIN(d->size - offset, (u64)1 << 28);
        int whole = n >= left, ok = 0;
        if (whole) n = left;
        u8 *w = k_try_alloc(n + 1);
        if (!w) return 0;
        n = k_file_read(d->file, offset, w, n);
        const u8 *p = w, *end = w + n;
        while (p < end && lex_is_space(*p)) p++;
        if (end - p < 4 || memcmp(p, "xref", 4)) {
            k_free(w);
            return 0;
        }
        p += 4;
        const u8 *q = table_entries(NULL, p, end);
        if (q) {
            Lexer l;
            Obj word;
            lex_init(&l, &d->arena, q, (size_t)(end - q), 1);
            lex_next(&l, &word);
            if (obj_is_keyword(&word, "trailer")) lex_next(&l, trailer);
            if (trailer->type == O_DICT && (!l.truncated || whole)) {
                /* Hybrid files: the stream lists what the table hides as free. */
                i64 extra = obj_int(obj_raw(trailer, "XRefStm"), 0);
                Obj unused = obj_null;
                if (extra > 0) read_stream_section(d, x, d->base + (u64)extra, &unused);
                table_entries(x, p, end);
                ok = 1;
            }
        }
        k_free(w);
        if (ok || whole) return ok;
    }
}

static int read_section(Doc *d, Xref *x, u64 offset, Obj *trailer) {
    if (offset >= d->size) return 0;
    *trailer = obj_null;
    return read_table_section(d, x, offset, trailer) || read_stream_section(d, x, offset, trailer);
}

static int find_startxref(Doc *d, u64 *offset) {
    u8 tail[4097];
    size_t n = (size_t)K_MIN(d->size, (u64)4096);
    n = k_file_read(d->file, d->size - n, tail, n);
    for (size_t i = n; i-- > 0;) {
        if (n - i < 10 || memcmp(tail + i, "startxref", 9)) continue;
        const u8 *p = tail + i + 9;
        int count;
        *offset = digits(&p, tail + n, &count);
        return count > 0;
    }
    return 0;
}

int xref_read(Doc *d, Xref *x) {
    u64 offset;
    if (!find_startxref(d, &offset)) return 0;
    u64 *seen = NULL;
    int nseen = 0, cseen = 0, have = 0;
    for (;;) {
        Obj t;
        int dup = nseen >= MAX_SECTIONS;
        for (int i = 0; i < nseen && !dup; i++) dup = seen[i] == offset;
        if (dup) break;
        K_PUSH(seen, nseen, cseen, offset);
        int ok = read_section(d, x, d->base + offset, &t);
        if (!ok && !have && d->base) { /* offsets that count the junk before the header */
            d->base = 0;
            ok = read_section(d, x, offset, &t);
        }
        if (!ok) {
            /* The newest part is usable without the older ones: whatever is
             * missing makes the caller fall back to a repair. */
            if (have) doc_log(d, "pdf: older cross-reference section unreadable");
            break;
        }
        if (!have || obj_raw(&x->trailer, "Root")->type == O_NULL) x->trailer = t;
        have = 1;
        i64 prev = obj_int(obj_raw(&t, "Prev"), 0);
        if (prev <= 0) break;
        offset = (u64)prev;
    }
    k_free(seen);
    return have && obj_raw(&x->trailer, "Root")->type != O_NULL;
}
