/* Fundamental types, memory and strings shared by the app and the plugins. */
#ifndef KIT_BASE_H
#define KIT_BASE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t i32;
typedef int64_t i64;

#define K_COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define K_MIN(a, b) ((a) < (b) ? (a) : (b))
#define K_MAX(a, b) ((a) > (b) ? (a) : (b))
#define K_CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#define K_PI 3.14159265358979323846

/* k_alloc / k_realloc never return NULL: they end the process if the system is
 * out of memory. Use k_try_alloc for any size that comes from a file. */
void *k_alloc(size_t size);               /* zeroed */
void *k_realloc(void *p, size_t size);
void *k_try_alloc(size_t size);           /* zeroed; NULL on failure or > 2 GB */
void k_free(void *p);
char *k_strdup(const char *s);
char *k_strndup(const char *s, size_t n);

/* Bump allocator: many small allocations, one free. Not thread safe. */
typedef struct KArenaBlock KArenaBlock;
typedef struct KArena {
    KArenaBlock *head;
    size_t total;
} KArena;
void *k_arena_alloc(KArena *a, size_t size); /* zeroed, 16-byte aligned */
char *k_arena_strndup(KArena *a, const char *s, size_t n);
char *k_arena_strdup(KArena *a, const char *s);
void k_arena_free(KArena *a);

/* Growable byte buffer. */
typedef struct KBuf {
    u8 *data;
    size_t len, cap;
} KBuf;
void k_buf_reserve(KBuf *b, size_t extra);
void k_buf_append(KBuf *b, const void *data, size_t n);
void k_buf_byte(KBuf *b, u8 v);
void k_buf_str(KBuf *b, const char *s);
void k_buf_fmt(KBuf *b, const char *fmt, ...);
void k_buf_utf8(KBuf *b, u32 cp);
char *k_buf_cstr(KBuf *b); /* terminates without counting the terminator */
void k_buf_free(KBuf *b);

/* Growable arrays: T *v; int n, cap;  K_PUSH(v, n, cap, value) */
#define K_GROW(v, n, cap)                                                       \
    do {                                                                       \
        if ((n) >= (cap)) {                                                    \
            (cap) = (cap) ? (cap) * 2 : 16;                                    \
            (v) = k_realloc((v), (size_t)(cap) * sizeof(*(v)));                \
        }                                                                      \
    } while (0)
#define K_PUSH(v, n, cap, value)                                               \
    do {                                                                       \
        K_GROW(v, n, cap);                                                     \
        (v)[(n)++] = (value);                                                  \
    } while (0)

/* UTF-8 / UTF-16. Invalid input decodes to U+FFFD and always advances. */
u32 k_utf8_next(const char **s, const char *end); /* end may be NULL */
int k_utf8_put(char out[4], u32 cp);
wchar_t *k_utf8_to_wide(const char *s);           /* free with k_free */
char *k_wide_to_utf8(const wchar_t *s);
char *k_utf16_to_utf8(const u8 *data, size_t bytes, int big_endian);

/* ASCII-only, locale independent. */
int k_stricmp(const char *a, const char *b);
int k_strnicmp(const char *a, const char *b, size_t n);
int k_ends_with_i(const char *s, const char *suffix);
double k_strtod(const char *s, const char **end);
void k_strlcpy(char *dst, const char *src, size_t size);

u64 k_hash(const void *data, size_t n, u64 seed);

static inline u16 k_be16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }
static inline u32 k_be24(const u8 *p) { return (u32)p[0] << 16 | (u32)p[1] << 8 | p[2]; }
static inline u32 k_be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static inline u16 k_le16(const u8 *p) { return (u16)(p[1] << 8 | p[0]); }
static inline u32 k_le32(const u8 *p) { return (u32)p[3] << 24 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0]; }

#endif
