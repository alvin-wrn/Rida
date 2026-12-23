/* Reading the bytes of a stream and running them through its filters. */
#include "doc.h"

#define MAX_RAW ((u64)1 << 30)

/* The bytes "endstream" near the end prove that /Length is right. */
static int ends_well(const u8 *p, size_t n) {
    size_t i = 0;
    while (i < n && lex_is_space(p[i])) i++;
    return n - i >= 9 && !memcmp(p + i, "endstream", 9);
}

/* Looks for the end of a stream whose length is missing or wrong. */
static u8 *read_until_end(Doc *d, u64 offset, size_t *size) {
    KBuf b = {0};
    size_t step = 65536, from = 0;
    u64 left = K_MIN(d->size - offset, MAX_RAW);
    for (;;) {
        size_t want = (size_t)K_MIN((u64)step, left - b.len);
        k_buf_reserve(&b, want + 1);
        size_t got = k_file_read(d->file, offset + b.len, b.data + b.len, want);
        b.len += got;
        const u8 *p = b.data + from, *end = b.data + b.len;
        while (end - p >= 9 && (p = memchr(p, 'e', (size_t)(end - p) - 8))) {
            if (!memcmp(p, "endstream", 9) || !memcmp(p, "endobj", 6)) {
                size_t n = (size_t)(p - b.data);
                if (n && b.data[n - 1] == '\n') n--;
                if (n && b.data[n - 1] == '\r') n--;
                *size = n;
                return b.data;
            }
            p++;
        }
        if (got < want || b.len >= left) break;
        from = b.len > 8 ? b.len - 8 : 0;
        step *= 2;
    }
    *size = b.len;
    return b.data;
}

static u8 *read_raw(Doc *d, const Stream *s, size_t *size) {
    *size = 0;
    if (s->data) {
        u8 *p = k_try_alloc(s->size + 1);
        if (p) memcpy(p, s->data, s->size), *size = s->size;
        return p;
    }
    if (s->offset >= d->size) return NULL;
    i64 len = get_int(d, &s->dict, "Length", -1);
    u64 left = d->size - s->offset;
    if (len >= 0 && (u64)len <= left && (u64)len < MAX_RAW) {
        u8 *p = k_try_alloc((size_t)len + 33);
        if (!p) return NULL;
        size_t n = k_file_read(d->file, s->offset, p, (size_t)len + 32);
        if (n >= (size_t)len && ends_well(p + len, n - (size_t)len)) {
            *size = (size_t)len;
            return p;
        }
        k_free(p);
    }
    return read_until_end(d, s->offset, size);
}

static const char *long_name(const char *f) {
    static const char *const map[][2] = {{"AHx", "ASCIIHexDecode"}, {"A85", "ASCII85Decode"}, {"LZW", "LZWDecode"},
                                         {"Fl", "FlateDecode"},     {"RL", "RunLengthDecode"}, {"CCF", "CCITTFaxDecode"},
                                         {"DCT", "DCTDecode"}};
    for (int i = 0; i < K_COUNT(map); i++)
        if (!strcmp(map[i][0], f)) return map[i][1];
    return f;
}

static ImageFilter image_filter(const char *f) {
    if (!strcmp(f, "DCTDecode")) return FILTER_DCT;
    if (!strcmp(f, "JPXDecode")) return FILTER_JPX;
    if (!strcmp(f, "CCITTFaxDecode")) return FILTER_CCITT;
    return !strcmp(f, "JBIG2Decode") ? FILTER_JBIG2 : FILTER_NONE;
}

static void unpredict(Doc *d, const Obj *parms, KBuf *b) {
    int predictor = (int)get_int(d, parms, "Predictor", 1);
    if (predictor > 1)
        filter_predictor(b, predictor, (int)get_int(d, parms, "Colors", 1), (int)get_int(d, parms, "BitsPerComponent", 8),
                         (int)get_int(d, parms, "Columns", 1));
}

int stream_decode(Doc *d, const Obj *stream, KBuf *out, size_t limit, ImageFilter *image, const Obj **parms_out) {
    if (image) *image = FILTER_NONE;
    if (parms_out) *parms_out = &obj_null;
    if (stream->type != O_STREAM) return 0;
    const Stream *s = stream->u.st;
    const Obj *filters = get2(d, &s->dict, "Filter", "F"), *parms = get2(d, &s->dict, "DecodeParms", "DP");
    u32 count = filters->type == O_ARRAY ? filters->n : filters->type == O_NAME;
    KBuf cur = {0};
    int ok = 1;
    if (count > 16) return 0;
    cur.data = read_raw(d, s, &cur.len);
    cur.cap = cur.len;
    if (!cur.data) return 0;
    if (d->crypt && !s->data && !obj_is_name(obj_raw(&s->dict, "Type"), "XRef")) {
        const char *name = NULL;
        const Obj *f0 = filters->type == O_ARRAY ? at(d, filters, 0) : filters;
        if (obj_is_name(f0, "Crypt")) {
            name = obj_name(get(d, parms->type == O_ARRAY ? at(d, parms, 0) : parms, "Name"));
            if (!*name) name = "Identity";
        }
        int meta = obj_is_name(get(d, &s->dict, "Type"), "Metadata");
        cur.len = crypt_stream(d->crypt, s->num, s->gen, name, meta, cur.data, cur.len);
    }
    for (u32 i = 0; i < count; i++) {
        const Obj *fo = filters->type == O_ARRAY ? at(d, filters, i) : filters;
        const Obj *pa = parms->type == O_ARRAY ? at(d, parms, i) : i == 0 || parms->type == O_NULL ? parms : &obj_null;
        const char *f = long_name(obj_name(fo));
        ImageFilter im = image_filter(f);
        if (im != FILTER_NONE) {
            if (image) {
                *image = im;
                if (parms_out) *parms_out = pa;
            } else {
                cur.len = 0;
                ok = 0;
            }
            break;
        }
        KBuf next = {0};
        if (!strcmp(f, "FlateDecode")) {
            ok &= k_zlib_inflate(cur.data, cur.len, &next, limit);
            unpredict(d, pa, &next);
        } else if (!strcmp(f, "LZWDecode")) {
            ok &= filter_lzw(cur.data, cur.len, get_int(d, pa, "EarlyChange", 1) != 0, &next, limit);
            unpredict(d, pa, &next);
        } else if (!strcmp(f, "ASCIIHexDecode")) {
            ok &= filter_hex(cur.data, cur.len, &next);
        } else if (!strcmp(f, "ASCII85Decode")) {
            ok &= filter_85(cur.data, cur.len, &next);
        } else if (!strcmp(f, "RunLengthDecode")) {
            ok &= filter_runlength(cur.data, cur.len, &next, limit);
        } else {
            if (strcmp(f, "Crypt")) ok = 0;
            continue;
        }
        k_buf_free(&cur);
        cur = next;
    }
    if (!out->len && !out->cap) {
        *out = cur; /* no copy in the usual case */
    } else {
        k_buf_append(out, cur.data, cur.len);
        k_buf_free(&cur);
    }
    return ok;
}
