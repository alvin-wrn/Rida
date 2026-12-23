#include "kit/io.h"

void k_xml_init(KXml *x, const char *text, size_t n) {
    memset(x, 0, sizeof(*x));
    x->p = text;
    x->end = text + n;
    if (n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) x->p += 3;
}

void k_xml_free(KXml *x) { k_arena_free(&x->arena); }

const char *k_xml_local(const char *name) {
    const char *c = strchr(name, ':');
    return c ? c + 1 : name;
}

void k_xml_decode(KBuf *b, const char *s, size_t n) {
    static const struct { const char *name; char c; } ents[] = {
        {"amp;", '&'}, {"lt;", '<'}, {"gt;", '>'}, {"quot;", '"'}, {"apos;", '\''}};
    const char *end = s + n;
    while (s < end) {
        const char *amp = memchr(s, '&', (size_t)(end - s));
        if (!amp) amp = end;
        k_buf_append(b, s, (size_t)(amp - s));
        s = amp;
        if (s >= end) return;
        size_t left = (size_t)(end - s - 1);
        if (left > 2 && s[1] == '#') {
            int hex = (s[2] | 32) == 'x';
            const char *q = s + (hex ? 3 : 2), *digits = q;
            u32 cp = 0;
            for (; q < end && cp < 0x110000; q++) {
                int c = *q | 32;
                if (*q >= '0' && *q <= '9') cp = cp * (hex ? 16 : 10) + (u32)(*q - '0');
                else if (hex && c >= 'a' && c <= 'f') cp = cp * 16 + (u32)(c - 'a' + 10);
                else break;
            }
            if (q > digits) {
                k_buf_utf8(b, cp ? cp : 0xFFFD);
                s = q < end && *q == ';' ? q + 1 : q;
                continue;
            }
        }
        int hit = 0;
        for (int i = 0; i < K_COUNT(ents) && !hit; i++) {
            size_t l = strlen(ents[i].name);
            if (left >= l && !memcmp(s + 1, ents[i].name, l)) {
                k_buf_byte(b, (u8)ents[i].c);
                s += l + 1;
                hit = 1;
            }
        }
        if (!hit) k_buf_byte(b, (u8)*s++);
    }
}

static int is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static const char *find(const char *p, const char *end, const char *what) {
    size_t n = strlen(what);
    for (; (size_t)(end - p) >= n; p++) {
        p = memchr(p, what[0], (size_t)(end - p) - n + 1);
        if (!p) return NULL;
        if (!memcmp(p, what, n)) return p;
    }
    return NULL;
}

static const char *decoded(KXml *x, const char *s, size_t n, size_t *len) {
    if (!memchr(s, '&', n)) {
        if (len) *len = n;
        return k_arena_strndup(&x->arena, s, n);
    }
    KBuf b = {0};
    k_xml_decode(&b, s, n);
    const char *r = k_arena_strndup(&x->arena, (char *)b.data, b.len);
    if (len) *len = b.len;
    k_buf_free(&b);
    return r;
}

KXmlEvent k_xml_next(KXml *x) {
    if (x->pending_close) {
        x->pending_close = 0;
        x->attr_count = 0;
        return K_XML_CLOSE; /* name and depth are still those of the tag */
    }
    if (x->arena.total > 64 * 1024) k_arena_free(&x->arena);
    else if (x->arena.head) k_arena_free(&x->arena);
    x->attr_count = 0;
    for (;;) {
        if (x->p >= x->end) return K_XML_EOF;
        if (*x->p != '<') {
            const char *s = x->p, *e = memchr(s, '<', (size_t)(x->end - s));
            x->p = e ? e : x->end;
            x->text = decoded(x, s, (size_t)(x->p - s), &x->text_len);
            return K_XML_TEXT;
        }
        size_t left = (size_t)(x->end - x->p);
        if (left >= 4 && !memcmp(x->p, "<!--", 4)) {
            const char *e = find(x->p + 4, x->end, "-->");
            x->p = e ? e + 3 : x->end;
            continue;
        }
        if (left >= 9 && !memcmp(x->p, "<![CDATA[", 9)) {
            const char *s = x->p + 9, *e = find(s, x->end, "]]>");
            x->p = e ? e + 3 : x->end;
            x->text_len = (size_t)((e ? e : x->end) - s);
            x->text = k_arena_strndup(&x->arena, s, x->text_len);
            return K_XML_TEXT;
        }
        if (left >= 2 && (x->p[1] == '?' || x->p[1] == '!')) {
            int bracket = 0; /* a DOCTYPE may hold an internal subset */
            const char *p = x->p + 2;
            for (; p < x->end && (bracket || *p != '>'); p++) bracket += *p == '[' ? 1 : *p == ']' ? -1 : 0;
            x->p = p < x->end ? p + 1 : p;
            continue;
        }
        break;
    }
    const char *p = x->p + 1, *end = x->end;
    int closing = p < end && *p == '/';
    if (closing) p++;
    const char *s = p;
    while (p < end && !is_space(*p) && *p != '>' && *p != '/') p++;
    x->name = k_arena_strndup(&x->arena, s, (size_t)(p - s));
    if (closing) {
        const char *e = memchr(p, '>', (size_t)(end - p));
        x->p = e ? e + 1 : end;
        /* `depth` reports the element being closed */
        if (x->depth > 0 && x->pending_close == 0) x->depth--;
        return K_XML_CLOSE;
    }
    int self = 0;
    for (;;) {
        while (p < end && is_space(*p)) p++;
        if (p >= end) break;
        if (*p == '>') {
            p++;
            break;
        }
        if (*p == '/') {
            self = p + 1 < end && p[1] == '>';
            p++;
            continue;
        }
        s = p;
        while (p < end && !is_space(*p) && *p != '=' && *p != '>' && *p != '/') p++;
        const char *name = k_arena_strndup(&x->arena, s, (size_t)(p - s));
        while (p < end && is_space(*p)) p++;
        const char *val = "";
        if (p < end && *p == '=') {
            p++;
            while (p < end && is_space(*p)) p++;
            if (p < end && (*p == '"' || *p == '\'')) {
                const char *e = memchr(p + 1, *p, (size_t)(end - p - 1));
                if (!e) e = end;
                val = decoded(x, p + 1, (size_t)(e - p - 1), NULL);
                p = e < end ? e + 1 : end;
            }
        } else if (p == s) {
            p++; /* stray '=' or similar: always make progress */
        }
        if (x->attr_count < K_COUNT(x->attrs)) {
            x->attrs[x->attr_count].name = name;
            x->attrs[x->attr_count++].value = val;
        }
    }
    x->p = p;
    if (self) x->pending_close = 1;
    else x->depth++;
    return K_XML_OPEN;
}

const char *k_xml_attr(const KXml *x, const char *name) {
    for (int i = 0; i < x->attr_count; i++)
        if (!strcmp(x->attrs[i].name, name)) return x->attrs[i].value;
    for (int i = 0; i < x->attr_count; i++)
        if (!strcmp(k_xml_local(x->attrs[i].name), name)) return x->attrs[i].value;
    return NULL;
}
