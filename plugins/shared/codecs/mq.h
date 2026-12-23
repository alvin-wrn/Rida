/* The MQ arithmetic decoder that JBIG2 (T.88 annex E) and JPEG 2000 (T.800
 * annex C) share. Inline: both spend most of their time here. */
#ifndef CODECS_MQ_H
#define CODECS_MQ_H

#include "kit/base.h"

typedef u8 MqCtx; /* state << 1 | likely symbol */
typedef struct MqState { u16 qe; u8 likely, unlikely; } MqState;
extern const MqState mq_states[94];

typedef struct Mq {
    const u8 *p, *end;
    u32 a, c;
    int ct;
    int over; /* bytes invented after the end */
} Mq;

static inline void mq_byte(Mq *m) {
    /* Past the end the coder is fed ones, exactly as after a marker. */
    int left = m->end - m->p > 1;
    if (!left || (m->p[0] == 0xFF && m->p[1] > 0x8F)) {
        m->c += 0xFF00;
        m->ct = 8;
        if (m->over < 1 << 20) m->over++;
        return;
    }
    int stuffed = m->p[0] == 0xFF;
    m->p++;
    m->c += (u32)*m->p << (stuffed ? 9 : 8);
    m->ct = stuffed ? 7 : 8;
}

static inline void mq_init(Mq *m, const u8 *d, size_t n) {
    m->p = d, m->end = d + n;
    m->over = 0;
    m->c = (n ? (u32)*d : 0xFFu) << 16;
    mq_byte(m);
    m->c <<= 7;
    m->ct -= 7;
    m->a = 0x8000;
}

static inline int mq_decode(Mq *m, MqCtx *ctx) {
    const MqState *s = &mq_states[*ctx];
    int bit = *ctx & 1;
    u32 qe = s->qe;
    m->a -= qe;
    if (m->c >> 16 < qe) {
        if (m->a < qe) *ctx = s->likely;
        else bit ^= 1, *ctx = s->unlikely;
        m->a = qe;
    } else {
        m->c -= qe << 16;
        if (m->a & 0x8000) return bit;
        if (m->a < qe) bit ^= 1, *ctx = s->unlikely;
        else *ctx = s->likely;
    }
    do {
        if (!m->ct) mq_byte(m);
        m->a <<= 1;
        m->c <<= 1;
        m->ct--;
    } while (!(m->a & 0x8000));
    return bit;
}

/* The end was reached long ago: what comes out is not data any more. */
static inline int mq_eof(const Mq *m) { return m->over > 64; }

#endif
