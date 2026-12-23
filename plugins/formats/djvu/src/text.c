/* The hidden text layer: a tree of zones over one UTF-8 string. */
#include "djvu.h"

enum { ZONE_PAGE = 1, ZONE_COLUMN, ZONE_REGION, ZONE_PARAGRAPH, ZONE_LINE, ZONE_WORD, ZONE_CHAR };

typedef struct Zone {
    int type, x, y, w, h; /* y upwards, of the bottom edge */
    i64 at, len;          /* bytes of the string */
} Zone;

typedef struct Reader {
    const u8 *p, *end;
    const char *text;
    size_t ntext;
    const PageMeta *meta;
    RidaTextFn fn;
    void *user;
    KBuf word;
    int stop;
    /* The run waiting to learn whether something follows it on its line. */
    Box box;
    int pending;
} Reader;

static void flush_run(Reader *r, int line_end) {
    if (!r->pending || r->stop) return;
    RidaTextRun run = {k_buf_cstr(&r->word), r->box.x, r->box.y, r->box.w, r->box.h, line_end};
    r->pending = 0;
    if (!r->fn(r->user, &run)) r->stop = 1;
}

static void emit(Reader *r, const Zone *z) {
    i64 a = K_CLAMP(z->at, 0, (i64)r->ntext), b = K_CLAMP(z->at + z->len, a, (i64)r->ntext);
    while (a < b && (u8)r->text[a] <= ' ') a++;
    while (b > a && (u8)r->text[b - 1] <= ' ') b--;
    if (a == b) return;
    flush_run(r, 0);
    r->word.len = 0;
    for (const char *s = r->text + a, *end = r->text + b; s < end;) { /* repairs broken UTF-8 on the way */
        u32 c = k_utf8_next(&s, end);
        k_buf_utf8(&r->word, c < 32 ? ' ' : c);
    }
    r->box = page_box(r->meta, z->x, z->y, z->x + z->w, z->y + z->h);
    r->pending = 1;
}

static int field(Reader *r, int bytes, int bias) {
    int v = 0;
    while (bytes--) v = v << 8 | *r->p++;
    return v - bias;
}

/* Reads a zone and what is inside. Positions are relative to the previous
 * sibling, or to the parent for the first one. */
static int read_zone(Reader *r, const Zone *parent, const Zone *prev, Zone *out, int depth) {
    if (r->end - r->p < 17 || depth > 16 || r->stop) return 0;
    Zone z = {*r->p++, 0, 0, 0, 0, 0, 0};
    z.x = field(r, 2, 0x8000), z.y = field(r, 2, 0x8000);
    z.w = field(r, 2, 0x8000), z.h = field(r, 2, 0x8000);
    z.at = field(r, 2, 0x8000), z.len = field(r, 3, 0);
    int children = field(r, 3, 0);
    if (z.type < ZONE_PAGE || z.type > ZONE_CHAR) return 0;
    if (prev) {
        if (z.type == ZONE_PAGE || z.type == ZONE_PARAGRAPH || z.type == ZONE_LINE) {
            z.x += prev->x;
            z.y = prev->y - (z.y + z.h);
        } else {
            z.x += prev->x + prev->w;
            z.y += prev->y;
        }
        z.at += prev->at + prev->len;
    } else if (parent) {
        z.x += parent->x;
        z.y = parent->y + parent->h - (z.y + z.h);
        z.at += parent->at;
    }
    /* Sums of millions of damaged zones must not overflow. */
    z.x = K_CLAMP(z.x, -1000000, 1000000), z.y = K_CLAMP(z.y, -1000000, 1000000);
    *out = z;
    int whole = z.type >= ZONE_WORD || !children;
    if (whole) emit(r, &z);
    Zone last, child;
    int ok = 1;
    for (int i = 0; i < children && ok; i++) {
        if (whole) { /* the characters of a word: it is already out, but they take up bytes */
            Reader quiet = *r;
            quiet.text = "", quiet.ntext = 0, quiet.pending = 0;
            ok = read_zone(&quiet, &z, i ? &last : NULL, &child, depth + 1);
            r->p = quiet.p;
        } else ok = read_zone(r, &z, i ? &last : NULL, &child, depth + 1);
        last = child;
    }
    if (z.type <= ZONE_LINE) flush_run(r, 1);
    return ok;
}

int djvu_text(RidaDoc *d, int page, RidaTextFn fn, void *user) {
    if (!doc_meta(d, page)) return RIDA_ERR_FORMAT;
    size_t n;
    u8 *data = doc_load(d, d->pages[page], &n);
    Chunks it;
    Chunk c;
    char type[5];
    KBuf b = {0};
    if (data && iff_open(&it, data, n, type))
        while (iff_next(&it, &c))
            if (!strcmp(c.id, "TXTz") || !strcmp(c.id, "TXTa")) {
                chunk_payload(&c, &b);
                break;
            }
    k_free(data);
    if (b.len > 3) {
        size_t len = K_MIN((size_t)k_be24(b.data), b.len - 3);
        Reader r = {0};
        r.p = b.data + 3 + len, r.end = b.data + b.len;
        r.text = (const char *)b.data + 3, r.ntext = len;
        r.meta = &d->meta[page], r.fn = fn, r.user = user;
        Zone z;
        if (r.p < r.end) r.p++; /* version */
        read_zone(&r, NULL, NULL, &z, 0);
        flush_run(&r, 1);
        k_buf_free(&r.word);
    }
    k_buf_free(&b);
    return RIDA_OK;
}
