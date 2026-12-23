#include "lsbits.h"

void k_code_single(KCode *c, KArena *a, int symbol) {
    memset(c, 0, sizeof(*c));
    c->fast = k_arena_alloc(a, sizeof(u16));
    c->fast[0] = (u16)(symbol << 4);
}

int k_code_build(KCode *c, KArena *a, const u8 *len, int n) {
    int offs[17], next[17], used = 0, last = 0, longest = 0, left = 1;
    memset(c, 0, sizeof(*c));
    for (int i = 0; i < n; i++) {
        if (!len[i]) continue;
        c->count[len[i]]++;
        used++;
        last = i;
    }
    if (used == 1) return k_code_single(c, a, last), 1;
    offs[1] = next[1] = 0;
    for (int l = 1; l < 16; l++) {
        left = left * 2 - c->count[l];
        if (left < 0) return 0;
        if (c->count[l]) longest = l;
        offs[l + 1] = offs[l] + c->count[l];
        next[l + 1] = (next[l] + c->count[l]) << 1;
    }
    if (left) return 0;
    c->bits = K_MIN(longest, K_CODE_BITS);
    c->fast = k_arena_alloc(a, sizeof(u16) << c->bits);
    if (longest > c->bits) {
        c->symbol = k_arena_alloc(a, (size_t)used * sizeof(u16));
        memset(c->fast, 0xFF, sizeof(u16) << c->bits);
    }
    for (int i = 0; i < n; i++) {
        int l = len[i], rev = 0;
        if (!l) continue;
        if (c->symbol) c->symbol[offs[l]++] = (u16)i;
        int code = next[l]++;
        if (l > c->bits) continue;
        for (int k = 0; k < l; k++) rev |= (code >> k & 1) << (l - 1 - k);
        for (; rev < 1 << c->bits; rev += 1 << l) c->fast[rev] = (u16)(i << 4 | l);
    }
    return 1;
}