/* Automatic numbers of lists and headings. */
#include "docx.h"
#include "web/layout/counters.h"

enum { NF_NONE = -1, NF_ORDINAL = -2, NF_LOWER = -3, NF_UPPER = -4 }; /* the rest are list styles of the engine */

int number_format(const char *f) {
    static const struct { const char *name; int v; } all[] = {
        {"decimal", LS_DECIMAL}, {"lowerRoman", LS_LOWER_ROMAN}, {"upperRoman", LS_UPPER_ROMAN}, {"lowerLetter", NF_LOWER},
        {"upperLetter", NF_UPPER}, {"decimalZero", LS_DECIMAL_ZERO}, {"ordinal", NF_ORDINAL}, {"none", NF_NONE}, {"bullet", NF_NONE},
        {"aiueo", LS_KATAKANA}, {"iroha", LS_KATAKANA_IROHA}, {"japaneseCounting", LS_SIMP_CHINESE}, {"chineseCounting", LS_SIMP_CHINESE},
        {"chineseCountingThousand", LS_SIMP_CHINESE}, {"ideographDigital", LS_CJK}, {"japaneseDigitalTenThousand", LS_CJK},
        {"ideographTraditional", LS_CJK_HEAVENLY}, {"ideographZodiac", LS_CJK_EARTHLY}, {"ganada", LS_KOREAN_HANGUL},
        {"hebrew1", LS_HEBREW}, {"arabicIndic", LS_ARABIC_INDIC}};
    for (int i = 0; f && i < K_COUNT(all); i++)
        if (!strcmp(all[i].name, f)) return all[i].v;
    return LS_DECIMAL;
}

void number_text(KBuf *b, int v, int f) {
    if (f == NF_NONE) return;
    if (f == NF_LOWER || f == NF_UPPER) { /* a..z, aa, bb..: not like a spreadsheet */
        if (v < 1) return;
        for (int i = 0; i <= (v - 1) / 26 && i < 30; i++) k_buf_byte(b, (u8)((f == NF_LOWER ? 'a' : 'A') + (v - 1) % 26));
    } else if (f == NF_ORDINAL) {
        int t = v % 100;
        k_buf_fmt(b, "%d%s", v, t >= 11 && t <= 13 ? "th" : v % 10 == 1 ? "st" : v % 10 == 2 ? "nd" : v % 10 == 3 ? "rd" : "th");
    } else {
        web_counter_text(b, v, f);
    }
}

static void read_level(Level *l, const Node *n) {
    l->node = n;
    l->start = (int)num(kid_val(n, "start"), 0);
    l->format = number_format(kid_val(n, "numFmt"));
    l->text = kid_val(n, "lvlText");
    l->restart = (int)num(kid_val(n, "lvlRestart"), -1);
    l->legal = kid(n, "isLgl") && is_on(kid_val(n, "isLgl"));
}

static int find_abstract(const RidaDoc *d, const char *id) {
    for (int i = 0; id && i < d->nabstracts; i++)
        if (!strcmp(d->abstracts[i].id, id)) return i;
    return -1;
}

void numbering_read(RidaDoc *d) {
    const Node *root = kid(d->numbering.root, "numbering");
    for (const Node *n = root ? root->first : NULL; n; n = n->next) {
        if (is(n, "abstractNum") && attr(n, "abstractNumId")) {
            Abstract a;
            memset(&a, 0, sizeof(a));
            a.id = attr(n, "abstractNumId");
            const Node *from = n;
            const char *link = kid_val(n, "numStyleLink"); /* defined by a style that another list belongs to */
            for (const Node *m = link ? root->first : NULL; m; m = m->next)
                if (is(m, "abstractNum") && kid_val(m, "styleLink") && !strcmp(kid_val(m, "styleLink"), link)) from = m;
            for (const Node *l = from->first; l; l = l->next) {
                int i = is(l, "lvl") ? (int)num(attr(l, "ilvl"), -1) : -1;
                if (i >= 0 && i < 9) read_level(&a.lv[i], l);
            }
            K_PUSH(d->abstracts, d->nabstracts, d->cabstracts, a);
        } else if (is(n, "num") && attr(n, "numId")) {
            Num m;
            memset(&m, 0, sizeof(m));
            m.id = attr(n, "numId");
            m.abstract = find_abstract(d, kid_val(n, "abstractNumId"));
            for (const Node *o = n->first; o; o = o->next) {
                int i = is(o, "lvlOverride") ? (int)num(attr(o, "ilvl"), -1) : -1;
                if (i >= 0 && i < 9) m.override[i] = o;
            }
            K_PUSH(d->nums, d->nnums, d->cnums, m);
        }
    }
}

static Num *find_num(RidaDoc *d, const char *id) {
    for (int i = 0; id && i < d->nnums; i++)
        if (!strcmp(d->nums[i].id, id)) return d->nums[i].abstract >= 0 ? &d->nums[i] : NULL;
    return NULL;
}

static Level level_of(const RidaDoc *d, const Num *n, int i) {
    Level l = d->abstracts[n->abstract].lv[i];
    const Node *o = kid(n->override[i], "lvl");
    if (o) read_level(&l, o);
    return l;
}

const Level *numbering_level(RidaDoc *d, const char *id, int i) {
    const Num *n = find_num(d, id);
    if (!n || i < 0 || i > 8) return NULL;
    Level *l = k_arena_alloc(&d->work, sizeof(*l));
    *l = level_of(d, n, i);
    return l->node ? l : NULL;
}

int numbering_level_of_style(RidaDoc *d, const char *id, const char *style) {
    const Num *n = find_num(d, id);
    for (int i = 0; n && style && i < 9; i++) {
        const char *s = kid_val(d->abstracts[n->abstract].lv[i].node, "pStyle");
        if (s && !strcmp(s, style)) return i;
    }
    return 0;
}

void numbering_label(RidaDoc *d, const char *id, int ilvl, KBuf *out) {
    Num *n = find_num(d, id);
    if (!n || ilvl < 0 || ilvl > 8) return;
    Abstract *a = &d->abstracts[n->abstract];
    Level own = level_of(d, n, ilvl);
    const char *again = kid_val(n->override[ilvl], "startOverride");
    if (again && !n->started[ilvl]) {
        a->count[ilvl] = (int)num(again, 1);
        a->used[ilvl] = 1;
    } else if (!a->used[ilvl]) {
        a->count[ilvl] = own.start;
        a->used[ilvl] = 1;
    } else if (a->count[ilvl] < 1000000) {
        a->count[ilvl]++;
    }
    n->started[ilvl] = 1;
    for (int i = ilvl + 1; i < 9; i++) /* deeper levels start over */
        if (a->lv[i].restart < 0 || ilvl < a->lv[i].restart) a->used[i] = 0;
    for (const char *s = own.text; s && *s; s++) {
        if (*s != '%' || s[1] < '1' || s[1] > '9') {
            k_buf_byte(out, (u8)*s);
            continue;
        }
        int i = *++s - '1';
        Level l = level_of(d, n, i);
        if (!a->used[i]) a->count[i] = l.start, a->used[i] = 1; /* a level that was skipped */
        number_text(out, a->count[i], own.legal && i != ilvl ? LS_DECIMAL : l.format);
    }
}
