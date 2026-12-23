/* The standard security handler, revisions 2 to 6 (ISO 32000-2, 7.6). */
#include "cipher.h"
#include "doc.h"

typedef enum { M_NONE, M_RC4, M_AES128, M_AES256 } Method;

struct Crypt {
    u8 key[32];
    int key_len;
    Method strings, streams;
    int encrypt_metadata;
    Doc *doc;
    const Obj *filters; /* CF */
};

static const u8 padding[32] = {0x28, 0xBF, 0x4E, 0x5E, 0x4E, 0x75, 0x8A, 0x41, 0x64, 0x00, 0x4E, 0x56, 0xFF, 0xFA, 0x01, 0x08,
                               0x2E, 0x2E, 0x00, 0xB6, 0xD0, 0x68, 0x3E, 0x80, 0x2F, 0x0C, 0xA9, 0xFE, 0x64, 0x53, 0x69, 0x7A};

typedef struct Handler { /* the encryption dictionary */
    int r, key_len, encrypt_metadata;
    u32 perms;
    const Obj *o, *u, *oe, *ue, *id;
} Handler;

static void pad_password(const char *pw, u8 out[32]) {
    size_t n = K_MIN(strlen(pw), (size_t)32);
    memcpy(out, pw, n);
    memcpy(out + n, padding, 32 - n);
}

/* Algorithm 2. */
static void file_key(const Handler *h, const u8 pw[32], u8 key[32]) {
    KBuf b = {0};
    u8 dig[16], p[4] = {(u8)h->perms, (u8)(h->perms >> 8), (u8)(h->perms >> 16), (u8)(h->perms >> 24)};
    k_buf_append(&b, pw, 32);
    k_buf_append(&b, h->o->u.s, 32);
    k_buf_append(&b, p, 4);
    if (h->id->type == O_STRING) k_buf_append(&b, h->id->u.s, h->id->n);
    if (h->r >= 4 && !h->encrypt_metadata) k_buf_append(&b, "\xFF\xFF\xFF\xFF", 4);
    md5(b.data, b.len, dig);
    k_buf_free(&b);
    for (int i = 0; h->r >= 3 && i < 50; i++) md5(dig, (size_t)h->key_len, dig);
    memcpy(key, dig, (size_t)h->key_len);
}

/* Algorithms 4 to 6: is this the user password? */
static int check_user(const Handler *h, const u8 pw[32], u8 key[32]) {
    file_key(h, pw, key);
    if (h->r == 2) {
        u8 t[32];
        memcpy(t, padding, 32);
        rc4(key, h->key_len, t, 32);
        return !memcmp(t, h->u->u.s, 32);
    }
    KBuf b = {0};
    u8 dig[16];
    k_buf_append(&b, padding, 32);
    if (h->id->type == O_STRING) k_buf_append(&b, h->id->u.s, h->id->n);
    md5(b.data, b.len, dig);
    k_buf_free(&b);
    for (int i = 0; i < 20; i++) {
        u8 k[16];
        for (int j = 0; j < h->key_len; j++) k[j] = (u8)(key[j] ^ i);
        rc4(k, h->key_len, dig, 16);
    }
    return !memcmp(dig, h->u->u.s, 16);
}

/* Algorithm 7: the owner password decrypts the user password. */
static int check_owner(const Handler *h, const u8 pw[32], u8 key[32]) {
    u8 dig[16], user[32];
    md5(pw, 32, dig);
    for (int i = 0; h->r >= 3 && i < 50; i++) md5(dig, 16, dig);
    memcpy(user, h->o->u.s, 32);
    for (int i = h->r == 2 ? 0 : 19; i >= 0; i--) {
        u8 k[16];
        for (int j = 0; j < h->key_len; j++) k[j] = (u8)(dig[j] ^ i);
        rc4(k, h->key_len, user, 32);
    }
    return check_user(h, user, key);
}

/* Algorithm 2.B. Revision 5 stops after the first digest. */
static void hash_r6(int r, const char *pw, size_t n, const u8 *salt, const u8 *user_key, u8 out[32]) {
    u8 k[64], in[127 + 8 + 48];
    memcpy(in, pw, n);
    memcpy(in + n, salt, 8);
    if (user_key) memcpy(in + n + 8, user_key, 48);
    k_sha256(in, n + 8 + (user_key ? 48 : 0), k);
    int len = 32;
    if (r >= 6) {
        size_t unit = n + 64 + 48;
        u8 *e = k_alloc(unit * 64);
        for (int i = 0;; i++) {
            size_t one = n + (size_t)len + (user_key ? 48 : 0);
            memcpy(e, pw, n);
            memcpy(e + n, k, (size_t)len);
            if (user_key) memcpy(e + n + len, user_key, 48);
            for (size_t j = 1; j < 64; j++) memcpy(e + j * one, e, one);
            Aes a;
            u8 iv[16];
            aes_init(&a, k, 16);
            memcpy(iv, k + 16, 16);
            aes_cbc_encrypt(&a, iv, e, one * 64);
            int sum = 0;
            for (int j = 0; j < 16; j++) sum += e[j];
            switch (sum % 3) { /* the first 16 bytes as a number, modulo 3 */
            case 0: k_sha256(e, one * 64, k), len = 32; break;
            case 1: sha512(e, one * 64, 384, k), len = 48; break;
            default: sha512(e, one * 64, 512, k), len = 64; break;
            }
            if (i >= 63 && e[one * 64 - 1] <= i - 31) break;
        }
        k_free(e);
    }
    memcpy(out, k, 32);
}

/* Algorithm 2.A. */
static int check_256(const Handler *h, const char *pw, u8 key[32]) {
    size_t n = K_MIN(strlen(pw), (size_t)127);
    const u8 *o = (const u8 *)h->o->u.s, *u = (const u8 *)h->u->u.s;
    u8 dig[32], iv[16] = {0};
    const Obj *wrapped = NULL;
    hash_r6(h->r, pw, n, u + 32, NULL, dig);
    if (!memcmp(dig, u, 32)) {
        hash_r6(h->r, pw, n, u + 40, NULL, dig);
        wrapped = h->ue;
    } else {
        hash_r6(h->r, pw, n, o + 32, u, dig);
        if (memcmp(dig, o, 32)) return 0;
        hash_r6(h->r, pw, n, o + 40, u, dig);
        wrapped = h->oe;
    }
    if (wrapped->type != O_STRING || wrapped->n < 32) return 0;
    Aes a;
    aes_init(&a, dig, 32);
    memcpy(key, wrapped->u.s, 32);
    aes_cbc_decrypt(&a, iv, key, 32);
    return 1;
}

static int check(const Handler *h, const char *pw, u8 key[32]) {
    if (h->r >= 5) return check_256(h, pw, key);
    u8 padded[32];
    pad_password(pw, padded);
    if (check_user(h, padded, key) || check_owner(h, padded, key)) return 1;
    /* The old schemes know no Unicode: writers used one byte per letter. */
    char latin[33];
    size_t n = 0;
    int wide = 0;
    for (const char *s = pw; *s && n < sizeof(latin) - 1;) {
        u32 cp = k_utf8_next(&s, NULL);
        wide |= cp > 127;
        latin[n++] = cp < 256 ? (char)cp : '?';
    }
    latin[n] = 0;
    if (!wide) return 0;
    pad_password(latin, padded);
    return check_user(h, padded, key) || check_owner(h, padded, key);
}

static Method method(Crypt *c, const char *name) {
    if (!strcmp(name, "Identity") || !*name) return M_NONE;
    const char *cfm = obj_name(get(c->doc, get(c->doc, c->filters, name), "CFM"));
    if (!strcmp(cfm, "AESV2")) return M_AES128;
    if (!strcmp(cfm, "AESV3")) return M_AES256;
    return !strcmp(cfm, "V2") ? M_RC4 : M_NONE;
}

int crypt_open(Doc *d, const char *password) {
    const Obj *e = get(d, d->trailer, "Encrypt");
    if (e->type != O_DICT) return RIDA_ERR_FORMAT;
    if (!obj_is_name(get(d, e, "Filter"), "Standard")) return RIDA_ERR_UNSUPPORTED;
    int v = (int)get_int(d, e, "V", 0);
    Handler h;
    h.r = (int)get_int(d, e, "R", 0);
    h.o = get(d, e, "O");
    h.u = get(d, e, "U");
    h.oe = get(d, e, "OE");
    h.ue = get(d, e, "UE");
    h.id = at(d, get(d, d->trailer, "ID"), 0);
    h.perms = (u32)get_int(d, e, "P", 0);
    const Obj *em = get(d, e, "EncryptMetadata");
    h.encrypt_metadata = em->type != O_BOOL || em->u.i;
    if (v < 1 || v > 5 || v == 3 || h.r < 2 || h.r > 6) return RIDA_ERR_UNSUPPORTED;
    u32 need = h.r >= 5 ? 48 : 32;
    if (h.o->type != O_STRING || h.u->type != O_STRING || h.o->n < need || h.u->n < (h.r == 2 ? 32 : need == 48 ? 48 : 16))
        return RIDA_ERR_FORMAT;

    Crypt *c = k_alloc(sizeof(*c));
    c->doc = d;
    c->encrypt_metadata = h.encrypt_metadata;
    c->filters = get(d, e, "CF");
    int bits = (int)get_int(d, e, "Length", 40);
    if (v >= 4) {
        const Obj *stm = get(d, e, "StmF"), *str = get(d, e, "StrF");
        c->streams = method(c, obj_name(stm));
        c->strings = method(c, obj_name(str));
        bits = 128;
        if (v == 4 && (c->streams == M_RC4 || c->strings == M_RC4)) {
            /* here the length may be given in bytes or in bits */
            int n = (int)get_int(d, get(d, c->filters, obj_name(stm)), "Length", 16);
            bits = n < 40 ? n * 8 : n;
        }
    } else {
        c->streams = c->strings = M_RC4;
        if (v == 1) bits = 40;
    }
    h.key_len = c->key_len = h.r >= 5 ? 32 : K_CLAMP(bits / 8, 5, 16);
    d->crypt = NULL; /* nothing read so far was encrypted */
    if (!check(&h, "", c->key) && !(password && check(&h, password, c->key))) {
        k_free(c);
        return RIDA_ERR_PASSWORD;
    }
    d->crypt = c;
    return RIDA_OK;
}

void crypt_free(Crypt *c) { k_free(c); }

static size_t decrypt(const Crypt *c, Method m, int num, int gen, u8 *s, size_t n) {
    if (m == M_NONE) return n;
    u8 key[32], in[25];
    int len = c->key_len;
    if (m == M_AES256) {
        memcpy(key, c->key, 32);
    } else { /* algorithm 1: a key for every object */
        memcpy(in, c->key, (size_t)len);
        in[len] = (u8)num;
        in[len + 1] = (u8)(num >> 8);
        in[len + 2] = (u8)(num >> 16);
        in[len + 3] = (u8)gen;
        in[len + 4] = (u8)(gen >> 8);
        if (m == M_AES128) memcpy(in + len + 5, "sAlT", 4);
        md5(in, (size_t)len + (m == M_AES128 ? 9 : 5), key);
        len = K_MIN(len + 5, 16);
    }
    if (m == M_RC4) {
        rc4(key, len, s, n);
        return n;
    }
    if (n < 32) return 0; /* an IV and at least one block */
    Aes a;
    u8 iv[16];
    aes_init(&a, key, m == M_AES256 ? 32 : 16);
    memcpy(iv, s, 16);
    n = (n - 16) & ~(size_t)15;
    memmove(s, s + 16, n);
    aes_cbc_decrypt(&a, iv, s, n);
    int pad = s[n - 1];
    return pad >= 1 && pad <= 16 ? n - (size_t)pad : n;
}

size_t crypt_string(const Crypt *c, int num, int gen, u8 *s, size_t n) { return decrypt(c, c->strings, num, gen, s, n); }

size_t crypt_stream(const Crypt *c, int num, int gen, const char *filter, int is_metadata, u8 *s, size_t n) {
    Method m = c->streams;
    if (filter) m = method((Crypt *)c, filter);
    else if (is_metadata && !c->encrypt_metadata) m = M_NONE;
    return decrypt(c, m, num, gen, s, n);
}
