/*
 * From inline boxes to atoms: white space processing, case, font choice, the
 * places where a line may break and the glyphs of each run. Plain text takes a
 * short path with ligatures and kerning; the rest goes through k_shape. None of
 * it depends on the width available, so it is done once per block however many
 * times the block is laid out.
 */
#include "web/layout/math.h"
#include "web/paint/paint.h"
#include "web/text/text.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Shaper {
    WebDoc *d;
    Box *block;
    const Style *over; /* ::first-line style, or NULL */
    KBuf text;
    Atom *v;
    int n, cap;
    /* what came before */
    LineClass prev;
    u32 prev_cp;
    int prev_wrap, after_space, have_prev;
    int opens;         /* index of the first of the OPEN atoms just added, or -1 */
    int newline;       /* the pending collapsed space had a line break in it */
    int shy;
    int rtl, marks, effects;
    const Box *prev_box;
    int cap_next;      /* text-transform: capitalize */
    u32 *cps;          /* characters of the atoms of the text box in hand */
    int ncps, ccps;
    Move *moves;
    int nmoves, cmoves;
    int joined;        /* letters that join: no room between them */
    int bidi;          /* has embeddings, isolates or overrides */
} Shaper;

static const char *lang_of(const WebNode *n) {
    for (; n; n = n->parent) {
        const char *l = n->nattrs ? web_attr(n, "lang") : NULL;
        if (l) return l;
    }
    return NULL;
}

static Atom *add(Shaper *s, int type, Box *box) {
    Atom a = {box, (u32)s->text.len, 0, 0, 0, (u8)type, 0};
    K_PUSH(s->v, s->n, s->cap, a);
    return &s->v[s->n - 1];
}

static int wraps(const Style *s) { return s->white_space != WS_NOWRAP && s->white_space != WS_PRE; }

/* Whether the space between two boxes may wrap is up to their common ancestor. */
static int boundary_wraps(const Shaper *s, const Box *box) {
    for (const Box *p = box->parent; p; p = p->parent) {
        for (const Box *q = s->prev_box; q; q = q->parent)
            if (p == q) return wraps(p->style);
        if (p == s->block) break;
    }
    return wraps(s->block->style);
}

/* Marks the break opportunity in front of what is about to be added. */
static u8 opportunity(Shaper *s, const Box *box, LineClass c, u32 cp) {
    const Style *st = box->style;
    if (!s->have_prev) return 0;
    int ok = web_line_break(s->prev, c, s->prev_cp, cp);
    if (!ok && st->word_break == WB_BREAK_ALL && c != LB_SP && s->prev != LB_GL && c != LB_GL && c != LB_CL && c != LB_CM && c != LB_EX) ok = 1;
    if (ok && st->word_break == WB_KEEP_ALL && s->prev != LB_SP && s->prev != LB_HY && s->prev != LB_BA && s->prev != LB_ZW &&
        web_is_cjk(cp) && web_is_cjk(s->prev_cp) && c == LB_ID && s->prev == LB_ID)
        ok = 0;
    if (s->shy) ok = 1;
    if (ok) {
        int allowed = box == s->prev_box ? wraps(st) : boundary_wraps(s, box);
        if (!allowed) ok = 0;
    }
    if (ok) {
        if (s->opens >= 0) {
            s->v[s->opens].flags |= AF_BREAK;
            return 0;
        }
        return AF_BREAK;
    }
    return s->opens < 0 && wraps(st) && c != LB_CM ? AF_WORD : 0;
}

static void passed(Shaper *s, const Box *box, LineClass c, u32 cp) {
    s->prev = c;
    s->prev_cp = cp;
    s->prev_box = box;
    s->have_prev = 1;
    s->opens = -1;
    s->shy = 0;
}

static void forced_break(Shaper *s, Box *box, int in_text) {
    Atom *a = add(s, ATOM_BREAK, box);
    a->flags = AF_KEEP;
    if (in_text) k_buf_byte(&s->text, '\n');
    s->have_prev = 0;
    s->after_space = 1;
    s->opens = -1;
    s->shy = 0;
    s->newline = 0;
}

static float advance(const Shaper *s, const Style *st, int face, int glyph, u32 cp, int upright) {
    (void)cp;
    if (upright) return st->font_size;
    return k_font_advance(s->d->faces[face]->font, glyph) * st->font_size;
}

static void space(Shaper *s, Box *box, const Style *st, u32 cp, int keep) {
    int face = web_face_primary(s->d, st);
    u8 f = opportunity(s, box, keep && s->after_space && st->white_space == WS_BREAK_SPACES ? LB_AL : LB_SP, cp);
    Atom *a = add(s, ATOM_GLYPH, box);
    a->face = (u16)face;
    a->glyph = (u32)k_font_glyph(s->d->faces[face]->font, cp == 0xA0 ? 0xA0 : ' ');
    a->adv = k_font_advance(s->d->faces[face]->font, (int)a->glyph) * st->font_size + css_px(st->letter_spacing, 0) +
             css_px(st->word_spacing, st->font_size * 0.25f);
    a->flags = (u8)((f & ~AF_WORD) | AF_SPACE | (keep ? AF_KEEP : 0));
    k_buf_utf8(&s->text, cp);
    passed(s, box, LB_SP, cp);
    s->after_space = 1;
}

/* Joins glyphs[first..n) with the ligatures of their font. */
static void ligatures(Shaper *s, int first, const Style *st) {
    int out = first;
    for (int i = first; i < s->n;) {
        Atom a = s->v[i];
        int g[4], k = 0, used = 0;
        while (k < 4 && i + k < s->n && s->v[i + k].type == ATOM_GLYPH && s->v[i + k].face == a.face &&
               !(s->v[i + k].glyph & GLYPH_SMALL) && !(k && (s->v[i + k].flags & (AF_BREAK | AF_SPACE)))) {
            g[k] = (int)s->v[i + k].glyph;
            k++;
        }
        int lig = k > 1 ? k_font_ligature(s->d->faces[a.face]->font, g, k, &used) : 0;
        if (lig && used > 1) {
            a.glyph = (u32)lig;
            a.adv = k_font_advance(s->d->faces[a.face]->font, lig) * st->font_size;
            i += used;
        } else {
            i++;
        }
        s->v[out++] = a;
    }
    s->n = out;
}

static void kerning(Shaper *s, int first, const Style *st) {
    for (int i = first; i + 1 < s->n; i++) {
        Atom *a = &s->v[i], *b = a + 1;
        if (b->type == ATOM_SHY && i + 2 < s->n) b++;
        if (a->type != ATOM_GLYPH || b->type != ATOM_GLYPH || a->face != b->face || ((a->glyph ^ b->glyph) & GLYPH_SMALL)) continue;
        float k = k_font_kern(s->d->faces[a->face]->font, (int)GLYPH_ID(a->glyph), (int)GLYPH_ID(b->glyph));
        if (k > -0.5f && k < 0.5f) a->adv += k * st->font_size * (a->glyph & GLYPH_SMALL ? SMALL_CAPS : 1);
    }
}

static int fits_run(const Atom *a, const Atom *b, int spaces) { /* b goes on with the run of a */
    return b->type == ATOM_GLYPH && b->face == a->face && !((a->glyph ^ b->glyph) & GLYPH_SMALL) && !(b->flags & AF_UPRIGHT) &&
           (spaces || !(b->flags & (AF_SPACE | AF_BREAK)));
}

/* The same with everything OpenType can do: from the atoms of single characters
 * to those of the glyphs the font wants. `after`: the character that follows. */
static void features(Shaper *s, int first, const Style *st, const char *lang, u32 before, u32 after) {
    int n = s->n - first;
    Atom *old = k_alloc((size_t)n * sizeof(*old) + 1);
    KGlyphs g = {NULL, 0, 0};
    memcpy(old, s->v + first, (size_t)n * sizeof(*old));
    s->n = first;
    for (int i = 0, e; i < n; i = e) {
        e = i + 1;
        /* some fonts draw a letter in another way next to a space */
        int spaces = old[i].type == ATOM_GLYPH && k_script_of(s->cps[i]) < K_SCRIPT_HEBREW && web_face_contextual(s->d, old[i].face);
        if (old[i].type != ATOM_GLYPH || old[i].flags & AF_UPRIGHT || (old[i].flags & AF_SPACE && !spaces)) {
            K_PUSH(s->v, s->n, s->cap, old[i]);
            continue;
        }
        KScript script = k_script_of(s->cps[i]);
        while (e < n && fits_run(&old[i], &old[e], spaces)) {
            KScript t = k_script_of(s->cps[e]);
            if (t != K_SCRIPT_COMMON && script != K_SCRIPT_COMMON && t != script) break;
            if (script == K_SCRIPT_COMMON) script = t;
            e++;
        }
        g.n = 0;
        for (int k = i; k < e; k++) {
            KGlyph one;
            memset(&one, 0, sizeof(one));
            one.cp = s->cps[k];
            one.glyph = (int)GLYPH_ID(old[k].glyph);
            one.cluster = k;
            K_PUSH(g.v, g.n, g.cap, one);
        }
        int rtl = script >= K_SCRIPT_HEBREW && script <= K_SCRIPT_NKO;
        const KShaper *shaper = web_shaper(s->d, st, old[i].face, script, lang, rtl);
        k_shape(shaper, &g, i ? (old[i - 1].type == ATOM_GLYPH ? s->cps[i - 1] : 0) : before, e < n ? (old[e].type == ATOM_GLYPH ? s->cps[e] : 0) : after);
        u32 small = old[i].glyph & GLYPH_SMALL;
        float size = st->font_size * (small ? SMALL_CAPS : 1), letter = css_px(st->letter_spacing, 0);
        for (int k = 0; k < g.n; k++) {
            const KGlyph *q = &g.v[k];
            Atom a = old[q->cluster];
            int head = !k || g.v[k - 1].cluster != q->cluster, tail = k + 1 == g.n || g.v[k + 1].cluster != q->cluster;
            if (a.flags & AF_SPACE && head) a.adv += (q->adv - k_font_advance(s->d->faces[a.face]->font, (int)GLYPH_ID(a.glyph))) * size;
            else a.adv = q->adv * size + (tail && !(s->joined && rtl) ? letter : 0);
            a.glyph = ((u32)q->glyph & 0xFFFF) | small;
            if (!head) a.flags &= (u8) ~(AF_BREAK | AF_WORD | AF_MARK);
            if ((q->x != 0 || q->y != 0 || q->back) && s->nmoves < 0x7FFE) {
                Move m = {q->x * size, q->y * size, q->back};
                if (!s->nmoves) K_PUSH(s->moves, s->nmoves, s->cmoves, m); /* 0 = not moved */
                a.glyph |= (u32)s->nmoves << 16;
                K_PUSH(s->moves, s->nmoves, s->cmoves, m);
            }
            K_PUSH(s->v, s->n, s->cap, a);
        }
    }
    k_free(g.v);
    k_free(old);
}

/* What hangs from another glyph is placed from its own pen, once the widths and
 * the direction are known. */
static void settle_moves(Shaper *s) {
    for (int i = 0; s->nmoves && i < s->n; i++) {
        const Atom *a = &s->v[i];
        if (a->type != ATOM_GLYPH || !GLYPH_MOVE(a->glyph) || a->flags & AF_RTL) continue;
        Move *m = &s->moves[GLYPH_MOVE(a->glyph)];
        for (int k = K_MAX(i - m->back, 0); k < i; k++) m->x -= s->v[k].adv;
    }
}

/* The letter with its accent as one character, when there is one. */
static u32 compose(u32 base, u32 mark) {
    WCHAR in[2] = {(WCHAR)base, (WCHAR)mark}, out[4];
    if (base > 0xFFFF || mark > 0xFFFF || base < 'A') return 0;
    return FoldStringW(MAP_PRECOMPOSED, in, 2, out, 4) == 1 ? out[0] : 0;
}

/* Lines of Thai and its like are cut between words. */
static void find_words(Shaper *s, int first, const Style *st) {
    int n = s->n - first;
    u8 *ok = k_alloc((size_t)n + 1);
    for (int i = 0, e; i < n; i = e) {
        for (e = i; e < n && s->v[first + e].type == ATOM_GLYPH && web_needs_words(s->cps[e]);) e++;
        if (e - i > 1) web_words(s->cps + i, e - i, ok + i);
        e += e == i;
    }
    for (int i = 1; i < n && wraps(st); i++)
        if (ok[i] && s->v[first + i].type == ATOM_GLYPH) s->v[first + i].flags = (u8)((s->v[first + i].flags & ~AF_WORD) | AF_BREAK);
    k_free(ok);
}

/* The word that starts at p, and where it may be cut. */
static u64 hyphen_points(const char *lang, const char *p, const char *end) {
    u32 w[64];
    int n = 0;
    while (p < end && n < 63) {
        u32 c = k_utf8_next(&p, end);
        if (c == 0xAD) return 0; /* the author did it */
        if (web_is_combining(c) || web_line_class(c, 0) != LB_AL || web_is_punct(c)) break;
        w[n++] = web_lower(c);
    }
    return web_hyphens(lang, w, n);
}

static void soft_hyphen(Shaper *s, Box *box, const Style *st) {
    int face = web_face_primary(s->d, st);
    const KFont *f = s->d->faces[face]->font;
    Atom *a = add(s, ATOM_SHY, box);
    a->face = (u16)face;
    a->glyph = (u32)k_font_glyph(f, '-');
    a->adv = k_font_advance(f, (int)a->glyph) * st->font_size;
    s->shy = 1;
}

/* First letter of the text after a box, if nothing comes between. */
static u32 char_after(const Shaper *s, const Box *b) {
    for (int guard = 0; b && b != s->block && guard < 50; guard++) {
        const Box *n = b->next;
        while (n && n->type == BOX_INLINE && n->first) n = n->first;
        if (n) {
            const char *p = n->text;
            return n->type == BOX_TEXT && n->text_len ? k_utf8_next(&p, p + n->text_len) : 0;
        }
        b = b->parent;
        if (b && b->type != BOX_INLINE) return 0;
    }
    return 0;
}

static void text(Shaper *s, Box *box) {
    const Style *st = s->over && box->style == s->block->style ? s->over : box->style;
    const char *p = box->text, *end = p + box->text_len, *lang = lang_of(box->node);
    int ws = st->white_space, collapse = ws == WS_NORMAL || ws == WS_NOWRAP || ws == WS_PRE_LINE;
    int keep_lines = ws != WS_NORMAL && ws != WS_NOWRAP, first = s->n, face = -1;
    int turned = st->orient && st->writing_mode < WM_SIDEWAYS_RL && st->text_orientation != TO_SIDEWAYS;
    float letter = css_px(st->letter_spacing, 0);
    int fancy = web_wants_features(st), words = 0, real_caps = 0, in_word = 0, letters = 0;
    u64 cuts = 0;
    u32 before = s->have_prev ? s->prev_cp : 0;
    s->ncps = s->joined = 0;
#define NOTE(cp) do { while (s->ncps < s->n - first) K_PUSH(s->cps, s->ncps, s->ccps, 0u); s->cps[s->ncps - 1] = (cp); } while (0)
    while (p < end) {
        const char *start = p;
        u32 cp = k_utf8_next(&p, end);
        if (cp == '\r') continue;
        if (cp == '\n' && keep_lines) {
            /* spaces before a kept line break go away when they collapse */
            if (collapse && s->n > first && (s->v[s->n - 1].flags & (AF_SPACE | AF_KEEP)) == AF_SPACE) s->v[s->n - 1].adv = 0;
            forced_break(s, box, 1);
            continue;
        }
        if (cp == ' ' || cp == '\n' || cp == '\t' || cp == '\f') {
            s->cap_next = 1;
            in_word = 0;
            if (!collapse) {
                if (cp == '\t') {
                    Atom *a = add(s, ATOM_TAB, box);
                    a->flags = AF_KEEP;
                    k_buf_byte(&s->text, '\t');
                    passed(s, box, LB_SP, ' ');
                } else {
                    space(s, box, st, ' ', 1);
                }
                continue;
            }
            if (s->after_space) {
                s->newline |= cp == '\n';
                continue;
            }
            /* a line break in the source between two ideographs is not a space */
            if (cp == '\n' || memchr(start, '\n', (size_t)(end - start))) {
                const char *q = start;
                int nl = 0;
                u32 next = 0;
                while (q < end) {
                    next = k_utf8_next(&q, end);
                    if (next != ' ' && next != '\n' && next != '\t' && next != '\r') break;
                    nl |= next == '\n';
                    next = 0;
                }
                if (nl && next && web_is_cjk(next) && web_is_cjk(s->prev_cp) && s->have_prev) continue;
            }
            space(s, box, st, ' ', 0);
            continue;
        }
        s->after_space = 0;
        if (cp == 0xAD) {
            if (st->hyphens != HY_NONE) soft_hyphen(s, box, st);
            continue;
        }
        if (cp == 0x200B) {
            passed(s, box, LB_ZW, cp);
            continue;
        }
        if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0) || cp == 0xFEFF || (cp >= 0x2060 && cp <= 0x2064)) {
            if (cp == 0x2060) passed(s, box, LB_GL, cp);
            continue;
        }
        if (cp == 0x200E || cp == 0x200F || cp == 0x61C || (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069)) {
            add(s, ATOM_BIDI, box)->glyph = cp;
            s->bidi = 1;
            continue;
        }
        if (st->hyphens == HY_AUTO) {
            int letter_here = cp > '9' && web_line_class(cp, 0) == LB_AL && !web_is_punct(cp);
            if (letter_here && !in_word) cuts = wraps(st) ? hyphen_points(lang, start, end) : 0, letters = 0;
            else if (letter_here && cuts >> letters & 1) soft_hyphen(s, box, st);
            in_word = letter_here;
            letters += letters < 63;
        }
        LineClass c = web_line_class(cp, st->line_strict == 3);
        u8 flags = opportunity(s, box, c, cp);
        u32 source = cp, small = 0;
        if (st->text_transform == TT_UPPER) cp = web_upper(cp);
        else if (st->text_transform == TT_LOWER) cp = web_lower(cp);
        else if (st->text_transform == TT_CAPITALIZE && s->cap_next) cp = web_upper(cp);
        if (!web_is_punct(source)) s->cap_next = 0;
        if (st->font_caps && !real_caps) {
            static const u32 tags[] = {0, 0x736D6370, 0x63327363, 0x70636170, 0x63327063, 0x756E6963, 0x7469746C}; /* smcp c2sc pcap c2pc unic titl */
            real_caps = web_face_has(s->d, face >= 0 ? face : web_face_for(s->d, st, lang, cp, -1), tags[st->font_caps]) ? 1 : -1;
            fancy |= real_caps > 0;
        }
        if (st->font_caps && real_caps < 0 && st->font_caps != CAPS_TITLING) {
            u32 up = web_upper(cp);
            if (up != cp || (st->font_caps != CAPS_SMALL && st->font_caps != CAPS_PETITE)) small = GLYPH_SMALL;
            cp = up;
        }
        if (st->math_variant) cp = web_math_letter(cp, st->math_variant);
        if (web_bidi_class(cp) == BD_R || web_bidi_class(cp) == BD_AN) s->rtl = 1;
        KScript script = cp >= 0x300 ? k_script_of(cp) : K_SCRIPT_LATIN;
        if (script >= K_SCRIPT_HEBREW || (c == LB_CM && cp != 0xFE0E)) fancy = 1;
        if (script >= K_SCRIPT_ARABIC && script <= K_SCRIPT_NKO) s->joined = 1;
        if (web_needs_words(cp)) words = 1;
        if (c == LB_CM && s->n > first && s->v[s->n - 1].type == ATOM_GLYPH && s->ncps == s->n - first && script == K_SCRIPT_COMMON) {
            Atom *b = &s->v[s->n - 1]; /* one glyph for both is better than two */
            u32 whole = compose(s->cps[s->ncps - 1], cp);
            int g = whole ? k_font_glyph(s->d->faces[b->face]->font, whole) : 0;
            if (g) {
                b->adv += (k_font_advance(s->d->faces[b->face]->font, g) - k_font_advance(s->d->faces[b->face]->font, (int)GLYPH_ID(b->glyph))) * st->font_size;
                b->glyph = (b->glyph & GLYPH_SMALL) | (u32)g;
                s->cps[s->ncps - 1] = whole;
                k_buf_append(&s->text, start, (size_t)(p - start));
                continue;
            }
        }
        /* marks and joiners follow the font of their base when it has them */
        int f = face;
        if (c != LB_CM || f < 0 || !k_font_glyph(s->d->faces[f]->font, cp)) f = web_face_for(s->d, st, lang, cp, face);
        const KFont *font = s->d->faces[f]->font;
        int g = k_font_glyph(font, cp);
        if (!g && c == LB_CM && cp != 0x200D && cp != 0x200C) continue; /* an unsupported mark is better invisible than a box */
        int upright = turned && (web_is_upright(cp) || st->text_orientation == TO_UPRIGHT);
        if (turned && web_is_cjk(cp)) {
            int vert = k_font_vertical(font, g);
            if (vert != g) g = vert, upright = 1;
        }
        face = f;
        Atom *a = add(s, ATOM_GLYPH, box);
        a->face = (u16)f;
        a->glyph = (u32)g | small;
        NOTE(cp);
        a->adv = !g && c == LB_CM ? 0 : advance(s, st, f, g, cp, upright) * (small ? SMALL_CAPS : 1) + (c == LB_CM ? 0 : letter);
        a->flags = (u8)(flags | (web_is_cjk(cp) ? AF_CJK : 0) | (upright ? AF_UPRIGHT : 0));
        if (cp == 0xA0) {
            a->flags |= AF_SPACE | AF_KEEP;
            a->adv += css_px(st->word_spacing, st->font_size * 0.25f);
        }
        if (st->text_emphasis.kind && c != LB_CM && !web_is_punct(source) && source != 0x3000) a->flags |= AF_MARK, s->marks = 1;
        k_buf_append(&s->text, start, (size_t)(p - start));
        if (c == LB_CM && s->have_prev) s->opens = -1;
        else passed(s, box, c, source);
    }
    if (s->n == first) return;
    while (s->ncps < s->n - first) K_PUSH(s->cps, s->ncps, s->ccps, 0u);
    if (words) find_words(s, first, st);
    for (int i = first; i < s->n && !fancy; i++) { /* script faces that a book brings along */
        const Atom *a = &s->v[i];
        if (a->type != ATOM_GLYPH || (i > first && a->face == s->v[i - 1].face)) continue;
        fancy = s->d->faces[a->face]->embedded && web_face_contextual(s->d, a->face);
    }
    if (fancy) {
        features(s, first, st, lang, before, s->joined ? char_after(s, box) : 0);
        return;
    }
    if (!(st->no_liga & 1) && letter == 0) ligatures(s, first, st);
    if (!st->font_kerning) kerning(s, first, st);
}
#undef NOTE

/* First or last character of the base of a ruby pair. */
static u32 edge_char(const Box *b, int last) {
    u32 cp = 0;
    for (const Box *c = last ? b->last : b->first; c; c = last ? c->prev : c->next) {
        if (c->type == BOX_TEXT && c->text_len) {
            const char *p = c->text, *e = p + c->text_len;
            while (p < e) {
                cp = k_utf8_next(&p, e);
                if (!last && cp > ' ') break;
            }
            return cp;
        }
        if ((cp = edge_char(c, last)) != 0) return cp;
    }
    return 0;
}

static void walk(Shaper *s, Box *parent) {
    for (Box *c = parent->first; c; c = c->next) {
        if (c->flt || c->abs || c->note) {
            add(s, c->flt ? ATOM_FLOAT : ATOM_ABS, c);
        } else if (c->type == BOX_TEXT) {
            text(s, c);
        } else if (c->type == BOX_BR) {
            forced_break(s, c, 1);
        } else if (c->type == BOX_WBR) {
            if (s->have_prev) passed(s, c, LB_ZW, 0x200B);
        } else if (c->type == BOX_TAB) {
            Atom *a = add(s, ATOM_TAB, c);
            a->flags = AF_KEEP | opportunity(s, c, LB_AL, 'a');
            k_buf_byte(&s->text, '\t');
            passed(s, c, LB_SP, ' ');
            s->after_space = 0;
        } else if (c->type == BOX_INLINE) {
            if (s->opens < 0) s->opens = s->n;
            s->bidi |= c->style->unicode_bidi != UB_NORMAL && (c->style->direction != s->block->style->direction || c->style->unicode_bidi >= UB_OVERRIDE);
            s->effects |= web_has_effect(c->style);
            add(s, ATOM_OPEN, c);
            walk(s, c);
            add(s, ATOM_CLOSE, c);
        } else {
            u32 a = 0x4E00, b = 0x4E00;
            if (c->type == BOX_RUBY && c->first) {
                a = edge_char(c->first, 0);
                b = edge_char(c->first, 1);
            }
            if (c->type == BOX_MATH) a = b = 'x'; /* what follows stays with it, as with a word */
            u8 f = opportunity(s, c, a ? web_line_class(a, 0) : LB_ID, a);
            Atom *o = add(s, ATOM_OBJECT, c);
            o->flags = f & ~AF_WORD;
            if (c->type != BOX_RUBY) k_buf_utf8(&s->text, 0xFFFC);
            passed(s, c, b ? web_line_class(b, 0) : LB_ID, b);
            s->after_space = 0;
        }
    }
}

/* ---- right to left ------------------------------------------------------------- */

static void levels(Shaper *s, Inline *in) {
    in->levels = k_alloc((size_t)s->n + 1);
    in->base_rtl = (u8)web_bidi(s->block, in, s->v, s->n, in->levels);
    for (int i = 0; i < s->n; i++) {
        Atom *a = &s->v[i];
        if (!(in->levels[i] & 1)) continue;
        a->flags |= AF_RTL;
        if (a->type != ATOM_GLYPH || GLYPH_MOVE(a->glyph)) continue;
        const char *p = in->text + a->text; /* brackets are mirrored */
        u32 cp = k_utf8_next(&p, in->text + in->len), m = web_mirror(cp);
        if (m != cp) a->glyph = (a->glyph & GLYPH_SMALL) | (u32)k_font_glyph(s->d->faces[a->face]->font, m);
    }
}

static void run(Shaper *s, WebDoc *d, Box *b, const Style *over) {
    memset(s, 0, sizeof(*s));
    s->d = d;
    s->block = b;
    s->over = over;
    s->opens = -1;
    s->after_space = 1;
    s->cap_next = 1;
    walk(s, b);
    k_free(s->cps);
}

void web_shape(WebDoc *d, Box *b) {
    Shaper s;
    if (b->inl) return;
    Inline *in = b->inl = k_alloc(sizeof(*in));
    in->next = d->inlines;
    d->inlines = in;
    if (b->first_line) {
        run(&s, d, b, b->first_line);
        settle_moves(&s);
        in->first_atoms = s.v;
        in->nfirst = s.n;
        in->first_moves = s.moves;
        k_buf_free(&s.text);
    }
    run(&s, d, b, NULL);
    in->atoms = s.v;
    in->natoms = s.n;
    in->text = k_buf_cstr(&s.text);
    in->len = (u32)s.text.len;
    in->marks = (u8)s.marks;
    in->effects = (u8)s.effects;
    if (s.rtl || s.bidi || b->style->direction == DIR_RTL || b->style->unicode_bidi >= UB_OVERRIDE) {
        in->rtl = 1;
        levels(&s, in);
    }
    settle_moves(&s);
    in->moves = s.moves;
    d->memory += (size_t)s.cap * sizeof(Atom) + s.text.cap + (size_t)s.cmoves * sizeof(Move);
}