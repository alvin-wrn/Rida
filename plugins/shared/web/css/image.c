/* <image> values: addresses and gradients. */
#include "web/css/css.h"

int css_is_image(const CssTok *t) {
    static const char *const fn[] = {"linear-gradient", "radial-gradient", "conic-gradient", "repeating-linear-gradient",
                                     "repeating-radial-gradient", "repeating-conic-gradient", "-webkit-linear-gradient",
                                     "-moz-linear-gradient", "-o-linear-gradient", "-webkit-radial-gradient", "image-set",
                                     "-webkit-image-set", "image", NULL};
    if (t->type == T_URL) return 1;
    if (t->type != T_FUNC) return 0;
    for (int i = 0; fn[i]; i++)
        if (!k_stricmp(fn[i], t->s)) return 1;
    return 0;
}

static int stops(CssCtx *cx, const CssTok *t, int n, int i, int conic, CssImage *im) {
    CssStop *v = NULL;
    int nv = 0, cap = 0, ok = 1;
    while (i < n && ok) {
        int e = css_comma(t, n, i);
        CssStop s;
        memset(&s, 0, sizeof(s));
        s.at.kind = L_AUTO;
        int k = css_color(cx, t + i, e - i, &s.color);
        if (!k) {
            /* a lone length is a colour hint: treated as an even spread */
            if (css_length(cx, t + i, e - i, LEN_PCT, &s.at) == e - i && nv) {
                i = e + 1;
                continue;
            }
            ok = 0;
            break;
        }
        i += k;
        int positions = 0;
        while (i < e && positions < 2) {
            float deg;
            int used;
            if (conic && css_angle(&t[i], &deg)) {
                CssLen a = {0, deg / 360, NULL, L_LEN};
                s.at = a;
                used = 1;
            } else {
                used = css_length(cx, t + i, e - i, LEN_PCT, &s.at);
            }
            if (!used) {
                ok = 0;
                break;
            }
            i += used;
            K_PUSH(v, nv, cap, s);
            positions++;
        }
        if (!positions) K_PUSH(v, nv, cap, s);
        if (i < e) ok = 0;
        i = e + 1;
    }
    if (ok && nv) {
        CssStop *c = k_arena_alloc(cx->arena, (size_t)nv * sizeof(*c));
        memcpy(c, v, (size_t)nv * sizeof(*c));
        im->stops = c;
        im->nstops = nv;
    }
    k_free(v);
    return ok && im->nstops > 0;
}

static u8 side(const CssTok *t) {
    return css_is(t, "top") ? 1 : css_is(t, "right") ? 2 : css_is(t, "bottom") ? 4 : css_is(t, "left") ? 8 : 0;
}

static int linear(CssCtx *cx, const CssTok *t, int n, int prefixed, CssImage *im) {
    int i = 0;
    im->kind = IMG_LINEAR;
    im->angle = 180;
    if (css_is(&t[0], "to") || side(&t[0])) {
        int to = css_is(&t[0], "to");
        i = to;
        while (i < n && side(&t[i])) im->corner |= side(&t[i++]);
        if (!to) im->corner = (u8)((im->corner & 1) << 2 | (im->corner & 4) >> 2 | (im->corner & 2) << 2 | (im->corner & 8) >> 2);
        if (i >= n || t[i++].type != T_COMMA) return 0;
    } else if (css_angle(&t[0], &im->angle)) {
        if (prefixed) im->angle = 90 - im->angle;
        i = 1;
        if (i >= n || t[i++].type != T_COMMA) return 0;
    }
    return stops(cx, t, n, i, 0, im);
}

static int radial(CssCtx *cx, const CssTok *t, int n, int conic, CssImage *im) {
    static const char *const extents[] = {"farthest-corner", "closest-side", "farthest-side", "closest-corner", NULL};
    CssLen half = {0, 0.5f, NULL, L_LEN};
    CssColor probe;
    im->kind = conic ? IMG_CONIC : IMG_RADIAL;
    im->pos[0] = im->pos[1] = half;
    int e = css_comma(t, n, 0), i = 0;
    if (css_color(cx, t, e, &probe)) return stops(cx, t, n, 0, conic, im);
    while (i < e) {
        int k = css_keyword(&t[i], extents);
        if (k >= 0) {
            im->extent = (u8)k;
            i++;
        } else if (css_is(&t[i], "circle") || css_is(&t[i], "ellipse")) {
            im->circle = css_is(&t[i++], "circle");
        } else if (css_is(&t[i], "from") && i + 1 < e && css_angle(&t[i + 1], &im->angle)) {
            i += 2;
        } else if (css_is(&t[i], "at")) {
            k = css_position(cx, t + i + 1, e - i - 1, im->pos);
            if (!k) return 0;
            i += 1 + k;
        } else {
            k = css_length(cx, t + i, e - i, LEN_PCT | LEN_POSITIVE, &im->size[0]);
            if (!k) return 0;
            i += k;
            im->size[1] = im->size[0];
            im->extent = EXTENT_SIZE;
            k = i < e ? css_length(cx, t + i, e - i, LEN_PCT | LEN_POSITIVE, &im->size[1]) : 0;
            if (!k) im->circle = 1;
            i += k;
        }
    }
    return stops(cx, t, n, e + 1, conic, im);
}

int css_image(CssCtx *cx, const CssTok *t, int n, CssImage *out) {
    memset(out, 0, sizeof(*out));
    if (n < 1) return 0;
    if (css_is(t, "none")) return 1;
    if (t->type == T_URL) {
        out->kind = IMG_URL;
        out->url = t->s;
        return 1;
    }
    if (!css_is_image(t)) return 0;
    int end = css_skip(t, n, 0), ok;
    const CssTok *in = t + 1;
    int m = end - 2;
    if (m < 1) return 0;
    if (strstr(t->s, "image")) { /* image-set() and image(): the first candidate */
        for (int i = 0; i < m; i++) {
            if (in[i].type != T_URL && in[i].type != T_STRING) continue;
            out->kind = IMG_URL;
            out->url = in[i].s;
            return end;
        }
        return 0;
    }
    out->repeating = !k_strnicmp(t->s, "repeating", 9);
    if (strstr(t->s, "linear")) ok = linear(cx, in, m, t->s[0] == '-', out);
    else ok = radial(cx, in, m, strstr(t->s, "conic") != NULL, out);
    return ok ? end : 0;
}
