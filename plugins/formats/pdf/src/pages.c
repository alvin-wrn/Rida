/* The page tree, walked by its counts so that only one branch is ever loaded. */
#include "doc.h"

#include <math.h>

#define MAX_DEPTH 64
#define MAX_PAGES 2000000
#define CONTENT_LIMIT ((size_t)256 << 20)

typedef struct Inherited {
    const Obj *resources, *media, *crop, *rotate;
} Inherited;

static void inherit(Doc *d, const Obj *node, Inherited *in) {
    const struct { const char *key; const Obj **slot; } keys[] = {
        {"Resources", &in->resources}, {"MediaBox", &in->media}, {"CropBox", &in->crop}, {"Rotate", &in->rotate}};
    for (int i = 0; i < K_COUNT(keys); i++) {
        const Obj *o = get(d, node, keys[i].key);
        if (o->type != O_NULL) *keys[i].slot = o;
    }
}

static int is_branch(Doc *d, const Obj *node) { return get(d, node, "Kids")->type == O_ARRAY; }

/* Pages below a node, by its word; damaged counts are worth nothing. */
static i64 count_of(Doc *d, const Obj *node) {
    if (!is_branch(d, node)) return node->type == O_DICT;
    return K_CLAMP(get_int(d, node, "Count", 0), 0, MAX_PAGES);
}

static const Obj *find_page(Doc *d, i64 index, Inherited *in) {
    const Obj *node = d->pages;
    for (int depth = 0; depth < MAX_DEPTH; depth++) {
        inherit(d, node, in);
        const Obj *kids = get(d, node, "Kids"), *next = NULL;
        if (kids->type != O_ARRAY) return index == 0 && node->type == O_DICT ? node : NULL;
        /* As many pages as children: then every child is a page and the one
         * wanted can be picked without loading its siblings. */
        if (count_of(d, node) == (i64)kids->n) {
            const Obj *kid = index < (i64)kids->n ? at(d, kids, (u32)index) : &obj_null;
            if (kid->type == O_DICT && !is_branch(d, kid)) {
                inherit(d, kid, in);
                return kid;
            }
        }
        for (u32 i = 0; i < kids->n && !next; i++) {
            const Obj *kid = at(d, kids, i);
            i64 n = count_of(d, kid);
            if (index < n) next = kid;
            else index -= n;
        }
        if (!next) return NULL;
        node = next;
    }
    return NULL;
}

/* Used when the counts make no sense. */
static i64 walk(Doc *d, const Obj *node, int depth, int *budget) {
    if (node->type != O_DICT || depth > MAX_DEPTH || --*budget < 0) return 0;
    const Obj *kids = get(d, node, "Kids");
    if (kids->type != O_ARRAY) return 1;
    i64 n = 0;
    for (u32 i = 0; i < kids->n; i++) n += walk(d, at(d, kids, i), depth + 1, budget);
    return n;
}

static void set_geometry(Doc *d, Page *p, const Inherited *in) {
    float media[4] = {0, 0, 612, 792}, crop[4];
    get_rect(d, in->media, media);
    if (!(media[2] - media[0] > 0.5f && media[3] - media[1] > 0.5f)) {
        media[0] = media[1] = 0;
        media[2] = 612;
        media[3] = 792;
    }
    memcpy(p->box, media, sizeof(media));
    if (get_rect(d, in->crop, crop)) {
        float r[4] = {K_MAX(media[0], crop[0]), K_MAX(media[1], crop[1]), K_MIN(media[2], crop[2]), K_MIN(media[3], crop[3])};
        if (r[2] - r[0] > 0.5f && r[3] - r[1] > 0.5f) memcpy(p->box, r, sizeof(r));
    }
    double unit = get_num(d, p->dict, "UserUnit", 1);
    float s = (float)(K_CLAMP(unit, 0.01, 1000.0) * 96 / 72);
    float x0 = p->box[0], y0 = p->box[1], x1 = p->box[2], y1 = p->box[3];
    s = K_MIN(s, 100000 / K_MAX(x1 - x0, y1 - y0));
    int turn = (int)(((obj_int(in->rotate, 0) / 90) % 4 + 4) % 4);
    p->rotate = turn * 90;
    p->w = (x1 - x0) * s;
    p->h = (y1 - y0) * s;
    if (turn & 1) {
        float t = p->w;
        p->w = p->h;
        p->h = t;
    }
    switch (turn) {
    case 0: p->to_css = k_mat(s, 0, 0, -s, -x0 * s, y1 * s); break;
    case 1: p->to_css = k_mat(0, s, s, 0, -y0 * s, -x0 * s); break;
    case 2: p->to_css = k_mat(-s, 0, 0, s, x1 * s, -y0 * s); break;
    default: p->to_css = k_mat(0, -s, -s, 0, y1 * s, x1 * s); break;
    }
    p->w = K_MAX(p->w, 1.0f);
    p->h = K_MAX(p->h, 1.0f);
}

const Page *page_known(Doc *d, int index) {
    if (index < 0 || index >= d->page_count) return NULL;
    AcquireSRWLockShared(&d->page_lock);
    const Page *p = d->page_table[index];
    ReleaseSRWLockShared(&d->page_lock);
    return p;
}

const Page *page_get(Doc *d, int index) {
    const Page *have = page_known(d, index);
    if (have || index < 0 || index >= d->page_count) return have;
    Inherited in = {&obj_null, &obj_null, &obj_null, &obj_null};
    const Obj *dict = find_page(d, index, &in);
    if (!dict) return NULL;
    Page *p = k_alloc(sizeof(*p));
    p->dict = dict;
    p->resources = in.resources;
    set_geometry(d, p, &in);
    AcquireSRWLockExclusive(&d->page_lock);
    if (d->page_table[index]) k_free(p);
    else d->page_table[index] = p;
    have = d->page_table[index];
    ReleaseSRWLockExclusive(&d->page_lock);
    return have;
}

int pages_open(Doc *d) {
    int budget = MAX_PAGES;
    i64 n = get_int(d, d->pages, "Count", 0);
    for (int pass = 0; pass < 2; pass++) {
        if (pass || n < 1 || n > MAX_PAGES) n = walk(d, d->pages, 0, &budget);
        if (n < 1) return 0;
        k_free(d->page_table);
        d->page_count = (int)n;
        d->page_table = k_alloc((size_t)n * sizeof(*d->page_table));
        const Page *first = page_get(d, 0);
        if (!first) continue;
        d->def_w = first->w;
        d->def_h = first->h;
        return 1;
    }
    return 0;
}

int page_index(Doc *d, const Obj *ref) {
    if (ref->type == O_INT) return ref->u.i >= 0 && ref->u.i < d->page_count ? (int)ref->u.i : -1;
    if (ref->type != O_REF) return -1;
    i64 num = ref->u.i, index = 0;
    const Obj *node = resolve(d, ref);
    for (int depth = 0; depth < MAX_DEPTH; depth++) {
        const Obj *up = obj_raw(node, "Parent"), *parent = resolve(d, up), *kids = get(d, parent, "Kids");
        if (up->type != O_REF || kids->type != O_ARRAY) return node == d->pages && index < d->page_count ? (int)index : -1;
        int flat = count_of(d, parent) == (i64)kids->n;
        u32 i = 0;
        for (; i < kids->n; i++) {
            const Obj *k = &kids->u.a[i];
            if (k->type == O_REF && k->u.i == num) break;
            index += flat ? 1 : count_of(d, resolve(d, k));
        }
        if (i == kids->n) return -1;
        num = up->u.i;
        node = parent;
    }
    return -1;
}

/* ---- content ------------------------------------------------------------- */

static void *content_load(Doc *d, const Obj *key, int variant, void *ctx, size_t *size) {
    (void)variant, (void)ctx;
    KBuf *b = k_alloc(sizeof(*b));
    if (key->type == O_STREAM) {
        stream_decode(d, key, b, CONTENT_LIMIT, NULL, NULL);
    } else {
        const Obj *c = get(d, key, "Contents");
        if (c->type == O_STREAM) stream_decode(d, c, b, CONTENT_LIMIT, NULL, NULL);
        for (u32 i = 0; c->type == O_ARRAY && i < c->n && b->len < CONTENT_LIMIT; i++) {
            KBuf part = {0};
            stream_decode(d, at(d, c, i), &part, CONTENT_LIMIT, NULL, NULL);
            k_buf_append(b, part.data, part.len);
            k_buf_byte(b, '\n'); /* parts are separate tokens */
            k_buf_free(&part);
        }
    }
    *size = b->cap;
    return b;
}

static void content_free(void *p) {
    k_buf_free(p);
    k_free(p);
}

const KBuf *stream_content(Doc *d, const Obj *key, CacheItem **item) {
    static const CacheOps ops = {content_load, content_free};
    return cache_get(d, C_CONTENT, key, 0, &ops, NULL, item);
}

const KBuf *page_content(Doc *d, const Page *p, CacheItem **item) { return stream_content(d, p->dict, item); }
