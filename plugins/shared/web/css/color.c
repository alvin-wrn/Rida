/* CSS Color 4: names, hex, every colour function, and the dark adaptation. */
#include "web/css/css.h"

#include <math.h>

/* Name and value, sorted by name for the binary search. */
static const struct { const char *name; u32 rgb; } names[] = {
    {"aliceblue", 0xF0F8FF}, {"antiquewhite", 0xFAEBD7}, {"aqua", 0x00FFFF}, {"aquamarine", 0x7FFFD4}, {"azure", 0xF0FFFF},
    {"beige", 0xF5F5DC}, {"bisque", 0xFFE4C4}, {"black", 0x000000}, {"blanchedalmond", 0xFFEBCD}, {"blue", 0x0000FF},
    {"blueviolet", 0x8A2BE2}, {"brown", 0xA52A2A}, {"burlywood", 0xDEB887}, {"cadetblue", 0x5F9EA0}, {"chartreuse", 0x7FFF00},
    {"chocolate", 0xD2691E}, {"coral", 0xFF7F50}, {"cornflowerblue", 0x6495ED}, {"cornsilk", 0xFFF8DC}, {"crimson", 0xDC143C},
    {"cyan", 0x00FFFF}, {"darkblue", 0x00008B}, {"darkcyan", 0x008B8B}, {"darkgoldenrod", 0xB8860B}, {"darkgray", 0xA9A9A9},
    {"darkgreen", 0x006400}, {"darkgrey", 0xA9A9A9}, {"darkkhaki", 0xBDB76B}, {"darkmagenta", 0x8B008B},
    {"darkolivegreen", 0x556B2F}, {"darkorange", 0xFF8C00}, {"darkorchid", 0x9932CC}, {"darkred", 0x8B0000},
    {"darksalmon", 0xE9967A}, {"darkseagreen", 0x8FBC8F}, {"darkslateblue", 0x483D8B}, {"darkslategray", 0x2F4F4F},
    {"darkslategrey", 0x2F4F4F}, {"darkturquoise", 0x00CED1}, {"darkviolet", 0x9400D3}, {"deeppink", 0xFF1493},
    {"deepskyblue", 0x00BFFF}, {"dimgray", 0x696969}, {"dimgrey", 0x696969}, {"dodgerblue", 0x1E90FF}, {"firebrick", 0xB22222},
    {"floralwhite", 0xFFFAF0}, {"forestgreen", 0x228B22}, {"fuchsia", 0xFF00FF}, {"gainsboro", 0xDCDCDC},
    {"ghostwhite", 0xF8F8FF}, {"gold", 0xFFD700}, {"goldenrod", 0xDAA520}, {"gray", 0x808080}, {"green", 0x008000},
    {"greenyellow", 0xADFF2F}, {"grey", 0x808080}, {"honeydew", 0xF0FFF0}, {"hotpink", 0xFF69B4}, {"indianred", 0xCD5C5C},
    {"indigo", 0x4B0082}, {"ivory", 0xFFFFF0}, {"khaki", 0xF0E68C}, {"lavender", 0xE6E6FA}, {"lavenderblush", 0xFFF0F5},
    {"lawngreen", 0x7CFC00}, {"lemonchiffon", 0xFFFACD}, {"lightblue", 0xADD8E6}, {"lightcoral", 0xF08080},
    {"lightcyan", 0xE0FFFF}, {"lightgoldenrodyellow", 0xFAFAD2}, {"lightgray", 0xD3D3D3}, {"lightgreen", 0x90EE90},
    {"lightgrey", 0xD3D3D3}, {"lightpink", 0xFFB6C1}, {"lightsalmon", 0xFFA07A}, {"lightseagreen", 0x20B2AA},
    {"lightskyblue", 0x87CEFA}, {"lightslategray", 0x778899}, {"lightslategrey", 0x778899}, {"lightsteelblue", 0xB0C4DE},
    {"lightyellow", 0xFFFFE0}, {"lime", 0x00FF00}, {"limegreen", 0x32CD32}, {"linen", 0xFAF0E6}, {"magenta", 0xFF00FF},
    {"maroon", 0x800000}, {"mediumaquamarine", 0x66CDAA}, {"mediumblue", 0x0000CD}, {"mediumorchid", 0xBA55D3},
    {"mediumpurple", 0x9370DB}, {"mediumseagreen", 0x3CB371}, {"mediumslateblue", 0x7B68EE}, {"mediumspringgreen", 0x00FA9A},
    {"mediumturquoise", 0x48D1CC}, {"mediumvioletred", 0xC71585}, {"midnightblue", 0x191970}, {"mintcream", 0xF5FFFA},
    {"mistyrose", 0xFFE4E1}, {"moccasin", 0xFFE4B5}, {"navajowhite", 0xFFDEAD}, {"navy", 0x000080}, {"oldlace", 0xFDF5E6},
    {"olive", 0x808000}, {"olivedrab", 0x6B8E23}, {"orange", 0xFFA500}, {"orangered", 0xFF4500}, {"orchid", 0xDA70D6},
    {"palegoldenrod", 0xEEE8AA}, {"palegreen", 0x98FB98}, {"paleturquoise", 0xAFEEEE}, {"palevioletred", 0xDB7093},
    {"papayawhip", 0xFFEFD5}, {"peachpuff", 0xFFDAB9}, {"peru", 0xCD853F}, {"pink", 0xFFC0CB}, {"plum", 0xDDA0DD},
    {"powderblue", 0xB0E0E6}, {"purple", 0x800080}, {"rebeccapurple", 0x663399}, {"red", 0xFF0000}, {"rosybrown", 0xBC8F8F},
    {"royalblue", 0x4169E1}, {"saddlebrown", 0x8B4513}, {"salmon", 0xFA8072}, {"sandybrown", 0xF4A460}, {"seagreen", 0x2E8B57},
    {"seashell", 0xFFF5EE}, {"sienna", 0xA0522D}, {"silver", 0xC0C0C0}, {"skyblue", 0x87CEEB}, {"slateblue", 0x6A5ACD},
    {"slategray", 0x708090}, {"slategrey", 0x708090}, {"snow", 0xFFFAFA}, {"springgreen", 0x00FF7F}, {"steelblue", 0x4682B4},
    {"tan", 0xD2B48C}, {"teal", 0x008080}, {"thistle", 0xD8BFD8}, {"tomato", 0xFF6347}, {"turquoise", 0x40E0D0},
    {"violet", 0xEE82EE}, {"wheat", 0xF5DEB3}, {"white", 0xFFFFFF}, {"whitesmoke", 0xF5F5F5}, {"yellow", 0xFFFF00},
    {"yellowgreen", 0x9ACD32}};

u32 css_named_color(const char *s, int *ok) {
    int lo = 0, hi = K_COUNT(names) - 1;
    *ok = 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, d = k_stricmp(s, names[mid].name);
        if (!d) return 0xFF000000u | names[mid].rgb;
        if (d < 0) hi = mid - 1;
        else lo = mid + 1;
    }
    *ok = 0;
    return 0;
}

static float clamp01(float v) { return v >= 0 ? K_MIN(v, 1.0f) : 0; /* also NaN */ }

static u32 pack(const float c[3], float a) {
    u32 v = (u32)(clamp01(a) * 255 + 0.5f) << 24;
    for (int i = 0; i < 3; i++) v |= (u32)(clamp01(c[i]) * 255 + 0.5f) << (16 - 8 * i);
    return v;
}

static float to_gamma(float v) {
    return v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f;
}
static float to_linear(float v) { return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }

static void hsl(float h, float s, float l, float out[3]) {
    float c = (1 - fabsf(2 * l - 1)) * s, x, m = l - c / 2;
    h = fmodf(h, 360);
    if (h < 0) h += 360;
    h /= 60;
    x = c * (1 - fabsf(fmodf(h, 2) - 1));
    int k = (int)h;
    static const u8 order[6][3] = {{0, 1, 2}, {1, 0, 2}, {2, 0, 1}, {2, 1, 0}, {1, 2, 0}, {0, 2, 1}}; /* index into c, x, 0 */
    float v[3] = {c, x, 0};
    for (int i = 0; i < 3; i++) out[i] = v[order[K_CLAMP(k, 0, 5)][i]] + m;
}

static void oklab_to_rgb(float l, float a, float b, float out[3]) {
    float x = l + 0.3963377774f * a + 0.2158037573f * b, y = l - 0.1055613458f * a - 0.0638541728f * b,
          z = l - 0.0894841775f * a - 1.2914855480f * b;
    x = x * x * x, y = y * y * y, z = z * z * z;
    out[0] = to_gamma(4.0767416621f * x - 3.3077115913f * y + 0.2309699292f * z);
    out[1] = to_gamma(-1.2684380046f * x + 2.6097574011f * y - 0.3413193965f * z);
    out[2] = to_gamma(-0.0041960863f * x - 0.7034186147f * y + 1.7076147010f * z);
}

static void rgb_to_oklab(u32 c, float out[3]) {
    float r = to_linear((float)(c >> 16 & 255) / 255), g = to_linear((float)(c >> 8 & 255) / 255), b = to_linear((float)(c & 255) / 255);
    float l = cbrtf(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    float m = cbrtf(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    float s = cbrtf(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    out[0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
    out[1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    out[2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

static float lab_inv(float t) { return t > 6.0f / 29 ? t * t * t : 3 * (6.0f / 29) * (6.0f / 29) * (t - 4.0f / 29); }

/* CIE Lab, D50, through a Bradford-adapted matrix to linear sRGB. */
static void lab_to_rgb(float l, float a, float b, float out[3]) {
    float fy = (l + 16) / 116, x = 0.9642f * lab_inv(fy + a / 500), y = lab_inv(fy), z = 0.8251f * lab_inv(fy - b / 200);
    out[0] = to_gamma(3.1341359f * x - 1.6173864f * y - 0.4906619f * z);
    out[1] = to_gamma(-0.9787955f * x + 1.9162544f * y + 0.0334427f * z);
    out[2] = to_gamma(0.0719554f * x - 0.2289769f * y + 1.4053861f * z);
}

u32 css_dark_adapt(u32 argb, const WebView *v) {
    /* Mirror the lightness so that white lands on the page colour and black on
     * the text colour. Order is preserved, so contrast within the book is too. */
    float c[3], bg[3], fg[3], out[3];
    rgb_to_oklab(argb, c);
    rgb_to_oklab(v->bg, bg);
    rgb_to_oklab(v->fg, fg);
    float t = clamp01(c[0]);
    /* the neutral axis goes from fg to bg; the colour's own chroma rides on it */
    float l = fg[0] + (bg[0] - fg[0]) * t;
    float chroma = hypotf(c[1], c[2]), keep = chroma > 0.02f ? 1.0f : 0.0f;
    float a = keep ? c[1] : fg[1] + (bg[1] - fg[1]) * t, b = keep ? c[2] : fg[2] + (bg[2] - fg[2]) * t;
    if (keep) l = l + (0.66f - l) * K_MIN(chroma * 1.6f, 0.4f); /* saturated colours look wrong at the extremes */
    oklab_to_rgb(l, a, b, out);
    return (pack(out, 1) & 0xFFFFFF) | (argb & 0xFF000000u);
}

/* Reads "a b c / d", "a, b, c, d" and mixtures; percentages become 0..1 with
 * a flag, angles degrees, `none` 0. */
static int components(CssCtx *cx, const CssTok *t, int n, float v[4], int pct[4]) {
    int k = 0;
    v[3] = 1;
    pct[3] = 0;
    for (int i = 1; i < n - 1;) {
        if (t[i].type == T_COMMA || (t[i].type == T_DELIM && t[i].ch == '/')) {
            i++;
            continue;
        }
        if (k == 4) return 0;
        pct[k] = 0;
        int used = css_number(cx, t + i, n - 1 - i, &v[k]);
        if (!used && t[i].type == T_PERCENT) {
            v[k] = t[i].num / 100;
            pct[k] = used = 1;
        } else if (!used && (css_angle(&t[i], &v[k]) || css_is(&t[i], "none"))) {
            if (t[i].type == T_IDENT) v[k] = 0;
            used = 1;
        }
        if (!used) return 0;
        i += used;
        k++;
    }
    return k >= 3;
}

static int hex_color(const char *s, u32 *out) {
    size_t n = strlen(s);
    u32 v = 0;
    if (n != 3 && n != 4 && n != 6 && n != 8) return 0;
    for (const char *q = s; *q; q++) {
        int c = *q | 32, d = *q >= '0' && *q <= '9' ? *q - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (d < 0) return 0;
        v = v << 4 | (u32)d;
        if (n <= 4) v = v << 4 | (u32)d;
    }
    if (n == 3 || n == 6) *out = 0xFF000000u | v;
    else *out = v >> 8 | v << 24;
    return 1;
}

static int function(CssCtx *cx, const CssTok *t, int n, u32 *out) {
    float v[4], c[3];
    int pct[4], end = css_skip(t, n, 0);
    static const char *const fn[] = {"rgb", "rgba", "hsl", "hsla", "hwb", "lab", "lch", "oklab", "oklch", NULL};
    int f = -1;
    for (int i = 0; fn[i]; i++)
        if (!k_stricmp(fn[i], t->s)) f = i;
    if (css_func(t, "color") && end > 3) { /* color(srgb r g b): other spaces are read as sRGB */
        CssTok tmp[16];
        if (end - 1 > 16) return 0;
        memcpy(tmp, t + 1, (size_t)(end - 1) * sizeof(*tmp));
        if (!components(cx, tmp, end - 1, v, pct)) return 0;
        *out = pack(v, v[3]);
        return end;
    }
    if (f < 0 || !components(cx, t, end, v, pct)) return 0;
    switch (f) {
    case 0: case 1:
        for (int i = 0; i < 3; i++) c[i] = pct[i] ? v[i] : v[i] / 255;
        break;
    case 2: case 3: hsl(v[0], clamp01(pct[1] ? v[1] : v[1] / 100), clamp01(pct[2] ? v[2] : v[2] / 100), c); break;
    case 4: {
        float w = clamp01(pct[1] ? v[1] : v[1] / 100), b = clamp01(pct[2] ? v[2] : v[2] / 100), s = w + b;
        hsl(v[0], 1, 0.5f, c);
        if (s > 1) w /= s, b /= s;
        for (int i = 0; i < 3; i++) c[i] = c[i] * (1 - w - b) + w;
        break;
    }
    case 5: lab_to_rgb(pct[0] ? v[0] * 100 : v[0], pct[1] ? v[1] * 125 : v[1], pct[2] ? v[2] * 125 : v[2], c); break;
    case 6: {
        float ch = pct[1] ? v[1] * 150 : v[1], h = v[2] * (float)K_PI / 180;
        lab_to_rgb(pct[0] ? v[0] * 100 : v[0], ch * cosf(h), ch * sinf(h), c);
        break;
    }
    case 7: oklab_to_rgb(v[0], pct[1] ? v[1] * 0.4f : v[1], pct[2] ? v[2] * 0.4f : v[2], c); break;
    default: {
        float ch = pct[1] ? v[1] * 0.4f : v[1], h = v[2] * (float)K_PI / 180;
        oklab_to_rgb(v[0], ch * cosf(h), ch * sinf(h), c);
    }
    }
    *out = pack(c, v[3]);
    return end;
}

int css_color(CssCtx *cx, const CssTok *t, int n, CssColor *out) {
    int used = 1, ok = 1;
    if (n < 1) return 0;
    out->current = 0;
    out->v = 0;
    if (t->type == T_HASH) {
        if (!hex_color(t->s, &out->v)) return 0;
    } else if (t->type == T_FUNC) {
        used = function(cx, t, n, &out->v);
        if (!used) return 0;
    } else if (t->type == T_IDENT) {
        if (!k_stricmp(t->s, "currentcolor")) {
            out->current = 1;
            return 1;
        }
        if (!k_stricmp(t->s, "transparent")) return 1;
        out->v = css_named_color(t->s, &ok);
        if (!ok) {
            static const struct { const char *name; int fg; } sys[] = {
                {"canvastext", 1}, {"canvas", 0}, {"windowtext", 1}, {"window", 0}, {"buttontext", 1}, {"fieldtext", 1}, {"field", 0}};
            for (int i = 0; i < K_COUNT(sys); i++) {
                if (k_stricmp(sys[i].name, t->s)) continue;
                out->v = sys[i].fg ? cx->view->fg : cx->view->bg;
                return 1;
            }
            if (k_stricmp(t->s, "linktext")) return 0;
            out->v = cx->view->link;
            return 1;
        }
    } else {
        return 0;
    }
    if (cx->author && cx->view->dark && out->v >> 24) out->v = css_dark_adapt(out->v, cx->view);
    return used;
}
