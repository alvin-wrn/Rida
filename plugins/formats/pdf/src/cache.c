/*
 * Shared results of slow work. The lock only guards the bookkeeping: loading
 * happens outside it, and threads wanting the same thing wait for the one
 * already working on it instead of repeating the work.
 */
#include "doc.h"

#define BUCKETS 1024

struct CacheItem {
    CacheItem *chain;       /* hash bucket */
    CacheItem *prev, *next; /* least recently used first */
    const Obj *key;
    CacheKind kind;
    int variant, refs, ready;
    void *value;
    size_t size;
    void (*free)(void *value);
};

struct Cache {
    SRWLOCK lock;
    CONDITION_VARIABLE loaded;
    CacheItem *buckets[BUCKETS];
    CacheItem lru; /* sentinel of the circular list */
    size_t used, budget;
};

Cache *cache_new(size_t budget) {
    Cache *c = k_alloc(sizeof(*c));
    InitializeSRWLock(&c->lock);
    InitializeConditionVariable(&c->loaded);
    c->lru.prev = c->lru.next = &c->lru;
    c->budget = budget;
    return c;
}

static CacheItem **bucket(Cache *c, CacheKind kind, const Obj *key, int variant) {
    u64 h = ((u64)(uintptr_t)key >> 4) * 0x9E3779B97F4A7C15ull + (u64)kind * 131 + (u64)variant * 7919;
    return &c->buckets[(h ^ h >> 32) % BUCKETS];
}

static void unlink_lru(CacheItem *i) {
    i->prev->next = i->next;
    i->next->prev = i->prev;
}

static void append_lru(Cache *c, CacheItem *i) {
    i->prev = c->lru.prev;
    i->next = &c->lru;
    i->prev->next = i;
    c->lru.prev = i;
}

static CacheItem *find(Cache *c, CacheKind kind, const Obj *key, int variant) {
    CacheItem *i = *bucket(c, kind, key, variant);
    while (i && (i->key != key || i->kind != kind || i->variant != variant)) i = i->chain;
    return i;
}

static void destroy(CacheItem *i) {
    if (i->value) i->free(i->value);
    k_free(i);
}

/* Takes idle items out until the budget is met; returns them as a list, to be
 * destroyed without the lock. */
static CacheItem *evict(Cache *c) {
    CacheItem *dead = NULL;
    for (CacheItem *i = c->lru.next, *next; i != &c->lru && c->used > c->budget; i = next) {
        next = i->next;
        if (i->refs || !i->size) continue;
        CacheItem **p = bucket(c, i->kind, i->key, i->variant);
        while (*p != i) p = &(*p)->chain;
        *p = i->chain;
        unlink_lru(i);
        c->used -= i->size;
        i->chain = dead;
        dead = i;
    }
    return dead;
}

static void destroy_list(CacheItem *i) {
    while (i) {
        CacheItem *next = i->chain;
        destroy(i);
        i = next;
    }
}

void *cache_peek(Doc *d, CacheKind kind, const Obj *key, int variant, CacheItem **item) {
    Cache *c = d->cache;
    AcquireSRWLockExclusive(&c->lock);
    CacheItem *i = find(c, kind, key, variant);
    if (i && (!i->ready || !i->value)) i = NULL;
    if (i) {
        i->refs++;
        unlink_lru(i);
        append_lru(c, i);
    }
    ReleaseSRWLockExclusive(&c->lock);
    *item = i;
    return i ? i->value : NULL;
}

void *cache_get(Doc *d, CacheKind kind, const Obj *key, int variant, const CacheOps *ops, void *ctx, CacheItem **item) {
    Cache *c = d->cache;
    AcquireSRWLockExclusive(&c->lock);
    CacheItem *i = find(c, kind, key, variant);
    if (i) {
        i->refs++;
        while (!i->ready) SleepConditionVariableSRW(&c->loaded, &c->lock, INFINITE, 0);
        unlink_lru(i);
        append_lru(c, i);
        ReleaseSRWLockExclusive(&c->lock);
        *item = i;
        return i->value;
    }
    i = k_alloc(sizeof(*i));
    i->key = key;
    i->kind = kind;
    i->variant = variant;
    i->refs = 1;
    i->free = ops->free;
    CacheItem **b = bucket(c, kind, key, variant);
    i->chain = *b;
    *b = i;
    append_lru(c, i);
    ReleaseSRWLockExclusive(&c->lock);

    size_t size = 0;
    void *v = ops->load(d, key, variant, ctx, &size);

    AcquireSRWLockExclusive(&c->lock);
    i->value = v;
    i->size = size + sizeof(*i);
    i->ready = 1;
    c->used += i->size;
    CacheItem *dead = evict(c);
    ReleaseSRWLockExclusive(&c->lock);
    WakeAllConditionVariable(&c->loaded);
    destroy_list(dead);
    *item = i;
    return v;
}

void cache_release(Doc *d, CacheItem *i) {
    if (!i) return;
    Cache *c = d->cache;
    AcquireSRWLockExclusive(&c->lock);
    i->refs--;
    CacheItem *dead = evict(c);
    ReleaseSRWLockExclusive(&c->lock);
    destroy_list(dead);
}

void cache_free(Cache *c) {
    if (!c) return;
    for (CacheItem *i = c->lru.next, *next; i != &c->lru; i = next) {
        next = i->next;
        destroy(i);
    }
    k_free(c);
}
