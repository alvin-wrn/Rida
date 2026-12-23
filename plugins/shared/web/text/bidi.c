/*
 * The bidirectional algorithm (UAX 9) over atoms. Embeddings and isolates come
 * from `unicode-bidi` on inline boxes and from the control characters.
 */
#include "web/text/text.h"

#define MAX_LEVEL 125

typedef struct Entry { u8 level, forced, isolate; int seq; u32 closes; const Box *box; } Entry;
typedef struct Bidi {
    const Atom *v;
    const char *text, *end;
    u8 *level, *cls;
    int *next;                 /* the following atom of the same sequence */
    int *head, *tail;          /* of each sequence */
    int nseq, cseq, ctail;
} Bidi;

static u32 char_of(const Bidi *b, int i) {
    const char *p = b->text + b->v[i].text;
    if (b->v[i].type == ATOM_BIDI) return b->v[i].glyph;
    return b->v[i].type == ATOM_GLYPH && p < b->end ? k_utf8_next(&p, b->end) : 0;
}

static int new_seq(Bidi *b) {
    int n = b->nseq;
    K_PUSH(b->head, b->nseq, b->cseq, -1);
    b->nseq = n;
    K_PUSH(b->tail, b->nseq, b->ctail, -1);
    return n;
}

static void put(Bidi *b, int i, const Entry *e, BidiClass c) {
    b->level[i] = e->level;
    b->cls[i] = (u8)(e->forced ? (e->forced == 1 ? BD_L : BD_R) : c);
    b->next[i] = -1;
    if (b->tail[e->seq] < 0) b->head[e->seq] = i;
    else b->next[b->tail[e->seq]] = i;
    b->tail[e->seq] = i;
}

/* Direction of the first strong character, isolates apart; -1 = none. */
static int first_strong(const Bidi *b, int i, int n) {
    int depth = 0;
    for (; i < n && b->v[i].type != ATOM_BREAK; i++) {
        u32 cp = char_of(b, i);
        if (cp >= 0x2066 && cp <= 0x2068) depth++;
        else if (cp == 0x2069 && --depth < 0) return -1;
        if (depth || !cp) continue;
        BidiClass c = web_bidi_class(cp);
        if (c == BD_L || c == BD_R) return c == BD_R;
    }
    return -1;
}

static int close_of(const Bidi *b, int i, int n) { /* end of an inline box */
    const Box *box = b->v[i].box;
    for (i++; i < n; i++)
        if (b->v[i].type == ATOM_CLOSE && b->v[i].box == box) return i;
    return n;
}

/* The rules W, N and I for one sequence. */
static void resolve(Bidi *b, int s, int n, int base) {
    int first = b->head[s], last = b->tail[s];
    if (first < 0) return;
    int level = b->level[first], before = first ? b->level[first - 1] : base, after = last + 1 < n ? b->level[last + 1] : base;
    BidiClass sos = K_MAX(level, before) & 1 ? BD_R : BD_L, eos = K_MAX(level, after) & 1 ? BD_R : BD_L, prev = sos, strong = sos;
    BidiClass own = level & 1 ? BD_R : BD_L;
    u8 *c = b->cls;
    for (int i = first; i >= 0; i = b->next[i]) {
        if (c[i] == BD_NSM) c[i] = (u8)prev;
        prev = (BidiClass)c[i];
        if (c[i] == BD_L || c[i] == BD_R) {
            u32 cp = c[i] == BD_R ? char_of(b, i) : 0;
            strong = cp >= 0x600 && (cp < 0x7C0 || (cp >= 0x860 && cp < 0x900) || (cp >= 0xFB50 && cp < 0xFF00)) ? BD_AN : BD_L;
        }
        if (c[i] == BD_EN && strong == BD_AN) c[i] = BD_AN; /* after an Arabic letter, not after a Hebrew one */
    }
    /* separators between numbers, signs next to them */
    for (int i = first, p = -1; i >= 0; p = i, i = b->next[i]) {
        u32 cp = c[i] == BD_ON && b->v[i].type == ATOM_GLYPH ? char_of(b, i) : 0;
        int q = b->next[i];
        if (!cp) continue;
        int sep = cp == ',' || cp == '.' || cp == ':' || cp == '/' || cp == '+' || cp == '-' || cp == 0x2212, plus = cp == '+' || cp == '-' || cp == 0x2212;
        int sign = cp == '%' || cp == '$' || cp == '#' || cp == 0xB0 || (cp >= 0xA2 && cp <= 0xA5) || cp == 0x20AC || cp == 0x2030;
        if (sep && p >= 0 && q >= 0 && c[p] == c[q] && (c[p] == BD_EN || (c[p] == BD_AN && !plus))) c[i] = c[p];
        if (sign && ((p >= 0 && c[p] == BD_EN) || (q >= 0 && c[q] == BD_EN))) c[i] = BD_EN;
    }
    strong = sos;
    for (int i = first; i >= 0; i = b->next[i]) {
        if (c[i] == BD_L || c[i] == BD_R) strong = (BidiClass)c[i];
        else if (c[i] == BD_EN && strong == BD_L) c[i] = BD_L;
    }
    /* brackets take a direction together */
    int open[64], no = 0;
    u32 want[64];
    for (int i = first; i >= 0; i = b->next[i]) {
        u32 cp = c[i] == BD_ON && b->v[i].type == ATOM_GLYPH ? char_of(b, i) : 0, m = cp ? web_mirror(cp) : 0;
        if (!cp || m == cp || cp == '<' || cp == '>' || cp == 0xAB || cp == 0xBB) continue;
        if (m > cp) {
            if (no < K_COUNT(open)) open[no] = i, want[no++] = m;
            continue;
        }
        int k = no;
        while (k && want[k - 1] != cp) k--;
        if (!k) continue;
        no = k - 1;
        int same = 0, other = 0, a = open[no];
        for (int q = b->next[a]; q >= 0 && q != i; q = b->next[q]) {
            BidiClass w = c[q] == BD_EN || c[q] == BD_AN ? BD_R : (BidiClass)c[q];
            if (w == own) same = 1;
            else if (w == BD_L || w == BD_R) other = 1;
        }
        if (!same && !other) continue;
        BidiClass d = own;
        if (!same) {
            BidiClass ctx = sos;
            for (int q = first; q >= 0 && q != a; q = b->next[q])
                if (c[q] == BD_L || c[q] == BD_R || c[q] == BD_EN || c[q] == BD_AN) ctx = c[q] == BD_L ? BD_L : BD_R;
            if (ctx != own) d = ctx;
        }
        c[a] = c[i] = (u8)d;
    }
    /* neutrals take the direction around them, or that of the embedding */
    prev = sos;
    for (int i = first; i >= 0;) {
        if (c[i] != BD_ON && c[i] != BD_WS) {
            prev = c[i] == BD_L ? BD_L : BD_R;
            i = b->next[i];
            continue;
        }
        int e = i;
        while (e >= 0 && (c[e] == BD_ON || c[e] == BD_WS)) e = b->next[e];
        BidiClass r = e < 0 ? eos : c[e] == BD_L ? BD_L : BD_R, d = prev == r ? r : own;
        for (int k = i; k != e; k = b->next[k]) c[k] = (u8)d;
        i = e;
    }
    for (int i = first; i >= 0; i = b->next[i])
        b->level[i] = (u8)(level + (level & 1 ? c[i] != BD_R : c[i] == BD_R ? 1 : c[i] == BD_L ? 0 : 2));
}

int web_bidi(const Box *block, const Inline *in, const Atom *v, int n, u8 *levels) {
    Bidi b = {v, in->text, in->text + in->len, levels, k_alloc((size_t)n + 1), k_alloc(((size_t)n + 1) * sizeof(int)), NULL, NULL, 0, 0, 0};
    const Style *s = block->style;
    int plain = s->unicode_bidi == UB_PLAINTEXT, strong = plain ? first_strong(&b, 0, n) : -1, result = 0;
    Entry stack[MAX_LEVEL + 2];
    int depth = 0, over = 0;
    for (int from = 0; from < n || from == 0;) { /* a paragraph at a time */
        int to = from;
        while (to < n && v[to].type != ATOM_BREAK) to++;
        if (plain && from) strong = first_strong(&b, from, n);
        int base = plain && strong >= 0 ? strong : s->direction == DIR_RTL;
        if (!from) result = base;
        int forced = s->unicode_bidi == UB_OVERRIDE || s->unicode_bidi == UB_ISOLATE_OVERRIDE;
        if (!from) {
            Entry root = {(u8)base, (u8)(forced ? 1 + (s->direction == DIR_RTL) : 0), 0, 0, 0, NULL};
            stack[0] = root;
        }
        stack[0].level = (u8)base;
        b.nseq = 0;
        for (int k = 0; k <= depth; k++) stack[k].seq = new_seq(&b); /* boxes stay open over a forced break */
        for (int i = from; i < to; i++) {
            const Atom *a = &v[i];
            int kind = 0, rtl = 0; /* 1 embed, 2 isolate; + 4 override */
            u32 closes = 0, cp = 0;
            if (a->type == ATOM_OPEN) {
                const Style *t = a->box->style;
                rtl = t->direction == DIR_RTL;
                switch (t->unicode_bidi) {
                case UB_EMBED: kind = 1; break;
                case UB_ISOLATE: kind = 2; break;
                case UB_OVERRIDE: kind = 5; break;
                case UB_ISOLATE_OVERRIDE: kind = 6; break;
                case UB_PLAINTEXT: {
                    int d = first_strong(&b, i + 1, close_of(&b, i, to));
                    kind = 2;
                    if (d >= 0) rtl = d;
                    break;
                }
                }
            } else if (a->type == ATOM_BIDI) {
                cp = a->glyph;
                if (cp == 0x202A || cp == 0x202B) kind = 1, rtl = cp == 0x202B, closes = 0x202C;
                else if (cp == 0x202D || cp == 0x202E) kind = 5, rtl = cp == 0x202E, closes = 0x202C;
                else if (cp >= 0x2066 && cp <= 0x2068) {
                    kind = 2, rtl = cp == 0x2067, closes = 0x2069;
                    if (cp == 0x2068) rtl = first_strong(&b, i + 1, to) == 1;
                }
            }
            Entry *e = &stack[depth];
            if (kind) {
                int level = rtl ? (e->level + 1) | 1 : (e->level + 2) & ~1;
                put(&b, i, e, BD_ON);
                if (level > MAX_LEVEL || depth >= MAX_LEVEL || over) {
                    over++;
                    continue;
                }
                Entry in_ = {(u8)level, (u8)(kind & 4 ? 1 + rtl : 0), (u8)(kind & 2), new_seq(&b), closes, a->type == ATOM_OPEN ? a->box : NULL};
                stack[++depth] = in_;
                continue;
            }
            int ends = (a->type == ATOM_CLOSE && a->box->style->unicode_bidi != UB_NORMAL) || cp == 0x202C || cp == 0x2069;
            if (ends && over) {
                over--;
            } else if (ends) {
                int k = depth;
                while (k && !(cp ? stack[k].closes == cp : stack[k].box == a->box)) {
                    if (cp && (stack[k].box || (cp == 0x202C && stack[k].isolate))) k = 1; /* belongs to something outside */
                    k--;
                }
                if (k > 0) {
                    int isolate = stack[k].isolate;
                    depth = k - 1;
                    if (!isolate) stack[depth].seq = new_seq(&b);
                }
            }
            BidiClass c = BD_ON;
            if (a->type == ATOM_BIDI && (cp == 0x200E || cp == 0x200F || cp == 0x61C)) c = cp == 0x200E ? BD_L : BD_R;
            else if (a->type == ATOM_GLYPH && !(a->flags & AF_SPACE)) c = web_bidi_class(char_of(&b, i));
            put(&b, i, &stack[depth], c);
        }
        for (int k = 0; k < b.nseq; k++) resolve(&b, k, to, base);
        if (to < n) levels[to] = (u8)base;
        from = to + 1;
    }
    k_free(b.cls);
    k_free(b.next);
    k_free(b.head);
    k_free(b.tail);
    return result;
}