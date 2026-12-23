/* Loads fonts: which glyph, how wide and what text every code stands for. */
#include "pdffont.h"

#include "encoding.h"

#include <math.h>

#define MEMO 256

typedef struct Simple { /* per code of a one-byte font */
    const KFont *font;
    int glyph;
    float stretch, width;
    char text[12];
} Simple;

typedef struct VMetric { /* W2: vertical metrics of a range of CIDs */
    int lo, hi;
    float w, vx, vy;
} VMetric;

struct Font {
    enum { F_SIMPLE, F_COMPOSITE, F_TYPE3 } kind;
    KBuf file;
    KFont *embedded;
    Subst subst;
    CMap *to_unicode;
    float ascent, descent;

    Simple *simple;

    CMap *encoding;       /* composite */
    float *widths;        /* by CID; negative = default */
    int nwidths;
    float default_width;
    VMetric *vertical;
    int nvertical, cvertical;
    float dvy, dw1;       /* DW2 */
    KBuf cid_to_gid;
    int by_unicode;       /* glyphs are found through the text of the code */
    int latin_cids;       /* an Adobe collection: the first CIDs are ASCII */
    int japanese;
    u16 *reverse;         /* glyph -> Unicode, when nothing else says */
    int nreverse;
    SRWLOCK memo_lock;    /* installed fonts found for single characters */
    struct { u32 cp; const KFont *font; int glyph; } memo[MEMO];

    KMat matrix;          /* Type 3 */
    const Obj *resources;
    const Obj *procs[256];
};

/* ---- shared parts -------------------------------------------------------- */

static KFont *open_program(Doc *d, const Obj *desc, KBuf *file, int *truetype) {
    static const char *const keys[] = {"FontFile3", "FontFile2", "FontFile"};
    for (int i = 0; i < 3; i++) {
        const Obj *o = get(d, desc, keys[i]);
        if (o->type != O_STREAM) continue;
        file->len = 0;
        stream_decode(d, o, file, (size_t)1 << 28, NULL, NULL);
        size_t skip = 0; /* blank bytes before the font */
        while (skip < file->len && skip < 64 && lex_is_space(file->data[skip]) && file->data[skip]) skip++;
        if (file->len < skip + 8) continue;
        const u8 *p = file->data + skip;
        KFont *f = k_font_open(p, file->len - skip, 0, 1);
        *truetype = i == 1 || p[0] == 0 || !memcmp(p, "true", 4);
        if (f) return f;
        doc_log(d, "pdf: unreadable embedded font");
    }
    return NULL;
}

static void read_extent(Doc *d, Font *f, const Obj *desc) {
    f->ascent = (float)get_num(d, desc, "Ascent", 0) / 1000;
    f->descent = fabsf((float)get_num(d, desc, "Descent", 0)) / 1000;
    const KFont *k = f->embedded ? f->embedded : f->subst.font;
    if (!(f->ascent > 0.3f && f->ascent < 1.5f)) f->ascent = k && k_font_metrics(k)->ascent > 0.3f ? k_font_metrics(k)->ascent : 0.8f;
    if (!(f->descent > 0.05f && f->descent < 1)) f->descent = 0.22f;
    f->ascent = K_MIN(f->ascent, 1.0f);
}

/* ---- one-byte fonts ------------------------------------------------------ */

typedef struct Names {
    Encoding base;
    const char *diff[256];
    int explicit_base; /* the file names an encoding */
    int any_diff;
} Names;

static void read_encoding(Doc *d, const Obj *enc, Names *n) {
    if (enc->type == O_NAME) {
        n->base = encoding_by_name(enc->u.s);
    } else if (enc->type == O_DICT) {
        n->base = encoding_by_name(obj_name(get(d, enc, "BaseEncoding")));
        const Obj *diff = get(d, enc, "Differences");
        i64 code = 0;
        for (u32 i = 0; diff->type == O_ARRAY && i < diff->n; i++) {
            const Obj *o = at(d, diff, i);
            if (o->type == O_NAME) {
                if (code >= 0 && code < 256) n->diff[code] = o->u.s;
                n->any_diff = 1;
                code++;
            } else {
                code = obj_int(o, code);
            }
        }
    }
    n->explicit_base = n->base != ENC_NONE;
}

static int positive(int g) { return g > 0 ? g : 0; }

static int truetype_symbolic(const KFont *f, int code) {
    static const u32 bases[] = {0xF000, 0, 0xF100, 0xF200};
    for (int i = 0; i < 4; i++) {
        int g = positive(k_font_glyph_cmap(f, 3, 0, bases[i] + (u32)code));
        if (g) return g;
    }
    return positive(k_font_glyph_cmap(f, 1, 0, (u32)code));
}

static int truetype_named(const KFont *f, const char *name) {
    u32 cp = glyph_unicode(name);
    int g = 0;
    if (cp) {
        g = positive(k_font_glyph_cmap(f, 3, 1, cp));
        if (!g) g = positive(k_font_glyph_cmap(f, 0, 3, cp));
        if (!g && k_font_glyph_cmap(f, 3, 0, cp) < 0) g = positive(k_font_glyph(f, cp));
    }
    return g;
}

/* ISO 32000-1, 9.6.6.4, plus what files that ignore it need. */
static int truetype_glyph(const KFont *f, int code, const char *name, int symbolic) {
    int g = 0;
    if (symbolic) g = truetype_symbolic(f, code);
    if (!g && name) {
        g = truetype_named(f, name);
        if (!g) {
            int mac = encoding_mac_code(name);
            if (mac >= 0) g = positive(k_font_glyph_cmap(f, 1, 0, (u32)mac));
        }
        if (!g) g = k_font_glyph_by_name(f, name);
        if (!g && name[0] == 'g' && name[1] >= '0' && name[1] <= '9') { /* "g123": a glyph number */
            int v = 0;
            for (const char *s = name + 1; *s >= '0' && *s <= '9' && v < 65536; s++) v = v * 10 + *s - '0';
            if (v < k_font_glyph_count(f)) g = v;
        }
    }
    if (!g) g = truetype_symbolic(f, code);
    if (!g && !name) {
        const char *std = encoding_glyph(ENC_STANDARD, code);
        if (std) g = truetype_named(f, std);
    }
    /* no usable character map at all: codes are glyph numbers */
    if (!g && !k_font_glyph(f, ' ') && k_font_glyph_cmap(f, 1, 0, 0) < 0 && k_font_glyph_cmap(f, 3, 0, 0) < 0 &&
        k_font_glyph_cmap(f, 3, 1, 0) < 0 && code < k_font_glyph_count(f))
        g = code;
    return g;
}

static int postscript_glyph(const KFont *f, int code, const char *diff, const Names *n) {
    int g = 0;
    if (diff) {
        g = k_font_glyph_by_name(f, diff);
        if (g || !strcmp(diff, ".notdef")) return g;
        /* the same character under another name */
        static const char *const alias[][2] = {{"nbspace", "space"}, {"sfthyphen", "hyphen"}, {"mu", "mu1"},
                                               {"Delta", "increment"}, {"Omega", "Ohm"}, {"middot", "periodcentered"},
                                               {"overscore", "macron"}, {"Tcommaaccent", "Tcedilla"}};
        for (int i = 0; i < K_COUNT(alias) && !g; i++)
            for (int k = 0; k < 2 && !g; k++)
                if (!strcmp(diff, alias[i][k])) g = k_font_glyph_by_name(f, alias[i][!k]);
        if (g) return g;
    } else if (n->explicit_base) {
        const char *name = encoding_glyph(n->base, code);
        if (name) g = k_font_glyph_by_name(f, name);
        if (g) return g;
    }
    g = k_font_glyph_builtin(f, code);
    if (!g && k_font_is_cid(f)) g = k_font_glyph_by_cid(f, code);
    return g;
}

static void load_simple(Doc *d, Font *f, const Obj *dict) {
    const Obj *desc = get(d, dict, "FontDescriptor");
    const char *name = obj_name(get(d, dict, "BaseFont"));
    int flags = desc->type == O_DICT ? (int)get_int(d, desc, "Flags", 0) : -1, truetype = 0;
    Names n;
    memset(&n, 0, sizeof(n));
    f->embedded = open_program(d, desc, &f->file, &truetype);
    read_encoding(d, get(d, dict, "Encoding"), &n);
    int special = subst_special(name);
    if (!f->embedded) f->subst = subst_find(name, flags);
    int symbolic = flags > 0 && (flags & 4) && !(flags & 32);
    /* An encoding on a font flagged symbolic is only trusted when the font has
     * no character map of its own for it. */
    if (symbolic && (n.explicit_base || n.any_diff) && f->embedded && truetype &&
        k_font_glyph_cmap(f->embedded, 3, 0, 0) < 0 && k_font_glyph_cmap(f->embedded, 3, 1, 0) >= 0)
        symbolic = 0;

    const Obj *widths = get(d, dict, "Widths");
    int first = (int)K_CLAMP(get_int(d, dict, "FirstChar", 0), -65536, 65536);
    float missing = (float)get_num(d, desc, "MissingWidth", 0) / 1000;

    f->simple = k_alloc(256 * sizeof(Simple));
    for (int c = 0; c < 256; c++) {
        Simple *s = &f->simple[c];
        const char *diff = n.diff[c], *base = encoding_glyph(n.base, c), *gname = diff ? diff : base;
        char own[64] = "";
        s->stretch = 1;
        u32 cp = gname ? glyph_unicode(gname) : 0;
        if (f->embedded) {
            s->font = f->embedded;
            s->glyph = truetype ? truetype_glyph(f->embedded, c, gname, symbolic) : postscript_glyph(f->embedded, c, diff, &n);
            if (!gname && k_font_glyph_name(f->embedded, s->glyph, own, sizeof(own)) && s->glyph) gname = own;
        } else {
            if (special && (!cp || !diff)) cp = encoding_unicode((Encoding)special, c);
            else if (!gname) cp = encoding_unicode(n.explicit_base ? n.base : truetype ? ENC_WIN : ENC_STANDARD, c);
            s->font = subst_glyph(&f->subst, cp, &s->glyph);
        }
        /* reading */
        if (gname && !(special && !diff)) {
            int len = glyph_text(gname, s->text, (int)sizeof(s->text) - 1);
            s->text[len] = 0;
        } else if (cp || (cp = encoding_unicode(special ? (Encoding)special : symbolic ? ENC_NONE : ENC_STANDARD, c)) != 0) {
            s->text[k_utf8_put(s->text, cp)] = 0;
        }
        if (!s->text[0] && c >= 0x20 && c < 0x7F && !(gname && *gname != 'g')) s->text[0] = (char)c;
        /* width */
        float own_width = s->font ? k_font_advance(s->font, s->glyph) : 0;
        if (widths->type == O_ARRAY && c >= first && c - first < (int)widths->n)
            s->width = (float)obj_num(at(d, widths, (u32)(c - first)), 0) / 1000;
        else if (widths->type == O_ARRAY || missing > 0)
            s->width = missing;
        else
            s->width = own_width;
        if (!f->embedded && s->width > 0 && own_width > 0) {
            float k = s->width / own_width;
            if (k < 0.98f || (!f->subst.exact && k > 1.02f)) s->stretch = K_CLAMP(k, 0.5f, 1.3f);
        }
    }
    read_extent(d, f, desc);
}

/* ---- composite fonts ----------------------------------------------------- */

static void set_width(Font *f, i64 cid, float w) {
    if (cid < 0 || cid > 65535) return;
    if (cid >= f->nwidths) {
        int n = (int)K_MIN(K_MAX(cid + 1, (i64)f->nwidths * 2), (i64)65536);
        f->widths = k_realloc(f->widths, (size_t)n * sizeof(float));
        for (int i = f->nwidths; i < n; i++) f->widths[i] = -1;
        f->nwidths = n;
    }
    f->widths[cid] = w / 1000;
}

static void read_widths(Doc *d, Font *f, const Obj *w) {
    for (u32 i = 0; w->type == O_ARRAY && i + 1 < w->n;) {
        i64 a = obj_int(at(d, w, i), -1);
        const Obj *o = at(d, w, i + 1);
        if (o->type == O_ARRAY) {
            for (u32 k = 0; k < o->n && k < 65536; k++) set_width(f, a + k, (float)obj_num(at(d, o, k), 0));
            i += 2;
        } else {
            i64 b = K_MIN(obj_int(o, -1), 65535);
            float v = (float)obj_num(at(d, w, i + 2), 0);
            for (i64 c = K_MAX(a, 0); c <= b; c++) set_width(f, c, v);
            i += 3;
        }
    }
}

static void read_vertical(Doc *d, Font *f, const Obj *w) {
    for (u32 i = 0; w->type == O_ARRAY && i + 1 < w->n && f->nvertical < 65536;) {
        int a = (int)K_CLAMP(obj_int(at(d, w, i), 0), 0, 65535);
        const Obj *o = at(d, w, i + 1);
        if (o->type == O_ARRAY) {
            for (u32 k = 0; k + 2 < o->n && k < 65536 * 3; k += 3) {
                VMetric m = {a + (int)(k / 3), a + (int)(k / 3), (float)obj_num(at(d, o, k), 0) / 1000,
                             (float)obj_num(at(d, o, k + 1), 0) / 1000, (float)obj_num(at(d, o, k + 2), 0) / 1000};
                K_PUSH(f->vertical, f->nvertical, f->cvertical, m);
            }
            i += 2;
        } else {
            VMetric m = {a, (int)K_CLAMP(obj_int(o, 0), 0, 65535), (float)obj_num(at(d, w, i + 2), 0) / 1000,
                         (float)obj_num(at(d, w, i + 3), 0) / 1000, (float)obj_num(at(d, w, i + 4), 0) / 1000};
            K_PUSH(f->vertical, f->nvertical, f->cvertical, m);
            i += 5;
        }
    }
}

static void build_reverse(Font *f) {
    int n = K_MIN(k_font_glyph_count(f->embedded), 65536);
    if (n < 1 || !(k_font_glyph(f->embedded, ' ') || k_font_glyph(f->embedded, 'e') || k_font_glyph(f->embedded, 'a'))) return;
    f->reverse = k_alloc((size_t)n * sizeof(u16));
    f->nreverse = n;
    for (u32 cp = 0xFFFF; cp >= 0x20; cp--) { /* downwards: the lowest code point wins */
        int g = k_font_glyph(f->embedded, cp);
        if (g > 0 && g < n) f->reverse[g] = (u16)cp;
    }
}

static void load_composite(Doc *d, Font *f, const Obj *dict) {
    const Obj *cid = at(d, get(d, dict, "DescendantFonts"), 0), *desc = get(d, cid, "FontDescriptor");
    const char *name = obj_name(get(d, cid, "BaseFont"));
    int truetype = 0;
    if (!*name) name = obj_name(get(d, dict, "BaseFont"));
    f->embedded = open_program(d, desc, &f->file, &truetype);
    f->encoding = cmap_load(d, get(d, dict, "Encoding"));
    if (!f->encoding) {
        static const Obj identity = {O_NAME, 10, {.s = "Identity-H"}};
        f->encoding = cmap_load(d, &identity);
    }
    f->default_width = (float)get_num(d, cid, "DW", 1000) / 1000;
    read_widths(d, f, get(d, cid, "W"));
    float dw2[2] = {880, -1000};
    get_floats(d, get(d, cid, "DW2"), dw2, 2);
    f->dvy = dw2[0] / 1000;
    f->dw1 = dw2[1] / 1000;
    if (cmap_vertical(f->encoding)) read_vertical(d, f, get(d, cid, "W2"));

    const Obj *map = get(d, cid, "CIDToGIDMap");
    if (map->type == O_STREAM) stream_decode(d, map, &f->cid_to_gid, 1 << 18, NULL, NULL);
    const Obj *ordering = get(d, get(d, cid, "CIDSystemInfo"), "Ordering");
    const char *ord = ordering->type == O_STRING ? ordering->u.s : "";
    f->japanese = !strcmp(ord, "Japan1");
    f->latin_cids = f->japanese || !strcmp(ord, "GB1") || !strcmp(ord, "CNS1") || !strcmp(ord, "Korea1") || !strcmp(ord, "KR");

    CMapKind kind = cmap_kind(f->encoding);
    /* Codes that are text rather than CIDs: without Adobe's tables the CID is
     * unknown, but a character map leads to the glyph just as well. */
    int textual = kind != CM_TABLES && kind != CM_IDENTITY;
    f->by_unicode = !f->embedded || (textual && !f->cid_to_gid.len);
    if (textual && f->embedded && k_font_is_cid(f->embedded) && !k_font_glyph(f->embedded, 'a') &&
        !k_font_glyph(f->embedded, 0x4E00))
        doc_log(d, "pdf: embedded CJK font needs a predefined CMap; using an installed font");
    if (f->by_unicode) f->subst = subst_find(name, desc->type == O_DICT ? (int)get_int(d, desc, "Flags", 0) : -1);
    if (f->embedded && !f->to_unicode && !textual) build_reverse(f);
    read_extent(d, f, desc);
}

/* ---- Type 3 -------------------------------------------------------------- */

static void load_type3(Doc *d, Font *f, const Obj *dict) {
    const Obj *procs = get(d, dict, "CharProcs"), *widths = get(d, dict, "Widths");
    Names n;
    memset(&n, 0, sizeof(n));
    read_encoding(d, get(d, dict, "Encoding"), &n);
    f->matrix = k_mat(0.001f, 0, 0, 0.001f, 0, 0);
    get_matrix(d, get(d, dict, "FontMatrix"), &f->matrix);
    f->resources = get(d, dict, "Resources");
    int first = (int)K_CLAMP(get_int(d, dict, "FirstChar", 0), -65536, 65536);
    f->simple = k_alloc(256 * sizeof(Simple));
    for (int c = 0; c < 256; c++) {
        Simple *s = &f->simple[c];
        const char *name = n.diff[c] ? n.diff[c] : encoding_glyph(n.base, c);
        if (name) {
            f->procs[c] = get(d, procs, name);
            s->text[glyph_text(name, s->text, (int)sizeof(s->text) - 1)] = 0;
        }
        if (widths->type == O_ARRAY && c >= first && c - first < (int)widths->n)
            s->width = (float)obj_num(at(d, widths, (u32)(c - first)), 0) * f->matrix.a;
    }
    float box[4];
    f->ascent = 0.8f;
    f->descent = 0.2f;
    if (get_rect(d, get(d, dict, "FontBBox"), box) && box[3] > box[1]) {
        float top = box[3] * fabsf(f->matrix.d), low = -box[1] * fabsf(f->matrix.d);
        if (top > 0.1f && top < 2) f->ascent = top;
        if (low >= 0 && low < 1) f->descent = low;
    }
}

/* ---- cache --------------------------------------------------------------- */

static void font_free(void *p) {
    Font *f = p;
    k_font_free(f->embedded);
    k_buf_free(&f->file);
    k_buf_free(&f->cid_to_gid);
    cmap_free(f->to_unicode);
    cmap_free(f->encoding);
    k_free(f->simple);
    k_free(f->widths);
    k_free(f->vertical);
    k_free(f->reverse);
    k_free(f);
}

static void *font_load(Doc *d, const Obj *dict, int variant, void *ctx, size_t *size) {
    (void)variant, (void)ctx;
    const char *sub = obj_name(get(d, dict, "Subtype"));
    Font *f = k_alloc(sizeof(*f));
    const Obj *tu = get(d, dict, "ToUnicode");
    if (tu->type == O_STREAM) f->to_unicode = cmap_load(d, tu);
    if (!strcmp(sub, "Type0")) {
        f->kind = F_COMPOSITE;
        load_composite(d, f, dict);
    } else if (!strcmp(sub, "Type3")) {
        f->kind = F_TYPE3;
        load_type3(d, f, dict);
    } else {
        f->kind = F_SIMPLE;
        load_simple(d, f, dict);
    }
    *size = sizeof(*f) + f->file.cap + f->cid_to_gid.cap + (size_t)f->nwidths * sizeof(float) + cmap_bytes(f->to_unicode) +
            cmap_bytes(f->encoding) + (f->simple ? 256 * sizeof(Simple) : 0) + (size_t)f->nreverse * 2;
    return f;
}

const Font *font_get(Doc *d, const Obj *dict, CacheItem **item) {
    static const CacheOps ops = {font_load, font_free};
    *item = NULL;
    return dict->type == O_DICT ? cache_get(d, C_FONT, dict, 0, &ops, NULL, item) : NULL;
}

/* ---- use ----------------------------------------------------------------- */

static u32 cid_unicode(const Font *f, int cid) {
    if (!f->latin_cids) return 0;
    if (cid >= 1 && cid <= 95) return (u32)cid + 31;
    if (f->japanese) {
        if (cid >= 231 && cid <= 325) return (u32)cid - 231 + 0x20;
        if (cid >= 842 && cid <= 924) return (u32)cid - 842 + 0x3041;
        if (cid >= 925 && cid <= 1010) return (u32)cid - 925 + 0x30A1;
    }
    return 0;
}

static u32 first_char(const Font *f, const FontChar *c) {
    char t[64];
    int n = font_text(f, c, t, sizeof(t) - 1);
    const char *s = t;
    t[n] = 0;
    return n ? k_utf8_next(&s, t + n) : 0;
}

/* Looking a character up in the installed fonts is slow, so remember it. */
static void find_by_unicode(Font *f, FontChar *c) {
    u32 cp = first_char(f, c), i = (cp * 2654435761u >> 16) % MEMO;
    if (!cp) return;
    AcquireSRWLockShared(&f->memo_lock);
    int hit = f->memo[i].cp == cp;
    c->font = f->memo[i].font;
    c->glyph = f->memo[i].glyph;
    ReleaseSRWLockShared(&f->memo_lock);
    if (hit) return;
    c->font = NULL;
    c->glyph = f->embedded ? k_font_glyph(f->embedded, cp) : 0;
    if (c->glyph > 0) c->font = f->embedded;
    else c->font = subst_glyph(&f->subst, cp, &c->glyph);
    AcquireSRWLockExclusive(&f->memo_lock);
    f->memo[i].cp = cp;
    f->memo[i].font = c->font;
    f->memo[i].glyph = c->glyph;
    ReleaseSRWLockExclusive(&f->memo_lock);
}

int font_next(const Font *f, const u8 *s, const u8 *end, FontChar *c) {
    if (s >= end) return 0;
    memset(c, 0, sizeof(*c));
    c->stretch = 1;
    if (f->kind != F_COMPOSITE) {
        const Simple *q = &f->simple[*s];
        c->code = *s;
        c->cid = *s;
        c->bytes = 1;
        c->font = q->font;
        c->glyph = q->glyph;
        c->width = q->width;
        if (f->kind == F_SIMPLE) c->stretch = q->stretch;
        return 1;
    }
    c->bytes = cmap_next(f->encoding, s, end, &c->code);
    int cid = cmap_cid(f->encoding, c->code, c->bytes);
    c->cid = K_MAX(cid, 0);
    c->width = cid >= 0 && cid < f->nwidths && f->widths[cid] >= 0 ? f->widths[cid] : f->default_width;
    if (f->by_unicode) {
        find_by_unicode((Font *)(uintptr_t)f, c);
        if (c->font && c->font != f->embedded && c->width > 0) {
            float own = k_font_advance(c->font, c->glyph);
            if (cid < 0) c->width = own < 0.75f && c->bytes == 1 ? own : c->width;
            if (own > c->width * 1.02f && c->width > 0) c->stretch = K_CLAMP(c->width / own, 0.5f, 1.0f);
        }
    } else {
        c->font = f->embedded;
        if (f->cid_to_gid.len) c->glyph = (size_t)c->cid * 2 + 1 < f->cid_to_gid.len ? k_be16(f->cid_to_gid.data + c->cid * 2) : 0;
        else c->glyph = k_font_glyph_by_cid(f->embedded, c->cid);
    }
    if (cmap_vertical(f->encoding)) {
        c->vx = c->width / 2;
        c->vy = f->dvy;
        c->down = f->dw1;
        for (int i = 0; i < f->nvertical; i++) {
            const VMetric *m = &f->vertical[i];
            if (c->cid < m->lo || c->cid > m->hi) continue;
            c->down = m->w;
            c->vx = m->vx;
            c->vy = m->vy;
            break;
        }
    }
    return c->bytes;
}

int font_text(const Font *f, const FontChar *c, char *out, int size) {
    if (f->to_unicode) {
        int n = cmap_text(f->to_unicode, c->code, c->bytes, out, size);
        /* some producers map everything they do not know to these */
        if (n && !(n == 3 && !memcmp(out, "\xEF\xBF\xBD", 3)) && !(n == 1 && (u8)out[0] < 0x20)) return n;
    }
    if (f->kind != F_COMPOSITE) {
        const char *t = f->simple[c->code & 255].text;
        int n = (int)K_MIN(strlen(t), (size_t)size);
        memcpy(out, t, (size_t)n);
        return n;
    }
    int n = cmap_text(f->encoding, c->code, c->bytes, out, size);
    if (n) return n;
    u32 cp = cid_unicode(f, c->cid);
    if (!cp && f->reverse && c->glyph > 0 && c->glyph < f->nreverse) cp = f->reverse[c->glyph];
    return cp && size >= 4 ? k_utf8_put(out, cp) : 0;
}

int font_vertical(const Font *f) { return f->kind == F_COMPOSITE && cmap_vertical(f->encoding); }

void font_extent(const Font *f, float *ascent, float *descent) {
    *ascent = f->ascent;
    *descent = f->descent;
}

int font_is_type3(const Font *f) { return f->kind == F_TYPE3; }
const Obj *font_proc(const Font *f, u32 code) { return f->procs[code & 255] ? f->procs[code & 255] : &obj_null; }
KMat font_matrix(const Font *f) { return f->matrix; }
const Obj *font_resources(const Font *f) { return f->resources; }
