/*
 * From inline boxes to atoms: white space processing, case, font choice,
 * kerning, ligatures, Arabic joining, bidirectional levels and the places
 * where a line may break. None of it depends on the width available, so it is
 * done once per block however many times the block is laid out.
 */
#include "web/layout/box.h"
#include "web/text/unicode.h"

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
    int rtl, marks;
    const Box *prev_box;
    int cap_next;      /* text-transform: capitalize */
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
        Atom *a = &s->v[i], *b = &s->v[i + 1];
        if (a->type != ATOM_GLYPH || b->type != ATOM_GLYPH || a->face != b->face || ((a->glyph ^ b->glyph) & GLYPH_SMALL)) continue;
        float k = k_font_kern(s->d->faces[a->face]->font, (int)(a->glyph & 0xFFFFFF), (int)(b->glyph & 0xFFFFFF));
        if (k > -0.5f && k < 0.5f) a->adv += k * st->font_size * (a->glyph & GLYPH_SMALL ? SMALL_CAPS : 1);
    }
}

static u32 arabic(const char *p, const char *end, u32 before, u32 cp, const char **next) {
    const char *q = p;
    u32 after = 0;
    while (q < end) {
        after = k_utf8_next(&q, end);
        if (!web_is_combining(after)) break;
        after = 0;
    }
    int joined = web_arabic_joins(before, 1);
    if (cp == 0x644) {
        static const u16 alef[][2] = {{0x622, 0xFEF5}, {0x623, 0xFEF7}, {0x625, 0xFEF9}, {0x627, 0xFEFB}};
        for (int i = 0; i < 4; i++) {
            if (alef[i][0] != after) continue;
            *next = q;
            return alef[i][1] + (u32)joined;
        }
    }
    u32 f = web_arabic_form(cp, joined, web_arabic_joins(after, 0));
    return f ? f : cp;
}

static void text(Shaper *s, Box *box) {
    const Style *st = s->over && box->style == s->block->style ? s->over : box->style;
    const char *p = box->text, *end = p + box->text_len, *lang = lang_of(box->node);
    int ws = st->white_space, collapse = ws == WS_NORMAL || ws == WS_NOWRAP || ws == WS_PRE_LINE;
    int keep_lines = ws != WS_NORMAL && ws != WS_NOWRAP, first = s->n, face = -1;
    int upright_ok = s->d->vertical && st->text_orientation != TO_SIDEWAYS;
    float letter = css_px(st->letter_spacing, 0);
    int liga = !st->no_liga && letter == 0;
    u32 before = 0;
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
            before = 0;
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
            if (st->hyphens != HY_NONE) {
                Atom *a = add(s, ATOM_SHY, box);
                face = web_face_primary(s->d, st);
                a->face = (u16)face;
                a->glyph = (u32)k_font_glyph(s->d->faces[face]->font, '-');
                a->adv = k_font_advance(s->d->faces[face]->font, (int)a->glyph) * st->font_size;
                s->shy = 1;
            }
            continue;
        }
        if (cp == 0x200B) {
            passed(s, box, LB_ZW, cp);
            continue;
        }
        if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0) || cp == 0xFEFF || cp == 0x2060 || cp == 0x200E || cp == 0x200F ||
            (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069)) {
            if (cp == 0x2060) passed(s, box, LB_GL, cp);
            continue;
        }
        LineClass c = web_line_class(cp, st->line_strict == 3);
        u8 flags = opportunity(s, box, c, cp);
        u32 source = cp, small = 0;
        if (st->text_transform == TT_UPPER) cp = web_upper(cp);
        else if (st->text_transform == TT_LOWER) cp = web_lower(cp);
        else if (st->text_transform == TT_CAPITALIZE && s->cap_next) cp = web_upper(cp);
        if (!web_is_punct(source)) s->cap_next = 0;
        if (st->font_caps) {
            u32 up = web_upper(cp);
            if (up != cp || st->font_caps == CAPS_ALL_SMALL) small = GLYPH_SMALL;
            cp = up;
        }
        if (web_bidi_class(cp) == BD_R || web_bidi_class(cp) == BD_AN) s->rtl = 1;
        if (cp >= 0x600 && cp < 0x700) {
            const char *next = p;
            u32 form = arabic(p, end, before, cp, &next);
            if (form != cp) {
                int f = web_face_for(s->d, st, lang, form, face);
                if (k_font_glyph(s->d->faces[f]->font, form)) cp = form, p = next;
            }
        }
        if (!web_is_combining(source)) before = source;
        /* marks and joiners follow the font of their base when it has them */
        int f = face;
        if (c != LB_CM || f < 0 || !k_font_glyph(s->d->faces[f]->font, cp)) f = web_face_for(s->d, st, lang, cp, face);
        const KFont *font = s->d->faces[f]->font;
        int g = k_font_glyph(font, cp);
        if (!g && c == LB_CM) continue; /* an unsupported mark is better invisible than a box */
        int upright = upright_ok && (web_is_upright(cp) || st->text_orientation == TO_UPRIGHT);
        if (s->d->vertical && web_is_cjk(cp)) {
            int vert = k_font_vertical(font, g);
            if (vert != g) g = vert, upright = 1;
        }
        face = f;
        Atom *a = add(s, ATOM_GLYPH, box);
        a->face = (u16)f;
        a->glyph = (u32)g | small;
        a->adv = advance(s, st, f, g, cp, upright) * (small ? SMALL_CAPS : 1) + (c == LB_CM ? 0 : letter);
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
    if (liga) ligatures(s, first, st);
    if (!st->font_kerning) kerning(s, first, st);
}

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
            add(s, ATOM_OPEN, c);
            walk(s, c);
            add(s, ATOM_CLOSE, c);
        } else {
            u32 a = 0x4E00, b = 0x4E00;
            if (c->type == BOX_RUBY && c->first) {
                a = edge_char(c->first, 0);
                b = edge_char(c->first, 1);
            }
            u8 f = opportunity(s, c, a ? web_line_class(a, 0) : LB_ID, a);
            Atom *o = add(s, ATOM_OBJECT, c);
            o->flags = f & ~AF_WORD;
            if (c->type != BOX_RUBY) k_buf_utf8(&s->text, 0xFFFC);
            passed(s, c, b ? web_line_class(b, 0) : LB_ID, b);
            s->after_space = 0;
        }
    }
}

/* ---- bidirectional levels (the implicit part of UAX 9) ------------------------ */

static void levels(Shaper *s) {
    int base = s->block->style->direction == DIR_RTL;
    u8 *cls = k_alloc((size_t)s->n + 1);
    BidiClass last = base ? BD_R : BD_L, strong = last;
    for (int i = 0; i < s->n; i++) {
        const Atom *a = &s->v[i];
        BidiClass c = BD_ON;
        if (a->type == ATOM_BREAK) {
            strong = last = base ? BD_R : BD_L;
        } else if (a->type == ATOM_GLYPH && !(a->flags & AF_SPACE)) {
            const char *p = (char *)s->text.data + a->text;
            c = web_bidi_class(k_utf8_next(&p, (char *)s->text.data + s->text.len));
            if (c == BD_NSM) c = last;
            if (c == BD_L || c == BD_R) strong = c;
            if (c == BD_EN && strong == BD_L) c = BD_L;
        }
        cls[i] = (u8)c;
        if (c != BD_ON && c != BD_WS) last = c;
    }
    /* neutrals take the direction around them, or the paragraph's */
    for (int i = 0; i < s->n;) {
        if (cls[i] != BD_ON && cls[i] != BD_WS) {
            i++;
            continue;
        }
        int e = i;
        while (e < s->n && (cls[e] == BD_ON || cls[e] == BD_WS)) e++;
        int l = i ? cls[i - 1] != BD_L : base, r = e < s->n ? cls[e] != BD_L : base;
        for (int k = i; k < e; k++) cls[k] = (u8)((l == r ? l : base) ? BD_R : BD_L);
        i = e;
    }
    for (int i = 0; i < s->n; i++) {
        int level = base ? (cls[i] == BD_R ? 1 : 2) : cls[i] == BD_L ? 0 : cls[i] == BD_R ? 1 : 2;
        s->v[i].flags = (u8)((s->v[i].flags & ~AF_RTL) | (level & 1 ? AF_RTL : 0));
        if (level & 1 && s->v[i].type == ATOM_GLYPH) { /* brackets are mirrored */
            const char *p = (char *)s->text.data + s->v[i].text;
            u32 cp = k_utf8_next(&p, (char *)s->text.data + s->text.len), m = web_mirror(cp);
            if (m != cp) s->v[i].glyph = (u32)k_font_glyph(s->d->faces[s->v[i].face]->font, m);
        }
        cls[i] = (u8)level;
    }
    s->block->inl->levels = cls;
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
}

void web_shape(WebDoc *d, Box *b) {
    Shaper s;
    if (b->inl) return;
    Inline *in = b->inl = k_alloc(sizeof(*in));
    in->next = d->inlines;
    d->inlines = in;
    if (b->first_line) {
        run(&s, d, b, b->first_line);
        in->first_atoms = s.v;
        in->nfirst = s.n;
        k_buf_free(&s.text);
    }
    run(&s, d, b, NULL);
    in->atoms = s.v;
    in->natoms = s.n;
    in->text = k_buf_cstr(&s.text);
    in->len = (u32)s.text.len;
    in->marks = (u8)s.marks;
    if (s.rtl || b->style->direction == DIR_RTL) {
        in->rtl = 1;
        levels(&s);
    }
    d->memory += (size_t)s.cap * sizeof(Atom) + s.text.cap;
}
