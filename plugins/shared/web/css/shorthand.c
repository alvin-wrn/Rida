/* Shorthand properties: each splits its value among the longhands it stands for. */
#include "web/css/css.h"

typedef struct Out {
    KArena *a;
    CssDecl *v;
    const u16 *ids; /* longhands, in the order of the table */
    int n;
} Out;

typedef int (*Expand)(Out *o, const CssTok *t, int n);

static const CssTok initial_tok = {T_IDENT, 0, 0, 0, 0, "initial"};
static const CssTok zero_pct = {T_PERCENT, 0, 0, 0, 0, ""};
static const CssTok one = {T_NUMBER, 0, 0, 0, 1, ""}, zero = {T_NUMBER, 0, 0, 0, 0, ""};
static const CssTok auto_tok = {T_IDENT, 0, 0, 0, 0, "auto"};

static void set(Out *o, int i, const CssTok *t, int n) {
    o->v[i].v = t;
    o->v[i].n = n;
}

static int valid(const Out *o, int i, const CssTok *t, int n) { return css_valid(o->ids[i], t, n); }

/* margin, padding, border-width...: one to four values */
static int four(Out *o, const CssTok *t, int n) {
    int at[5], k = 0;
    for (int i = 0; i < n; i = css_skip(t, n, i)) {
        if (k == 4) return 0;
        at[k++] = i;
    }
    at[k] = n;
    static const u8 pick[5][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 1, 2, 1}, {0, 1, 2, 3}};
    if (!k) return 0;
    for (int i = 0; i < 4; i++) {
        int s = pick[k][i];
        set(o, i, t + at[s], at[s + 1] - at[s]);
        if (!valid(o, i, t + at[s], at[s + 1] - at[s])) return 0;
    }
    return 1;
}

static int same(Out *o, const CssTok *t, int n) {
    for (int i = 0; i < o->n; i++) set(o, i, t, n);
    return valid(o, 0, t, n);
}

/* gap, overflow, place-*, margin-inline...: one or two values */
static int two(Out *o, const CssTok *t, int n) {
    int e = css_skip(t, n, 0);
    set(o, 0, t, e);
    if (e < n) set(o, 1, t + e, n - e);
    else set(o, 1, t, e);
    return valid(o, 0, t, e) && valid(o, 1, o->v[1].v, o->v[1].n);
}

/* border, outline, list-style...: components in any order, all optional */
static int any_order(Out *o, const CssTok *t, int n) {
    for (int i = 0; i < n;) {
        int e = css_skip(t, n, i), hit = 0;
        for (int k = 0; k < o->n && !hit; k++) {
            if (o->v[k].v || !valid(o, k, t + i, e - i)) continue;
            set(o, k, t + i, e - i);
            hit = 1;
        }
        if (!hit) return 0;
        i = e;
    }
    return n > 0;
}

/* position image type; "none" is for whichever of the last two is not given */
static int list_style(Out *o, const CssTok *t, int n) {
    int i = 0;
    while (i < n && !css_is(&t[i], "none")) i = css_skip(t, n, i);
    if (i >= n) return any_order(o, t, n);
    CssTok *rest = k_arena_alloc(o->a, (size_t)(n + 1) * sizeof(*rest));
    int m = 0;
    for (int k = 0; k < n; k++)
        if (!css_is(&t[k], "none")) rest[m++] = t[k];
    if (n - m > 2 || (m && !any_order(o, rest, m))) return 0;
    if (!o->v[1].v) set(o, 1, t + i, 1);
    if (!o->v[2].v) set(o, 2, t + i, 1);
    return 1;
}

/* The same value for the four sides, or for two: border, border-inline */
static int border(Out *o, const CssTok *t, int n) {
    Out sub = *o;
    CssDecl d[3];
    int each = o->n / 3, first[3] = {0, each, 2 * each};
    u16 ids[3] = {o->ids[0], o->ids[each], o->ids[2 * each]};
    memset(d, 0, sizeof(d));
    sub.v = d;
    sub.ids = ids;
    sub.n = 3;
    if (!any_order(&sub, t, n)) return 0;
    for (int k = 0; k < 3; k++)
        for (int s = 0; s < each && d[k].v; s++) set(o, first[k] + s, d[k].v, d[k].n);
    return 1;
}

static int radius(Out *o, const CssTok *t, int n) {
    int slash = 0;
    while (slash < n && !(t[slash].type == T_DELIM && t[slash].ch == '/')) slash = css_skip(t, n, slash);
    int at[2][5], k[2] = {0, 0};
    for (int side = 0; side < 2; side++) {
        int from = side ? slash + 1 : 0, to = side ? n : slash;
        for (int i = from; i < to; i = css_skip(t, to, i)) {
            if (k[side] == 4) return 0;
            at[side][k[side]++] = i;
        }
        at[side][k[side]] = to;
    }
    if (!k[0]) return 0;
    static const u8 pick[5][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 1, 2, 1}, {0, 1, 2, 3}};
    for (int i = 0; i < 4; i++) {
        int s = pick[k[0]][i], a = at[0][s], an = at[0][s + 1] - a, r = k[1] ? pick[k[1]][i] : 0;
        int b = k[1] ? at[1][r] : a, bn = k[1] ? at[1][r + 1] - b : an;
        CssTok *v = k_arena_alloc(o->a, (size_t)(an + bn) * sizeof(*v));
        memcpy(v, t + a, (size_t)an * sizeof(*v));
        memcpy(v + an, t + b, (size_t)bn * sizeof(*v));
        set(o, i, v, an + bn);
        if (!valid(o, i, v, an + bn)) return 0;
    }
    return 1;
}

static int font(Out *o, const CssTok *t, int n) { /* style caps weight size line-height family */
    static const char *const system[] = {"caption", "icon", "menu", "message-box", "small-caption", "status-bar", NULL};
    if (n == 1 && css_keyword(t, system) >= 0) return 1;
    int i = 0;
    for (; i < n; i++) {
        if (css_is(&t[i], "normal")) continue;
        int hit = 0;
        for (int k = 0; k < 3 && !hit; k++) {
            if (o->v[k].v || !valid(o, k, t + i, 1)) continue;
            /* p_caps accepts any word: only take the ones it knows */
            if (k == 1 && !css_is(&t[i], "small-caps")) continue;
            set(o, k, t + i, 1);
            hit = 1;
        }
        if (!hit && (t[i].type != T_IDENT || strstr(t[i].s, "condensed") == NULL)) break;
    }
    if (i >= n) return 0;
    int e = css_skip(t, n, i);
    if (!valid(o, 3, t + i, e - i)) return 0;
    set(o, 3, t + i, e - i);
    i = e;
    if (i + 1 < n && t[i].type == T_DELIM && t[i].ch == '/') {
        e = css_skip(t, n, i + 1);
        if (!valid(o, 4, t + i + 1, e - i - 1)) return 0;
        set(o, 4, t + i + 1, e - i - 1);
        i = e;
    }
    set(o, 5, t + i, n - i);
    return i < n && valid(o, 5, t + i, n - i);
}

typedef struct Parts { CssTok *v; int n, cap; } Parts;

static void put(Parts *p, const CssTok *t, int n) {
    for (int i = 0; i < n; i++) K_PUSH(p->v, p->n, p->cap, t[i]);
}

/* image position size repeat origin clip, per comma separated layer; then what
 * is said once: the colour of a background, the mode and composition of a mask */
static int background(Out *o, const CssTok *t, int n) {
    enum { IMAGE, POSITION, SIZE, REPEAT_, ORIGIN, CLIP, REST };
    static const CssTok comma = {T_COMMA, 0, 0, 0, 0, ""};
    static const CssTok none = {T_IDENT, 0, 0, 0, 0, "none"}, rep = {T_IDENT, 0, 0, 0, 0, "repeat"},
                        pad = {T_IDENT, 0, 0, 0, 0, "padding-box"}, bor = {T_IDENT, 0, 0, 0, 0, "border-box"};
    int mask = o->n > REST + 1;
    const CssTok *defaults[6] = {&none, &zero_pct, &auto_tok, &rep, mask ? &bor : &pad, &bor};
    Parts part[6];
    int ok = 1;
    memset(part, 0, sizeof(part));
    for (int i = 0; i < n && ok;) {
        int e = css_comma(t, n, i), got[6] = {0, 0, 0, 0, 0, 0};
        if (i) for (int k = 0; k < 6; k++) put(&part[k], &comma, 1);
        while (i < e && ok) {
            int s = css_skip(t, e, i);
            if (css_is(&t[i], "scroll") || css_is(&t[i], "fixed") || css_is(&t[i], "local")) {
                i = s;
            } else if (!got[IMAGE] && valid(o, IMAGE, t + i, s - i)) {
                put(&part[IMAGE], t + i, s - i);
                got[IMAGE] = 1;
                i = s;
            } else if (!got[REPEAT_] && valid(o, REPEAT_, t + i, s - i)) {
                if (s < e && valid(o, REPEAT_, t + i, s - i + 1)) s++;
                put(&part[REPEAT_], t + i, s - i);
                got[REPEAT_] = 1;
                i = s;
            } else if (!got[CLIP] && valid(o, CLIP, t + i, 1)) {
                if (!got[ORIGIN]) put(&part[ORIGIN], t + i, 1), got[ORIGIN] = 1;
                else put(&part[CLIP], t + i, 1), got[CLIP] = 1;
                i++;
            } else if (!got[POSITION] && valid(o, POSITION, t + i, s - i)) {
                while (s < e && valid(o, POSITION, t + i, css_skip(t, e, s) - i)) s = css_skip(t, e, s);
                put(&part[POSITION], t + i, s - i);
                got[POSITION] = 1;
                i = s;
                if (i + 1 < e && t[i].type == T_DELIM && t[i].ch == '/') {
                    s = css_skip(t, e, ++i);
                    if (!valid(o, SIZE, t + i, s - i)) ok = 0;
                    if (s < e && valid(o, SIZE, t + i, css_skip(t, e, s) - i)) s = css_skip(t, e, s);
                    put(&part[SIZE], t + i, s - i);
                    got[SIZE] = 1;
                    i = s;
                }
            } else {
                ok = 0;
                for (int k = REST; k < o->n && !ok; k++)
                    if (!o->v[k].v && (mask || e == n) && valid(o, k, t + i, s - i)) set(o, k, t + i, s - i), ok = 1;
                i = s;
            }
        }
        for (int k = 0; k < 6; k++)
            if (!got[k]) {
                /* one box keyword sets both origin and clip */
                if (k == CLIP && got[ORIGIN] && part[ORIGIN].n) put(&part[CLIP], &part[ORIGIN].v[part[ORIGIN].n - 1], 1);
                else put(&part[k], defaults[k], 1);
                if (k == POSITION) put(&part[k], &zero_pct, 1); /* a single value would centre the other axis */
            }
        i = e + 1;
    }
    for (int k = 0; k < 6; k++) {
        if (ok && part[k].n) {
            CssTok *v = k_arena_alloc(o->a, (size_t)part[k].n * sizeof(*v));
            memcpy(v, part[k].v, (size_t)part[k].n * sizeof(*v));
            set(o, k, v, part[k].n);
        }
        k_free(part[k].v);
    }
    return ok;
}

/* source slice [/ width [/ outset]] repeat */
static int border_image(Out *o, const CssTok *t, int n) {
    enum { SOURCE, SLICE, WIDTH, OUTSET, REPEAT_ };
    for (int i = 0; i < n;) {
        int s = css_skip(t, n, i);
        if (!o->v[SLICE].v && valid(o, SLICE, t + i, s - i)) {
            for (int part = SLICE; part <= OUTSET; part++) {
                s = i;
                while (s < n && valid(o, part, t + i, css_skip(t, n, s) - i)) s = css_skip(t, n, s);
                if (s > i) set(o, part, t + i, s - i);
                else if (part != WIDTH) return 0;
                i = s;
                if (i >= n || t[i].type != T_DELIM || t[i].ch != '/') break;
                i++;
            }
        } else if (!o->v[SOURCE].v && valid(o, SOURCE, t + i, s - i)) {
            set(o, SOURCE, t + i, s - i);
            i = s;
        } else if (!o->v[REPEAT_].v && valid(o, REPEAT_, t + i, 1)) {
            s = i + 1 < n && valid(o, REPEAT_, t + i, 2) ? i + 2 : i + 1;
            set(o, REPEAT_, t + i, s - i);
            i = s;
        } else {
            return 0;
        }
    }
    return n > 0;
}

static int decoration(Out *o, const CssTok *t, int n) { /* line style color thickness */
    CssTok *lines = k_arena_alloc(o->a, (size_t)n * sizeof(*lines));
    int k = 0;
    for (int i = 0; i < n;) {
        int e = css_skip(t, n, i), hit = 0;
        if (valid(o, 0, t + i, e - i)) {
            lines[k++] = t[i];
            hit = 1;
        }
        for (int j = 1; j < o->n && !hit; j++) {
            if (o->v[j].v || !valid(o, j, t + i, e - i)) continue;
            set(o, j, t + i, e - i);
            hit = 1;
        }
        if (!hit) return 0;
        i = e;
    }
    if (k) set(o, 0, lines, k);
    return n > 0;
}

static int emphasis(Out *o, const CssTok *t, int n) { /* style color */
    int e = n;
    if (n > 1) {
        for (int i = css_skip(t, n, 0); i < n; i = css_skip(t, n, i))
            if (valid(o, 1, t + i, n - i)) e = i;
        if (e == n && valid(o, 1, t, css_skip(t, n, 0))) { /* colour first */
            int s = css_skip(t, n, 0);
            set(o, 1, t, s);
            set(o, 0, t + s, n - s);
            return valid(o, 0, t + s, n - s);
        }
    }
    set(o, 0, t, e);
    if (e < n) set(o, 1, t + e, n - e);
    return valid(o, 0, t, e);
}

static int flex(Out *o, const CssTok *t, int n) { /* grow shrink basis */
    if (n == 1 && css_is(t, "none")) {
        set(o, 0, &zero, 1), set(o, 1, &zero, 1), set(o, 2, &auto_tok, 1);
        return 1;
    }
    if (n == 1 && css_is(t, "auto")) {
        set(o, 0, &one, 1), set(o, 1, &one, 1), set(o, 2, &auto_tok, 1);
        return 1;
    }
    for (int i = 0; i < n;) {
        int e = css_skip(t, n, i);
        if (!o->v[0].v && valid(o, 0, t + i, e - i)) {
            set(o, 0, t + i, e - i);
            if (e < n && valid(o, 1, t + e, css_skip(t, n, e) - e)) {
                set(o, 1, t + e, css_skip(t, n, e) - e);
                e = css_skip(t, n, e);
            }
        } else if (!o->v[2].v && valid(o, 2, t + i, e - i)) {
            set(o, 2, t + i, e - i);
        } else {
            return 0;
        }
        i = e;
    }
    if (!o->v[0].v) set(o, 0, &one, 1);
    if (!o->v[1].v) set(o, 1, &one, 1);
    if (!o->v[2].v) set(o, 2, &zero_pct, 1);
    return n > 0;
}

/* grid-row, grid-column, grid-area: values separated by '/' */
static int slashes(Out *o, const CssTok *t, int n) {
    int k = 0;
    for (int i = 0; i <= n && k < o->n;) {
        int e = i;
        while (e < n && !(t[e].type == T_DELIM && t[e].ch == '/')) e++;
        if (e == i || !valid(o, k, t + i, e - i)) return 0;
        set(o, k++, t + i, e - i);
        i = e + 1;
    }
    /* a missing end line repeats a named start line */
    for (int j = k; j < o->n; j++) {
        const CssDecl *from = &o->v[j >= 2 ? j - 2 : 0];
        if (from->v && from->n == 1 && from->v->type == T_IDENT) set(o, j, from->v, from->n);
    }
    return k > 0;
}

static int grid_template(Out *o, const CssTok *t, int n) { /* rows columns areas */
    int slash = 0, strings = 0;
    while (slash < n && !(t[slash].type == T_DELIM && t[slash].ch == '/')) slash = css_skip(t, n, slash);
    if (slash < n) {
        if (!valid(o, 1, t + slash + 1, n - slash - 1)) return 0;
        set(o, 1, t + slash + 1, n - slash - 1);
    }
    for (int i = 0; i < slash; i++) strings += t[i].type == T_STRING;
    if (!strings) {
        set(o, 0, t, slash);
        return slash > 0 && valid(o, 0, t, slash);
    }
    CssTok *areas = k_arena_alloc(o->a, (size_t)strings * sizeof(*areas)), *rows = k_arena_alloc(o->a, (size_t)(slash + strings) * sizeof(*rows));
    int na = 0, nr = 0;
    for (int i = 0; i < slash;) {
        if (t[i].type != T_STRING) {
            i++;
            continue;
        }
        areas[na++] = t[i++];
        int e = i;
        while (e < slash && t[e].type != T_STRING) e++;
        if (e > i) while (i < e) rows[nr++] = t[i++];
        else rows[nr++] = auto_tok;
    }
    set(o, 2, areas, na);
    set(o, 0, rows, nr);
    return valid(o, 0, rows, nr);
}

static int variant(Out *o, const CssTok *t, int n) { /* each word goes to the longhand that knows it */
    static const CssTok none = {T_IDENT, 0, 0, 0, 0, "none"};
    if (n == 1 && css_is(t, "normal")) return 1;
    if (n == 1 && css_is(t, "none")) return set(o, 1, &none, 1), 1;
    for (int k = 0; k < o->n; k++) {
        CssTok *v = k_arena_alloc(o->a, (size_t)n * sizeof(*v));
        int m = 0;
        for (int i = 0; i < n; i++)
            if (!css_is(&t[i], "normal") && !css_is(&t[i], "none") && valid(o, k, t + i, 1)) v[m++] = t[i];
        if (m) set(o, k, v, m);
    }
    for (int i = 0; i < n; i++)
        if (t[i].type != T_IDENT) return 0;
    return 1;
}

/* ---- the table --------------------------------------------------------------- */

static const struct {
    const char *name;
    Expand fn;
    const char *longhands;
} table[] = {
    {"margin", four, "margin-top margin-right margin-bottom margin-left"},
    {"padding", four, "padding-top padding-right padding-bottom padding-left"},
    {"inset", four, "top right bottom left"},
    {"border-width", four, "border-top-width border-right-width border-bottom-width border-left-width"},
    {"border-style", four, "border-top-style border-right-style border-bottom-style border-left-style"},
    {"border-color", four, "border-top-color border-right-color border-bottom-color border-left-color"},
    {"border", border, "border-top-width border-right-width border-bottom-width border-left-width border-top-style "
                       "border-right-style border-bottom-style border-left-style border-top-color border-right-color "
                       "border-bottom-color border-left-color border-image-source"},
    {"border-top", any_order, "border-top-width border-top-style border-top-color"},
    {"border-right", any_order, "border-right-width border-right-style border-right-color"},
    {"border-bottom", any_order, "border-bottom-width border-bottom-style border-bottom-color"},
    {"border-left", any_order, "border-left-width border-left-style border-left-color"},
    {"border-inline-start", any_order, "border-inline-start-width border-inline-start-style border-inline-start-color"},
    {"border-inline-end", any_order, "border-inline-end-width border-inline-end-style border-inline-end-color"},
    {"border-block-start", any_order, "border-block-start-width border-block-start-style border-block-start-color"},
    {"border-block-end", any_order, "border-block-end-width border-block-end-style border-block-end-color"},
    {"border-inline", border, "border-inline-start-width border-inline-end-width border-inline-start-style border-inline-end-style "
                             "border-inline-start-color border-inline-end-color"},
    {"border-block", border, "border-block-start-width border-block-end-width border-block-start-style border-block-end-style "
                            "border-block-start-color border-block-end-color"},
    {"border-inline-width", two, "border-inline-start-width border-inline-end-width"},
    {"border-inline-style", two, "border-inline-start-style border-inline-end-style"},
    {"border-inline-color", two, "border-inline-start-color border-inline-end-color"},
    {"border-block-width", two, "border-block-start-width border-block-end-width"},
    {"border-block-style", two, "border-block-start-style border-block-end-style"},
    {"border-block-color", two, "border-block-start-color border-block-end-color"},
    {"border-radius", radius, "border-top-left-radius border-top-right-radius border-bottom-right-radius border-bottom-left-radius"},
    {"margin-inline", two, "margin-inline-start margin-inline-end"},
    {"margin-block", two, "margin-block-start margin-block-end"},
    {"padding-inline", two, "padding-inline-start padding-inline-end"},
    {"padding-block", two, "padding-block-start padding-block-end"},
    {"inset-inline", two, "inset-inline-start inset-inline-end"},
    {"inset-block", two, "inset-block-start inset-block-end"},
    {"font", font, "font-style font-variant-caps font-weight font-size line-height font-family"},
    {"font-variant", variant, "font-variant-caps font-variant-ligatures font-variant-numeric font-variant-position font-variant-east-asian"},
    {"background", background, "background-image background-position background-size background-repeat background-origin "
                               "background-clip background-color"},
    {"mask", background, "mask-image mask-position mask-size mask-repeat mask-origin mask-clip mask-mode mask-composite"},
    {"marker", same, "marker-start marker-mid marker-end"},
    {"border-image", border_image, "border-image-source border-image-slice border-image-width border-image-outset border-image-repeat"},
    {"list-style", list_style, "list-style-position list-style-image list-style-type"},
    {"outline", any_order, "outline-width outline-style outline-color"},
    {"text-decoration", decoration, "text-decoration-line text-decoration-style text-decoration-color text-decoration-thickness"},
    {"text-emphasis", emphasis, "text-emphasis-style text-emphasis-color"},
    {"overflow", two, "overflow-x overflow-y"},
    {"gap", two, "row-gap column-gap"},
    {"grid-gap", two, "row-gap column-gap"},
    {"flex", flex, "flex-grow flex-shrink flex-basis"},
    {"flex-flow", any_order, "flex-direction flex-wrap"},
    {"columns", any_order, "column-width column-count"},
    {"column-rule", any_order, "column-rule-width column-rule-style column-rule-color"},
    {"place-items", two, "align-items justify-items"},
    {"place-content", two, "align-content justify-content"},
    {"place-self", two, "align-self justify-self"},
    {"grid-row", slashes, "grid-row-start grid-row-end"},
    {"grid-column", slashes, "grid-column-start grid-column-end"},
    {"grid-area", slashes, "grid-row-start grid-column-start grid-row-end grid-column-end"},
    {"grid-template", grid_template, "grid-template-rows grid-template-columns grid-template-areas"},
    {"grid", grid_template, "grid-template-rows grid-template-columns grid-template-areas"},
};

int css_shorthand_find(const char *name) {
    for (int i = 0; i < K_COUNT(table); i++)
        if (!k_stricmp(table[i].name, name)) return CSS_SHORTHAND + i;
    return -1;
}

int css_shorthand_props(int id, u16 out[CSS_MAX_LONGHANDS]) {
    int k = 0;
    for (const char *s = table[id - CSS_SHORTHAND].longhands; *s;) {
        char name[48];
        size_t n = strcspn(s, " ");
        k_strlcpy(name, s, K_MIN(n + 1, sizeof(name)));
        out[k++] = (u16)css_prop_find(name);
        s += n;
        while (*s == ' ') s++;
    }
    return k;
}

int css_expand(int id, KArena *a, const CssTok *t, int n, CssDecl *out) {
    static const char *const wide[] = {"inherit", "initial", "unset", "revert", "revert-layer", NULL};
    u16 ids[CSS_MAX_LONGHANDS];
    int k = css_shorthand_props(id, ids);
    memset(out, 0, (size_t)k * sizeof(*out));
    for (int i = 0; i < k; i++) out[i].prop = ids[i];
    Out o = {a, out, ids, k};
    if (n == 1 && css_keyword(t, wide) >= 0) {
        for (int i = 0; i < k; i++) set(&o, i, t, 1);
        return k;
    }
    if (n < 1 || !table[id - CSS_SHORTHAND].fn(&o, t, n)) return 0;
    for (int i = 0; i < k; i++)
        if (!out[i].v) set(&o, i, &initial_tok, 1);
    return k;
}
