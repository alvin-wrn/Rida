/* Styles, theme, colours, and the CSS classes that the text ends up using. */
#include "docx.h"

/* ---- styles ------------------------------------------------------------------ */

void styles_read(RidaDoc *d) {
    const Node *root = kid(d->styles_part.root, "styles");
    for (int i = 0; i < 256; i++) d->style_hash[i] = -1;
    d->default_p = d->default_t = d->default_c = -1;
    d->def_rpr = at(root, "docDefaults/rPrDefault/rPr");
    d->def_ppr = at(root, "docDefaults/pPrDefault/pPr");
    for (const Node *n = root ? root->first : NULL; n; n = n->next) {
        if (!is(n, "style") || !attr(n, "styleId")) continue;
        StyleDef s = {attr(n, "styleId"), kid_val(n, "name"), attr(n, "type"), n, -1, -1};
        if (!s.type) s.type = "paragraph";
        if (!s.name) s.name = "";
        int h = (int)(k_hash(s.id, strlen(s.id), 0) & 255);
        s.next_hash = d->style_hash[h];
        d->style_hash[h] = d->nstyles;
        if (attr(n, "default") && is_on(attr(n, "default"))) {
            if (!strcmp(s.type, "paragraph")) d->default_p = d->nstyles;
            if (!strcmp(s.type, "table")) d->default_t = d->nstyles;
            if (!strcmp(s.type, "character")) d->default_c = d->nstyles;
        }
        K_PUSH(d->styles, d->nstyles, d->cstyles, s);
    }
    for (int i = 0; i < d->nstyles; i++) d->styles[i].base = style_find(d, kid_val(d->styles[i].node, "basedOn"));
}

int style_find(const RidaDoc *d, const char *id) {
    if (!id || !d->nstyles) return -1;
    for (int i = d->style_hash[k_hash(id, strlen(id), 0) & 255]; i >= 0; i = d->styles[i].next_hash)
        if (!strcmp(d->styles[i].id, id)) return i;
    return -1;
}

void layer_add(Layers *l, const Node *n, int lv) {
    if (!n || l->n == K_COUNT(l->v)) return;
    l->v[l->n] = n;
    l->lv[l->n++] = (u8)lv;
}

void layer_style(const RidaDoc *d, Layers *l, int style, const char *part, int lv) {
    int chain[24], n = 0; /* a loop of styles just stops here */
    for (; style >= 0 && n < K_COUNT(chain); style = d->styles[style].base) chain[n++] = style;
    while (n--) layer_add(l, kid(d->styles[chain[n]].node, part), lv);
}

const Node *prop(const Layers *l, const char *name) {
    for (int i = l->n; i-- > 0;) {
        const Node *k = kid(l->v[i], name);
        if (k) return k;
    }
    return NULL;
}

const char *prop_attr(const Layers *l, const char *name, const char *a, int *layer) {
    for (int i = l->n; i-- > 0;) {
        const char *v = attr(kid(l->v[i], name), a);
        if (v) {
            if (layer) *layer = i;
            return v;
        }
    }
    if (layer) *layer = -1;
    return NULL;
}

int prop_on(const Layers *l, const char *name) {
    const Node *n = prop(l, name);
    return n && is_on(attr(n, "val"));
}

int prop_toggle(const Layers *l, const char *name) {
    int seen = -1, v = 0;
    for (int i = l->n; i-- > 0;) {
        const Node *k = kid(l->v[i], name);
        if (!k || l->lv[i] == seen) continue; /* within one kind of style the nearest decides */
        int on = is_on(attr(k, "val"));
        if (l->lv[i] == LV_DIRECT) return on;
        if (l->lv[i] == LV_DEFAULTS) v |= on;
        else v ^= on;
        seen = l->lv[i];
    }
    return v;
}

/* ---- theme and colours ---------------------------------------------------------- */

const char *theme_font(const RidaDoc *d, const char *slot) {
    const Node *f = at(d->theme.root, "theme/themeElements/fontScheme");
    f = kid(f, !strncmp(slot, "major", 5) ? "majorFont" : "minorFont");
    const char *v = attr(kid(f, strstr(slot, "EastAsia") ? "ea" : strstr(slot, "Bidi") ? "cs" : "latin"), "typeface");
    return v && *v ? v : NULL;
}

int hex_color(const char *s, u32 *rgb) {
    u32 v = 0;
    int n = 0;
    if (!s) return 0;
    if (*s == '#') s++;
    for (; n < 6; n++, s++) {
        int c = *s | 32, h = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (h < 0) return 0;
        v = v << 4 | (u32)h;
    }
    *rgb = v;
    return 1;
}

int theme_color(const RidaDoc *d, const char *slot, u32 *rgb) {
    static const char *const alias[][2] = {
        {"dark1", "dk1"}, {"text1", "dk1"}, {"tx1", "dk1"}, {"light1", "lt1"}, {"background1", "lt1"}, {"bg1", "lt1"},
        {"dark2", "dk2"}, {"text2", "dk2"}, {"tx2", "dk2"}, {"light2", "lt2"}, {"background2", "lt2"}, {"bg2", "lt2"},
        {"hyperlink", "hlink"}, {"followedHyperlink", "folHlink"}};
    if (!slot) return 0;
    for (int i = 0; i < K_COUNT(alias); i++)
        if (!strcmp(slot, alias[i][0])) slot = alias[i][1];
    const Node *c = kid(at(d->theme.root, "theme/themeElements/clrScheme"), slot);
    if (!c) return 0;
    const char *v = attr(kid(c, "srgbClr"), "val");
    return hex_color(v ? v : attr(kid(c, "sysClr"), "lastClr"), rgb);
}

/* `at` is "val" or "fill". The value written next to a theme colour is what the
 * theme gave when the file was saved. 0 = automatic. */
int word_color(const RidaDoc *d, const Node *n, const char *a, u32 *rgb) {
    if (!n) return 0;
    int fill = !strcmp(a, "fill");
    if (hex_color(attr(n, a), rgb)) return 1;
    return theme_color(d, attr(n, fill ? "themeFill" : "themeColor"), rgb);
}

int shading(const RidaDoc *d, const Node *shd, u32 *rgb) {
    const char *v = attr(shd, "val");
    u32 ink = 0, fill = 0xFFFFFF;
    if (!shd || (v && !strcmp(v, "nil"))) return 0;
    int has_fill = word_color(d, shd, "fill", &fill);
    float k = !v || !strcmp(v, "clear") ? 0 : !strcmp(v, "solid") ? 1 : !strncmp(v, "pct", 3) ? num(v + 3, 0) / 100 : 0.4f;
    if (k <= 0) {
        *rgb = fill;
        return has_fill;
    }
    hex_color(attr(shd, "color"), &ink);
    *rgb = 0;
    for (int s = 0; s <= 16; s += 8) {
        float a = (float)(ink >> s & 255), b = (float)(fill >> s & 255);
        *rgb |= (u32)(b + (a - b) * K_CLAMP(k, 0, 1) + 0.5f) << s;
    }
    return 1;
}

const char *border_css(const RidaDoc *d, const Node *b, char *buf, size_t n) {
    static const char *const kinds[][2] = {
        {"double", "double"}, {"triple", "double"}, {"dotted", "dotted"}, {"dashed", "dashed"}, {"dashSmallGap", "dashed"},
        {"dotDash", "dashed"}, {"dotDotDash", "dashed"}, {"dashDotStroked", "dashed"}, {"inset", "inset"}, {"outset", "outset"},
        {"threeDEngrave", "groove"}, {"threeDEmboss", "ridge"}, {"thinThick", "double"}, {"thickThin", "double"}};
    const char *v = attr(b, "val"), *style = "solid";
    if (!b || !v || !strcmp(v, "nil") || !strcmp(v, "none")) return NULL;
    float w = K_CLAMP(num(attr(b, "sz"), 4) / 8, 0.25f, 12);
    for (int i = 0; i < K_COUNT(kinds); i++)
        if (!strncmp(v, kinds[i][0], strlen(kinds[i][0]))) style = kinds[i][1];
    if (!strcmp(style, "double")) w *= 3; /* the size is that of each line */
    u32 c = 0;
    word_color(d, b, "color", &c);
    if (hex_color(attr(b, "color"), &c)) {}
    snprintf(buf, n, "%.2fpt %s #%06X", w, style, c);
    return buf;
}

/* ---- classes ------------------------------------------------------------------------ */

/* Text with the same looks shares one class: the engine then styles it once. */
int css_class(RidaDoc *d, const char *css) {
    if (d->nclasses * 2 >= d->cclasses) {
        int old = d->cclasses;
        struct ClassSlot *v = d->classes;
        d->cclasses = old ? old * 2 : 256;
        d->classes = k_alloc((size_t)d->cclasses * sizeof(*v));
        for (int i = 0; i < old; i++) {
            if (!v[i].css) continue;
            u64 h = k_hash(v[i].css, strlen(v[i].css), 0);
            while (d->classes[h & (u64)(d->cclasses - 1)].css) h++;
            d->classes[h & (u64)(d->cclasses - 1)] = v[i];
        }
        k_free(v);
    }
    u64 h = k_hash(css, strlen(css), 0);
    for (;; h++) {
        struct ClassSlot *s = &d->classes[h & (u64)(d->cclasses - 1)];
        if (!s->css) {
            s->css = k_arena_strdup(&d->work, css);
            s->id = ++d->nclasses;
            k_buf_fmt(&d->css, ".c%d{", s->id);
            k_buf_str(&d->css, css);
            k_buf_str(&d->css, "}\n");
            return s->id;
        }
        if (!strcmp(s->css, css)) return s->id;
    }
}
