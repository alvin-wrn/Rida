#include "kit/io.h"

typedef struct Parser {
    KArena *arena;
    const char *p, *end;
    int depth;
} Parser;

static void skip_ws(Parser *s) {
    while (s->p < s->end && (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r')) s->p++;
}

static int hex4(Parser *s, u32 *out) {
    if (s->end - s->p < 4) return 0;
    u32 v = 0;
    for (int i = 0; i < 4; i++) {
        int c = *s->p++, d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if ((c | 32) >= 'a' && (c | 32) <= 'f') d = (c | 32) - 'a' + 10;
        else return 0;
        v = v << 4 | (u32)d;
    }
    *out = v;
    return 1;
}

static const char *string(Parser *s) {
    if (s->p >= s->end || *s->p != '"') return NULL;
    KBuf b = {0};
    s->p++;
    while (s->p < s->end && *s->p != '"') {
        char c = *s->p++;
        if (c != '\\') {
            k_buf_byte(&b, (u8)c);
            continue;
        }
        if (s->p >= s->end) break;
        c = *s->p++;
        u32 cp, lo;
        switch (c) {
        case 'n': k_buf_byte(&b, '\n'); break;
        case 't': k_buf_byte(&b, '\t'); break;
        case 'r': k_buf_byte(&b, '\r'); break;
        case 'b': k_buf_byte(&b, '\b'); break;
        case 'f': k_buf_byte(&b, '\f'); break;
        case 'u':
            if (!hex4(s, &cp)) goto bad;
            if (cp >= 0xD800 && cp < 0xDC00 && s->end - s->p > 6 && s->p[0] == '\\' && s->p[1] == 'u') {
                s->p += 2;
                if (!hex4(s, &lo)) goto bad;
                cp = 0x10000 + ((cp & 0x3FF) << 10) + (lo & 0x3FF);
            }
            k_buf_utf8(&b, cp);
            break;
        default: k_buf_byte(&b, (u8)c);
        }
    }
    if (s->p >= s->end) goto bad;
    s->p++;
    const char *r = k_arena_strndup(s->arena, b.data ? (char *)b.data : "", b.len);
    k_buf_free(&b);
    return r;
bad:
    k_buf_free(&b);
    return NULL;
}

static int word(Parser *s, const char *w) {
    size_t n = strlen(w);
    if ((size_t)(s->end - s->p) < n || memcmp(s->p, w, n)) return 0;
    s->p += n;
    return 1;
}

static KJson *value(Parser *s) {
    skip_ws(s);
    if (s->p >= s->end || s->depth > 64) return NULL;
    KJson *j = k_arena_alloc(s->arena, sizeof(*j));
    char c = *s->p;
    if (c == '"') {
        j->type = K_JSON_STRING;
        j->str = string(s);
        return j->str ? j : NULL;
    }
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        j->type = c == '{' ? K_JSON_OBJECT : K_JSON_ARRAY;
        KJson **tail = &j->child;
        s->p++;
        s->depth++;
        skip_ws(s);
        if (s->p < s->end && *s->p == close) {
            s->p++;
            s->depth--;
            return j;
        }
        for (;;) {
            const char *key = NULL;
            if (c == '{') {
                skip_ws(s);
                if (!(key = string(s))) return NULL;
                skip_ws(s);
                if (s->p >= s->end || *s->p++ != ':') return NULL;
            }
            KJson *v = value(s);
            if (!v) return NULL;
            v->key = key;
            *tail = v;
            tail = &v->next;
            j->count++;
            skip_ws(s);
            if (s->p >= s->end) return NULL;
            char d = *s->p++;
            if (d == close) break;
            if (d != ',') return NULL;
        }
        s->depth--;
        return j;
    }
    if (word(s, "true")) {
        j->type = K_JSON_BOOL;
        j->num = 1;
        return j;
    }
    if (word(s, "false")) {
        j->type = K_JSON_BOOL;
        return j;
    }
    if (word(s, "null")) return j;
    /* copy: the text is not necessarily terminated */
    char num[48];
    int n = 0;
    while (s->p < s->end && n < 47 && strchr("+-0123456789.eE", *s->p) && *s->p) num[n++] = *s->p++;
    num[n] = 0;
    const char *e;
    j->type = K_JSON_NUMBER;
    j->num = k_strtod(num, &e);
    return e != num && !*e ? j : NULL;
}

KJson *k_json_parse(KArena *a, const char *text, size_t n) {
    Parser s = {a, text, text + n, 0};
    if (n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) s.p += 3;
    KJson *j = value(&s);
    skip_ws(&s);
    return s.p == s.end ? j : NULL;
}

const KJson *k_json_get(const KJson *o, const char *key) {
    if (!o || o->type != K_JSON_OBJECT) return NULL;
    for (const KJson *c = o->child; c; c = c->next)
        if (!strcmp(c->key, key)) return c;
    return NULL;
}

const char *k_json_str(const KJson *o, const char *key, const char *fallback) {
    const KJson *v = k_json_get(o, key);
    return v && v->type == K_JSON_STRING ? v->str : fallback;
}

double k_json_num(const KJson *o, const char *key, double fallback) {
    const KJson *v = k_json_get(o, key);
    return v && (v->type == K_JSON_NUMBER || v->type == K_JSON_BOOL) ? v->num : fallback;
}

void k_json_quote(KBuf *b, const char *s) {
    k_buf_byte(b, '"');
    for (; *s; s++) {
        u8 c = (u8)*s;
        if (c == '"' || c == '\\') k_buf_byte(b, '\\'), k_buf_byte(b, c);
        else if (c < 32) k_buf_fmt(b, "\\u%04x", c);
        else k_buf_byte(b, c);
    }
    k_buf_byte(b, '"');
}
