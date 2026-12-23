/* Writing the JSON of the answers. Every field is always there: null is that
 * there is none. */
#ifndef APP_AI_TELL_H
#define APP_AI_TELL_H

#include "ai/share.h"

static inline void key(KBuf *b, const char *name) { k_buf_fmt(b, "%s\"%s\": ", b->len && b->data[b->len - 1] != '{' ? ", " : "", name); }
static inline void text(KBuf *b, const char *name, const char *value) {
    key(b, name);
    if (value && *value) share_quote(b, value);
    else k_buf_str(b, "null");
}
static inline void whole(KBuf *b, const char *name, long v) { key(b, name), k_buf_fmt(b, "%ld", v); }
static inline void tenths(KBuf *b, const char *name, double v) { key(b, name), k_buf_fmt(b, "%.1f", v); }
static inline void yes(KBuf *b, const char *name, int v) { key(b, name), k_buf_str(b, v ? "true" : "false"); }
static inline void nothing(KBuf *b, const char *name) { key(b, name), k_buf_str(b, "null"); }

#endif
