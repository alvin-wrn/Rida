/* What the document says about itself: the Info dictionary and the XMP packet. */
#include "metadata.h"

#include <stdio.h>

#define MAX_XMP (1 << 20)

static const char *find(const char *s, const char *end, const char *what) {
    size_t n = strlen(what);
    for (; s && (size_t)(end - s) >= n; s++) {
        s = memchr(s, what[0], (size_t)(end - s) - n + 1);
        if (!s) break;
        if (!memcmp(s, what, n)) return s;
    }
    return NULL;
}

static void put_entity(KBuf *b, const char *s, size_t n) {
    static const struct { const char *name; char c; } names[] = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}};
    if (n > 1 && *s == '#') {
        u32 v = 0, base = s[1] == 'x' ? 16 : 10;
        for (size_t i = base == 16 ? 2 : 1; i < n && v < 0x110000; i++) {
            int c = s[i];
            v = v * base + (u32)(c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
        }
        k_buf_utf8(b, v);
        return;
    }
    for (int i = 0; i < K_COUNT(names); i++)
        if (strlen(names[i].name) == n && !memcmp(names[i].name, s, n)) k_buf_byte(b, (u8)names[i].c);
}

/* Appends character data without tags, with single spaces. */
static void put_text(KBuf *b, const char *s, const char *end) {
    size_t from = b->len;
    while (s < end) {
        const char *semi;
        if (*s == '<') {
            s = find(s, end, ">");
            if (!s) return;
            s++;
        } else if (*s == '&' && (semi = memchr(s, ';', (size_t)K_MIN(end - s, 12))) != NULL) {
            put_entity(b, s + 1, (size_t)(semi - s - 1));
            s = semi + 1;
        } else {
            if ((u8)*s > ' ') k_buf_byte(b, (u8)*s);
            else if (b->len > from && b->data[b->len - 1] != ' ') k_buf_byte(b, ' ');
            s++;
        }
    }
    while (b->len > from && b->data[b->len - 1] == ' ') b->len--;
}

/* The value of a property, written as an element or as an attribute. Lists are
 * joined with `sep`; without one only the first item counts. */
static void xmp_get(const KBuf *xmp, const char *name, const char *sep, KBuf *out) {
    char tag[64];
    const char *s = (const char *)xmp->data, *end = s + xmp->len, *p = s;
    snprintf(tag, sizeof(tag), "<%s", name);
    size_t n = strlen(tag);
    while ((p = find(p, end, tag)) != NULL && p + n < end && p[n] != '>' && p[n] != ' ') p += n;
    if (p && p + n < end) {
        const char *from = find(p, end, ">"), *to;
        snprintf(tag, sizeof(tag), "</%s>", name);
        to = from ? find(from, end, tag) : NULL;
        if (!to || from[-1] == '/') return;
        const char *li = find(from, to, "<rdf:li");
        if (!li) {
            put_text(out, from + 1, to);
            return;
        }
        while (li) {
            const char *a = find(li, to, ">"), *z = a ? find(a, to, "</rdf:li>") : NULL;
            if (!z) return;
            size_t was = out->len;
            if (was) k_buf_append(out, sep, strlen(sep));
            size_t start = out->len;
            put_text(out, a + 1, z);
            if (out->len == start) out->len = was;
            else if (!sep) return;
            li = find(z, to, "<rdf:li");
        }
        return;
    }
    snprintf(tag, sizeof(tag), "%s=", name);
    p = find(s, end, tag);
    if (!p || p + strlen(tag) + 1 >= end) return;
    p += strlen(tag);
    const char *z = memchr(p + 1, *p, (size_t)(end - p) - 1);
    if (z && (*p == '"' || *p == '\'')) put_text(out, p + 1, z);
}

static void load_xmp(Doc *d, KBuf *out) {
    const Obj *o = get(d, d->catalog, "Metadata");
    if (o->type != O_STREAM) return;
    stream_decode(d, o, out, MAX_XMP, NULL, NULL);
    if (out->len < 4) return;
    int big = out->data[0] == 0xFE || !out->data[0];
    if (!big && out->data[0] != 0xFF && out->data[1]) return;
    char *t = k_utf16_to_utf8(out->data, out->len, big);
    out->len = 0;
    k_buf_append(out, t, strlen(t));
    k_free(t);
}

static int digits(const char *s, int n) {
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        v = v * 10 + s[i] - '0';
    }
    return v;
}

/* "D:20101231..." or ISO 8601 to YYYY or YYYY-MM-DD; empty when it is neither. */
static void tidy_date(KBuf *b) {
    char out[16] = "";
    const char *s = k_buf_cstr(b);
    if (!strncmp(s, "D:", 2)) s += 2;
    int y = digits(s, 4);
    if (y >= 1000 && y <= 2999) {
        const char *m = s + 4;
        m += *m == '-';
        int mm = digits(m, 2), dd = mm > 0 ? digits(m + 2 + (m[2] == '-'), 2) : -1;
        if (mm >= 1 && mm <= 12 && dd >= 1 && dd <= 31) snprintf(out, sizeof(out), "%04d-%02d-%02d", y, mm, dd);
        else snprintf(out, sizeof(out), "%04d", y);
    }
    b->len = 0;
    k_buf_append(b, out, strlen(out));
}

static void from_info(Doc *d, const char *name, KBuf *out) {
    const Obj *o = get(d, get(d, d->trailer, "Info"), name);
    if (o->type != O_STRING) return;
    char *s = text_string(o);
    const char *a = s, *z = s + strlen(s);
    while (a < z && (u8)*a <= ' ') a++;
    while (z > a && (u8)z[-1] <= ' ') z--;
    k_buf_append(out, a, (size_t)(z - a));
    k_free(s);
}

int metadata_get(Doc *d, const char *key, char *buf, int size) {
    static const struct {
        const char *key, *info, *xmp[3], *sep;
    } map[] = {
        {"title", "Title", {"dc:title"}, NULL},
        {"author", "Author", {"dc:creator"}, "; "},
        {"publisher", NULL, {"dc:publisher"}, "; "},
        {"date", "CreationDate", {"prism:publicationDate", "dc:date", "xmp:CreateDate"}, NULL},
        {"language", NULL, {"dc:language"}, NULL},
        {"subject", "Keywords", {"dc:subject", "pdf:Keywords"}, "; "},
        {"description", "Subject", {"dc:description"}, NULL}, /* the standard pairs these two */
        {"series", NULL, {"calibre:series", "prism:publicationName"}, NULL},
    };
    if (size < 1) return 0;
    buf[0] = 0;
    for (int i = 0; i < K_COUNT(map); i++) {
        if (strcmp(key, map[i].key)) continue;
        KBuf v = {0}, xmp = {0};
        int date = !strcmp(key, "date");
        if (!strcmp(key, "language")) {
            const Obj *o = get(d, d->catalog, "Lang");
            char *s = o->type == O_STRING ? text_string(o) : NULL;
            if (s) k_buf_append(&v, s, strlen(s));
            k_free(s);
        }
        /* the date in Info is that of the file, so a better one goes first */
        if (map[i].info && !date) from_info(d, map[i].info, &v);
        if (!v.len) load_xmp(d, &xmp);
        for (int k = 0; !v.len && xmp.len && k < 3 && map[i].xmp[k]; k++) {
            xmp_get(&xmp, map[i].xmp[k], map[i].sep, &v);
            if (date) tidy_date(&v);
        }
        if (date && !v.len) {
            from_info(d, map[i].info, &v);
            tidy_date(&v);
        }
        size_t n = K_MIN(v.len, (size_t)size - 1);
        while (n && n < v.len && (v.data[n] & 0xC0) == 0x80) n--; /* not in the middle of a character */
        if (n) memcpy(buf, v.data, n);
        buf[n] = 0;
        k_buf_free(&v);
        k_buf_free(&xmp);
        return (int)strlen(buf);
    }
    return 0;
}
