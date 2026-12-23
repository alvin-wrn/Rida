/* Embedded fonts are scrambled with a key made from the book's identifier. */
#include "epub.h"

static u32 rol(u32 v, int n) { return v << n | v >> (32 - n); }

static void sha1(const u8 *data, size_t n, u8 out[20]) {
    u32 h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    u64 bits = (u64)n * 8;
    for (size_t at = 0; at < n + 9; at += 64) {
        u32 w[80] = {0};
        for (size_t i = 0; i < 64; i++) {
            u8 b = at + i < n ? data[at + i] : at + i == n ? 0x80 : 0;
            w[i / 4] |= (u32)b << (24 - i % 4 * 8);
        }
        if (at + 64 >= n + 9) {
            w[14] = (u32)(bits >> 32);
            w[15] = (u32)bits;
        }
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            u32 f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
            u32 k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
            u32 t = rol(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rol(b, 30);
            b = a;
            a = t;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }
    for (int i = 0; i < 20; i++) out[i] = (u8)(h[i / 4] >> (24 - i % 4 * 8));
}

void epub_idpf_key(const char *id, u8 key[20]) {
    KBuf b = {0};
    for (; *id; id++)
        if (*id != ' ' && *id != '\t' && *id != '\r' && *id != '\n') k_buf_byte(&b, (u8)*id);
    sha1(b.data ? b.data : (const u8 *)"", b.len, key);
    k_buf_free(&b);
}

int epub_adobe_key(const char *uuid, u8 key[16]) {
    int n = 0;
    if (!k_strnicmp(uuid, "urn:uuid:", 9)) uuid += 9;
    memset(key, 0, 16);
    for (; *uuid && n < 32; uuid++) {
        int c = *uuid | 32, v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) continue;
        key[n / 2] |= (u8)(v << (n & 1 ? 0 : 4));
        n++;
    }
    return n == 32;
}

void epub_deobfuscate(u8 *d, size_t n, const u8 *key, int size, size_t limit) {
    for (size_t i = 0; i < n && i < limit; i++) d[i] ^= key[i % (size_t)size];
}
