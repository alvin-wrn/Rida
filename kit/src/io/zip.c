/* ZIP reader: stored and deflated entries, ZIP64 sizes. */
#include "kit/io.h"

typedef struct Entry {
    char *name;
    u64 offset, packed, size;
    int method, encrypted;
} Entry;

struct KZip {
    KFile *file;
    KArena arena;
    Entry *entries;
    int count;
    int *buckets, nbuckets; /* open addressing on the exact name */
};

static u64 le64(const u8 *p) { return k_le32(p) | (u64)k_le32(p + 4) << 32; }

static int read_directory(KZip *z) {
    u64 size = k_file_size(z->file);
    size_t tail = (size_t)K_MIN(size, 65557u);
    if (tail < 22) return 0;
    u8 *buf = k_alloc(tail);
    int found = -1;
    if (k_file_read(z->file, size - tail, buf, tail) == tail) {
        for (int i = (int)tail - 22; i >= 0 && found < 0; i--)
            if (k_le32(buf + i) == 0x06054b50) found = i;
    }
    if (found < 0) {
        k_free(buf);
        return 0;
    }
    u64 count = k_le16(buf + found + 10), dir_size = k_le32(buf + found + 12), dir_at = k_le32(buf + found + 16);
    if (found >= 20 && k_le32(buf + found - 20) == 0x07064b50) {
        u8 e[56];
        if (k_file_read(z->file, le64(buf + found - 12), e, 56) == 56 && k_le32(e) == 0x06064b50) {
            count = le64(e + 32);
            dir_size = le64(e + 40);
            dir_at = le64(e + 48);
        }
    }
    k_free(buf);
    if (dir_at > size || dir_size > size - dir_at || count > dir_size / 46) return 0;
    u8 *dir = k_try_alloc((size_t)dir_size + 1);
    if (!dir) return 0;
    if (k_file_read(z->file, dir_at, dir, (size_t)dir_size) != dir_size) {
        k_free(dir);
        return 0;
    }
    z->entries = k_arena_alloc(&z->arena, (size_t)count * sizeof(Entry));
    const u8 *p = dir, *end = dir + dir_size;
    while (z->count < (int)count && end - p >= 46 && k_le32(p) == 0x02014b50) {
        size_t nl = k_le16(p + 28), xl = k_le16(p + 30), cl = k_le16(p + 32);
        if ((size_t)(end - p) < 46 + nl + xl + cl) break;
        Entry *e = &z->entries[z->count++];
        e->encrypted = k_le16(p + 8) & 1;
        e->method = k_le16(p + 10);
        e->packed = k_le32(p + 20);
        e->size = k_le32(p + 24);
        e->offset = k_le32(p + 42);
        e->name = k_arena_strndup(&z->arena, (const char *)p + 46, nl);
        for (char *s = e->name; *s; s++)
            if (*s == '\\') *s = '/';
        for (const u8 *x = p + 46 + nl, *xe = x + xl; xe - x >= 4;) {
            size_t len = k_le16(x + 2);
            if (len > (size_t)(xe - x) - 4) break;
            if (k_le16(x) == 1) { /* ZIP64: only the saturated fields, in order */
                const u8 *v = x + 4, *ve = v + len;
                if (e->size == 0xffffffff && ve - v >= 8) e->size = le64(v), v += 8;
                if (e->packed == 0xffffffff && ve - v >= 8) e->packed = le64(v), v += 8;
                if (e->offset == 0xffffffff && ve - v >= 8) e->offset = le64(v);
            }
            x += 4 + len;
        }
        p += 46 + nl + xl + cl;
    }
    k_free(dir);
    return 1;
}

KZip *k_zip_open(const wchar_t *path) {
    KFile *f = k_file_open(path);
    if (!f) return NULL;
    KZip *z = k_alloc(sizeof(*z));
    z->file = f;
    if (!read_directory(z)) {
        k_zip_close(z);
        return NULL;
    }
    z->nbuckets = 16;
    while (z->nbuckets < z->count * 2) z->nbuckets *= 2;
    z->buckets = k_arena_alloc(&z->arena, (size_t)z->nbuckets * sizeof(int));
    for (int i = 0; i < z->count; i++) {
        const char *n = z->entries[i].name;
        u32 h = (u32)k_hash(n, strlen(n), 0) & (u32)(z->nbuckets - 1);
        while (z->buckets[h]) h = (h + 1) & (u32)(z->nbuckets - 1);
        z->buckets[h] = i + 1;
    }
    return z;
}

void k_zip_close(KZip *z) {
    if (!z) return;
    k_file_close(z->file);
    k_arena_free(&z->arena);
    k_free(z);
}

int k_zip_count(const KZip *z) { return z->count; }
const char *k_zip_name(const KZip *z, int i) { return z->entries[i].name; }
size_t k_zip_size(const KZip *z, int i) { return (size_t)z->entries[i].size; }

int k_zip_find(const KZip *z, const char *name) {
    u32 h = (u32)k_hash(name, strlen(name), 0) & (u32)(z->nbuckets - 1);
    for (; z->buckets[h]; h = (h + 1) & (u32)(z->nbuckets - 1))
        if (!strcmp(z->entries[z->buckets[h] - 1].name, name)) return z->buckets[h] - 1;
    for (int i = 0; i < z->count; i++)
        if (!k_stricmp(z->entries[i].name, name)) return i;
    return -1;
}

u8 *k_zip_read(KZip *z, int i, size_t *size) {
    if (size) *size = 0;
    if (i < 0 || i >= z->count) return NULL;
    const Entry *e = &z->entries[i];
    u8 h[30];
    if (e->encrypted || (e->method != 0 && e->method != 8)) return NULL;
    if (k_file_read(z->file, e->offset, h, 30) != 30 || k_le32(h) != 0x04034b50) return NULL;
    u64 at = e->offset + 30 + k_le16(h + 26) + k_le16(h + 28);
    if (at > k_file_size(z->file) || e->packed > k_file_size(z->file) - at) return NULL;
    u8 *packed = k_try_alloc((size_t)e->packed + 1);
    if (!packed) return NULL;
    if (k_file_read(z->file, at, packed, (size_t)e->packed) != e->packed) {
        k_free(packed);
        return NULL;
    }
    if (e->method == 0) {
        if (size) *size = (size_t)e->packed;
        return packed;
    }
    KBuf out = {0};
    /* The declared size is a hint, not to be trusted for a huge allocation. */
    k_buf_reserve(&out, (size_t)K_MIN(e->size, e->packed * 40 + 1024) + 1);
    int ok = k_inflate(packed, (size_t)e->packed, &out, (size_t)1 << 30);
    k_free(packed);
    if (!ok && !out.len) {
        k_buf_free(&out);
        return NULL;
    }
    k_buf_cstr(&out);
    if (size) *size = out.len;
    return out.data;
}
