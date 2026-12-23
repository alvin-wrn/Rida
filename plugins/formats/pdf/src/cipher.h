/* The ciphers and digests PDF security handlers are built from. */
#ifndef PDF_CIPHER_H
#define PDF_CIPHER_H

#include "kit/base.h"

void md5(const void *data, size_t n, u8 out[16]);
/* bits: 384 or 512. Writes bits / 8 bytes. */
void sha512(const void *data, size_t n, int bits, u8 *out);
void rc4(const u8 *key, int key_len, u8 *data, size_t n);

typedef struct Aes {
    u32 enc[60], dec[60];
    int rounds;
} Aes;
void aes_init(Aes *a, const u8 *key, int key_len); /* 16 or 32 */
/* CBC over whole blocks, in place. `iv` is updated. */
void aes_cbc_decrypt(const Aes *a, u8 iv[16], u8 *data, size_t n);
void aes_cbc_encrypt(const Aes *a, u8 iv[16], u8 *data, size_t n);

#endif
