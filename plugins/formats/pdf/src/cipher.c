/* MD5 (RFC 1321), SHA-384/512 (FIPS 180-4), RC4 and AES (FIPS 197). */
#include "cipher.h"

#include <math.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* ---- md5 ---------------------------------------------------------------- */

static u32 rotl(u32 v, int n) { return v << n | v >> (32 - n); }

static void md5_block(u32 h[4], const u8 *p) {
    static const u8 shifts[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
    u32 a = h[0], b = h[1], c = h[2], d = h[3];
    for (int i = 0; i < 64; i++) {
        u32 f;
        int g;
        switch (i >> 4) {
        case 0: f = (b & c) | (~b & d), g = i; break;
        case 1: f = (d & b) | (~d & c), g = (5 * i + 1) & 15; break;
        case 2: f = b ^ c ^ d, g = (3 * i + 5) & 15; break;
        default: f = c ^ (b | ~d), g = (7 * i) & 15; break;
        }
        /* the constants are defined as the bits of the sine */
        u32 k = (u32)(u64)floor(fabs(sin((double)i + 1)) * 4294967296.0);
        u32 t = a + f + k + k_le32(p + g * 4);
        a = d;
        d = c;
        c = b;
        b += rotl(t, shifts[i >> 4][i & 3]);
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
}

void md5(const void *data, size_t n, u8 out[16]) {
    u32 h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    const u8 *p = data;
    size_t left = n;
    u8 tail[128] = {0};
    for (; left >= 64; left -= 64, p += 64) md5_block(h, p);
    memcpy(tail, p, left);
    tail[left] = 0x80;
    size_t end = left < 56 ? 64 : 128;
    u64 bits = (u64)n * 8;
    for (int i = 0; i < 8; i++) tail[end - 8 + (size_t)i] = (u8)(bits >> (8 * i));
    for (size_t i = 0; i < end; i += 64) md5_block(h, tail + i);
    for (int i = 0; i < 16; i++) out[i] = (u8)(h[i / 4] >> (8 * (i % 4)));
}

/* ---- sha-512 ------------------------------------------------------------ */

static const u64 sha_k[80] = {
    0x428a2f98d728ae22ull, 0x7137449123ef65cdull, 0xb5c0fbcfec4d3b2full, 0xe9b5dba58189dbbcull, 0x3956c25bf348b538ull,
    0x59f111f1b605d019ull, 0x923f82a4af194f9bull, 0xab1c5ed5da6d8118ull, 0xd807aa98a3030242ull, 0x12835b0145706fbeull,
    0x243185be4ee4b28cull, 0x550c7dc3d5ffb4e2ull, 0x72be5d74f27b896full, 0x80deb1fe3b1696b1ull, 0x9bdc06a725c71235ull,
    0xc19bf174cf692694ull, 0xe49b69c19ef14ad2ull, 0xefbe4786384f25e3ull, 0x0fc19dc68b8cd5b5ull, 0x240ca1cc77ac9c65ull,
    0x2de92c6f592b0275ull, 0x4a7484aa6ea6e483ull, 0x5cb0a9dcbd41fbd4ull, 0x76f988da831153b5ull, 0x983e5152ee66dfabull,
    0xa831c66d2db43210ull, 0xb00327c898fb213full, 0xbf597fc7beef0ee4ull, 0xc6e00bf33da88fc2ull, 0xd5a79147930aa725ull,
    0x06ca6351e003826full, 0x142929670a0e6e70ull, 0x27b70a8546d22ffcull, 0x2e1b21385c26c926ull, 0x4d2c6dfc5ac42aedull,
    0x53380d139d95b3dfull, 0x650a73548baf63deull, 0x766a0abb3c77b2a8ull, 0x81c2c92e47edaee6ull, 0x92722c851482353bull,
    0xa2bfe8a14cf10364ull, 0xa81a664bbc423001ull, 0xc24b8b70d0f89791ull, 0xc76c51a30654be30ull, 0xd192e819d6ef5218ull,
    0xd69906245565a910ull, 0xf40e35855771202aull, 0x106aa07032bbd1b8ull, 0x19a4c116b8d2d0c8ull, 0x1e376c085141ab53ull,
    0x2748774cdf8eeb99ull, 0x34b0bcb5e19b48a8ull, 0x391c0cb3c5c95a63ull, 0x4ed8aa4ae3418acbull, 0x5b9cca4f7763e373ull,
    0x682e6ff3d6b2b8a3ull, 0x748f82ee5defb2fcull, 0x78a5636f43172f60ull, 0x84c87814a1f0ab72ull, 0x8cc702081a6439ecull,
    0x90befffa23631e28ull, 0xa4506cebde82bde9ull, 0xbef9a3f7b2c67915ull, 0xc67178f2e372532bull, 0xca273eceea26619cull,
    0xd186b8c721c0c207ull, 0xeada7dd6cde0eb1eull, 0xf57d4f7fee6ed178ull, 0x06f067aa72176fbaull, 0x0a637dc5a2c898a6ull,
    0x113f9804bef90daeull, 0x1b710b35131c471bull, 0x28db77f523047d84ull, 0x32caab7b40c72493ull, 0x3c9ebe0a15c9bebcull,
    0x431d67c49c100d4cull, 0x4cc5d4becb3e42b6ull, 0x597f299cfc657e2aull, 0x5fcb6fab3ad6faecull, 0x6c44198c4a475817ull};

static u64 rotr64(u64 v, int n) { return v >> n | v << (64 - n); }

static void sha512_block(u64 h[8], const u8 *p) {
    u64 w[80], s[8];
    for (int i = 0; i < 16; i++) w[i] = (u64)k_be32(p + i * 8) << 32 | k_be32(p + i * 8 + 4);
    for (int i = 16; i < 80; i++) {
        u64 a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (rotr64(a, 1) ^ rotr64(a, 8) ^ a >> 7) + w[i - 7] + (rotr64(b, 19) ^ rotr64(b, 61) ^ b >> 6);
    }
    memcpy(s, h, sizeof(s));
    for (int i = 0; i < 80; i++) {
        u64 e = s[4], a = s[0];
        u64 t1 = s[7] + (rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41)) + ((e & s[5]) ^ (~e & s[6])) + sha_k[i] + w[i];
        u64 t2 = (rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39)) + ((a & s[1]) ^ (a & s[2]) ^ (s[1] & s[2]));
        memmove(s + 1, s, 7 * sizeof(*s));
        s[4] += t1;
        s[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) h[i] += s[i];
}

void sha512(const void *data, size_t n, int bits, u8 *out) {
    static const u64 init512[8] = {0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull, 0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull,
                                   0x510e527fade682d1ull, 0x9b05688c2b3e6c1full, 0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull};
    static const u64 init384[8] = {0xcbbb9d5dc1059ed8ull, 0x629a292a367cd507ull, 0x9159015a3070dd17ull, 0x152fecd8f70e5939ull,
                                   0x67332667ffc00b31ull, 0x8eb44a8768581511ull, 0xdb0c2e0d64f98fa7ull, 0x47b5481dbefa4fa4ull};
    u64 h[8];
    const u8 *p = data;
    size_t left = n;
    u8 tail[256] = {0};
    memcpy(h, bits == 384 ? init384 : init512, sizeof(h));
    for (; left >= 128; left -= 128, p += 128) sha512_block(h, p);
    memcpy(tail, p, left);
    tail[left] = 0x80;
    size_t end = left < 112 ? 128 : 256;
    u64 len = (u64)n * 8;
    for (int i = 0; i < 8; i++) tail[end - 1 - (size_t)i] = (u8)(len >> (8 * i));
    for (size_t i = 0; i < end; i += 128) sha512_block(h, tail + i);
    for (int i = 0; i < bits / 8; i++) out[i] = (u8)(h[i / 8] >> (56 - 8 * (i % 8)));
}

/* ---- rc4 ---------------------------------------------------------------- */

void rc4(const u8 *key, int len, u8 *data, size_t n) {
    u8 s[256];
    u8 j = 0;
    if (len <= 0) return;
    for (int i = 0; i < 256; i++) s[i] = (u8)i;
    for (int i = 0; i < 256; i++) {
        j = (u8)(j + s[i] + key[i % len]);
        u8 t = s[i];
        s[i] = s[j];
        s[j] = t;
    }
    u8 a = 0, b = 0;
    for (size_t k = 0; k < n; k++) {
        a++;
        u8 x = s[a];
        b = (u8)(b + x);
        u8 y = s[b];
        s[a] = y;
        s[b] = x;
        data[k] ^= s[(u8)(x + y)];
    }
}

/* ---- aes ---------------------------------------------------------------- */

static u8 sbox[256], inv_sbox[256];
static u32 dec_table[256]; /* InvMixColumns of the inverse S-box, first column */
static INIT_ONCE tables_once = INIT_ONCE_STATIC_INIT;

static u8 xtime(u8 v) { return (u8)(v << 1 ^ (v & 0x80 ? 0x1b : 0)); }

static u8 mul(u8 a, u8 b) {
    u8 r = 0;
    for (; b; b >>= 1, a = xtime(a))
        if (b & 1) r ^= a;
    return r;
}

static BOOL CALLBACK make_tables(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o, (void)p, (void)c;
    u8 a = 1, b = 1; /* b is always the inverse of a: multiply by 3, divide by 3 */
    do {
        a = (u8)(a ^ xtime(a));
        b ^= (u8)(b << 1);
        b ^= (u8)(b << 2);
        b ^= (u8)(b << 4);
        if (b & 0x80) b ^= 0x09;
        u8 r = b;
        for (int i = 1; i < 5; i++) r ^= (u8)(b << i | b >> (8 - i));
        sbox[a] = (u8)(r ^ 0x63);
    } while (a != 1);
    sbox[0] = 0x63;
    for (int i = 0; i < 256; i++) inv_sbox[sbox[i]] = (u8)i;
    for (int i = 0; i < 256; i++) {
        u8 v = inv_sbox[i];
        dec_table[i] = (u32)mul(v, 14) << 24 | (u32)mul(v, 9) << 16 | (u32)mul(v, 13) << 8 | mul(v, 11);
    }
    return TRUE;
}

static u32 sub_word(u32 w) {
    return (u32)sbox[w >> 24] << 24 | (u32)sbox[w >> 16 & 255] << 16 | (u32)sbox[w >> 8 & 255] << 8 | sbox[w & 255];
}

static u32 rotr(u32 v, int n) { return v >> n | v << (32 - n); }

/* InvMixColumns through the table, which already undoes an S-box. */
static u32 inv_mix(u32 w) {
    return dec_table[sbox[w >> 24]] ^ rotr(dec_table[sbox[w >> 16 & 255]], 8) ^ rotr(dec_table[sbox[w >> 8 & 255]], 16) ^
           rotr(dec_table[sbox[w & 255]], 24);
}

void aes_init(Aes *a, const u8 *key, int key_len) {
    InitOnceExecuteOnce(&tables_once, make_tables, NULL, NULL);
    int nk = key_len / 4;
    a->rounds = nk + 6;
    int n = 4 * (a->rounds + 1);
    u8 rcon = 1;
    for (int i = 0; i < nk; i++) a->enc[i] = k_be32(key + i * 4);
    for (int i = nk; i < n; i++) {
        u32 t = a->enc[i - 1];
        if (i % nk == 0) {
            t = sub_word(rotr(t, 24)) ^ (u32)rcon << 24;
            rcon = xtime(rcon);
        } else if (nk > 6 && i % nk == 4) {
            t = sub_word(t);
        }
        a->enc[i] = a->enc[i - nk] ^ t;
    }
    for (int i = 0; i < n; i++) {
        u32 w = a->enc[n - 4 - i / 4 * 4 + i % 4];
        a->dec[i] = i < 4 || i >= n - 4 ? w : inv_mix(w);
    }
}

static void put32(u8 *p, u32 v) {
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

static void decrypt_block(const Aes *a, const u32 in[4], u32 out[4]) {
    u32 s[4], t[4];
    const u32 *k = a->dec;
    for (int i = 0; i < 4; i++) s[i] = in[i] ^ k[i];
    k += 4;
    for (int r = 1; r < a->rounds; r++, k += 4) {
        for (int i = 0; i < 4; i++)
            t[i] = dec_table[s[i] >> 24] ^ rotr(dec_table[s[(i + 3) & 3] >> 16 & 255], 8) ^
                   rotr(dec_table[s[(i + 2) & 3] >> 8 & 255], 16) ^ rotr(dec_table[s[(i + 1) & 3] & 255], 24) ^ k[i];
        memcpy(s, t, sizeof(s));
    }
    for (int i = 0; i < 4; i++)
        out[i] = ((u32)inv_sbox[s[i] >> 24] << 24 | (u32)inv_sbox[s[(i + 3) & 3] >> 16 & 255] << 16 |
                  (u32)inv_sbox[s[(i + 2) & 3] >> 8 & 255] << 8 | inv_sbox[s[(i + 1) & 3] & 255]) ^ k[i];
}

void aes_cbc_decrypt(const Aes *a, u8 iv[16], u8 *data, size_t n) {
    u32 prev[4], in[4], out[4];
    for (int i = 0; i < 4; i++) prev[i] = k_be32(iv + i * 4);
    for (; n >= 16; n -= 16, data += 16) {
        for (int i = 0; i < 4; i++) in[i] = k_be32(data + i * 4);
        decrypt_block(a, in, out);
        for (int i = 0; i < 4; i++) put32(data + i * 4, out[i] ^ prev[i]);
        memcpy(prev, in, sizeof(prev));
    }
    for (int i = 0; i < 4; i++) put32(iv + i * 4, prev[i]);
}

/* Only used on the short strings of the revision 6 key derivation. */
static void encrypt_block(const Aes *a, u8 s[16]) {
    u8 t[16];
    for (int r = 0; r <= a->rounds; r++) {
        if (r) {
            for (int c = 0; c < 4; c++)
                for (int i = 0; i < 4; i++) t[c * 4 + i] = sbox[s[(c + i) % 4 * 4 + i]];
            for (int c = 0; c < 4 && r < a->rounds; c++) {
                u8 *q = t + c * 4, all = (u8)(q[0] ^ q[1] ^ q[2] ^ q[3]), first = q[0];
                for (int i = 0; i < 4; i++) q[i] ^= (u8)(all ^ xtime((u8)(q[i] ^ (i < 3 ? q[i + 1] : first))));
            }
            memcpy(s, t, 16);
        }
        for (int i = 0; i < 16; i++) s[i] ^= (u8)(a->enc[r * 4 + i / 4] >> (24 - 8 * (i % 4)));
    }
}

void aes_cbc_encrypt(const Aes *a, u8 iv[16], u8 *data, size_t n) {
    for (; n >= 16; n -= 16, data += 16) {
        for (int i = 0; i < 16; i++) data[i] ^= iv[i];
        encrypt_block(a, data);
        memcpy(iv, data, 16);
    }
}
