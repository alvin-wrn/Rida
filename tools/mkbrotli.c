/*
 * Writes kit/src/io/brotli_data.c, the static dictionary and the word
 * transformations of Brotli, from the text of RFC 7932:
 *
 *     mkbrotli rfc7932.txt kit/src/io/brotli_data.c
 *
 * Both are checked against the lengths and CRC-32 given there. The words go
 * from the longest to the shortest, which packs better: short ones are often
 * found inside long ones. The deflate encoder looks for the cheapest way to
 * write every block instead of the fastest, since it runs once in a lifetime.
 */
#include "kit/io.h"

#include <stdio.h>
#include <stdlib.h>

enum { WINDOW = 32768, MAX_LEN = 258, ROUNDS = 40 };

static u32 crc32(const u8 *d, size_t n) {
    u32 c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *d++;
        for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

/* ---- reading the RFC -------------------------------------------------------- */

static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

/* Lines with nothing but hexadecimal digits. */
static void read_words(const char *s, const char *end, KBuf *out) {
    while (s < end) {
        size_t n = strcspn(s, "\r\n"), a = strspn(s, " "), k = a;
        while (k < n && hex(s[k]) >= 0) k++;
        if (k == n && n > a && (n - a) % 2 == 0)
            for (; a < n; a += 2) k_buf_byte(out, (u8)(hex(s[a]) << 4 | hex(s[a + 1])));
        s += n;
        s += strspn(s, "\r\n");
    }
}

static const char *quoted(const char *s, KBuf *out) {
    for (s++; *s && *s != '"'; s++) {
        int c = *s;
        if (c == '\\') {
            c = *++s;
            if (c == 'n') c = '\n';
            else if (c == 't') c = '\t';
            else if (c == 'x') c = hex(s[1]) << 4 | hex(s[2]), s += 2;
        }
        k_buf_byte(out, (u8)c);
    }
    k_buf_byte(out, 0);
    return s + 1;
}

static int transform_id(const char *s) {
    if (!strncmp(s, "FermentFirst", 12)) return 1;
    if (!strncmp(s, "FermentAll", 10)) return 2;
    if (!strncmp(s, "OmitFirst", 9)) return 2 + s[9] - '0';
    if (!strncmp(s, "OmitLast", 8)) return 11 + s[8] - '0';
    return 0;
}

/* `12   ""   OmitLast1   ""` becomes: prefix, 0, transform, suffix, 0. */
static void read_transforms(const char *s, const char *end, KBuf *out) {
    for (int id = 0; s < end && id < 121;) {
        const char *q = s + strspn(s, " ");
        size_t n = strcspn(s, "\r\n");
        if (q > s && atoi(q) == id && *q >= '0' && *q <= '9' && q[strspn(q, "0123456789 ")] == '"') {
            q = quoted(q + strspn(q, "0123456789 "), out);
            q += strspn(q, " ");
            k_buf_byte(out, (u8)transform_id(q));
            quoted(strchr(q, '"'), out);
            id++;
        }
        s += n;
        s += strspn(s, "\r\n");
    }
}

/* ---- deflate ---------------------------------------------------------------- */

typedef struct Match { u16 len, dist; } Match; /* dist reaches at least len */
typedef struct Codes { u8 lit[288], dist[32]; } Codes;
typedef struct Freq { u32 lit[288], dist[32]; } Freq;
typedef struct Step { u16 len, dist; } Step; /* dist 0: a literal */

static const u16 len_base[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const u8 len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const u16 dist_base[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                  193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};

static int len_code(int len) {
    int i = 28;
    while (len < len_base[i]) i--;
    return i;
}
static int dist_code(int dist) {
    int i = 29;
    while (dist < dist_base[i]) i--;
    return i;
}
static int dist_extra(int code) { return code < 4 ? 0 : code / 2 - 1; }

static u8 *data;
static int size;
static Match **found; /* for each place, longer and longer matches at the shortest distance */
static int *nfound;

static void find_matches(void) {
    int *head = malloc(65536 * 256 * sizeof(int)), *prev = malloc((size_t)size * sizeof(int));
    found = k_alloc((size_t)size * sizeof(*found));
    nfound = k_alloc((size_t)size * sizeof(*nfound));
    if (!head || !prev) exit(3);
    for (int i = 0; i < 65536 * 256; i++) head[i] = -1;
    for (int i = 0; i + 3 <= size; i++) {
        u32 h = k_be24(data + i);
        int best = 2, cap = 0, max = K_MIN(MAX_LEN, size - i);
        for (int at = head[h]; at >= 0 && i - at <= WINDOW && best < max; at = prev[at]) {
            int n = 3;
            while (n < max && data[at + n] == data[i + n]) n++;
            if (n <= best) continue;
            Match m = {(u16)n, (u16)(i - at)};
            K_PUSH(found[i], nfound[i], cap, m);
            best = n;
        }
        prev[i] = head[h];
        head[h] = i;
    }
    free(head);
    free(prev);
}

/* Huffman code lengths; frequencies are flattened until none is too long. */
static void code_lengths(const u32 *freq, unsigned count, int limit, u8 *len) {
    u32 f[600];
    int parent[600], alive[600];
    for (int shift = 0;; shift++) {
        int n = (int)count, nodes = n, live = 0;
        for (int i = 0; i < n; i++) {
            f[i] = freq[i] ? (freq[i] >> shift) + 1 : 0;
            if (f[i]) alive[live++] = i;
        }
        memset(len, 0, count);
        if (live == 1) len[alive[0]] = 1;
        if (live < 2) return;
        while (live > 1) {
            int pick[2];
            for (int k = 0; k < 2; k++) {
                int b = 0;
                for (int i = 1; i < live; i++)
                    if (f[alive[i]] < f[alive[b]]) b = i;
                pick[k] = alive[b];
                alive[b] = alive[--live];
            }
            f[nodes] = f[pick[0]] + f[pick[1]];
            parent[pick[0]] = parent[pick[1]] = nodes;
            alive[live++] = nodes++;
        }
        int longest = 0;
        for (int i = 0; i < n; i++) {
            if (!f[i]) continue;
            int l = 0;
            for (int k = i; k != nodes - 1; k = parent[k]) l++;
            len[i] = (u8)l;
            longest = K_MAX(longest, l);
        }
        if (longest <= limit) return;
    }
}

typedef struct Out { KBuf b; u32 acc; int n; } Out;

static void put(Out *o, u32 v, int n) {
    o->acc |= v << o->n;
    o->n += n;
    while (o->n >= 8) {
        k_buf_byte(&o->b, (u8)o->acc);
        o->acc >>= 8;
        o->n -= 8;
    }
}

static void put_code(Out *o, const u8 *len, int n, int symbol) {
    u32 code = 0, rev = 0;
    for (int i = 0; i < n; i++)
        if (len[i] && (len[i] < len[symbol] || (len[i] == len[symbol] && i < symbol))) code += 1u << (15 - len[i]);
    code >>= 15 - len[symbol];
    for (int i = 0; i < len[symbol]; i++) rev |= (code >> i & 1) << (len[symbol] - 1 - i);
    put(o, rev, len[symbol]);
}

/* Writes the tables of a block and returns their size in bits; `o` may be NULL. */
static int tables(const Codes *c, Out *o) {
    static const u8 order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    static const u8 extra[3] = {2, 3, 7};
    u8 all[320], sym[320], arg[320], len[19];
    u32 freq[19] = {0};
    int nlit = 286, ndist = 30, n = 0, bits = 14, nlen = 19;
    while (nlit > 257 && !c->lit[nlit - 1]) nlit--;
    while (ndist > 1 && !c->dist[ndist - 1]) ndist--;
    memcpy(all, c->lit, (size_t)nlit);
    memcpy(all + nlit, c->dist, (size_t)ndist);
    for (int i = 0; i < nlit + ndist;) {
        int run = 1, v = all[i];
        while (i + run < nlit + ndist && all[i + run] == v) run++;
        if (!v && run >= 3) {
            run = K_MIN(run, 138);
            sym[n] = run > 10 ? 18 : 17;
            arg[n++] = (u8)(run - (run > 10 ? 11 : 3));
        } else {
            sym[n] = (u8)v;
            arg[n++] = 0;
            int left = v ? run - 1 : 0;
            run = 1;
            for (; left >= 3; n++) {
                int k = K_MIN(left, 6);
                sym[n] = 16;
                arg[n] = (u8)(k - 3);
                left -= k;
                run += k;
            }
        }
        i += run;
    }
    for (int i = 0; i < n; i++) freq[sym[i]]++;
    code_lengths(freq, 19, 7, len);
    while (nlen > 4 && !len[order[nlen - 1]]) nlen--;
    bits += nlen * 3;
    for (int i = 0; i < n; i++) bits += len[sym[i]] + (sym[i] > 15 ? extra[sym[i] - 16] : 0);
    if (!o) return bits;
    put(o, (u32)nlit - 257, 5);
    put(o, (u32)ndist - 1, 5);
    put(o, (u32)nlen - 4, 4);
    for (int i = 0; i < nlen; i++) put(o, len[order[i]], 3);
    for (int i = 0; i < n; i++) {
        put_code(o, len, 19, sym[i]);
        if (sym[i] > 15) put(o, arg[i], extra[sym[i] - 16]);
    }
    return bits;
}

static void count(const Step *s, int n, int at, Freq *f) {
    memset(f, 0, sizeof(*f));
    f->lit[256] = 1;
    for (int i = 0; i < n; i++) {
        if (s[i].dist) f->lit[257 + len_code(s[i].len)]++, f->dist[dist_code(s[i].dist)]++;
        else f->lit[data[at]]++;
        at += s[i].len;
    }
}

static int block_bits(const Freq *f, Codes *c) {
    memset(c, 0, sizeof(*c));
    code_lengths(f->lit, 286, 15, c->lit);
    code_lengths(f->dist, 30, 15, c->dist);
    int bits = 3 + tables(c, NULL);
    for (int i = 0; i < 286; i++) bits += (int)f->lit[i] * (c->lit[i] + (i > 256 ? len_extra[i - 257] : 0));
    for (int i = 0; i < 30; i++) bits += (int)f->dist[i] * (c->dist[i] + dist_extra(i));
    return bits;
}

/* The cheapest steps from `a` to `b` if codes had these lengths. */
static int cheapest(int a, int b, const Codes *c, Step *out) {
    int n = b - a, steps = 0, lencost[MAX_LEN + 1], distcost[30];
    int *cost = k_alloc((size_t)(n + 1) * sizeof(*cost));
    Step *from = k_alloc((size_t)(n + 1) * sizeof(*from));
    for (int l = 3; l <= MAX_LEN; l++) lencost[l] = (c->lit[257 + len_code(l)] ? c->lit[257 + len_code(l)] : 13) + len_extra[len_code(l)];
    for (int d = 0; d < 30; d++) distcost[d] = (c->dist[d] ? c->dist[d] : 13) + dist_extra(d);
    for (int i = 1; i <= n; i++) cost[i] = 1 << 30;
    for (int i = 0; i < n; i++) {
        int k = cost[i] + (c->lit[data[a + i]] ? c->lit[data[a + i]] : 13), l = 3;
        if (k < cost[i + 1]) cost[i + 1] = k, from[i + 1].len = 1, from[i + 1].dist = 0;
        for (int m = 0; m < nfound[a + i]; m++) {
            Match f = found[a + i][m];
            int d = cost[i] + distcost[dist_code(f.dist)];
            for (; l <= f.len && i + l <= n; l++)
                if (d + lencost[l] < cost[i + l]) cost[i + l] = d + lencost[l], from[i + l].len = (u16)l, from[i + l].dist = f.dist;
        }
    }
    for (int i = n; i > 0; i -= from[i].len) steps++;
    for (int i = n, k = steps; i > 0; i -= from[i].len) out[--k] = from[i];
    k_free(cost);
    k_free(from);
    return steps;
}

static int optimise(int a, int b, Codes *best, Step *steps, int *nsteps) {
    Codes c;
    Freq f;
    Step *t = k_alloc((size_t)(b - a) * sizeof(*t));
    int bits = 1 << 30;
    memset(c.lit, 8, sizeof(c.lit));
    memset(c.dist, 5, sizeof(c.dist));
    for (int r = 0; r < ROUNDS; r++) {
        int n = cheapest(a, b, &c, t);
        count(t, n, a, &f);
        int k = block_bits(&f, &c);
        if (k >= bits) continue;
        bits = k;
        *best = c;
        *nsteps = n;
        memcpy(steps, t, (size_t)n * sizeof(*t));
    }
    k_free(t);
    return bits;
}

/* Cuts where two sets of codes cost less than one. */
static void split(const Step *s, int n, int at, int *cuts, int *ncuts) {
    Codes c;
    Freq f;
    count(s, n, at, &f);
    int whole = block_bits(&f, &c), best = whole, where = 0, cut = 0, pos = at;
    for (int i = 0, next = 0; i < n; i++) {
        if (i == next && i) {
            count(s, i, at, &f);
            int k = block_bits(&f, &c);
            count(s + i, n - i, pos, &f);
            k += block_bits(&f, &c);
            if (k < best) best = k, where = i, cut = pos;
        }
        if (i == next) next += K_MAX(n / 40, 200);
        pos += s[i].len;
    }
    if (!where) return;
    split(s, where, at, cuts, ncuts);
    cuts[(*ncuts)++] = cut;
    split(s + where, n - where, cut, cuts, ncuts);
}

static void deflate(Out *o) {
    int cuts[256], n = 0, steps;
    Step *s = k_alloc((size_t)size * sizeof(*s));
    Codes c;
    find_matches();
    optimise(0, size, &c, s, &steps);
    split(s, steps, 0, cuts, &n);
    cuts[n++] = size;
    for (int i = 0, a = 0; i < n; a = cuts[i++]) {
        printf("block %d..%d: %d bits\n", a, cuts[i], optimise(a, cuts[i], &c, s, &steps));
        put(o, i == n - 1, 1);
        put(o, 2, 2);
        tables(&c, o);
        for (int k = 0, at = a; k < steps; at += s[k++].len) {
            if (!s[k].dist) {
                put_code(o, c.lit, 286, data[at]);
                continue;
            }
            int l = len_code(s[k].len), d = dist_code(s[k].dist);
            put_code(o, c.lit, 286, 257 + l);
            put(o, (u32)(s[k].len - len_base[l]), len_extra[l]);
            put_code(o, c.dist, 30, d);
            put(o, (u32)(s[k].dist - dist_base[d]), dist_extra(d));
        }
        put_code(o, c.lit, 286, 256);
    }
    put(o, 0, 7);
    k_free(s);
}

/* ---- */

int main(int argc, char **argv) {
    static const u8 bits[25] = {0, 0, 0, 0, 10, 10, 11, 11, 10, 10, 10, 10, 10, 9, 9, 8, 7, 7, 8, 7, 7, 6, 6, 5, 5};
    if (argc < 3) return puts("mkbrotli rfc7932.txt output.c"), 2;
    size_t n;
    wchar_t *in = k_utf8_to_wide(argv[1]), *to = k_utf8_to_wide(argv[2]);
    char *t = (char *)k_file_load(in, &n);
    if (!t) return puts("cannot read the RFC"), 1;
    const char *a = strstr(t, "\nAppendix A.  Static"), *b = strstr(t, "\nAppendix B.  List"), *c = strstr(t, "\nAppendix C.  Comp");
    if (!a || !b || !c) return puts("that is not RFC 7932"), 1;
    KBuf words = {0}, forms = {0}, all = {0}, back = {0}, src = {0};
    read_words(a, b, &words);
    read_transforms(b, c, &forms);
    printf("words %u bytes, crc %08x; transforms %u bytes, crc %08x\n", (unsigned)words.len, crc32(words.data, words.len), (unsigned)forms.len,
           crc32(forms.data, forms.len));
    if (words.len != 122784 || crc32(words.data, words.len) != 0x5136cb04 || forms.len != 648 || crc32(forms.data, forms.len) != 0x3d965f81)
        return puts("they do not match the RFC"), 1;
    size_t end = words.len;
    for (int l = 24; l >= 4; l--) {
        end -= (size_t)l << bits[l];
        k_buf_append(&all, words.data + end, (size_t)l << bits[l]);
    }
    k_buf_append(&all, forms.data, forms.len);
    data = all.data;
    size = (int)all.len;
    Out o = {{NULL, 0, 0}, 0, 0};
    deflate(&o);
    if (!k_inflate(o.b.data, o.b.len, &back, 0) || back.len != all.len || memcmp(back.data, all.data, all.len)) return puts("wrong deflate"), 1;
    printf("%u bytes packed\n", (unsigned)o.b.len);

    k_buf_fmt(&src, "/* Written by tools/mkbrotli.c: %u bytes of words and transformations of RFC 7932\n"
                    " * as raw deflate, %u bytes, in little endian numbers. */\n#include \"brotli.h\"\n\nconst size_t k_brotli_packed = %u;\nconst u64 k_brotli_data[%u] = {",
              (unsigned)all.len, (unsigned)o.b.len, (unsigned)o.b.len, (unsigned)(o.b.len + 7) / 8);
    while (o.b.len & 7) k_buf_byte(&o.b, 0);
    for (size_t i = 0; i < o.b.len; i += 8)
        k_buf_fmt(&src, "%s0x%x%08x,", i % 48 ? "" : "\n", k_le32(o.b.data + i + 4), k_le32(o.b.data + i));
    k_buf_str(&src, "\n};\n");
    if (!k_file_save(to, src.data, src.len)) return puts("cannot write"), 1;
    return 0;
}
