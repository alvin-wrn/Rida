/* From MathML elements to the boxes of an equation: sizes of scripts, the
 * operators and their spaces, letters in italics. */
#include "web/layout/math.h"

typedef struct Ctx {
    const MathBuild *b;
    int level, display, variant; /* depth of scripts; displaystyle; mathvariant of an ancestor, -1 = none */
    int depth;
} Ctx;

static Box *tree(Ctx c, WebNode *n);

/* ---- boxes ------------------------------------------------------------------------ */

static float shrink(int level) {
    static const float k[] = {1, 0.71f, 0.55f, 0.5f};
    return k[K_CLAMP(level, 0, 3)];
}

enum { LOOK_PLAIN = 0, LOOK_OPERATOR = -1 }; /* what a token asks besides */

static const MathLook *look_of(const Ctx *c, const Style *from, int look) {
    KArena *a = &c->b->d->arena;
    size_t h = ((size_t)from >> 4) * 31 + (size_t)(c->level * 7 + look + 1);
    MathLook *k = &c->b->looks[(h ^ h >> 8) % MATH_LOOKS];
    if (k->style && k->from == from && k->level == c->level && k->orient == c->b->orient && k->look == look) return k;
    Style *s = k_arena_alloc(a, sizeof(*s));
    *s = from->orient == c->b->orient ? *from : *web_oriented(a, from, c->b->orient);
    s->font_size *= shrink(c->level);
    s->display = DISP_INLINE_BLOCK;
    s->white_space = WS_NOWRAP;
    s->line_height.kind = L_FR;
    s->line_height.v = 1.2f;
    s->text_align = TA_LEFT;
    memset(&s->text_indent, 0, sizeof(s->text_indent));
    s->width.kind = s->height.kind = L_AUTO;
    s->max_width.kind = s->max_height.kind = L_NONE;
    memset(&s->min_width, 0, sizeof(s->min_width));
    memset(&s->min_height, 0, sizeof(s->min_height));
    memset(s->margin, 0, sizeof(s->margin));
    memset(s->padding, 0, sizeof(s->padding));
    memset(s->border_width, 0, sizeof(s->border_width));
    s->text_orientation = TO_SIDEWAYS;
    s->position = POS_STATIC;
    s->flt = FLOAT_NONE;
    s->overflow_x = s->overflow_y = OVER_VISIBLE;
    if (look == LOOK_OPERATOR) s->math_variant = s->font_italic = 0;
    else if (look > 0) s->math_variant = (u8)look;
    MathLook made = {from, c->level, c->b->orient, look, s, css_anonymous_style(a, s, DISP_BLOCK)};
    *k = made;
    return k;
}

static Box *new_math(const Ctx *c, MathKind kind, WebNode *n, const Style *from) {
    KArena *a = &c->b->d->arena;
    Box *x = k_arena_alloc(a, sizeof(*x));
    x->type = BOX_MATH;
    x->style = look_of(c, from, LOOK_PLAIN)->style;
    x->node = n;
    x->bfc = 1;
    x->math = k_arena_alloc(a, sizeof(*x->math));
    x->math->kind = (u8)kind;
    x->math->display = (u8)c->display;
    x->math->level = (u8)c->level;
    x->math->rule = -1;
    if (n && !n->box) n->box = x;
    return x;
}

static void append(Box *parent, Box *c) {
    c->parent = parent;
    c->prev = parent->last;
    if (parent->last) parent->last->next = c;
    else parent->first = c;
    parent->last = c;
}

static int is(const WebNode *n, const char *name) { return n->name && !strcmp(n->name, name); }

static int shown(const WebNode *n) { return n->name && n->style && n->style->display != DISP_NONE; }

static WebNode *nth(const WebNode *n, int i) {
    for (WebNode *c = n->first; c; c = c->next)
        if (shown(c) && !i--) return c;
    return NULL;
}

/* The box of a child, or an empty row where it is missing. */
static Box *part(Ctx c, WebNode *n, WebNode *parent) {
    if (n && !is(n, "none")) return tree(c, n);
    return new_math(&c, MATH_ROW, NULL, parent->style);
}

static int truth(const WebNode *n, const char *name, int otherwise) {
    const char *v = web_attr(n, name);
    return v && !strcmp(v, "true") ? 1 : v && !strcmp(v, "false") ? 0 : otherwise;
}

/* ---- tokens ------------------------------------------------------------------------------ */

static Box *token(Ctx c, WebNode *n) {
    Box *x = new_math(&c, MATH_TOKEN, n, n->style), *in = k_arena_alloc(&c.b->d->arena, sizeof(*in));
    char *t = web_node_text(n);
    const char *p = t, *end = t + strlen(t);
    u32 cp = p < end ? k_utf8_next(&p, end) : 0;
    int one = cp && p == end;
    int own = web_math_variant(web_attr(n, "mathvariant"));
    if (own < 0) own = c.variant;
    if (own < 0 && is(n, "mi") && one) own = 2;
    if (is(n, "mo")) {
        x->math->cp = one ? cp : 0;
        x->math->op = MO_OPERATOR;
    }
    const MathLook *k = look_of(&c, n->style, is(n, "mo") ? LOOK_OPERATOR : K_MAX(own, LOOK_PLAIN));
    x->style = k->style;
    in->type = BOX_BLOCK;
    in->anon = in->bfc = 1;
    in->style = k->inside;
    in->node = n;
    append(x, in);
    if (one && cp == '-' && x->math->op) {
        x->math->cp = 0x2212;
        in->first = in->last = k_arena_alloc(&c.b->d->arena, sizeof(*in));
        in->first->type = BOX_TEXT;
        in->first->style = in->style;
        in->first->node = n;
        in->first->parent = in;
        in->first->text = "\xE2\x88\x92";
        in->first->text_len = 3;
        in->lines = in->has_content = 1;
    } else {
        c.b->fill(c.b->user, in, n);
    }
    k_free(t);
    return x;
}

/* A bracket or separator that has no element. */
static Box *sign(Ctx c, WebNode *n, const char *s, int len) {
    const char *p = s;
    Box *x = new_math(&c, MATH_TOKEN, NULL, n->style), *in = k_arena_alloc(&c.b->d->arena, sizeof(*in)), *t = k_arena_alloc(&c.b->d->arena, sizeof(*t));
    x->math->cp = k_utf8_next(&p, s + len);
    x->math->op = MO_OPERATOR;
    in->type = BOX_BLOCK;
    in->anon = in->bfc = in->lines = in->has_content = 1;
    in->style = look_of(&c, n->style, LOOK_PLAIN)->inside;
    in->node = t->node = n;
    t->type = BOX_TEXT;
    t->style = in->style;
    t->text = k_arena_strndup(&c.b->d->arena, s, (size_t)len);
    t->text_len = (u32)len;
    append(x, in);
    append(in, t);
    return x;
}

/* ---- operators in their row --------------------------------------------------------------- */

/* The operator a box amounts to: x with scripts is still the operator x. */
Box *web_math_core(Box *b) {
    for (int guard = 0; b && b->math && guard < 100; guard++) {
        int k = b->math->kind;
        if (k == MATH_TOKEN) return b->math->op ? b : NULL;
        if (k == MATH_SCRIPTS || k == MATH_LIMITS || (k == MATH_ROW && b->first && b->first == b->last)) b = b->first;
        else return NULL;
    }
    return NULL;
}

static void operators(Box *row) {
    int n = 0;
    for (Box *c = row->first; c; c = c->next) n++;
    for (Box *c = row->first; c; c = c->next) {
        Box *o = web_math_core(c);
        if (!o || o->math->form) continue;
        MathBox *m = o->math;
        float em = o->style->font_size;
        const WebNode *e = o->node && is(o->node, "mo") ? o->node : NULL;
        const char *f = e ? web_attr(e, "form") : NULL;
        int form = n > 1 && c == row->first ? MO_PREFIX : n > 1 && c == row->last ? MO_POSTFIX : MO_INFIX;
        Box *before = c->prev ? web_math_core(c->prev) : NULL;
        if (before && form == MO_INFIX && before->math->form - 1 != MO_POSTFIX && !(before->math->op & MO_SIDEWAYS && before->math->op & MO_ACCENT)) form = MO_PREFIX;
        if (m->cp == ')' || m->cp == ']' || m->cp == '}' || m->cp == 0x27E9 || m->cp == 0x232A || m->cp == '!') form = MO_POSTFIX;
        if (f) form = !strcmp(f, "prefix") ? MO_PREFIX : !strcmp(f, "postfix") ? MO_POSTFIX : MO_INFIX;
        float a, z;
        int op = web_math_operator(m->cp, form, &a, &z);
        if (!m->cp) a = o->first->first && form != MO_PREFIX ? 5 / 18.0f : 0, z = o->first->first ? 3 / 18.0f : 0; /* a word: lim, mod */
        a *= em;
        z *= em;
        if (e) {
            static const struct { const char *name; int bit; } bits[] = {
                {"stretchy", MO_STRETCHY}, {"symmetric", MO_SYMMETRIC}, {"largeop", MO_LARGE}, {"movablelimits", MO_MOVABLE}, {"accent", MO_ACCENT}, {"fence", MO_FENCE}};
            for (int i = 0; i < K_COUNT(bits); i++) op = truth(e, bits[i].name, (op & bits[i].bit) != 0) ? op | bits[i].bit : op & ~bits[i].bit;
            a = web_math_length(web_attr(e, "lspace"), em, a);
            z = web_math_length(web_attr(e, "rspace"), em, z);
            m->min_size = web_math_length(web_attr(e, "minsize"), em, 0);
            m->max_size = web_math_length(web_attr(e, "maxsize"), em, 0);
        }
        if (m->level) a = z = 0; /* scripts are set tight */
        m->op = op | MO_OPERATOR;
        m->form = form + 1;
        m->lspace = a;
        m->rspace = z;
    }
}

/* ---- elements ----------------------------------------------------------------------------- */

static void fill_row(Ctx c, Box *x, WebNode *n) {
    for (WebNode *k = n->first; k; k = k->next) {
        if (k->name) {
            if (shown(k)) append(x, tree(c, k));
        } else if (strspn(k->text, " \t\r\n") < k->text_len) { /* should be in an element */
            append(x, sign(c, n, k->text, (int)k->text_len));
            x->last->math->op = 0;
        }
    }
    operators(x);
}

static Box *row_of(Ctx c, WebNode *n) {
    Box *x = new_math(&c, MATH_ROW, n, n->style);
    fill_row(c, x, n);
    return x;
}

static Ctx script(Ctx c, int by) {
    c.level += by;
    c.display = 0;
    return c;
}

static u8 side(const char *v, size_t n) { return !v ? TA_CENTER : n >= 4 && !strncmp(v, "left", 4) ? TA_LEFT : n >= 5 && !strncmp(v, "right", 5) ? TA_RIGHT : TA_CENTER; }

static Box *scripts(Ctx c, WebNode *n) {
    int under = is(n, "msub"), over = is(n, "msup");
    Box *x = new_math(&c, MATH_SCRIPTS, n, n->style);
    append(x, part(c, nth(n, 0), n));
    append(x, part(script(c, 1), over ? NULL : nth(n, 1), n));
    append(x, part(script(c, 1), under ? NULL : nth(n, over ? 1 : 2), n));
    x->math->pre = 2;
    return x;
}

static Box *multiscripts(Ctx c, WebNode *n) {
    Box *x = new_math(&c, MATH_SCRIPTS, n, n->style);
    int k = 0;
    x->math->pre = -1;
    for (WebNode *e = n->first; e; e = e->next) {
        if (is(e, "mprescripts")) {
            if (k & 1) append(x, part(script(c, 1), NULL, n)), k++;
            if (x->math->pre < 0) x->math->pre = k;
            continue;
        }
        if (!e->name || (!shown(e) && !is(e, "none"))) continue;
        if (!x->first) append(x, tree(c, e));
        else append(x, part(script(c, 1), e, n)), k++;
    }
    if (!x->first) append(x, part(c, NULL, n));
    if (k & 1) append(x, part(script(c, 1), NULL, n)), k++;
    if (x->math->pre < 0) x->math->pre = k;
    return x;
}

static Box *limits(Ctx c, WebNode *n) {
    int over = is(n, "mover"), both = is(n, "munderover");
    Box *x = new_math(&c, MATH_LIMITS, n, n->style);
    WebNode *k[3] = {nth(n, 0), over ? NULL : nth(n, 1), over ? nth(n, 1) : both ? nth(n, 2) : NULL};
    append(x, part(c, k[0], n));
    for (int i = 1; i < 3; i++) {
        /* an accent keeps its size */
        Ctx in = script(c, 1);
        const char *name = i == 1 ? "accentunder" : "accent";
        int accent = 0;
        if (k[i] && is(k[i], "mo")) {
            char *t = web_node_text(k[i]);
            const char *p = t, *end = t + strlen(t);
            float a, z;
            u32 cp = p < end ? k_utf8_next(&p, end) : 0;
            accent = p == end && truth(k[i], "accent", (web_math_operator(cp, MO_POSTFIX, &a, &z) & MO_ACCENT) != 0);
            k_free(t);
        }
        accent = truth(n, name, accent);
        if (accent) in.level--;
        if (i == 1) x->math->under_accent = (u8)accent;
        else x->math->accent = (u8)accent;
        Box *b = part(in, k[i], n);
        append(x, b);
        Box *o = web_math_core(b);
        if (o && o->math->cp && !o->math->form) { /* what goes over or under stretches with what it covers */
            const char *v = o->node ? web_attr(o->node, "stretchy") : NULL;
            float a, z;
            o->math->op = web_math_operator(o->math->cp, MO_INFIX, &a, &z) | MO_OPERATOR;
            if (v && !strcmp(v, "false")) o->math->op &= ~MO_STRETCHY;
            o->math->form = MO_POSTFIX + 1;
        }
    }
    return x;
}

static Box *table(Ctx c, WebNode *n) {
    Box *x = new_math(&c, MATH_TABLE, n, n->style);
    c.display = truth(n, "displaystyle", 0);
    x->math->columns = web_attr(n, "columnalign");
    x->math->lines = web_attr(n, "columnlines");
    x->math->row_lines = web_attr(n, "rowlines");
    x->math->notation = web_attr(n, "frame");
    x->math->size[0] = web_attr(n, "columnspacing");
    x->math->size[1] = web_attr(n, "rowspacing");
    for (WebNode *r = n->first; r; r = r->next) {
        if (!shown(r)) continue;
        int is_row = is(r, "mtr") || is(r, "mlabeledtr"), label = is(r, "mlabeledtr");
        Box *row = new_math(&c, MATH_TABLE_ROW, is_row ? r : NULL, r->style);
        row->math->columns = is_row ? web_attr(r, "columnalign") : NULL;
        append(x, row);
        for (WebNode *e = is_row ? r->first : r; e; e = is_row ? e->next : NULL) {
            if (!shown(e) || label) {
                label &= !shown(e); /* the number of the equation is put last */
                continue;
            }
            const char *span = web_attr(e, "columnspan"), *rows = web_attr(e, "rowspan");
            Box *cell = is(e, "mtd") ? row_of(c, e) : tree(c, e);
            cell->math->columns = web_attr(e, "columnalign");
            cell->math->span = span ? (int)K_CLAMP(k_strtod(span, NULL), 1, 100) : 1;
            cell->math->rows = rows ? (int)K_CLAMP(k_strtod(rows, NULL), 1, 1000) : 1;
            append(row, cell);
        }
        if (is(r, "mlabeledtr") && nth(r, 0)) append(row, row_of(c, nth(r, 0))), row->last->math->span = row->last->math->rows = 1;
    }
    return x;
}

static Box *fenced(Ctx c, WebNode *n) {
    const char *open = web_attr(n, "open"), *close = web_attr(n, "close"), *sep = web_attr(n, "separators");
    Box *x = new_math(&c, MATH_ROW, n, n->style);
    int first = 1;
    if (!open) open = "(";
    if (!close) close = ")";
    if (!sep) sep = ",";
    if (*open) append(x, sign(c, n, open, (int)strlen(open)));
    if (*open) x->last->math->form = MO_PREFIX + 1, x->last->math->op = MO_OPERATOR | MO_STRETCHY | MO_SYMMETRIC | MO_FENCE;
    for (WebNode *k = n->first; k; k = k->next) {
        if (!shown(k)) continue;
        while (*sep == ' ') sep++;
        if (!first && *sep) {
            const char *e = sep;
            k_utf8_next(&e, sep + strlen(sep));
            append(x, sign(c, n, sep, (int)(e - sep)));
            while (*e == ' ') e++;
            if (*e) sep = e; /* the last one serves for the rest */
        }
        first = 0;
        append(x, tree(c, k));
    }
    if (*close) append(x, sign(c, n, close, (int)strlen(close)));
    if (*close) x->last->math->form = MO_POSTFIX + 1, x->last->math->op = MO_OPERATOR | MO_STRETCHY | MO_SYMMETRIC | MO_FENCE;
    operators(x);
    return x;
}

static Box *tree(Ctx c, WebNode *n) {
    static const char *const sizes[] = {"width", "height", "depth", "lspace", "voffset"};
    if (++c.depth > WEB_MAX_DEPTH) return new_math(&c, MATH_ROW, n, n->style);
    const char *v = web_attr(n, "scriptlevel");
    c.display = truth(n, "displaystyle", c.display);
    if (v) c.level = K_CLAMP((*v == '+' || *v == '-' ? c.level : 0) + (int)k_strtod(v + (*v == '+'), NULL), 0, 3);
    if (n->ns != WEB_NS_MATH || is(n, "mi") || is(n, "mn") || is(n, "mo") || is(n, "mtext") || is(n, "ms")) return token(c, n);
    if ((v = web_attr(n, "mathvariant")) != NULL) c.variant = web_math_variant(v);
    if (is(n, "mfrac")) {
        Box *x = new_math(&c, MATH_FRAC, n, n->style);
        Ctx in = script(c, c.display ? 0 : 1);
        for (int i = 0; i < 2; i++) append(x, part(in, nth(n, i), n));
        v = web_attr(n, "linethickness");
        if (v) {
            const char *e;
            double times = k_strtod(v, &e);
            x->math->rule = !strcmp(v, "thin") ? -0.5f : !strcmp(v, "thick") ? -2 : e == v ? -1 : *e ? K_MAX(web_math_length(v, x->style->font_size, 0), 0)
                          : -(float)K_CLAMP(times, 0, 100);
        }
        x->math->align[0] = side(web_attr(n, "numalign"), 9);
        x->math->align[1] = side(web_attr(n, "denomalign"), 9);
        return x;
    }
    if (is(n, "msqrt") || is(n, "mroot")) {
        Box *x = new_math(&c, MATH_ROOT, n, n->style), *in;
        if (n->name[1] == 's') {
            in = new_math(&c, MATH_ROW, NULL, n->style);
            fill_row(c, in, n);
        } else {
            in = part(c, nth(n, 0), n);
        }
        append(x, in);
        if (n->name[1] == 'r') append(x, part(script(c, 2), nth(n, 1), n));
        return x;
    }
    if (is(n, "msub") || is(n, "msup") || is(n, "msubsup")) return scripts(c, n);
    if (is(n, "mmultiscripts")) return multiscripts(c, n);
    if (is(n, "munder") || is(n, "mover") || is(n, "munderover")) return limits(c, n);
    if (is(n, "mtable")) return table(c, n);
    if (is(n, "mfenced")) return fenced(c, n);
    if (is(n, "mspace") || is(n, "mpadded")) {
        Box *x = new_math(&c, is(n, "mspace") ? MATH_SPACE : MATH_PADDED, n, n->style);
        for (int i = 0; i < K_COUNT(sizes); i++) x->math->size[i] = web_attr(n, sizes[i]);
        fill_row(c, x, n);
        return x;
    }
    if (is(n, "menclose") || is(n, "merror")) {
        Box *x = new_math(&c, MATH_ENCLOSE, n, n->style);
        v = web_attr(n, "notation");
        x->math->notation = n->name[2] == 'r' ? "box" : v ? v : "longdiv";
        Box *in = new_math(&c, MATH_ROW, NULL, n->style);
        fill_row(c, in, n);
        append(x, in);
        return x;
    }
    if (is(n, "semantics") || is(n, "maction")) {
        WebNode *pick = NULL;
        v = is(n, "maction") ? web_attr(n, "selection") : NULL;
        if (v) pick = nth(n, K_CLAMP((int)k_strtod(v, NULL), 1, 1000) - 1);
        if (!pick) pick = nth(n, 0);
        return part(c, pick, n);
    }
    return row_of(c, n); /* mrow, mstyle, mphantom, a, and what nobody knows */
}

/* ---- the whole --------------------------------------------------------------------------------- */

int web_math_tree(const MathBuild *b, WebNode *math, Box **out, int cap) {
    const char *display = web_attr(math, "display"), *mode = web_attr(math, "mode");
    Ctx c = {b, 0, 0, -1, 0};
    c.display = truth(math, "displaystyle", (display && !strcmp(display, "block")) || (mode && !strcmp(mode, "display")));
    if (web_attr(math, "mathvariant")) c.variant = web_math_variant(web_attr(math, "mathvariant"));
    Box *all = new_math(&c, MATH_ROW, NULL, math->style), *top = all;
    fill_row(c, all, math);
    while (top->first && top->first == top->last && top->math->kind == MATH_ROW && top->first->math->kind == MATH_ROW) top = top->first;
    int n = 0, open = 0;
    out[n++] = all;
    if (math->style->direction == DIR_RTL) return n; /* the line around it may go the other way */
    /* pieces that end after a relation or a sum, outside of brackets */
    for (Box *k = top->first, *next; k && n < cap; k = next) {
        const Box *o = web_math_core(k);
        next = k->next;
        if (!o) continue;
        int bar = o->math->cp == '|' || o->math->cp == 0x2016 || o->math->cp == 0x2225; /* opens or closes? */
        if (o->math->op & MO_FENCE && !bar) open += o->math->form == MO_PREFIX + 1 ? 1 : o->math->form == MO_POSTFIX + 1 ? -1 : 0;
        if (open > 0 || !(o->math->op & MO_BREAK) || !next || o->math->form != MO_INFIX + 1) continue;
        Box *rest = new_math(&c, MATH_ROW, NULL, top->style);
        rest->style = top->style;
        rest->first = k->next;
        rest->last = top->last;
        for (Box *q = rest->first; q; q = q->next) q->parent = rest;
        rest->first->prev = NULL;
        top->last = k;
        k->next = NULL;
        out[n++] = top = rest;
    }
    return n;
}
