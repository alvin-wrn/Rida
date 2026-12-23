/* What the Brotli decoder and its generated data share. */
#ifndef KIT_BROTLI_H
#define KIT_BROTLI_H

#include "kit/base.h"

/* The words of the dictionary, longest first, and after them each of the 121
 * transformations as: prefix, 0, kind, suffix, 0. Packed with deflate. */
enum { K_BROTLI_WORDS = 122784, K_BROTLI_FORMS = 648 };
extern const size_t k_brotli_packed;
extern const u64 k_brotli_data[];

#endif