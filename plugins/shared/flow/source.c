/* Small things done to the text of a page before it is laid out. */
#include "flow/flow.h"

void flow_escape(KBuf *b, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '&') k_buf_str(b, "&amp;");
        else if (s[i] == '<') k_buf_str(b, "&lt;");
        else if (s[i] == '>') k_buf_str(b, "&gt;");
        else if (s[i] == '"') k_buf_str(b, "&quot;");
        else k_buf_byte(b, (u8)s[i]);
    }
}

/* Past the '>' of the tag at `i`, quotes respected. */
static size_t tag_end(const char *s, size_t n, size_t i) {
    int quote = 0;
    for (; i < n; i++) {
        if (quote) quote = s[i] == quote ? 0 : quote;
        else if (s[i] == '"' || s[i] == '\'') quote = s[i];
        else if (s[i] == '>') return i + 1;
    }
    return n;
}

static int has_id(const char *s, size_t n) {
    int quote = 0;
    for (size_t i = 0; i + 2 < n; i++) {
        if (quote) quote = s[i] == quote ? 0 : quote;
        else if (s[i] == '"' || s[i] == '\'') quote = s[i];
        else if ((s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r') && !k_strnicmp(s + i + 1, "id", 2) && i + 3 < n &&
                 (s[i + 3] == '=' || s[i + 3] == ' ')) return 1;
    }
    return 0;
}

/* Where something that is not markup ends: comments, scripts, styles. */
static size_t opaque(const char *s, size_t n, size_t i) {
    static const struct { const char *open, *close; } kinds[] = {{"<!--", "-->"}, {"<script", "</script"}, {"<style", "</style"}, {"<textarea", "</textarea"}, {"<title", "</title"}};
    for (int k = 0; k < K_COUNT(kinds); k++) {
        size_t a = strlen(kinds[k].open), b = strlen(kinds[k].close);
        if (i + a > n || k_strnicmp(s + i, kinds[k].open, a)) continue;
        for (size_t j = i + a; j + b <= n; j++)
            if (s[j] == kinds[k].close[0] && !k_strnicmp(s + j, kinds[k].close, b)) return j + b;
        return k ? i + a : n; /* never closed */
    }
    return i;
}

void flow_number_headings(const char *s, size_t n, KBuf *out) {
    size_t from = 0;
    int count = 0;
    for (size_t i = 0; i + 3 < n; i++) {
        if (s[i] != '<') continue;
        size_t past = opaque(s, n, i);
        if (past > i) {
            i = past - 1;
            continue;
        }
        if ((s[i + 1] | 32) != 'h' || s[i + 2] < '1' || s[i + 2] > '6' || !strchr(" \t\r\n>", s[i + 3])) continue;
        size_t end = tag_end(s, n, i);
        if (!has_id(s + i, end - i)) {
            k_buf_append(out, s + from, i + 3 - from);
            k_buf_fmt(out, " id=\"rida-heading-%d\"", ++count);
            from = i + 3;
        }
        i = end - 1;
    }
    if (from < n) k_buf_append(out, s + from, n - from);
}
