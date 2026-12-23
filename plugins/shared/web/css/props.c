/*
 * The property registry. A row gives the name, where the computed value lives
 * in Style, the function that reads it and the initial value. Whether it is
 * inherited follows from the field's place in the structure.
 *
 * Parsers return the number of tokens they used; anything left over makes the
 * declaration invalid, and it is dropped as the specification asks.
 */
#include "web/css/css.h"

#include <math.h>
#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define ARG(x) ((const void *)(size_t)(x))
#define INT_ARG(p) ((int)(size_t)(p))
#define P(fn) static int fn(CssCtx *cx, const CssTok *t, int n, const void *arg, void *out)
#define UNUSED ((void)cx, (void)n, (void)arg, (void)out)

/* ---- generic parsers ------------------------------------------------------ */

P(p_kw) {
    int k = css_keyword(t, arg);
    UNUSED;
    if (k < 0) return 0;
    *(u8 *)out = (u8)k;
    return 1;
}
P(p_len) { return css_length(cx, t, n, INT_ARG(arg), out); }
P(p_color) { return UNUSED, css_color(cx, t, n, out); }
P(p_num) { /* arg 1: not negative */
    float v;
    int k = css_number(cx, t, n, &v);
    if (!k || (arg && v < 0)) return 0;
    *(float *)out = v;
    return k;
}
P(p_alpha) {
    float v;
    int k = 1;
    (void)arg;
    if (t->type == T_PERCENT) v = t->num / 100;
    else k = css_number(cx, t, n, &v);
    if (k) *(float *)out = K_CLAMP(v, 0.0f, 1.0f);
    return k;
}
P(p_int) { /* arg: smallest value allowed, plus "auto" = 0 when it is 1 */
    float v;
    UNUSED;
    if (INT_ARG(arg) == 1 && css_is(t, "auto")) {
        *(int *)out = 0;
        return 1;
    }
    int k = css_number(cx, t, n, &v);
    if (!k || (arg && v < (float)INT_ARG(arg))) return 0;
    *(int *)out = (int)K_CLAMP(v, -1e8f, 1e8f);
    return k;
}
P(p_flag) { /* arg: the word that sets the flag; any identifier clears it */
    UNUSED;
    if (t->type != T_IDENT) return 0;
    *(u8 *)out = (u8)css_is(t, arg);
    return 1;
}
P(p_list_position) {
    UNUSED;
    *(u8 *)out = (u8)css_is(t, "inside");
    return css_is(t, "inside") || css_is(t, "outside");
}
P(p_image) { return UNUSED, css_image(cx, t, n, out); }
P(p_two_len) {
    CssLen *v = out;
    int k = css_length(cx, t, n, INT_ARG(arg), &v[0]);
    if (!k) return 0;
    v[1] = v[0];
    return k + (k < n ? css_length(cx, t + k, n - k, INT_ARG(arg), &v[1]) : 0);
}
P(p_pos) { return UNUSED, css_position(cx, t, n, out); }

typedef int (*Item)(CssCtx *cx, const CssTok *t, int n, void *out);

static int comma_list(CssCtx *cx, const CssTok *t, int n, size_t size, Item item, CssList *out) {
    int count = 0;
    for (int i = 0; i <= n; i = css_comma(t, n, i) + 1) count++;
    if (count > 256) return 0;
    char *v = k_arena_alloc(cx->arena, (size_t)count * size);
    for (int i = 0, k = 0; k < count; k++) {
        int e = css_comma(t, n, i);
        if (e == i || item(cx, t + i, e - i, v + (size_t)k * size) != e - i) return 0;
        i = e + 1;
    }
    out->v = v;
    out->n = count;
    return n;
}

/* ---- keywords --------------------------------------------------------------- */

#define KW(name, ...) static const char *const name[] = {__VA_ARGS__, NULL}
KW(k_float, "none", "left", "right", "inline-start", "inline-end");
KW(k_clear, "none", "left", "right", "both");
KW(k_box_sizing, "content-box", "border-box");
KW(k_overflow, "visible", "hidden", "scroll", "auto", "clip");
KW(k_visibility, "visible", "hidden", "collapse");
KW(k_border, "none", "hidden", "solid", "double", "dotted", "dashed", "groove", "ridge", "inset", "outset");
KW(k_align, "start", "end", "left", "right", "center", "justify", "auto", "match-parent");
KW(k_transform, "none", "uppercase", "lowercase", "capitalize", "full-width");
KW(k_space, "normal", "nowrap", "pre", "pre-wrap", "pre-line", "break-spaces");
KW(k_wrap, "normal", "break-word", "anywhere");
KW(k_word, "normal", "break-all", "keep-all", "break-word");
KW(k_hyphens, "manual", "none", "auto");
KW(k_dir, "ltr", "rtl");
KW(k_mode, "horizontal-tb", "vertical-rl", "vertical-lr", "sideways-rl", "sideways-lr");
KW(k_orientation, "mixed", "upright", "sideways");
KW(k_line_break, "auto", "strict", "normal", "loose", "anywhere");
KW(k_deco_style, "solid", "double", "dotted", "dashed", "wavy");
KW(k_bidi, "normal", "embed", "isolate", "bidi-override", "isolate-override", "plaintext");
KW(k_fit, "fill", "contain", "cover", "none", "scale-down");
KW(k_fdir, "row", "row-reverse", "column", "column-reverse");
KW(k_fwrap, "nowrap", "wrap", "wrap-reverse");
KW(k_blend, "normal", "multiply", "screen", "overlay", "darken", "lighten", "color-dodge", "color-burn", "hard-light",
   "soft-light", "difference", "exclusion", "hue", "saturation", "color", "luminosity");
KW(k_cap, "butt", "round", "square");
KW(k_join, "miter", "round", "bevel");
KW(k_anchor, "start", "middle", "end");
KW(k_container, "normal", "inline-size", "size");
KW(k_mask_mode, "match-source", "alpha", "luminance");
KW(k_composite, "add", "subtract", "intersect", "exclude");

P(p_display) {
    static const char *const names[] = {
        "none", "inline", "block", "inline-block", "list-item", "table", "inline-table", "table-row-group", "table-header-group",
        "table-footer-group", "table-row", "table-cell", "table-column", "table-column-group", "table-caption", "flex",
        "inline-flex", "grid", "inline-grid", "flow-root", "contents", "ruby", "ruby-base", "ruby-text", "ruby-text-container",
        "-rida-tab", NULL};
    int k = css_keyword(t, names);
    (void)cx, (void)arg;
    if (k < 0 && (css_is(t, "-webkit-box") || css_is(t, "-ms-flexbox") || css_is(t, "-webkit-flex"))) k = DISP_FLEX;
    if (k < 0 && css_is(t, "oeb-column-number")) k = DISP_BLOCK;
    if (k < 0) return 0;
    if (n == 2) { /* "inline flex", "block flow-root" ... */
        int in = css_keyword(&t[1], names);
        if (css_is(&t[1], "flow")) in = k == DISP_INLINE ? DISP_INLINE : DISP_BLOCK;
        if (in < 0) return 0;
        if (k == DISP_INLINE)
            k = in == DISP_FLEX ? DISP_INLINE_FLEX : in == DISP_GRID ? DISP_INLINE_GRID : in == DISP_TABLE ? DISP_INLINE_TABLE
              : in == DISP_FLOW_ROOT ? DISP_INLINE_BLOCK : in;
        else k = in;
        *(u8 *)out = (u8)k;
        return 2;
    }
    *(u8 *)out = (u8)k;
    return 1;
}

P(p_position) {
    KW(names, "static", "relative", "absolute", "fixed", "sticky", "-rida-footnote");
    int k = css_keyword(t, names);
    UNUSED;
    if (k < 0 && css_is(t, "-webkit-sticky")) k = POS_STICKY;
    if (k >= 0) *(u8 *)out = (u8)k;
    return k >= 0;
}

P(p_float) {
    int k = css_keyword(t, k_float);
    UNUSED;
    if (k < 0) return 0;
    *(u8 *)out = (u8)(k > 2 ? k - 2 : k);
    return 1;
}

P(p_text_align) {
    int k = css_keyword(t, k_align);
    UNUSED;
    if (k < 0) k = css_is(t, "-webkit-center") || css_is(t, "-moz-center") ? TA_CENTER_BLOCKS : css_is(t, "-webkit-right") ? TA_RIGHT
                 : css_is(t, "-webkit-left") ? TA_LEFT : -1;
    if (k < 0) return 0;
    if (k == TA_MATCH_PARENT) k = cx->parent->text_align;
    *(u8 *)out = (u8)k;
    return 1;
}

P(p_box_align) {
    static const struct { const char *s; u8 v; } m[] = {
        {"normal", AL_NORMAL}, {"auto", AL_AUTO}, {"stretch", AL_STRETCH}, {"start", AL_START}, {"flex-start", AL_START},
        {"self-start", AL_START}, {"end", AL_END}, {"flex-end", AL_END}, {"self-end", AL_END}, {"center", AL_CENTER},
        {"baseline", AL_BASELINE}, {"space-between", AL_BETWEEN}, {"space-around", AL_AROUND}, {"space-evenly", AL_EVENLY},
        {"left", AL_LEFT}, {"right", AL_RIGHT}, {"justify", AL_BETWEEN}};
    int skip = n == 2 && (css_is(t, "safe") || css_is(t, "unsafe") || css_is(t, "first") || css_is(t, "last"));
    UNUSED;
    for (int i = 0; i < K_COUNT(m); i++) {
        if (!css_is(t + skip, m[i].s)) continue;
        *(u8 *)out = m[i].v;
        return 1 + skip;
    }
    return 0;
}

P(p_break) {
    static const struct { const char *s; u8 v; } m[] = {
        {"auto", BRK_AUTO}, {"avoid", BRK_AVOID}, {"avoid-page", BRK_AVOID}, {"avoid-column", BRK_AVOID}, {"always", BRK_ALWAYS},
        {"page", BRK_ALWAYS}, {"all", BRK_ALWAYS}, {"left", BRK_LEFT}, {"right", BRK_RIGHT}, {"recto", BRK_RIGHT},
        {"verso", BRK_LEFT}, {"column", BRK_COLUMN}};
    UNUSED;
    for (int i = 0; i < K_COUNT(m); i++) {
        if (!css_is(t, m[i].s)) continue;
        *(u8 *)out = m[i].v;
        return 1;
    }
    return 0;
}

/* ---- fonts and text --------------------------------------------------------- */

P(p_font_size) {
    static const char *const names[] = {"xx-small", "x-small", "small", "medium", "large", "x-large", "xx-large", "xxx-large", NULL};
    static const float sizes[] = {9, 10, 13, 16, 18, 24, 32, 48};
    float *size = out;
    int k = css_keyword(t, names);
    (void)arg;
    if (k >= 0) {
        *size = sizes[k] * cx->view->font_scale;
        return 1;
    }
    if (css_is(t, "smaller") || css_is(t, "larger")) {
        *size = css_is(t, "smaller") ? cx->parent->font_size / 1.2f : cx->parent->font_size * 1.2f;
        return 1;
    }
    CssLen l;
    k = css_length(cx, t, n, LEN_PCT | LEN_POSITIVE, &l);
    if (!k) return 0;
    *size = K_CLAMP(css_px(l, cx->parent->font_size), 0.0f, 4000.0f);
    return k;
}

P(p_weight) {
    int *w = out, p = cx->parent->font_weight;
    (void)arg, (void)n;
    if (t->type == T_NUMBER && t->num >= 1 && t->num <= 1000) *w = (int)t->num;
    else if (css_is(t, "normal")) *w = 400;
    else if (css_is(t, "bold")) *w = 700;
    else if (css_is(t, "bolder")) *w = p < 350 ? 400 : p < 550 ? 700 : 900;
    else if (css_is(t, "lighter")) *w = p < 550 ? 100 : p < 750 ? 400 : 700;
    else return 0;
    return 1;
}

P(p_font_style) {
    float deg;
    UNUSED;
    if (css_is(t, "normal")) *(u8 *)out = 0;
    else if (css_is(t, "italic") || css_is(t, "oblique")) *(u8 *)out = 1;
    else return 0;
    return n > 1 && css_angle(&t[1], &deg) ? 2 : 1;
}

P(p_family) {
    const char *v[32];
    int k = 0, i = 0;
    (void)arg;
    KBuf b = {0};
    while (i < n) {
        const char *s;
        if (t[i].type == T_STRING) {
            s = t[i++].s;
        } else {
            b.len = 0;
            while (i < n && t[i].type == T_IDENT) {
                if (b.len) k_buf_byte(&b, ' ');
                k_buf_str(&b, t[i++].s);
            }
            if (!b.len) break;
            s = k_arena_strdup(cx->arena, k_buf_cstr(&b));
        }
        if (k < K_COUNT(v)) v[k++] = s;
        if (i == n) break;
        if (t[i].type != T_COMMA) {
            k = 0;
            break;
        }
        i++;
    }
    k_buf_free(&b);
    if (!k) return 0;
    CssList *l = out;
    l->v = memcpy(k_arena_alloc(cx->arena, (size_t)k * sizeof(char *)), v, (size_t)k * sizeof(char *));
    l->n = k;
    return i;
}

static const char *const k_caps[] = {"normal", "small-caps", "all-small-caps", "petite-caps", "all-petite-caps", "unicase", "titling-caps", NULL};
static const char *const k_ligatures[] = {"no-common-ligatures", "discretionary-ligatures", "historical-ligatures", "historical-forms",
                                          "no-contextual", "common-ligatures", "contextual", "no-discretionary-ligatures",
                                          "no-historical-ligatures", NULL};
static const char *const k_numeric[] = {"lining-nums", "oldstyle-nums", "proportional-nums", "tabular-nums", "diagonal-fractions",
                                        "stacked-fractions", "ordinal", "slashed-zero", NULL};
static const char *const k_position[] = {"sub", "super", NULL};
static const char *const k_east_asian[] = {"jis78", "jis83", "jis90", "jis04", "simplified", "traditional", "full-width",
                                           "proportional-width", "ruby", NULL};
P(p_bits) { /* arg: the keywords of the bits */
    u16 v = 0;
    (void)cx;
    for (int i = 0; i < n; i++) {
        int k = css_keyword(&t[i], arg);
        if (k < 0 && !css_is(&t[i], "normal") && !(css_is(&t[i], "none") && arg == k_ligatures)) return 0;
        if (css_is(&t[i], "none")) v |= 17;
        else if (k >= 0) v |= (u16)(1 << k);
    }
    if (arg == k_ligatures) v &= 31;
    if (arg == k_east_asian) *(u16 *)out = v;
    else *(u8 *)out = (u8)v;
    return n;
}
P(p_features) { /* "tag" [on | off | number], ... */
    CssFeature v[32];
    int k = 0;
    CssList *l = out;
    (void)arg;
    if (n == 1 && css_is(t, "normal")) return 1;
    for (int i = 0; i < n;) {
        if (t[i].type != T_STRING || strlen(t[i].s) != 4 || k == K_COUNT(v)) return 0;
        const u8 *s = (const u8 *)t[i++].s;
        v[k].tag = (u32)s[0] << 24 | (u32)s[1] << 16 | (u32)s[2] << 8 | s[3];
        v[k].value = 1;
        if (i < n && t[i].type == T_NUMBER) v[k].value = (int)K_CLAMP(t[i].num, 0, 999), i++;
        else if (i < n && t[i].type == T_IDENT) v[k].value = !css_is(&t[i], "off"), i++;
        k++;
        if (i < n && t[i++].type != T_COMMA) return 0;
    }
    l->v = memcpy(k_arena_alloc(cx->arena, (size_t)k * sizeof(*v)), v, (size_t)k * sizeof(*v));
    l->n = k;
    return n;
}

P(p_line_height) {
    CssLen *l = out;
    float v;
    int k = css_number(cx, t, n, &v);
    (void)arg;
    if (k) {
        if (v < 0) return 0;
        l->v = v;
        l->kind = L_FR;
        return k;
    }
    k = css_length(cx, t, n, LEN_PCT | LEN_NORMAL | LEN_POSITIVE, l);
    if (k && l->kind != L_NORMAL) {
        float px = css_px(*l, cx->style->font_size);
        /* sizes in points follow the reader's text size, like the font does */
        if (t->type == T_DIM && t->unit >= U_PX && t->unit <= U_Q) px *= cx->view->font_scale;
        l->v = px;
        l->pct = 0;
        l->kind = L_LEN;
    }
    return k;
}

P(p_indent) {
    CssIndent *v = out;
    int i = 0, got = 0;
    (void)arg;
    memset(v, 0, sizeof(*v));
    while (i < n) {
        if (css_is(&t[i], "hanging")) v->hanging = 1, i++;
        else if (css_is(&t[i], "each-line")) v->each = 1, i++;
        else {
            int k = got ? 0 : css_length(cx, t + i, n - i, LEN_PCT, &v->len);
            if (!k) return 0;
            got = 1;
            i += k;
        }
    }
    return got ? i : 0;
}

P(p_tab_size) {
    CssLen *l = out;
    (void)arg;
    if (t->type == T_NUMBER && t->num >= 0) {
        l->v = t->num;
        l->kind = L_FR;
        return 1;
    }
    return css_length(cx, t, n, LEN_POSITIVE, l);
}

P(p_tab_stops) {
    KW(aligns, "left", "center", "right", "decimal", "clear");
    CssTab v[64];
    int k = 0, i = 0;
    (void)arg;
    if (css_is(t, "none")) return 1;
    while (i < n && k < K_COUNT(v)) {
        CssLen l;
        int u = css_length(cx, t + i, n - i, 0, &l), al = 0;
        if (!u) return 0;
        i += u;
        CssTab tab = {l.v, 0, 0, {0, 0}};
        if (i < n && (al = css_keyword(&t[i], aligns)) >= 0) i++;
        tab.align = (u8)K_MAX(al, 0);
        if (i < n && t[i].type == T_STRING) tab.leader = t[i++].s[0];
        v[k++] = tab;
    }
    CssList *l = out;
    l->v = memcpy(k_arena_alloc(cx->arena, (size_t)k * sizeof(*v)), v, (size_t)k * sizeof(*v));
    l->n = k;
    return i;
}

P(p_deco_line) {
    u8 v = 0;
    UNUSED;
    for (int i = 0; i < n; i++) {
        if (css_is(&t[i], "underline")) v |= DECO_UNDERLINE;
        else if (css_is(&t[i], "overline")) v |= DECO_OVERLINE;
        else if (css_is(&t[i], "line-through")) v |= DECO_THROUGH;
        else if (!css_is(&t[i], "blink") && !(css_is(&t[i], "none") && n == 1)) return 0;
    }
    *(u8 *)out = v;
    return n;
}
P(p_thickness) {
    if (css_is(t, "from-font")) return 1; /* the initial value, auto, already asks the font */
    return css_length(cx, t, n, INT_ARG(arg), out);
}

P(p_emphasis) {
    static const char *const marks[] = {"none", "dot", "circle", "double-circle", "triangle", "sesame", NULL};
    CssEmphasis *e = out;
    (void)cx, (void)arg;
    memset(e, 0, sizeof(*e));
    if (t->type == T_STRING) {
        e->kind = EM_STRING;
        e->string = t->s;
        return 1;
    }
    int i = 0;
    for (; i < n && i < 2; i++) {
        int k = css_keyword(&t[i], marks);
        if (k >= 0) e->kind = (u8)k;
        else if (css_is(&t[i], "open")) e->open = 1;
        else if (!css_is(&t[i], "filled")) return 0;
        if (k < 0 && !e->kind) e->kind = EM_CIRCLE;
    }
    return i;
}
P(p_under) { /* text-emphasis-position, ruby-position */
    UNUSED;
    for (int i = 0; i < n; i++) {
        if (t[i].type != T_IDENT) return 0;
        *(u8 *)out = (u8)(css_is(&t[i], "under") || css_is(&t[i], "after"));
    }
    return n;
}

static int shadow_item(CssCtx *cx, const CssTok *t, int n, void *out) {
    CssShadow *s = out;
    float v[4] = {0, 0, 0, 0};
    int k = 0, i = 0;
    s->color.current = 1;
    while (i < n) {
        CssLen l;
        int u = css_length(cx, t + i, n - i, 0, &l);
        if (u) {
            if (k == 4) return 0;
            v[k++] = l.v;
        } else if (css_is(&t[i], "inset")) {
            s->inset = u = 1;
        } else {
            u = css_color(cx, t + i, n - i, &s->color);
        }
        if (!u) return 0;
        i += u;
    }
    s->x = v[0], s->y = v[1], s->blur = K_CLAMP(v[2], 0.0f, 200.0f), s->spread = v[3];
    return k >= 2 ? i : 0;
}
P(p_shadow) {
    (void)arg;
    if (css_is(t, "none")) return 1;
    return comma_list(cx, t, n, sizeof(CssShadow), shadow_item, out);
}

/* ---- generated content and lists -------------------------------------------- */

static const char *const list_types[] = {
    "none", "disc", "circle", "square", "decimal", "decimal-leading-zero", "lower-roman", "upper-roman", "lower-alpha",
    "upper-alpha", "lower-greek", "hiragana", "katakana", "hiragana-iroha", "katakana-iroha", "cjk-decimal", "cjk-earthly-branch",
    "cjk-heavenly-stem", "korean-hangul-formal", "cjk-ideographic", "armenian", "georgian", "hebrew", "arabic-indic",
    "disclosure-closed", "disclosure-open", NULL};

int css_list_type(const char *name) {
    static const struct { const char *s; int v; } alias[] = {
        {"lower-latin", LS_LOWER_ALPHA}, {"upper-latin", LS_UPPER_ALPHA}, {"simp-chinese-informal", LS_SIMP_CHINESE},
        {"japanese-informal", LS_SIMP_CHINESE}, {"trad-chinese-informal", LS_SIMP_CHINESE}, {"upper-armenian", LS_ARMENIAN}};
    for (int i = 0; list_types[i]; i++)
        if (!k_stricmp(list_types[i], name)) return i;
    for (int i = 0; i < K_COUNT(alias); i++)
        if (!k_stricmp(alias[i].s, name)) return alias[i].v;
    return -1;
}
P(p_list_type) {
    CssListType *l = out;
    (void)arg;
    if (t->type == T_STRING) {
        l->type = LS_STRING;
        l->string = t->s;
        return 1;
    }
    if (css_func(t, "symbols")) {
        CssCounterStyle c;
        int k = css_symbols(cx->arena, t, n, &c);
        l->type = LS_SYMBOLS;
        if (k) l->symbols = memcpy(k_arena_alloc(cx->arena, sizeof(c)), &c, sizeof(c));
        return k;
    }
    if (t->type != T_IDENT) return 0;
    l->type = css_list_type(t->s);
    if (l->type < 0) l->type = LS_NAMED; /* perhaps an @counter-style */
    l->string = t->s;
    return 1;
}

P(p_content) {
    CssList *l = out;
    CssContent v[32];
    int k = 0, i = 0;
    (void)arg;
    if (css_is(t, "normal") || css_is(t, "none")) {
        l->n = css_is(t, "none") ? 0 : -1;
        return 1;
    }
    memset(v, 0, sizeof(v));
    while (i < n && k < K_COUNT(v)) {
        CssContent *c = &v[k++];
        const CssTok *a = &t[i];
        int e = css_skip(t, n, i);
        c->list.type = LS_DECIMAL;
        if (a->type == T_DELIM && a->ch == '/') { /* alternative text: not shown */
            k--;
            i = n;
            break;
        }
        if (a->type == T_STRING) c->s = a->s;
        else if (a->type == T_URL) c->kind = CONTENT_IMAGE, c->s = a->s;
        else if (css_is(a, "open-quote")) c->kind = CONTENT_OPEN_QUOTE;
        else if (css_is(a, "close-quote")) c->kind = CONTENT_CLOSE_QUOTE;
        else if (css_is(a, "no-open-quote") || css_is(a, "no-close-quote")) c->kind = CONTENT_NO_QUOTE;
        else if (css_func(a, "attr") && i + 1 < n) c->kind = CONTENT_ATTR, c->s = a[1].s;
        else if (css_func(a, "counter") && i + 1 < n) {
            c->kind = CONTENT_COUNTER;
            c->s = a[1].s;
            if (e - i >= 5 && !p_list_type(cx, &a[3], e - i - 4, NULL, &c->list)) return 0;
        } else if (css_func(a, "counters") && e - i >= 5) {
            c->kind = CONTENT_COUNTERS;
            c->s = a[1].s;
            c->sep = a[3].s;
            if (e - i >= 7 && !p_list_type(cx, &a[5], e - i - 6, NULL, &c->list)) return 0;
        } else return 0;
        i = e;
    }
    l->v = memcpy(k_arena_alloc(cx->arena, (size_t)k * sizeof(*v)), v, (size_t)k * sizeof(*v));
    l->n = k;
    return i;
}

P(p_counters) { /* arg: value when none is given */
    CssList *l = out;
    CssCounter v[32];
    int k = 0, i = 0;
    if (css_is(t, "none")) return 1;
    while (i < n && k < K_COUNT(v)) {
        if (t[i].type != T_IDENT) return 0;
        v[k].name = t[i++].s;
        v[k].value = INT_ARG(arg);
        if (i < n && t[i].type == T_NUMBER) v[k].value = (int)K_CLAMP(t[i++].num, -1e9f, 1e9f);
        k++;
    }
    l->v = memcpy(k_arena_alloc(cx->arena, (size_t)k * sizeof(*v)), v, (size_t)k * sizeof(*v));
    l->n = k;
    return i;
}

P(p_quotes) {
    CssList *l = out;
    const char *v[16];
    (void)arg;
    if (css_is(t, "none") || css_is(t, "auto")) {
        l->n = css_is(t, "none") ? 0 : -1;
        return 1;
    }
    if (n % 2 || n > K_COUNT(v)) return 0;
    for (int i = 0; i < n; i++) {
        if (t[i].type != T_STRING) return 0;
        v[i] = t[i].s;
    }
    l->v = memcpy(k_arena_alloc(cx->arena, (size_t)n * sizeof(*v)), v, (size_t)n * sizeof(*v));
    l->n = n;
    return n;
}

/* ---- boxes -------------------------------------------------------------------- */

P(p_border_width) {
    CssLen *l = out;
    float px = css_is(t, "thin") ? 1.0f : css_is(t, "medium") ? 3.0f : css_is(t, "thick") ? 5.0f : 0;
    (void)arg;
    if (!px) return css_length(cx, t, n, LEN_POSITIVE, l);
    l->v = px;
    return 1;
}

static int size_item(CssCtx *cx, const CssTok *t, int n, void *out) {
    CssPair *p = out;
    if (css_is(t, "cover") || css_is(t, "contain")) {
        p->v[0].kind = p->v[1].kind = css_is(t, "cover") ? L_MAX_CONTENT : L_MIN_CONTENT;
        return 1;
    }
    p->v[1].kind = L_AUTO;
    int k = css_length(cx, t, n, LEN_PCT | LEN_AUTO | LEN_POSITIVE, &p->v[0]);
    return k ? k + (k < n ? css_length(cx, t + k, n - k, LEN_PCT | LEN_AUTO | LEN_POSITIVE, &p->v[1]) : 0) : 0;
}
static int pos_item(CssCtx *cx, const CssTok *t, int n, void *out) { return css_position(cx, t, n, ((CssPair *)out)->v); }
static int image_item(CssCtx *cx, const CssTok *t, int n, void *out) { return css_image(cx, t, n, out); }
static int repeat_item(CssCtx *cx, const CssTok *t, int n, void *out) {
    KW(names, "repeat", "no-repeat", "space", "round", "repeat-x", "repeat-y");
    CssRepeat *r = out;
    int k = css_keyword(t, names);
    (void)cx;
    if (k < 0) return 0;
    if (k >= 4) {
        r->x = k == 4 ? REPEAT : NO_REPEAT;
        r->y = k == 5 ? REPEAT : NO_REPEAT;
        return 1;
    }
    r->x = r->y = (u8)k;
    if (n > 1 && (k = css_keyword(&t[1], names)) >= 0 && k < 4) {
        r->y = (u8)k;
        return 2;
    }
    return 1;
}
P(p_bi_repeat) {
    KW(names, "stretch", "repeat", "round", "space");
    static const u8 to[] = {NO_REPEAT, REPEAT, REPEAT_ROUND, REPEAT_SPACE};
    CssRepeat *r = out;
    UNUSED;
    int a = css_keyword(t, names), b = n > 1 ? css_keyword(&t[1], names) : a;
    if (a < 0 || b < 0) return 0;
    r->x = to[a];
    r->y = to[b];
    return n > 1 ? 2 : 1;
}
static int area_item(CssCtx *cx, const CssTok *t, int n, void *out) {
    KW(names, "border-box", "padding-box", "content-box", "text");
    int k = css_keyword(t, names);
    (void)cx, (void)n;
    if (k >= 0) *(u8 *)out = (u8)k;
    return k >= 0;
}
P(p_bg_size) { return UNUSED, comma_list(cx, t, n, sizeof(CssPair), size_item, out); }
P(p_bg_pos) { return UNUSED, comma_list(cx, t, n, sizeof(CssPair), pos_item, out); }
P(p_bg_image) { return UNUSED, comma_list(cx, t, n, sizeof(CssImage), image_item, out); }
P(p_bg_repeat) { return UNUSED, comma_list(cx, t, n, sizeof(CssRepeat), repeat_item, out); }
P(p_bg_area) { return UNUSED, comma_list(cx, t, n, 1, area_item, out); }

P(p_valign) {
    KW(names, "baseline", "sub", "super", "top", "text-top", "middle", "bottom", "text-bottom");
    CssVAlign *v = out;
    int k = css_keyword(t, names);
    (void)arg;
    if (k >= 0) {
        v->kw = (u8)k;
        return 1;
    }
    v->kw = VA_LEN;
    return css_length(cx, t, n, LEN_PCT, &v->len);
}

P(p_z) {
    CssZ *z = out;
    float v;
    (void)arg;
    if (css_is(t, "auto")) {
        z->is_auto = 1;
        return 1;
    }
    int k = css_number(cx, t, n, &v);
    z->z = k ? (int)K_CLAMP(v, -1e8f, 1e8f) : 0;
    return k;
}

P(p_aspect) {
    float a, b = 1;
    int i = css_is(t, "auto");
    UNUSED;
    if (i == n) return 1;
    int k = css_number(cx, t + i, n - i, &a);
    if (!k) return 0;
    i += k;
    if (i + 1 < n && t[i].type == T_DELIM && t[i].ch == '/') {
        k = css_number(cx, t + i + 1, n - i - 1, &b);
        if (!k) return 0;
        i += 1 + k;
    }
    if (i < n && css_is(&t[i], "auto")) i++;
    *(float *)out = a > 0 && b > 0 ? a / b : 0;
    return i;
}

/* ---- transforms ---------------------------------------------------------------- */

P(p_transform) {
    CssList *l = out;
    CssTransform v[16];
    int k = 0, i = 0;
    (void)arg;
    if (css_is(t, "none")) return 1;
    memset(v, 0, sizeof(v));
    while (i < n) {
        if (t[i].type == T_COMMA) { /* SVG attributes may use commas */
            i++;
            continue;
        }
        if (t[i].type != T_FUNC || k == K_COUNT(v)) return 0;
        const char *f = t[i].s;
        int e = css_skip(t, n, i), na = 0;
        CssLen a[6];
        float x[6] = {0, 0, 0, 0, 0, 0};
        memset(a, 0, sizeof(a));
        for (int j = i + 1; j < e - 1;) {
            if (t[j].type == T_COMMA) {
                j++;
                continue;
            }
            if (na == 6) {
                na++; /* 3D: too many arguments, only planar parts are drawn */
                break;
            }
            int u = css_length(cx, t + j, e - 1 - j, LEN_PCT | LEN_NUMBER, &a[na]);
            if (!u) u = css_angle_calc(cx, t + j, e - 1 - j, &a[na].v);
            if (!u) return 0;
            x[na] = a[na].v;
            na++;
            j += u;
        }
        CssTransform *m = &v[k++];
        m->op = 'm';
        m->m[0] = m->m[3] = 1;
        float rad = x[0] * (float)K_PI / 180;
        if (!k_strnicmp(f, "translate", 9)) {
            char ax = (char)(f[9] | 32);
            m->op = 't';
            if (ax == 'y') m->y = a[0];
            else if (ax != 'z') m->x = a[0], m->y = ax == 'x' ? m->y : a[1];
        } else if (!k_strnicmp(f, "scale", 5)) {
            char ax = (char)(f[5] | 32);
            if (ax != 'y' && ax != 'z') m->m[0] = x[0];
            if (ax == 'y') m->m[3] = x[0];
            else if (ax != 'x' && ax != 'z') m->m[3] = na > 1 ? x[1] : x[0];
        } else if (!k_stricmp(f, "rotate") || !k_stricmp(f, "rotateZ")) {
            m->m[0] = m->m[3] = cosf(rad);
            m->m[1] = sinf(rad);
            m->m[2] = -m->m[1];
            if (na == 3) { /* SVG: rotate(angle, cx, cy) */
                if (k + 2 > K_COUNT(v)) return 0;
                v[k] = *m;
                m->op = 't';
                m->x = a[1];
                m->y = a[2];
                v[k + 1].op = 't';
                v[k + 1].x.v = -x[1];
                v[k + 1].y.v = -x[2];
                k += 2;
            }
        } else if (!k_strnicmp(f, "skew", 4)) {
            char ax = (char)(f[4] | 32);
            if (ax == 'y') m->m[1] = tanf(rad);
            else m->m[2] = tanf(rad), m->m[1] = ax == 'x' ? 0 : tanf(x[1] * (float)K_PI / 180);
        } else if (!k_stricmp(f, "matrix") && na == 6) {
            if (k + 1 > K_COUNT(v)) return 0;
            m->op = 't';
            m->x = a[4];
            m->y = a[5];
            v[k].op = 'm';
            memcpy(v[k++].m, x, 4 * sizeof(float));
        } else if (k_strnicmp(f, "rotate", 6) && k_stricmp(f, "perspective") && k_stricmp(f, "matrix3d")) {
            return 0;
        }
        i = e;
    }
    l->v = memcpy(k_arena_alloc(cx->arena, (size_t)k * sizeof(*v)), v, (size_t)k * sizeof(*v));
    l->n = k;
    return i;
}

/* ---- flexbox and grid ------------------------------------------------------------ */

static int breadth(CssCtx *cx, const CssTok *t, int n, CssLen *out) {
    memset(out, 0, sizeof(*out));
    if (t->type == T_DIM && t->unit == U_FR) {
        if (t->num < 0) return 0;
        out->v = t->num;
        out->kind = L_FR;
        return 1;
    }
    return css_length(cx, t, n, LEN_PCT | LEN_AUTO | LEN_SIZE | LEN_POSITIVE, out);
}

typedef struct Tracks {
    CssCtx *cx;
    CssTrack v[256];
    int n;
    KBuf names;
} Tracks;

static int track_list(Tracks *k, const CssTok *t, int n, int depth, u8 autos) {
    for (int i = 0; i < n;) {
        int e = css_skip(t, n, i);
        if (t[i].type == T_LBRACK) {
            for (int j = i + 1; j < e - 1; j++) k_buf_byte(&k->names, ' '), k_buf_str(&k->names, t[j].s);
            i = e;
            continue;
        }
        if (css_func(&t[i], "repeat")) {
            int c = css_comma(t, e - 1, i + 1);
            if (depth || c >= e - 1) return 0;
            u8 a = css_is(&t[i + 1], "auto-fill") ? 1 : css_is(&t[i + 1], "auto-fit") ? 2 : 0;
            int count = a ? 1 : t[i + 1].type == T_NUMBER ? (int)K_CLAMP(t[i + 1].num, 1.0f, 256.0f) : 0;
            if (!count) return 0;
            while (count--)
                if (!track_list(k, t + c + 1, e - 1 - c - 1, 1, a)) return 0;
            i = e;
            continue;
        }
        if (k->n == K_COUNT(k->v)) return 1; /* enough: the rest would be off the page */
        CssTrack *r = &k->v[k->n++];
        memset(r, 0, sizeof(*r));
        r->autos = autos;
        if (css_func(&t[i], "minmax")) {
            int c = css_comma(t, e - 1, i + 1);
            if (c >= e - 1 || !breadth(k->cx, t + i + 1, c - i - 1, &r->min) || !breadth(k->cx, t + c + 1, e - 2 - c, &r->max)) return 0;
            if (r->min.kind == L_FR) return 0;
        } else {
            if (!breadth(k->cx, t + i, e - i, &r->min)) return 0;
            r->max = r->min;
            if (r->min.kind == L_FR) r->min.kind = L_AUTO, r->min.v = 0;
        }
        if (k->names.len) {
            r->names = k_arena_strdup(k->cx->arena, k_buf_cstr(&k->names));
            k->names.len = 0;
        }
        i = e;
    }
    return 1;
}

P(p_tracks) {
    CssList *l = out;
    (void)arg;
    if (n == 1 && (css_is(t, "none") || css_is(t, "auto"))) return 1;
    Tracks *k = k_alloc(sizeof(*k));
    k->cx = cx;
    int ok = 1;
    if (css_is(t, "subgrid")) { /* only names follow, one group per line */
        for (int i = 1, e; (i < n || i == 1) && ok && k->n < K_COUNT(k->v); i = e) {
            CssTrack *r = &k->v[k->n++];
            memset(r, 0, sizeof(*r));
            r->autos = SUBGRID;
            e = i < n ? css_skip(t, n, i) : i + 1;
            if (i >= n) break;
            ok = t[i].type == T_LBRACK;
            for (int j = i + 1; j < e - 1; j++) k_buf_byte(&k->names, ' '), k_buf_str(&k->names, t[j].s);
            r->names = k_arena_strdup(cx->arena, k_buf_cstr(&k->names));
            k->names.len = 0;
        }
    } else {
        ok = track_list(k, t, n, 0, 0);
    }
    if (ok && k->n) {
        l->v = memcpy(k_arena_alloc(cx->arena, (size_t)k->n * sizeof(CssTrack)), k->v, (size_t)k->n * sizeof(CssTrack));
        l->n = k->n;
    }
    ok = ok && k->n;
    k_buf_free(&k->names);
    k_free(k);
    return ok ? n : 0;
}

P(p_areas) {
    CssList *l = out;
    (void)arg;
    if (css_is(t, "none")) return 1;
    const char **v = k_arena_alloc(cx->arena, (size_t)n * sizeof(*v));
    for (int i = 0; i < n; i++) {
        if (t[i].type != T_STRING) return 0;
        v[i] = t[i].s;
    }
    l->v = v;
    l->n = n;
    return n;
}

P(p_grid_line) {
    CssGridLine *g = out;
    UNUSED;
    if (css_is(t, "auto")) return 1;
    for (int i = 0; i < n; i++) {
        if (css_is(&t[i], "span")) g->span = 1;
        else if (t[i].type == T_NUMBER && t[i].num != 0) g->n = (int)K_CLAMP(t[i].num, -1000.0f, 1000.0f);
        else if (t[i].type == T_IDENT) g->name = t[i].s;
        else return 0;
    }
    g->set = 1;
    return n;
}
P(p_grid_flow) {
    u8 *v = out;
    UNUSED;
    for (int i = 0; i < n; i++) {
        if (css_is(&t[i], "column")) v[0] = 1;
        else if (css_is(&t[i], "dense")) v[1] = 1;
        else if (!css_is(&t[i], "row")) return 0;
    }
    return n;
}

P(p_names) { /* container-name */
    CssList *l = out;
    (void)arg;
    if (css_is(t, "none")) return 1;
    const char **v = k_arena_alloc(cx->arena, (size_t)n * sizeof(*v));
    for (int i = 0; i < n; i++) {
        if (t[i].type != T_IDENT) return 0;
        v[i] = t[i].s;
    }
    l->v = v;
    l->n = n;
    return n;
}

/* ---- SVG --------------------------------------------------------------------------- */

P(p_ref) {
    UNUSED;
    *(const char **)out = t->type == T_URL ? t->s : NULL;
    return t->type == T_URL || css_is(t, "none");
}
P(p_shift) {
    CssVAlign *v = out;
    (void)arg;
    v->kw = css_is(t, "sub") ? VA_SUB : css_is(t, "super") ? VA_SUPER : css_is(t, "baseline") ? VA_BASELINE : VA_LEN;
    return v->kw == VA_LEN ? css_length(cx, t, n, LEN_PCT | LEN_NUMBER, &v->len) : 1;
}
P(p_dominant) {
    static const char *const names[] = {"auto", "middle", "central", "hanging", "text-after-edge", "text-before-edge", "alphabetic", "baseline",
                                        "mathematical", "ideographic", "text-bottom", "text-top", "before-edge", "after-edge", NULL};
    static const u8 to[] = {0, 1, 2, 3, 4, 5, 0, 0, 1, 4, 4, 5, 5, 4};
    int k = css_keyword(t, names);
    UNUSED;
    if (k >= 0) *(u8 *)out = to[k];
    return k >= 0;
}
P(p_paint_order) {
    int stroke = -1, fill = -1;
    UNUSED;
    for (int i = 0; i < n; i++) {
        if (css_is(&t[i], "stroke")) stroke = i;
        else if (css_is(&t[i], "fill")) fill = i;
        else if (!css_is(&t[i], "markers") && !css_is(&t[i], "normal")) return 0;
    }
    *(u8 *)out = stroke >= 0 && (fill < 0 || stroke < fill);
    return n;
}
P(p_paint) {
    CssPaint *p = out;
    (void)arg;
    if (css_is(t, "context-fill") || css_is(t, "context-stroke")) {
        p->url = css_is(t, "context-fill") ? "context-fill" : "context-stroke";
        return 1;
    }
    if (css_is(t, "none")) {
        p->none = 1;
        return 1;
    }
    if (t->type == T_URL) {
        p->url = t->s;
        if (n == 1) return 1;
        if (css_is(&t[1], "none")) return p->none = 1, 2;
        int k = css_color(cx, t + 1, n - 1, &p->color);
        return k ? 1 + k : 0;
    }
    return css_color(cx, t, n, &p->color);
}
P(p_dash) {
    CssList *l = out;
    CssLen v[32];
    int k = 0, i = 0;
    (void)arg;
    if (css_is(t, "none")) return 1;
    while (i < n && k < K_COUNT(v)) {
        if (t[i].type == T_COMMA) {
            i++;
            continue;
        }
        int u = css_length(cx, t + i, n - i, LEN_PCT | LEN_NUMBER | LEN_POSITIVE, &v[k]);
        if (!u) return 0;
        i += u;
        k++;
    }
    l->v = memcpy(k_arena_alloc(cx->arena, (size_t)k * sizeof(*v)), v, (size_t)k * sizeof(*v));
    l->n = k;
    return i;
}

/* ---- the table ----------------------------------------------------------------------- */

#define F(f) (u16)offsetof(Style, f), (u16)sizeof(((Style *)0)->f)
#define SIZE_FLAGS ARG(LEN_PCT | LEN_AUTO | LEN_SIZE | LEN_POSITIVE)
#define MAX_FLAGS ARG(LEN_PCT | LEN_NONE | LEN_SIZE | LEN_POSITIVE)
#define MARGIN ARG(LEN_PCT | LEN_AUTO)
#define PAD ARG(LEN_PCT | LEN_POSITIVE)
#define SVG_LEN ARG(LEN_PCT | LEN_NUMBER)

const CssProp css_props[] = {
    /* These two come first: other values are computed from them. */
    {"font-size", F(font_size), p_font_size, NULL, "medium"},
    {"color", F(color), p_color, NULL, "canvastext"},

    {"font-family", F(font_family), p_family, NULL, "serif"},
    {"font-weight", F(font_weight), p_weight, NULL, "normal"},
    {"font-style", F(font_italic), p_font_style, NULL, "normal"},
    {"font-variant-caps", F(font_caps), p_kw, k_caps, "normal"},
    {"font-variant-ligatures", F(no_liga), p_bits, k_ligatures, "normal"},
    {"font-variant-numeric", F(var_numeric), p_bits, k_numeric, "normal"},
    {"font-variant-position", F(var_position), p_bits, k_position, "normal"},
    {"font-variant-east-asian", F(var_east_asian), p_bits, k_east_asian, "normal"},
    {"font-feature-settings", F(font_features), p_features, NULL, "normal"},
    {"font-kerning", F(font_kerning), p_flag, "none", "auto"},
    {"text-fill-color", F(text_fill), p_color, NULL, "currentcolor"},
    {"line-height", F(line_height), p_line_height, NULL, "normal"},
    {"-rida-line-factor", F(line_factor), p_num, ARG(1), "1"},
    {"-rida-line-min", F(line_min), p_num, ARG(1), "0"},
    {"letter-spacing", F(letter_spacing), p_len, ARG(LEN_NORMAL), "normal"},
    {"word-spacing", F(word_spacing), p_len, ARG(LEN_NORMAL | LEN_PCT), "normal"},
    {"text-indent", F(text_indent), p_indent, NULL, "0"},
    {"text-align", F(text_align), p_text_align, NULL, "start"},
    {"text-align-last", F(text_align_last), p_kw, k_align, "auto"},
    {"text-transform", F(text_transform), p_kw, k_transform, "none"},
    {"white-space", F(white_space), p_kw, k_space, "normal"},
    {"overflow-wrap", F(overflow_wrap), p_kw, k_wrap, "normal"},
    {"word-break", F(word_break), p_kw, k_word, "normal"},
    {"line-break", F(line_strict), p_kw, k_line_break, "auto"},
    {"hyphens", F(hyphens), p_kw, k_hyphens, "manual"},
    {"direction", F(direction), p_kw, k_dir, "ltr"},
    {"writing-mode", F(writing_mode), p_kw, k_mode, "horizontal-tb"},
    {"text-orientation", F(text_orientation), p_kw, k_orientation, "mixed"},
    {"text-combine-upright", F(combine_upright), p_flag, "all", "none"},
    {"visibility", F(visibility), p_kw, k_visibility, "visible"},
    {"list-style-position", F(list_inside), p_list_position, NULL, "outside"},
    {"list-style-type", F(list_type), p_list_type, NULL, "disc"},
    {"list-style-image", F(list_image), p_image, NULL, "none"},
    {"border-collapse", F(border_collapse), p_flag, "collapse", "separate"},
    {"border-spacing", F(border_spacing), p_two_len, ARG(LEN_POSITIVE), "0"},
    {"caption-side", F(caption_bottom), p_flag, "bottom", "top"},
    {"empty-cells", F(empty_cells_hide), p_flag, "hide", "show"},
    {"ruby-position", F(ruby_under), p_under, NULL, "over"},
    {"text-emphasis-style", F(text_emphasis), p_emphasis, NULL, "none"},
    {"text-emphasis-position", F(emphasis_under), p_under, NULL, "over"},
    {"text-emphasis-color", F(emphasis_color), p_color, NULL, "currentcolor"},
    {"quotes", F(quotes), p_quotes, NULL, "auto"},
    {"orphans", F(orphans), p_int, ARG(1), "2"},
    {"widows", F(widows), p_int, ARG(1), "2"},
    {"tab-size", F(tab_size), p_tab_size, NULL, "8"},
    {"-rida-tab-stops", F(tab_stops), p_tab_stops, NULL, "none"},
    {"text-shadow", F(text_shadow), p_shadow, NULL, "none"},
    {"fill", F(fill), p_paint, NULL, "black"},
    {"stroke", F(stroke), p_paint, NULL, "none"},
    {"fill-rule", F(fill_evenodd), p_flag, "evenodd", "nonzero"},
    {"clip-rule", F(clip_evenodd), p_flag, "evenodd", "nonzero"},
    {"fill-opacity", F(fill_opacity), p_alpha, NULL, "1"},
    {"stroke-opacity", F(stroke_opacity), p_alpha, NULL, "1"},
    {"stroke-width", F(stroke_width), p_len, SVG_LEN, "1"},
    {"stroke-linecap", F(line_cap), p_kw, k_cap, "butt"},
    {"stroke-linejoin", F(line_join), p_kw, k_join, "miter"},
    {"stroke-miterlimit", F(miter), p_num, ARG(1), "4"},
    {"stroke-dasharray", F(dash), p_dash, NULL, "none"},
    {"stroke-dashoffset", F(dash_offset), p_len, SVG_LEN, "0"},
    {"text-anchor", F(text_anchor), p_kw, k_anchor, "start"},
    {"marker-start", F(marker[0]), p_ref, NULL, "none"},
    {"marker-mid", F(marker[1]), p_ref, NULL, "none"},
    {"marker-end", F(marker[2]), p_ref, NULL, "none"},
    {"paint-order", F(stroke_first), p_paint_order, NULL, "normal"},
    {"dominant-baseline", F(dominant_baseline), p_dominant, NULL, "auto"},
    {"color-interpolation-filters", F(filter_srgb), p_flag, "srgb", "linearRGB"},

    {"display", F(display), p_display, NULL, "inline"},
    {"position", F(position), p_position, NULL, "static"},
    {"float", F(flt), p_float, NULL, "none"},
    {"clear", F(clear), p_kw, k_clear, "none"},
    {"box-sizing", F(box_sizing), p_kw, k_box_sizing, "content-box"},
    {"overflow-x", F(overflow_x), p_kw, k_overflow, "visible"},
    {"overflow-y", F(overflow_y), p_kw, k_overflow, "visible"},
    {"table-layout", F(table_fixed), p_flag, "fixed", "auto"},
    {"top", F(inset[0]), p_len, MARGIN, "auto"},
    {"right", F(inset[1]), p_len, MARGIN, "auto"},
    {"bottom", F(inset[2]), p_len, MARGIN, "auto"},
    {"left", F(inset[3]), p_len, MARGIN, "auto"},
    {"width", F(width), p_len, SIZE_FLAGS, "auto"},
    {"height", F(height), p_len, SIZE_FLAGS, "auto"},
    {"min-width", F(min_width), p_len, SIZE_FLAGS, "0"},
    {"min-height", F(min_height), p_len, SIZE_FLAGS, "0"},
    {"max-width", F(max_width), p_len, MAX_FLAGS, "none"},
    {"max-height", F(max_height), p_len, MAX_FLAGS, "none"},
    {"margin-top", F(margin[0]), p_len, MARGIN, "0"},
    {"margin-right", F(margin[1]), p_len, MARGIN, "0"},
    {"margin-bottom", F(margin[2]), p_len, MARGIN, "0"},
    {"margin-left", F(margin[3]), p_len, MARGIN, "0"},
    {"padding-top", F(padding[0]), p_len, PAD, "0"},
    {"padding-right", F(padding[1]), p_len, PAD, "0"},
    {"padding-bottom", F(padding[2]), p_len, PAD, "0"},
    {"padding-left", F(padding[3]), p_len, PAD, "0"},
    {"border-top-width", F(border_width[0]), p_border_width, NULL, "medium"},
    {"border-right-width", F(border_width[1]), p_border_width, NULL, "medium"},
    {"border-bottom-width", F(border_width[2]), p_border_width, NULL, "medium"},
    {"border-left-width", F(border_width[3]), p_border_width, NULL, "medium"},
    {"border-top-style", F(border_style[0]), p_kw, k_border, "none"},
    {"border-right-style", F(border_style[1]), p_kw, k_border, "none"},
    {"border-bottom-style", F(border_style[2]), p_kw, k_border, "none"},
    {"border-left-style", F(border_style[3]), p_kw, k_border, "none"},
    {"border-top-color", F(border_color[0]), p_color, NULL, "currentcolor"},
    {"border-right-color", F(border_color[1]), p_color, NULL, "currentcolor"},
    {"border-bottom-color", F(border_color[2]), p_color, NULL, "currentcolor"},
    {"border-left-color", F(border_color[3]), p_color, NULL, "currentcolor"},
    {"border-top-left-radius", F(radius[0]), p_two_len, PAD, "0"},
    {"border-top-right-radius", F(radius[1]), p_two_len, PAD, "0"},
    {"border-bottom-right-radius", F(radius[2]), p_two_len, PAD, "0"},
    {"border-bottom-left-radius", F(radius[3]), p_two_len, PAD, "0"},
    {"background-color", F(background), p_color, NULL, "transparent"},
    {"background-image", F(bg_image), p_bg_image, NULL, "none"},
    {"background-position", F(bg_pos), p_bg_pos, NULL, "0% 0%"},
    {"background-size", F(bg_size), p_bg_size, NULL, "auto"},
    {"background-repeat", F(bg_repeat), p_bg_repeat, NULL, "repeat"},
    {"background-origin", F(bg_origin), p_bg_area, NULL, "padding-box"},
    {"background-clip", F(bg_clip), p_bg_area, NULL, "border-box"},
    {"box-shadow", F(box_shadow), p_shadow, NULL, "none"},
    {"outline-width", F(outline_width), p_border_width, NULL, "medium"},
    {"outline-style", F(outline_style), p_kw, k_border, "none"},
    {"outline-color", F(outline_color), p_color, NULL, "currentcolor"},
    {"outline-offset", F(outline_offset), p_len, ARG(0), "0"},
    {"opacity", F(opacity), p_alpha, NULL, "1"},
    {"mix-blend-mode", F(blend), p_kw, k_blend, "normal"},
    {"transform", F(transform), p_transform, NULL, "none"},
    {"transform-origin", F(transform_origin), p_pos, NULL, "50% 50%"},
    {"z-index", F(z_index), p_z, NULL, "auto"},
    {"vertical-align", F(vertical_align), p_valign, NULL, "baseline"},
    {"unicode-bidi", F(unicode_bidi), p_kw, k_bidi, "normal"},
    {"text-decoration-line", F(deco_line), p_deco_line, NULL, "none"},
    {"text-decoration-style", F(deco_style), p_kw, k_deco_style, "solid"},
    {"text-decoration-color", F(deco_color), p_color, NULL, "currentcolor"},
    {"text-decoration-thickness", F(deco_thickness), p_thickness, ARG(LEN_AUTO), "auto"},
    {"text-underline-offset", F(underline_offset), p_thickness, ARG(LEN_AUTO), "auto"},
    {"content", F(content), p_content, NULL, "normal"},
    {"counter-reset", F(counter_reset), p_counters, ARG(0), "none"},
    {"counter-increment", F(counter_increment), p_counters, ARG(1), "none"},
    {"counter-set", F(counter_set), p_counters, ARG(0), "none"},
    {"object-fit", F(object_fit), p_kw, k_fit, "fill"},
    {"object-position", F(object_pos), p_pos, NULL, "50% 50%"},
    {"aspect-ratio", F(aspect), p_aspect, NULL, "auto"},
    {"break-before", F(break_before), p_break, NULL, "auto"},
    {"break-after", F(break_after), p_break, NULL, "auto"},
    {"break-inside", F(break_inside), p_break, NULL, "auto"},
    {"column-count", F(column_count), p_int, ARG(1), "auto"},
    {"column-width", F(column_width), p_len, ARG(LEN_AUTO | LEN_POSITIVE), "auto"},
    {"row-gap", F(gap[0]), p_len, ARG(LEN_NORMAL | LEN_PCT | LEN_POSITIVE), "normal"},
    {"column-gap", F(gap[1]), p_len, ARG(LEN_NORMAL | LEN_PCT | LEN_POSITIVE), "normal"},
    {"column-rule-width", F(rule_width), p_border_width, NULL, "medium"},
    {"column-rule-style", F(rule_style), p_kw, k_border, "none"},
    {"column-rule-color", F(rule_color), p_color, NULL, "currentcolor"},
    {"column-span", F(column_span_all), p_flag, "all", "none"},
    {"column-fill", F(column_fill_auto), p_flag, "auto", "balance"},
    {"flex-direction", F(flex_direction), p_kw, k_fdir, "row"},
    {"flex-wrap", F(flex_wrap), p_kw, k_fwrap, "nowrap"},
    {"flex-grow", F(flex_grow), p_num, ARG(1), "0"},
    {"flex-shrink", F(flex_shrink), p_num, ARG(1), "1"},
    {"flex-basis", F(flex_basis), p_len, SIZE_FLAGS, "auto"},
    {"align-items", F(align_items), p_box_align, NULL, "normal"},
    {"align-self", F(align_self), p_box_align, NULL, "auto"},
    {"align-content", F(align_content), p_box_align, NULL, "normal"},
    {"justify-content", F(justify_content), p_box_align, NULL, "normal"},
    {"justify-items", F(justify_items), p_box_align, NULL, "normal"},
    {"justify-self", F(justify_self), p_box_align, NULL, "auto"},
    {"order", F(order), p_int, NULL, "0"},
    {"grid-template-columns", F(grid_columns), p_tracks, NULL, "none"},
    {"grid-template-rows", F(grid_rows), p_tracks, NULL, "none"},
    {"grid-auto-columns", F(grid_auto_columns), p_tracks, NULL, "auto"},
    {"grid-auto-rows", F(grid_auto_rows), p_tracks, NULL, "auto"},
    {"grid-template-areas", F(grid_areas), p_areas, NULL, "none"},
    {"grid-auto-flow", (u16)offsetof(Style, grid_flow_column), 2, p_grid_flow, NULL, "row"},
    {"grid-row-start", F(grid_line[0]), p_grid_line, NULL, "auto"},
    {"grid-column-start", F(grid_line[1]), p_grid_line, NULL, "auto"},
    {"grid-row-end", F(grid_line[2]), p_grid_line, NULL, "auto"},
    {"grid-column-end", F(grid_line[3]), p_grid_line, NULL, "auto"},
    {"container-type", F(container_type), p_kw, k_container, "normal"},
    {"container-name", F(container_name), p_names, NULL, "none"},
    {"stop-color", F(stop_color), p_color, NULL, "black"},
    {"stop-opacity", F(stop_opacity), p_alpha, NULL, "1"},
    {"flood-color", F(flood_color), p_color, NULL, "black"},
    {"flood-opacity", F(flood_opacity), p_alpha, NULL, "1"},
    {"lighting-color", F(lighting_color), p_color, NULL, "white"},
    {"baseline-shift", F(baseline_shift), p_shift, NULL, "baseline"},
    {"vector-effect", F(fixed_stroke), p_flag, "non-scaling-stroke", "none"},
    {"transform-box", F(transform_fill_box), p_flag, "fill-box", "view-box"},
    {"mask-type", F(mask_alpha), p_flag, "alpha", "luminance"},
    {"clip-path", F(clip_path), css_shape, NULL, "none"},
    {"shape-outside", F(shape_outside), css_shape, ARG(1), "none"},
    {"shape-margin", F(shape_margin), p_len, PAD, "0"},
    {"shape-image-threshold", F(shape_threshold), p_alpha, NULL, "0"},
    {"filter", F(filter), css_filter, NULL, "none"},
    {"mask-image", F(mask_image), p_bg_image, NULL, "none"},
    {"mask-position", F(mask_pos), p_bg_pos, NULL, "0% 0%"},
    {"mask-size", F(mask_size), p_bg_size, NULL, "auto"},
    {"mask-repeat", F(mask_repeat), p_bg_repeat, NULL, "repeat"},
    {"mask-origin", F(mask_origin), p_bg_area, NULL, "border-box"},
    {"mask-clip", F(mask_clip), p_bg_area, NULL, "border-box"},
    {"mask-mode", F(mask_mode), p_kw, k_mask_mode, "match-source"},
    {"mask-composite", F(mask_composite), p_kw, k_composite, "add"},
    {"border-image-source", F(border_image), p_bg_image, NULL, "none"},
    {"border-image-slice", F(bi_slice), css_border_sides, ARG(0), "100%"},
    {"border-image-width", F(bi_width), css_border_sides, ARG(1), "1"},
    {"border-image-outset", F(bi_outset), css_border_sides, ARG(2), "0"},
    {"border-image-repeat", F(bi_repeat), p_bi_repeat, NULL, "stretch"},
};
const int css_prop_count = K_COUNT(css_props);

int css_prop_inherited(int id) { return css_props[id].offset < offsetof(Style, inherited_end); }

/* ---- lookup ------------------------------------------------------------------------------ */

static const struct { const char *from, *to; } aliases[] = {
    {"word-wrap", "overflow-wrap"}, {"page-break-before", "break-before"}, {"page-break-after", "break-after"},
    {"page-break-inside", "break-inside"}, {"column-break-before", "break-before"}, {"column-break-after", "break-after"},
    {"column-break-inside", "break-inside"}, {"grid-column-gap", "column-gap"}, {"grid-row-gap", "row-gap"},
    {"font-variant-alternates", "font-variant-ligatures"}, {"margin-inline-start", "margin-left"}, {"margin-inline-end", "margin-right"},
    {"margin-start", "margin-left"}, {"margin-end", "margin-right"}, {"padding-start", "padding-left"},
    {"margin-block-start", "margin-top"}, {"margin-block-end", "margin-bottom"}, {"padding-inline-start", "padding-left"},
    {"padding-inline-end", "padding-right"}, {"padding-block-start", "padding-top"}, {"padding-block-end", "padding-bottom"},
    {"inline-size", "width"}, {"block-size", "height"}, {"max-inline-size", "max-width"}, {"min-inline-size", "min-width"},
    {"max-block-size", "max-height"}, {"min-block-size", "min-height"}, {"border-inline-start-width", "border-left-width"},
    {"border-inline-end-width", "border-right-width"}, {"border-inline-start-style", "border-left-style"},
    {"border-inline-end-style", "border-right-style"}, {"border-inline-start-color", "border-left-color"},
    {"border-inline-end-color", "border-right-color"}, {"border-start-start-radius", "border-top-left-radius"},
    {"border-start-end-radius", "border-top-right-radius"}, {"border-end-start-radius", "border-bottom-left-radius"},
    {"border-end-end-radius", "border-bottom-right-radius"}, {"inset-inline-start", "left"}, {"inset-inline-end", "right"},
    {"inset-block-start", "top"}, {"inset-block-end", "bottom"}, {"text-combine", "text-combine-upright"},
    {"text-combine-horizontal", "text-combine-upright"}, {"alignment-baseline", "dominant-baseline"}};

#define SLOTS 1024
static u16 slots[SLOTS]; /* id + 1 */
static INIT_ONCE once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK build_index(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o, (void)p, (void)c;
    for (int i = 0; i < css_prop_count; i++) {
        u32 h = web_name_hash(css_props[i].name, strlen(css_props[i].name)) % SLOTS;
        while (slots[h]) h = (h + 1) % SLOTS;
        slots[h] = (u16)(i + 1);
    }
    return TRUE;
}

static int is_logical(const char *name) {
    return strstr(name, "inline-") || strstr(name, "block-") || strstr(name, "-start") || strstr(name, "-end") || !strcmp(name + strlen(name) - 5, "-size");
}

static int find_exact(const char *name) {
    InitOnceExecuteOnce(&once, build_index, NULL, NULL);
    for (u32 h = web_name_hash(name, strlen(name)) % SLOTS; slots[h]; h = (h + 1) % SLOTS)
        if (!k_stricmp(css_props[slots[h] - 1].name, name)) return slots[h] - 1;
    for (int i = 0; i < K_COUNT(aliases); i++)
        if (!k_stricmp(aliases[i].from, name)) {
            int id = find_exact(aliases[i].to);
            return id < CSS_LOGICAL && is_logical(aliases[i].from) ? id | CSS_LOGICAL : id;
        }
    return css_shorthand_find(name);
}

static u16 turned[10][K_COUNT(css_props)]; /* logical sides as physical ones, by direction and writing mode */
static INIT_ONCE turn_once = INIT_ONCE_STATIC_INIT;

/* Each side in the order top right bottom left of horizontal left-to-right text. */
static BOOL CALLBACK build_turned(PINIT_ONCE o, PVOID p, PVOID *c) {
    static const char *const side[] = {"top", "right", "bottom", "left"};
    static const u8 to[10][4] = {{0, 1, 2, 3}, {0, 3, 2, 1}, {1, 2, 3, 0}, {1, 0, 3, 2}, {3, 2, 1, 0}, {3, 0, 1, 2},
                                 {1, 2, 3, 0}, {1, 0, 3, 2}, {3, 0, 1, 2}, {3, 2, 1, 0}};
    (void)o, (void)p, (void)c;
    for (int m = 0; m < K_COUNT(turned); m++) {
        for (int i = 0; i < css_prop_count; i++) {
            const char *name = css_props[i].name;
            char out[48];
            int a = -1, b = -1, id = i;
            const char *at = NULL;
            for (int k = 0; k < 4; k++) {
                const char *s = strstr(name, side[k]);
                if (s && (k & 1)) b = to[m][k];
                else if (s) a = to[m][k];
                if (s && (!at || s < at)) at = s;
            }
            if (at) {
                const char *tail = at + strcspn(at, "-"), *two = tail;
                if (a >= 0 && b >= 0) {
                    two = tail + 1 + strcspn(tail + 1, "-");
                    if (a & 1) { int t = a; a = b, b = t; }
                    snprintf(out, sizeof(out), "%.*s%s-%s%s", (int)(at - name), name, side[a], side[b], two);
                } else {
                    snprintf(out, sizeof(out), "%.*s%s%s", (int)(at - name), name, side[a >= 0 ? a : b], tail);
                }
                id = find_exact(out);
            } else if (m >= 2 && strstr(name, "width") && strlen(name) <= 9) {
                snprintf(out, sizeof(out), "%.*sheight", (int)(strstr(name, "width") - name), name);
                id = find_exact(out);
            } else if (m >= 2 && strstr(name, "height") && strlen(name) <= 10 && strcmp(name, "line-height")) {
                snprintf(out, sizeof(out), "%.*swidth", (int)(strstr(name, "height") - name), name);
                id = find_exact(out);
            }
            turned[m][i] = (u16)(id < 0 ? i : id);
        }
    }
    return TRUE;
}

int css_prop_turn(int id, int rtl, int mode) {
    InitOnceExecuteOnce(&turn_once, build_turned, NULL, NULL);
    return turned[mode * 2 + (rtl != 0)][id];
}

int css_prop_find(const char *name) {
    static const char *const prefixes[] = {"-webkit-", "-moz-", "-ms-", "-epub-", "-o-", "-khtml-", "-apple-"};
    int id = find_exact(name);
    for (int i = 0; id < 0 && name[0] == '-' && i < K_COUNT(prefixes); i++) {
        size_t n = strlen(prefixes[i]);
        if (!k_strnicmp(name, prefixes[i], n)) id = find_exact(name + n);
    }
    return id;
}

/* ---- initial values and validation --------------------------------------------------------- */

static Style initial;
static const WebView neutral = {800, 1000, 1, 0, 0xFF000000, 0xFFFFFFFF, 0xFF0000EE, 0, 0, 0, 0, 0, NULL, NULL, 0, 0, 0, 0};
static INIT_ONCE initial_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK build_initial(PINIT_ONCE o, PVOID p, PVOID *c) {
    static KArena arena; /* lives as long as the process */
    CssCtx cx = {&arena, &initial, &initial, &neutral, 16, 0, 0, 0, NULL, 0};
    (void)o, (void)p, (void)c;
    initial.font_size = 16;
    initial.font_weight = 400;
    for (int i = 0; i < css_prop_count; i++) {
        int n;
        CssTok *t = css_tokenize(&arena, css_props[i].initial, strlen(css_props[i].initial), NULL, &n);
        css_props[i].parse(&cx, t, n, css_props[i].arg, (char *)&initial + css_props[i].offset);
    }
    return TRUE;
}

const Style *css_initial_style(void) {
    InitOnceExecuteOnce(&initial_once, build_initial, NULL, NULL);
    return &initial;
}

int css_valid(int prop, const CssTok *t, int n) {
    KArena a = {0};
    prop &= ~CSS_LOGICAL;
    Style s = *css_initial_style();
    union { CssLen l[4]; CssImage im; CssPair p[4]; void *ptr; char bytes[256]; } tmp;
    CssCtx cx = {&a, css_initial_style(), &s, &neutral, 16, 0, prop == 0, 0, NULL, 0};
    memset(&tmp, 0, sizeof(tmp));
    int ok = n > 0 && css_props[prop].parse(&cx, t, n, css_props[prop].arg, &tmp) == n;
    k_arena_free(&a);
    return ok;
}
