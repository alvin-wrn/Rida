/*
 * Decoded pages and dictionaries, dropped least recently used first. The lock
 * covers only the table: a thread that finds an object being decoded by another
 * waits for that one, and everything else goes on in parallel.
 */
#include "djvu.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Entry {
    const CacheOps *ops;
    int key, refs, loading;
    void *value;
    size_t cost;
    u64 used;
    struct Entry *next;
} Entry;

struct Cache {
    SRWLOCK lock;
    CONDITION_VARIABLE changed;
    Entry *head;
    size_t total, budget;
    u64 clock;
};

Cache *cache_new(size_t budget) {
    Cache *c = k_alloc(sizeof(*c));
    InitializeSRWLock(&c->lock);
    InitializeConditionVariable(&c->changed);
    c->budget = budget;
    return c;
}

void cache_free(Cache *c) {
    if (!c) return;
    for (Entry *e = c->head; e;) {
        Entry *next = e->next;
        if (e->value) e->ops->unload(e->value);
        k_free(e);
        e = next;
    }
    k_free(c);
}

static void unlink_entry(Cache *c, Entry *e) {
    Entry **p = &c->head;
    while (*p != e) p = &(*p)->next;
    *p = e->next;
    c->total -= e->cost;
}

/* Unlinks what does not fit; the caller frees the list without the lock. */
static Entry *evict(Cache *c) {
    Entry *out = NULL;
    while (c->total > c->budget) {
        Entry *old = NULL;
        for (Entry *e = c->head; e; e = e->next)
            if (!e->refs && !e->loading && (!old || e->used < old->used)) old = e;
        if (!old) break;
        unlink_entry(c, old);
        old->next = out;
        out = old;
    }
    return out;
}

static void drop(Entry *e) {
    while (e) {
        Entry *next = e->next;
        e->ops->unload(e->value);
        k_free(e);
        e = next;
    }
}

void *cache_get(Cache *c, RidaDoc *d, const CacheOps *ops, int key, const volatile long *cancel) {
    AcquireSRWLockExclusive(&c->lock);
    Entry *e;
    for (;;) {
        for (e = c->head; e && (e->key != key || e->ops != ops); e = e->next) {}
        if (!e || !e->loading) break;
        /* If that thread is cancelled the entry vanishes and we take over. */
        SleepConditionVariableSRW(&c->changed, &c->lock, 20, 0);
        if (cancel && *cancel) {
            ReleaseSRWLockExclusive(&c->lock);
            return NULL;
        }
    }
    if (e) {
        e->refs++;
        e->used = ++c->clock;
        ReleaseSRWLockExclusive(&c->lock);
        return e->value;
    }
    e = k_alloc(sizeof(*e));
    e->ops = ops, e->key = key, e->loading = 1;
    e->next = c->head;
    c->head = e;
    ReleaseSRWLockExclusive(&c->lock);

    size_t cost = 0;
    void *value = ops->load(d, key, cancel, &cost);

    AcquireSRWLockExclusive(&c->lock);
    Entry *old = NULL;
    if (value) {
        e->value = value, e->cost = cost, e->loading = 0, e->refs = 1, e->used = ++c->clock;
        c->total += cost;
        old = evict(c);
    } else {
        unlink_entry(c, e);
    }
    ReleaseSRWLockExclusive(&c->lock);
    WakeAllConditionVariable(&c->changed);
    if (!value) k_free(e);
    drop(old);
    return value;
}

void cache_release(Cache *c, void *value) {
    if (!value) return;
    AcquireSRWLockExclusive(&c->lock);
    for (Entry *e = c->head; e; e = e->next)
        if (e->value == value) {
            e->refs--;
            break;
        }
    Entry *old = evict(c);
    ReleaseSRWLockExclusive(&c->lock);
    drop(old);
}
