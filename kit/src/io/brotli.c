/* Brotli decompression (RFC 7932). Only WOFF 2 fonts need it: programs that do
 * not call it do not carry its dictionary. */
#include "brotli.h"
#include "kit/io.h"
#include "lsbits.h"

/* One of the three things a command is made of: literals, lengths, distances. */
typedef struct Kind {
    int types, type, before;
    u32 left; /* elements until the block type changes */
    KCode type_code, count_code;
} Kind;

typedef struct Brotli {
    KBits b;
    KArena mem; /* the codes of one meta-block */
    KBuf *out;
    size_t start;
    u8 *words; /* the dictionary, once it is needed */
    u16 forms[121];
    u32 window;
    int ring[4], last;
    u8 lut1[256], lut2[256];
} Brotli;

/* ---- prefix codes ---------------------------------------------------------- */

static int simple_code(Brotli *z, int alphabet, KCode *c) {
    static const u8 shape[5][4] = {{0}, {1, 1}, {1, 2, 2}, {2, 2, 2, 2}, {1, 2, 3, 3}};
    u8 len[704] = {0};
    int bits = 0, n = (int)k_bits_take(&z->b, 2) + 1, s[4];
    while (1 << bits < alphabet) bits++;
    for (int i = 0; i < n; i++) {
        s[i] = (int)k_bits_take(&z->b, bits);
        if (s[i] >= alphabet) return 0;
        for (int k = 0; k < i; k++)
            if (s[k] == s[i]) return 0;
    }
    if (n == 1) return k_code_single(c, &z->mem, s[0]), 1;
    int row = n < 4 ? n - 1 : 3 + (int)k_bits_take(&z->b, 1);
    for (int i = 0; i < n; i++) len[s[i]] = shape[row][i];
    return k_code_build(c, &z->mem, len, alphabet);
}

static int read_code(Brotli *z, int alphabet, KCode *c) {
    static const u8 order[18] = {1, 2, 3, 4, 0, 5, 17, 6, 16, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    static const u8 value[16] = {0, 4, 3, 2, 0, 4, 3, 1, 0, 4, 3, 2, 0, 4, 3, 5}, taken[4] = {2, 2, 2, 3};
    u8 len[704] = {0}, small[18] = {0};
    int skip = (int)k_bits_take(&z->b, 2), space = 32, used = 0;
    if (skip == 1) return simple_code(z, alphabet, c);
    for (int i = skip; i < 18 && space > 0; i++) {
        if (z->b.n < 4) k_bits_fill(&z->b);
        int v = (int)(z->b.acc & 15);
        k_bits_take(&z->b, taken[v & 3] + ((v & 7) == 7));
        small[order[i]] = value[v];
        if (value[v]) space -= 32 >> value[v], used++;
    }
    KCode lens;
    if ((space && used != 1) || !k_code_build(&lens, &z->mem, small, 18)) return 0;
    int before = 8, repeated = 0, run = 0, at = 0;
    for (space = 32768; at < alphabet && space > 0;) {
        int s = k_code_read(&z->b, &lens);
        if (s < 16) {
            run = 0;
            len[at++] = (u8)s;
            if (s) before = s, space -= 32768 >> s;
            continue;
        }
        int extra = s - 14, v = s == 16 ? before : 0, old;
        if (v != repeated) run = 0, repeated = v;
        old = run;
        if (run) run = (run - 2) << extra;
        run += (int)k_bits_take(&z->b, extra) + 3;
        if (run - old > alphabet - at) return 0;
        memset(len + at, v, (size_t)(run - old));
        at += run - old;
        if (v) space -= (run - old) << (15 - v);
    }
    return !space && !k_bits_done(&z->b) && k_code_build(c, &z->mem, len, alphabet);
}

static KCode *read_codes(Brotli *z, int n, int alphabet) {
    KCode *c = k_arena_alloc(&z->mem, (size_t)n * sizeof(*c));
    for (int i = 0; i < n; i++)
        if (!read_code(z, alphabet, &c[i])) return NULL;
    return c;
}

/* ---- the header of a meta-block ----------------------------------------------- */

static int read_count(KBits *b) { /* 1..256 */
    if (!k_bits_take(b, 1)) return 1;
    int n = (int)k_bits_take(b, 3);
    return 1 + (1 << n) + (int)k_bits_take(b, n);
}

static u32 block_length(Brotli *z, const Kind *k) {
    static const u16 base[26] = {1,   5,   9,   13,  17,  25,  33,  41,  49,  65,   81,   97,   113,
                                 145, 177, 209, 241, 305, 369, 497, 753, 1265, 2289, 4337, 8433, 16625};
    static const u8 extra[26] = {2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 7, 8, 9, 10, 11, 12, 13, 24};
    int s = k_code_read(&z->b, &k->count_code);
    return base[s] + k_bits_take(&z->b, extra[s]);
}

static int read_kind(Brotli *z, Kind *k) {
    memset(k, 0, sizeof(*k));
    k->types = read_count(&z->b);
    k->before = 1;
    k->left = 1u << 30; /* more than a meta-block has */
    if (k->types == 1) return 1;
    if (!read_code(z, k->types + 2, &k->type_code) || !read_code(z, 26, &k->count_code)) return 0;
    k->left = block_length(z, k);
    return 1;
}

static void next_block(Brotli *z, Kind *k) {
    if (k->types < 2) {
        k->left = 1u << 30;
        return;
    }
    int s = k_code_read(&z->b, &k->type_code), t = s == 0 ? k->before : s == 1 ? k->type + 1 : s - 2;
    if (t >= k->types) t -= k->types;
    k->before = k->type;
    k->type = t;
    k->left = block_length(z, k);
}

/* Which code to use for each block type and context. Returns how many there are. */
static int read_map(Brotli *z, u8 *map, int n) {
    int trees = read_count(&z->b), runs = 0;
    if (trees == 1) return 1;
    if (k_bits_take(&z->b, 1)) runs = (int)k_bits_take(&z->b, 4) + 1;
    KCode c;
    if (!read_code(z, trees + runs, &c)) return 0;
    for (int i = 0; i < n;) {
        int s = k_code_read(&z->b, &c);
        if (s && s <= runs) {
            int k = (1 << s) + (int)k_bits_take(&z->b, s);
            if (k > n - i) return 0;
            i += k; /* already zero */
        } else {
            map[i++] = (u8)(s ? s - runs : 0);
        }
        if (k_bits_done(&z->b)) return 0;
    }
    if (k_bits_take(&z->b, 1)) { /* move to front */
        u8 mtf[256];
        for (int i = 0; i < 256; i++) mtf[i] = (u8)i;
        for (int i = 0; i < n; i++) {
            int at = map[i];
            u8 v = map[i] = mtf[at];
            memmove(mtf + 1, mtf, (size_t)at);
            mtf[0] = v;
        }
    }
    return trees;
}

/* ---- dictionary ------------------------------------------------------------------ */

static int load_words(Brotli *z) {
    KBuf b = {0};
    k_inflate((const u8 *)k_brotli_data, k_brotli_packed, &b, 0);
    z->words = b.data;
    if (b.len != K_BROTLI_WORDS + K_BROTLI_FORMS) return 0;
    const u8 *s = b.data + K_BROTLI_WORDS;
    for (int i = 0; i < 121; i++) {
        z->forms[i] = (u16)(s - b.data - K_BROTLI_WORDS);
        s += strlen((const char *)s) + 2;
        s += strlen((const char *)s) + 1;
    }
    return 1;
}

static int capital(u8 *w, int left) { /* returns the bytes of the letter */
    if (w[0] < 0xC0) {
        if (w[0] >= 'a' && w[0] <= 'z') w[0] ^= 32;
        return 1;
    }
    if (w[0] < 0xE0) {
        if (left > 1) w[1] ^= 32;
        return 2;
    }
    if (left > 2) w[2] ^= 5;
    return 3;
}

/* Appends word `id` of the given length. Returns its final length, or -1. */
static int put_word(Brotli *z, int len, u32 id, u32 room) {
    static const u8 bits[25] = {0, 0, 0, 0, 10, 10, 11, 11, 10, 10, 10, 10, 10, 9, 9, 8, 7, 7, 8, 7, 7, 6, 6, 5, 5};
    if (len < 4 || len > 24 || id >> bits[len] > 120 || (!z->words && !load_words(z))) return -1;
    size_t at = 0;
    for (int l = 24; l > len; l--) at += (size_t)l << bits[l];
    const u8 *w = z->words + at + (id & ((1u << bits[len]) - 1)) * (u32)len;
    const u8 *form = z->words + K_BROTLI_WORDS + z->forms[id >> bits[len]];
    u8 t[64];
    int n = 0;
    while (*form) t[n++] = *form++;
    int kind = form[1], first = kind >= 3 && kind < 12 ? kind - 2 : 0, last = kind >= 12 ? kind - 11 : 0;
    len -= first + last;
    if (len > 0) {
        memcpy(t + n, w + first, (size_t)len);
        for (int i = 0; (kind == 1 && !i) || (kind == 2 && i < len);) i += capital(t + n + i, len - i);
        n += len;
    }
    for (form += 2; *form;) t[n++] = *form++;
    if ((u32)n > room) return -1;
    k_buf_append(z->out, t, (size_t)n);
    return n;
}

/* ---- the commands of a meta-block -------------------------------------------------- */

static void context_tables(Brotli *z) {
    for (int c = 0; c < 256; c++) {
        int alnum = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ? 2 : c >= 'a' && c <= 'z' ? 3 : c > ' ' && c < 127 ? 1 : 0;
        z->lut1[c] = (u8)(c >= 0xE0 ? 2 : alnum);
        z->lut2[c] = c == 0 ? 0 : c < 16 ? 1 : c < 64 ? 2 : c < 128 ? 3 : c < 192 ? 4 : c < 240 ? 5 : c < 255 ? 6 : 7;
    }
}

static int context(const Brotli *z, int mode, u8 p1, u8 p2) {
    static const u8 lut0[128] = {
        0,  0,  0,  0,  0,  0,  0,  0,  0,  4,  4,  0,  0,  4,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
        8,  12, 16, 12, 12, 20, 12, 16, 24, 28, 12, 12, 32, 12, 36, 12, 44, 44, 44, 44, 44, 44, 44, 44, 44, 44, 32, 32, 24, 40, 28, 12,
        12, 48, 52, 52, 52, 48, 52, 52, 52, 48, 52, 52, 52, 52, 52, 48, 52, 52, 52, 52, 52, 48, 52, 52, 52, 52, 52, 24, 12, 28, 12, 12,
        12, 56, 60, 60, 60, 56, 60, 60, 60, 56, 60, 60, 60, 60, 60, 56, 60, 60, 60, 60, 60, 56, 60, 60, 60, 60, 60, 24, 12, 28, 12, 0};
    switch (mode) {
    case 0: return p1 & 63;
    case 1: return p1 >> 2;
    case 2: return (p1 < 128 ? lut0[p1] : (p1 >= 0xC0 ? 2 : 0) | (p1 & 1)) | z->lut1[p2];
    default: return z->lut2[p1] << 3 | z->lut2[p2];
    }
}

static int commands(Brotli *z, u32 size) {
    static const u16 ins_base[24] = {0, 1, 2, 3, 4, 5, 6, 8, 10, 14, 18, 26, 34, 50, 66, 98, 130, 194, 322, 578, 1090, 2114, 6210, 22594};
    static const u8 ins_extra[24] = {0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9, 10, 12, 14, 24};
    static const u16 copy_base[24] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 18, 22, 30, 38, 54, 70, 102, 134, 198, 326, 582, 1094, 2118};
    static const u8 copy_extra[24] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9, 10, 24};
    static const u8 ins_group[11] = {0, 0, 0, 0, 8, 8, 0, 16, 8, 16, 16}, copy_group[11] = {0, 8, 0, 8, 0, 8, 16, 0, 16, 8, 16};
    static const int8_t near_step[12] = {-1, 1, -2, 2, -3, 3, -1, 1, -2, 2, -3, 3};
    Kind lit, cmd, dist;
    KBits *b = &z->b;
    if (!read_kind(z, &lit) || !read_kind(z, &cmd) || !read_kind(z, &dist)) return 0;
    int postfix = (int)k_bits_take(b, 2), direct = (int)k_bits_take(b, 4) << postfix;
    u8 mode[256], *lit_map = k_arena_alloc(&z->mem, 64 * 256), dist_map[4 * 256] = {0};
    for (int i = 0; i < lit.types; i++) mode[i] = (u8)k_bits_take(b, 2);
    int nlit = read_map(z, lit_map, 64 * lit.types), ndist = nlit ? read_map(z, dist_map, 4 * dist.types) : 0;
    if (!nlit || !ndist) return 0;
    KCode *lits = read_codes(z, nlit, 256), *cmds = lits ? read_codes(z, cmd.types, 704) : NULL;
    KCode *dists = cmds ? read_codes(z, ndist, 16 + direct + (48 << postfix)) : NULL;
    if (!dists) return 0;

    k_buf_reserve(z->out, size);
    size_t end = z->out->len + size;
    while (z->out->len < end) {
        if (!cmd.left) next_block(z, &cmd);
        cmd.left--;
        int s = k_code_read(b, &cmds[cmd.type]), g = s >> 6;
        int i = ins_group[g] + (s >> 3 & 7), c = copy_group[g] + (s & 7);
        u32 insert = ins_base[i] + k_bits_take(b, ins_extra[i]), copy = copy_base[c] + k_bits_take(b, copy_extra[c]);
        if (insert > end - z->out->len || k_bits_done(b)) return 0;
        u8 *q = z->out->data + z->out->len; /* there is room for the whole meta-block */
        size_t made = z->out->len - z->start;
        u8 p1 = made > 0 ? q[-1] : 0, p2 = made > 1 ? q[-2] : 0;
        z->out->len += insert;
        while (insert--) {
            if (!lit.left) next_block(z, &lit);
            lit.left--;
            u8 v = (u8)k_code_read(b, &lits[lit_map[lit.type * 64 + context(z, mode[lit.type], p1, p2)]]);
            p2 = p1;
            *q++ = p1 = v;
        }
        if (k_bits_done(b)) return 0;
        if (z->out->len == end) break;

        made = z->out->len - z->start;
        u32 far = (u32)K_MIN(made, z->window), d;
        int code = 0;
        if (s >= 128) {
            if (!dist.left) next_block(z, &dist);
            dist.left--;
            code = k_code_read(b, &dists[dist_map[dist.type * 4 + (int)K_MIN(copy - 2, 3u)]]);
        }
        if (code < 16) {
            int v = z->ring[(z->last - (code < 4 ? code : code >= 10)) & 3] + (code < 4 ? 0 : near_step[code - 4]);
            if (v <= 0) return 0;
            d = (u32)v;
        } else if (code < 16 + direct) {
            d = (u32)code - 15;
        } else {
            int k = code - direct - 16, bits = 1 + (k >> (postfix + 1)), high = k >> postfix;
            u32 off = ((2u + (high & 1)) << bits) - 4 + k_bits_take(b, bits);
            d = (off << postfix) + (u32)(k & ((1 << postfix) - 1)) + (u32)direct + 1;
        }
        u32 room = (u32)(end - z->out->len);
        if (d > far) {
            if (put_word(z, (int)K_MIN(copy, 99u), d - far - 1, room) < 0) return 0;
            continue;
        }
        if (copy > room) return 0;
        if (code) z->ring[++z->last & 3] = (int)d;
        const u8 *r = q - d;
        z->out->len += copy;
        while (copy--) *q++ = *r++;
    }
    return !k_bits_done(b);
}

/* ---- stream ---------------------------------------------------------------------------- */

static int raw_bytes(KBits *b, u32 n, KBuf *out) { /* `out` NULL: skips them */
    k_bits_take(b, b->n & 7);
    for (; n && b->n >= 8; n--) {
        u8 v = (u8)k_bits_take(b, 8);
        if (out) k_buf_byte(out, v);
    }
    if (k_bits_done(b) || n > (size_t)(b->end - b->p)) return 0;
    if (n) b->acc = 0; /* it may hold a piece of what is taken here */
    if (out) k_buf_append(out, b->p, n);
    b->p += n;
    return 1;
}

static int stream(Brotli *z, size_t limit) {
    KBits *b = &z->b;
    int bits = 16;
    if (k_bits_take(b, 1)) {
        int v = (int)k_bits_take(b, 3);
        if (v) {
            bits = 17 + v;
        } else {
            v = (int)k_bits_take(b, 3);
            if (v == 1) return 0; /* large windows are not part of the RFC */
            bits = v ? 8 + v : 17;
        }
    }
    z->window = (1u << bits) - 16;
    for (int last = 0; !last;) {
        last = (int)k_bits_take(b, 1);
        if (last && k_bits_take(b, 1)) break;
        int nibbles = (int)k_bits_take(b, 2) + 4;
        if (nibbles == 7) { /* data for others */
            if (k_bits_take(b, 1)) return 0;
            int bytes = (int)k_bits_take(b, 2);
            u32 skip = bytes ? k_bits_take(b, bytes * 8) + 1 : 0;
            if (!raw_bytes(b, skip, NULL)) return 0;
            continue;
        }
        u32 size = k_bits_take(b, nibbles * 4) + 1;
        if (k_bits_done(b) || size > limit - (z->out->len - z->start)) return 0;
        if (!last && k_bits_take(b, 1)) {
            if (!raw_bytes(b, size, z->out)) return 0;
            continue;
        }
        int ok = commands(z, size);
        k_arena_free(&z->mem);
        if (!ok) return 0;
    }
    return !k_bits_done(b);
}

int k_brotli(const u8 *src, size_t n, KBuf *out, size_t limit) {
    Brotli *z = k_alloc(sizeof(*z));
    static const int ring[4] = {16, 15, 11, 4};
    z->b.p = src;
    z->b.end = src + n;
    z->out = out;
    z->start = out->len;
    memcpy(z->ring, ring, sizeof(ring));
    z->last = 3;
    context_tables(z);
    int ok = stream(z, limit ? limit : (size_t)1 << 31);
    k_free(z->words);
    k_free(z);
    return ok;
}