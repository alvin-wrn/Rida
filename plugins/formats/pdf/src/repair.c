/* Rebuilds the cross-reference table of a damaged file by looking for objects. */
#include "doc.h"

#define CHUNK ((size_t)4 << 20)
#define BEFORE 64 /* context kept from the previous chunk */
#define AFTER 16

typedef struct Found {
    int num;
    u64 pos;
} Found;

typedef struct Scan {
    Xref *x;
    Found last;     /* object the scan is inside of */
    Found *packs;   /* object streams, in file order */
    int npacks, cpacks;
    u64 trailers[64]; /* newest ones, as a ring */
    int ntrailers;
    Found xref_streams[64];
    int nxref_streams;
    int catalog;
} Scan;

static int is_digit(int c) { return c >= '0' && c <= '9'; }

/* `p` points at "obj". Looks backwards for the two numbers. */
static void object(Scan *s, const u8 *start, const u8 *p, u64 pos) {
    const u8 *q = p;
    while (q > start && lex_is_space(q[-1])) q--;
    const u8 *gen_end = q;
    while (q > start && is_digit(q[-1])) q--;
    if (q == gen_end || gen_end - q > 5) return;
    u32 gen = 0;
    for (const u8 *t = q; t < gen_end; t++) gen = gen * 10 + (u32)(*t - '0');
    const u8 *gen_start = q;
    while (q > start && lex_is_space(q[-1])) q--;
    if (q == gen_start) return;
    const u8 *num_end = q;
    while (q > start && is_digit(q[-1])) q--;
    if (q == num_end || num_end - q > 9) return;
    i64 num = 0;
    for (const u8 *t = q; t < num_end; t++) num = num * 10 + (*t - '0');
    XrefEntry *e = xref_slot(s->x, num);
    if (!e) return;
    /* the last definition in the file is the current one */
    e->kind = X_PLAIN;
    e->at = pos - (u64)(p - q);
    e->gen = gen;
    s->last.num = (int)num;
    s->last.pos = e->at;
}

static void scan(Doc *d, Scan *s) {
    u8 *b = k_alloc(BEFORE + CHUNK);
    size_t keep = 0; /* bytes at the front already examined */
    u64 at = 0;      /* file offset of b[keep] */
    for (;;) {
        size_t got = k_file_read(d->file, at, b + keep, BEFORE + CHUNK - keep), n = keep + got;
        int last = keep + got < BEFORE + CHUNK;
        u64 origin = at - keep;
        size_t stop = last ? n : n - AFTER;
        for (size_t i = keep; i < stop; i++) {
            size_t left = n - i;
            const u8 *p = b + i;
            switch (*p) {
            case 'o':
                if (left >= 3 && p[1] == 'b' && p[2] == 'j' && i && (lex_is_space(p[-1]) || is_digit(p[-1])))
                    object(s, b, p, origin + i);
                break;
            case 't':
                if (left >= 7 && !memcmp(p, "trailer", 7)) s->trailers[s->ntrailers++ % 64] = origin + i + 7;
                break;
            case '/':
                if (left >= 7 && !memcmp(p, "/ObjStm", 7)) {
                    if (s->last.pos && (!s->npacks || s->packs[s->npacks - 1].pos != s->last.pos))
                        K_PUSH(s->packs, s->npacks, s->cpacks, s->last);
                } else if (left >= 5 && !memcmp(p, "/XRef", 5) && (left < 6 || p[5] != 'S')) {
                    s->xref_streams[s->nxref_streams++ % 64] = s->last;
                } else if (left >= 8 && !memcmp(p, "/Catalog", 8)) {
                    s->catalog = s->last.num;
                }
                break;
            default: break;
            }
        }
        if (last) break;
        keep = BEFORE;
        memmove(b, b + stop - BEFORE, BEFORE);
        at = origin + stop;
    }
    k_free(b);
}

/* Lists the contents of an object stream, unless something newer replaced them. */
static void expand(Doc *d, Scan *s, Found f) {
    Obj o;
    int num = f.num, gen;
    if (s->x->v[f.num].kind != X_PLAIN || s->x->v[f.num].at != f.pos) return;
    if (!parse_object_at(d, &d->arena, &d->obj_lock, f.pos, &num, &gen, &o) || o.type != O_STREAM) return;
    if (!obj_is_name(obj_raw(&o, "Type"), "ObjStm")) return;
    KBuf b = {0};
    stream_decode(d, &o, &b, (size_t)1 << 28, NULL, NULL);
    i64 n = get_int(d, &o, "N", 0), first = get_int(d, &o, "First", 0);
    KArena a = {0};
    Lexer l;
    lex_init(&l, &a, b.data, b.len, 0);
    for (i64 i = 0; i < n; i++) {
        Obj id, off;
        lex_next(&l, &id);
        lex_next(&l, &off);
        if (id.type != O_INT || off.type != O_INT) break;
        XrefEntry *e = xref_slot(s->x, id.u.i);
        if (!e || (e->kind == X_PLAIN && e->at > f.pos)) continue;
        e->kind = X_PACKED;
        e->at = (u64)f.num;
        e->gen = (u32)i;
        u64 pos = (u64)(first + off.u.i);
        if (s->catalog < 0 && off.u.i >= 0 && pos < b.len) {
            Obj body;
            Lexer m;
            lex_init(&m, &a, b.data + pos, b.len - pos, 1);
            lex_next(&m, &body);
            if (obj_is_name(obj_raw(&body, "Type"), "Catalog")) s->catalog = (int)id.u.i;
        }
    }
    k_arena_free(&a);
    k_buf_free(&b);
}

static int merge_trailer(Entry *v, int n, const Obj *t) {
    static const char *const keys[] = {"Root", "Info", "Encrypt", "ID"};
    for (int k = 0; k < K_COUNT(keys); k++) {
        const Obj *o = obj_raw(t, keys[k]);
        int have = o->type == O_NULL;
        for (int i = 0; i < n; i++) have |= !strcmp(v[i].key, keys[k]);
        if (have) continue;
        v[n].key = keys[k];
        v[n++].val = *o;
    }
    return n;
}

int xref_repair(Doc *d, Xref *x) {
    Scan *s = k_alloc(sizeof(*s));
    memset(x, 0, sizeof(*x));
    s->x = x;
    s->catalog = -1;
    scan(d, s);

    Entry *v = k_arena_alloc(&d->arena, 8 * sizeof(Entry));
    int n = 0;
    for (int i = s->ntrailers - 1; i >= 0 && i > s->ntrailers - 64; i--) {
        u64 pos = s->trailers[i % 64];
        size_t len = (size_t)K_MIN(d->size - pos, (u64)16384);
        u8 *w = k_alloc(len + 1);
        len = k_file_read(d->file, pos, w, len);
        Lexer l;
        Obj t;
        AcquireSRWLockExclusive(&d->obj_lock);
        lex_init(&l, &d->arena, w, len, 1);
        lex_next(&l, &t);
        ReleaseSRWLockExclusive(&d->obj_lock);
        n = merge_trailer(v, n, &t);
        k_free(w);
    }
    for (int i = s->nxref_streams - 1; i >= 0 && i > s->nxref_streams - 64; i--) {
        Obj o;
        int num = -1, gen;
        if (parse_object_at(d, &d->arena, &d->obj_lock, s->xref_streams[i % 64].pos, &num, &gen, &o)) n = merge_trailer(v, n, &o);
    }
    for (int i = 0; i < s->npacks; i++) expand(d, s, s->packs[i]);

    const Obj *root = NULL;
    for (int i = 0; i < n; i++)
        if (!strcmp(v[i].key, "Root")) root = &v[i].val;
    int usable = root && root->type == O_REF && root->u.i < x->n && x->v[root->u.i].kind > X_FREE;
    if (!usable && s->catalog >= 0) {
        int i = 0;
        while (i < n && strcmp(v[i].key, "Root")) i++;
        v[i].key = "Root";
        v[i].val.type = O_REF;
        v[i].val.n = 0;
        v[i].val.u.i = s->catalog;
        n = K_MAX(n, i + 1);
        usable = 1;
    }
    x->trailer.type = O_DICT;
    x->trailer.n = (u32)n;
    x->trailer.u.d = v;
    /* positions found are real ones, but tables count from the header */
    for (int i = 0; i < x->n; i++)
        if (x->v[i].kind == X_PLAIN) x->v[i].at -= K_MIN(d->base, x->v[i].at);
    k_free(s->packs);
    k_free(s);
    return usable;
}
