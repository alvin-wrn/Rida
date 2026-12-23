/* Opening a document and loading its objects on demand. */
#include "doc.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#define CACHE_BUDGET ((size_t)256 << 20)

typedef struct ObjStm {
    KBuf data;
    int n, first;
    struct { int num; u32 off; } *v;
} ObjStm;

/* An object stream whose own dictionary depends on an object stream would
 * recurse without end, and could deadlock two threads in the cache. */
static __thread int in_objstm;
/* Repairing reads objects, which must not ask for a repair in turn. */
static __thread int in_repair;

void doc_log(const Doc *d, const char *fmt, ...) {
    char s[256];
    va_list ap;
    if (!d->host.log) return;
    va_start(ap, fmt);
    vsnprintf(s, sizeof(s), fmt, ap);
    va_end(ap);
    d->host.log(d->host.ctx, s);
}

/* ---- parsing at a file offset ------------------------------------------- */

typedef struct StringKey {
    const Crypt *crypt;
    int num, gen;
} StringKey;

static size_t decrypt_string(void *ctx, u8 *s, size_t n) {
    StringKey *k = ctx;
    return crypt_string(k->crypt, k->num, k->gen, s, n);
}

static int parse_window(Doc *d, KArena *a, const u8 *w, size_t n, u64 offset, int *num, int *gen, Obj *out, int *cut) {
    Lexer l;
    Obj o[3];
    lex_init(&l, a, w, n, 0);
    for (int i = 0; i < 3; i++) lex_next(&l, &o[i]);
    *cut = l.truncated;
    if (o[0].type != O_INT || o[1].type != O_INT || !obj_is_keyword(&o[2], "obj")) {
        *cut = 0;
        return 0;
    }
    if (o[0].u.i < 0 || o[0].u.i > 0x7fffffff || (*num >= 0 && o[0].u.i != *num)) return 0;
    *num = (int)o[0].u.i;
    *gen = (int)(o[1].u.i & 0xffff);
    StringKey key = {d->crypt, *num, *gen};
    if (d->crypt && *num != d->encrypt_num) {
        l.filter = decrypt_string;
        l.filter_ctx = &key;
    }
    l.refs = 1;
    lex_next(&l, out);
    if (out->type == O_KEYWORD || out->type == O_EOF) *out = obj_null; /* "1 0 obj endobj" */
    if (out->type == O_DICT) {
        Obj k;
        lex_next(&l, &k);
        if (obj_is_keyword(&k, "stream")) {
            const u8 *p = l.p;
            while (p < l.end && (*p == ' ' || *p == '\t')) p++;
            if (p < l.end && *p == '\r') p++;
            if (p < l.end && *p == '\n') p++;
            if (p >= l.end) l.truncated = 1;
            Stream *s = k_arena_alloc(a, sizeof(*s));
            s->dict = *out;
            s->offset = offset + (u64)(p - w);
            s->num = *num;
            s->gen = *gen;
            out->type = O_STREAM;
            out->u.st = s;
        }
    }
    *cut = l.truncated;
    return 1;
}

int parse_object_at(Doc *d, KArena *a, SRWLOCK *lock, u64 offset, int *num, int *gen, Obj *out) {
    if (offset >= d->size) return 0;
    int want = *num, ok = 0, cut = 1;
    for (size_t n = 4096; cut; n *= 8) {
        size_t left = (size_t)K_MIN(d->size - offset, (u64)1 << 28);
        int whole = n >= left;
        if (whole) n = left;
        u8 *w = k_try_alloc(n);
        if (!w) return 0;
        n = k_file_read(d->file, offset, w, n);
        *num = want;
        if (lock) AcquireSRWLockExclusive(lock);
        ok = parse_window(d, a, w, n, offset, num, gen, out, &cut);
        if (lock) ReleaseSRWLockExclusive(lock);
        k_free(w);
        if (whole) break;
    }
    return ok;
}

/* ---- object streams ------------------------------------------------------ */

static void objstm_free(void *p) {
    ObjStm *s = p;
    k_buf_free(&s->data);
    k_free(s->v);
    k_free(s);
}

static void *objstm_load(Doc *d, const Obj *key, int variant, void *ctx, size_t *size) {
    (void)variant, (void)ctx;
    KBuf b = {0};
    stream_decode(d, key, &b, (size_t)1 << 28, NULL, NULL);
    i64 n = get_int(d, key, "N", 0), first = get_int(d, key, "First", 0);
    if (n <= 0 || first <= 0 || (u64)first > b.len || n > first) {
        k_buf_free(&b);
        return NULL;
    }
    ObjStm *s = k_alloc(sizeof(*s));
    s->data = b;
    s->first = (int)first;
    s->v = k_alloc((size_t)n * sizeof(*s->v));
    KArena a = {0};
    Lexer l;
    lex_init(&l, &a, b.data, (size_t)first, 0);
    for (; s->n < n; s->n++) {
        Obj num, off;
        lex_next(&l, &num);
        lex_next(&l, &off);
        if (num.type != O_INT || off.type != O_INT || off.u.i < 0 || (u64)(first + off.u.i) >= b.len) break;
        s->v[s->n].num = (int)num.u.i;
        s->v[s->n].off = (u32)(first + off.u.i);
    }
    k_arena_free(&a);
    *size = b.cap + (size_t)n * sizeof(*s->v);
    return s;
}

static const CacheOps objstm_ops = {objstm_load, objstm_free};

static int load_packed(Doc *d, const Xref *x, XrefEntry e, int num, Obj *out) {
    if (in_objstm || e.at >= (u64)x->n || x->v[e.at].kind != X_PLAIN) return 0;
    int ok = 0;
    CacheItem *item = NULL;
    in_objstm = 1;
    const Obj *stm = obj_load(d, (int)e.at);
    ObjStm *s = stm->type == O_STREAM ? cache_get(d, C_OBJSTM, stm, 0, &objstm_ops, NULL, &item) : NULL;
    in_objstm = 0;
    if (s) {
        int i = (int)K_MIN(e.gen, 0x7fffffffu);
        if (i >= s->n || s->v[i].num != num)
            for (i = 0; i < s->n && s->v[i].num != num; i++) {}
        if (i < s->n) {
            Lexer l;
            AcquireSRWLockExclusive(&d->obj_lock);
            lex_init(&l, &d->arena, s->data.data + s->v[i].off, s->data.len - s->v[i].off, 1);
            lex_next(&l, out);
            ReleaseSRWLockExclusive(&d->obj_lock);
            if (out->type == O_KEYWORD || out->type == O_EOF) *out = obj_null;
            ok = 1;
        }
    }
    if (item) cache_release(d, item);
    return ok;
}

/* ---- objects ------------------------------------------------------------- */

static Xref *repaired(Doc *d) {
    Xref *x = d->repaired;
    if (x) return x;
    AcquireSRWLockExclusive(&d->repair_lock);
    if (!d->repaired) {
        doc_log(d, "pdf: damaged cross-reference table, scanning the file");
        x = k_alloc(sizeof(*x));
        in_repair = 1;
        xref_repair(d, x);
        in_repair = 0;
        MemoryBarrier();
        d->repaired = x;
    }
    x = d->repaired;
    ReleaseSRWLockExclusive(&d->repair_lock);
    return x;
}

static int load_from(Doc *d, const Xref *x, int num, Obj *o, int *damaged) {
    if (num >= x->n) return 0;
    XrefEntry e = x->v[num];
    int n = num, gen;
    if (e.kind == X_PLAIN) {
        if (parse_object_at(d, &d->arena, &d->obj_lock, d->base + e.at, &n, &gen, o)) return 1;
        *damaged = 1;
    } else if (e.kind == X_PACKED) {
        if (load_packed(d, x, e, num, o)) return 1;
        *damaged = !in_objstm;
    }
    return 0;
}

const Obj *obj_load(Doc *d, int num) {
    if (num < 0 || num >= d->xref.n || !d->objs) return &obj_null;
    const Obj *have = d->objs[num];
    if (have) return have;
    Obj o = obj_null;
    int damaged = 0;
    if (!load_from(d, &d->xref, num, &o, &damaged)) {
        o = obj_null;
        if (in_objstm && d->xref.v[num].kind == X_PACKED) return &obj_null; /* not a final answer */
        if (damaged && !in_repair && !load_from(d, repaired(d), num, &o, &damaged)) o = obj_null;
    }
    AcquireSRWLockExclusive(&d->obj_lock);
    if (!d->objs[num]) {
        Obj *p = k_arena_alloc(&d->arena, sizeof(*p));
        *p = o;
        MemoryBarrier();
        d->objs[num] = p;
    }
    have = d->objs[num];
    ReleaseSRWLockExclusive(&d->obj_lock);
    return have;
}

const Obj *resolve(Doc *d, const Obj *o) {
    for (int i = 0; o->type == O_REF; i++) {
        if (i > 16) return &obj_null;
        o = obj_load(d, (int)o->u.i);
    }
    return o;
}

const Obj *get(Doc *d, const Obj *dict, const char *key) { return resolve(d, obj_raw(dict, key)); }

const Obj *get2(Doc *d, const Obj *dict, const char *key, const char *short_key) {
    const Obj *o = get(d, dict, key);
    return o->type == O_NULL ? get(d, dict, short_key) : o;
}

const Obj *at(Doc *d, const Obj *a, u32 i) {
    return a->type == O_ARRAY && i < a->n ? resolve(d, &a->u.a[i]) : &obj_null;
}

double get_num(Doc *d, const Obj *dict, const char *key, double fallback) { return obj_num(get(d, dict, key), fallback); }
i64 get_int(Doc *d, const Obj *dict, const char *key, i64 fallback) { return obj_int(get(d, dict, key), fallback); }

int get_floats(Doc *d, const Obj *a, float *v, int max) {
    int n = 0;
    if (a->type != O_ARRAY) return 0;
    for (; n < (int)a->n && n < max; n++) {
        double x = obj_num(at(d, a, (u32)n), 0);
        v[n] = (float)K_CLAMP(x, -1e30, 1e30);
    }
    return n;
}

int get_rect(Doc *d, const Obj *a, float r[4]) {
    float v[4];
    if (get_floats(d, a, v, 4) < 4) return 0;
    r[0] = K_MIN(v[0], v[2]);
    r[1] = K_MIN(v[1], v[3]);
    r[2] = K_MAX(v[0], v[2]);
    r[3] = K_MAX(v[1], v[3]);
    return 1;
}

int get_matrix(Doc *d, const Obj *a, KMat *m) {
    float v[6];
    if (get_floats(d, a, v, 6) < 6) return 0;
    *m = k_mat(v[0], v[1], v[2], v[3], v[4], v[5]);
    return 1;
}

char *text_string(const Obj *o) {
    static const u16 low[8] = {0x2D8, 0x2C7, 0x2C6, 0x2D9, 0x2DD, 0x2DB, 0x2DA, 0x2DC}; /* 0x18.. */
    static const u16 high[33] = {0x2022, 0x2020, 0x2021, 0x2026, 0x2014, 0x2013, 0x192,  0x2044, 0x2039, 0x203A, 0x2212,
                                 0x2030, 0x201E, 0x201C, 0x201D, 0x2018, 0x2019, 0x201A, 0x2122, 0xFB01, 0xFB02, 0x141,
                                 0x152,  0x160,  0x178,  0x17D,  0x131,  0x142,  0x153,  0x161,  0x17E,  0xFFFD, 0x20AC}; /* 0x80.. */
    if (o->type != O_STRING && o->type != O_NAME) return k_strdup("");
    const u8 *s = (const u8 *)o->u.s;
    size_t n = o->n;
    if (n >= 2 && ((s[0] == 0xFE && s[1] == 0xFF) || (s[0] == 0xFF && s[1] == 0xFE)))
        return k_utf16_to_utf8(s + 2, n - 2, s[0] == 0xFE);
    if (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF) return k_strndup((const char *)s + 3, n - 3);
    KBuf b = {0};
    for (size_t i = 0; i < n; i++) {
        u32 c = s[i];
        if (c >= 0x18 && c < 0x20) c = low[c - 0x18];
        else if (c >= 0x80 && c <= 0xA0) c = high[c - 0x80];
        if (c) k_buf_utf8(&b, c);
    }
    return k_buf_cstr(&b);
}

/* ---- opening ------------------------------------------------------------- */

static int find_header(Doc *d) {
    u8 head[1032];
    size_t n = k_file_read(d->file, 0, head, sizeof(head));
    for (size_t i = 0; i + 5 <= n; i++) {
        if (memcmp(head + i, "%PDF-", 5)) continue;
        d->base = i;
        return 1;
    }
    return 0;
}

/* Everything that depends on the cross-reference table being right. */
static int open_with(Doc *d, const char *password) {
    d->objs = k_try_alloc((size_t)d->xref.n * sizeof(*d->objs));
    if (!d->objs) return RIDA_ERR_MEMORY;
    d->trailer = &d->xref.trailer;
    const Obj *enc = obj_raw(d->trailer, "Encrypt");
    d->encrypt_num = enc->type == O_REF ? (int)enc->u.i : -1;
    if (enc->type != O_NULL) {
        int st = crypt_open(d, password);
        if (st) return st;
    }
    d->catalog = get(d, d->trailer, "Root");
    d->pages = get(d, d->catalog, "Pages");
    if (d->pages->type != O_DICT) return RIDA_ERR_FORMAT;
    return pages_open(d) ? RIDA_OK : RIDA_ERR_FORMAT;
}

static void forget(Doc *d) {
    k_free((void *)d->objs);
    d->objs = NULL;
    crypt_free(d->crypt);
    d->crypt = NULL;
    xref_free(&d->xref);
}

int doc_open(const RidaHost *host, const wchar_t *path, const char *password, Doc **out) {
    KFile *f = k_file_open(path);
    if (!f) return RIDA_ERR_IO;
    Doc *d = k_alloc(sizeof(*d));
    if (host) d->host = *host;
    d->file = f;
    d->size = k_file_size(f);
    d->cache = cache_new(CACHE_BUDGET);
    int st = RIDA_ERR_FORMAT;
    if (find_header(d)) {
        if (xref_read(d, &d->xref)) st = open_with(d, password);
        if (st == RIDA_ERR_FORMAT) {
            doc_log(d, "pdf: unusable cross-reference table, rebuilding it");
            forget(d);
            /* pointers into the old table may be cache keys */
            cache_free(d->cache);
            d->cache = cache_new(CACHE_BUDGET);
            if (d->repaired) { /* already scanned on the way here */
                d->xref = *d->repaired;
                k_free(d->repaired);
                d->repaired = NULL;
                st = open_with(d, password);
            } else if (xref_repair(d, &d->xref)) {
                st = open_with(d, password);
            }
        }
    }
    if (st) {
        doc_close(d);
        return st;
    }
    oc_open(d);
    *out = d;
    return RIDA_OK;
}

void doc_close(Doc *d) {
    if (!d) return;
    cache_free(d->cache);
    forget(d);
    if (d->repaired) {
        xref_free(d->repaired);
        k_free(d->repaired);
    }
    if (d->page_table) {
        for (int i = 0; i < d->page_count; i++) k_free(d->page_table[i]);
        k_free(d->page_table);
    }
    oc_free(d->oc);
    k_arena_free(&d->arena);
    k_file_close(d->file);
    k_free(d);
}
