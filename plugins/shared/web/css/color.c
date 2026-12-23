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

/* ---- other RGB spaces, all through CIE XYZ D65 ---- */

enum { SP_SRGB, SP_LINEAR, SP_P3, SP_A98, SP_REC2020, SP_PROPHOTO, SP_XYZ, SP_XYZ50 };
static const char *const spaces[] = {"srgb", "srgb-linear", "display-p3", "a98-rgb", "rec2020", "prophoto-rgb", "xyz", "xyz-d50",
                                     "xyz-d65", NULL};

static void mul(const float m[9], const float v[3], float out[3]) {
    for (int i = 0; i < 3; i++) out[i] = m[i * 3] * v[0] + m[i * 3 + 1] * v[1] + m[i * 3 + 2] * v[2];
}

static float decode(int space, float v) {
    float a = fabsf(v), r;
    switch (space) {
    case SP_SRGB: case SP_P3: r = to_linear(a); break;
    case SP_A98: r = powf(a, 563.0f / 256); break;
    case SP_REC2020: r = a < 0.08124286f ? a / 4.5f : powf((a + 0.09929683f) / 1.09929683f, 1 / 0.45f); break;
    case SP_PROPHOTO: r = a <= 16.0f / 512 ? a / 16 : powf(a, 1.8f); break;
    default: return v;
    }
    return v < 0 ? -r : r;
}

static void space_to_rgb(int space, const float in[3], float out[3]) {
    static const float to_xyz[][9] = {
        {0.4865709f, 0.2656677f, 0.1982173f, 0.2289746f, 0.6917385f, 0.0792869f, 0, 0.0451134f, 1.0439444f},
        {0.5766690f, 0.1855582f, 0.1882286f, 0.2973450f, 0.6273636f, 0.0752915f, 0.0270314f, 0.0706889f, 0.9913375f},
        {0.6369580f, 0.1446169f, 0.1688810f, 0.2627002f, 0.6779981f, 0.0593017f, 0, 0.0280727f, 1.0609851f},
        {0.7977605f, 0.1351858f, 0.0313493f, 0.2880711f, 0.7118432f, 0.0000857f, 0, 0, 0.8251046f}};
    static const float d50_to_d65[9] = {0.9554734f, -0.0230985f, 0.0632593f, -0.0283697f, 1.0099956f, 0.0210414f, 0.0123140f, -0.0205077f, 1.3303659f};
    static const float to_srgb[9] = {3.2409699f, -1.5373832f, -0.4986108f, -0.9692436f, 1.8759675f, 0.0415551f, 0.0556301f, -0.2039770f, 1.0569715f};
    float v[3], x[3];
    if (space == SP_SRGB) {
        memcpy(out, in, 3 * sizeof(float));
        return;
    }
    for (int i = 0; i < 3; i++) v[i] = decode(space, in[i]);
    if (space != SP_LINEAR) {
        if (space >= SP_XYZ) memcpy(x, v, sizeof(x));
        else mul(to_xyz[space - SP_P3], v, x);
        if (space == SP_PROPHOTO || space == SP_XYZ50) mul(d50_to_d65, x, v), memcpy(x, v, sizeof(x));
        mul(to_srgb, x, v);
    }
    for (int i = 0; i < 3; i++) out[i] = to_gamma(v[i]);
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

/* ---- color-mix() --------------------------------------------------------------------- */

static int raw_color(CssCtx *cx, const CssTok *t, int n, CssColor *out);

enum { MIX_SRGB, MIX_LINEAR, MIX_OKLAB, MIX_OKLCH, MIX_HSL };

static void to_mix(int space, u32 c, float v[3]) {
    float rgb[3] = {(float)(c >> 16 & 255) / 255, (float)(c >> 8 & 255) / 255, (float)(c & 255) / 255};
    if (space == MIX_OKLAB || space == MIX_OKLCH) {
        rgb_to_oklab(c, v);
        if (space == MIX_OKLAB) return;
        float a = v[1], b = v[2];
        v[1] = hypotf(a, b);
        v[2] = v[1] > 0.004f ? atan2f(b, a) * 180 / (float)K_PI : -1000; /* grey has no hue */
        return;
    }
    if (space == MIX_HSL) {
        float hi = K_MAX(rgb[0], K_MAX(rgb[1], rgb[2])), lo = K_MIN(rgb[0], K_MIN(rgb[1], rgb[2])), d = hi - lo;
        v[1] = hi + lo > 0 && hi + lo < 2 ? d / (1 - fabsf(hi + lo - 1)) : 0;
        v[0] = (hi + lo) / 2;
        v[2] = d <= 0 ? -1000 : hi == rgb[0] ? 60 * (rgb[1] - rgb[2]) / d : hi == rgb[1] ? 120 + 60 * (rgb[2] - rgb[0]) / d : 240 + 60 * (rgb[0] - rgb[1]) / d;
        return;
    }
    for (int i = 0; i < 3; i++) v[i] = space == MIX_LINEAR ? to_linear(rgb[i]) : rgb[i];
}

static void from_mix(int space, const float v[3], float out[3]) {
    float h = v[2] * (float)K_PI / 180;
    if (space == MIX_OKLAB) oklab_to_rgb(v[0], v[1], v[2], out);
    else if (space == MIX_OKLCH) oklab_to_rgb(v[0], v[1] * cosf(h), v[1] * sinf(h), out);
    else if (space == MIX_HSL) hsl(v[2], clamp01(v[1]), clamp01(v[0]), out);
    else
        for (int i = 0; i < 3; i++) out[i] = space == MIX_LINEAR ? to_gamma(v[i]) : v[i];
}

/* color-mix(in oklab, red 30%, blue). lab, lch and hwb are mixed in their
 * modern equivalents. Mixing with currentColor needs its value now. */
static int mix(CssCtx *cx, const CssTok *t, int n, CssColor *out) {
    static const struct { const char *name; int space; } names[] = {
        {"srgb", MIX_SRGB}, {"srgb-linear", MIX_LINEAR}, {"oklab", MIX_OKLAB}, {"oklch", MIX_OKLCH}, {"hsl", MIX_HSL}, {"lab", MIX_OKLAB},
        {"lch", MIX_OKLCH}, {"hwb", MIX_HSL}, {"xyz", MIX_LINEAR}, {"xyz-d65", MIX_LINEAR}, {"xyz-d50", MIX_LINEAR}, {"display-p3", MIX_SRGB}};
    int end = css_skip(t, n, 0), i = 1, space = MIX_OKLAB, hue = 0;
    float share[2] = {-1, -1}, v[2][3], a[2], c[3];
    if (css_is(&t[1], "in")) {
        int at = css_comma(t, end - 1, 1);
        space = -1;
        for (int k = 0; k < K_COUNT(names) && at > 2; k++)
            if (css_is(&t[2], names[k].name)) space = names[k].space;
        if (space < 0 || at >= end - 1) return 0;
        if (at > 3) hue = css_is(&t[3], "longer") ? 1 : css_is(&t[3], "increasing") ? 2 : css_is(&t[3], "decreasing") ? 3 : 0;
        i = at + 1;
    }
    for (int k = 0; k < 2; k++) {
        CssColor one;
        int e = css_comma(t, end - 1, i), used;
        if (i < e && t[i].type == T_PERCENT) share[k] = t[i++].num / 100;
        if (!(used = raw_color(cx, t + i, e - i, &one))) return 0;
        i += used;
        if (i < e && t[i].type == T_PERCENT) share[k] = t[i++].num / 100;
        if (i != e) return 0;
        i = e + 1;
        if (one.current == 1) one.v = cx->style->color.v;
        to_mix(space, one.v, v[k]);
        a[k] = (float)(one.v >> 24) / 255;
    }
    if (i < end) return 0;
    if (share[0] < 0) share[0] = share[1] < 0 ? 0.5f : 1 - share[1];
    if (share[1] < 0) share[1] = 1 - share[0];
    float sum = share[0] + share[1], fade = K_MIN(sum, 1.0f);
    if (sum <= 0 || share[0] < 0 || share[1] < 0) return 0;
    float p = share[0] / sum, q = share[1] / sum, alpha = a[0] * p + a[1] * q;
    int polar = space == MIX_OKLCH || space == MIX_HSL;
    if (polar) { /* a colour without hue, or without anything, takes the other's */
        for (int k = 0; k < 2; k++)
            if (v[k][2] < -900) v[k][2] = v[!k][2] < -900 ? 0 : v[!k][2];
        float d = fmodf(v[1][2] - v[0][2] + 720, 360);
        if (hue == 0 && d > 180) d -= 360;
        if (hue == 1 && d < 180 && d > 0) d -= 360;
        if (hue == 3 && d > 0) d -= 360;
        v[1][2] = v[0][2] + d;
    }
    for (int k = 0; k < 3; k++) {
        if (polar && k == 2) c[k] = v[0][k] * p + v[1][k] * q;
        else c[k] = alpha > 0 ? (v[0][k] * a[0] * p + v[1][k] * a[1] * q) / alpha : 0;
    }
    float rgb[3];
    from_mix(space, c, rgb);
    out->v = pack(rgb, alpha * fade);
    return end;
}

static int function(CssCtx *cx, const CssTok *t, int n, u32 *out) {
    float v[4], c[3];
    int pct[4], end = css_skip(t, n, 0);
    static const char *const fn[] = {"rgb", "rgba", "hsl", "hsla", "hwb", "lab", "lch", "oklab", "oklch", NULL};
    int f = -1;
    for (int i = 0; fn[i]; i++)
        if (!k_stricmp(fn[i], t->s)) f = i;
    if (css_func(t, "color") && end > 3) { /* color(space a b c) */
        int space = css_keyword(&t[1], spaces);
        if (space < 0 || !components(cx, t + 1, end - 1, v, pct)) return 0;
        space_to_rgb(space > SP_XYZ50 ? SP_XYZ : space, v, c);
        *out = pack(c, v[3]);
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

/* As the book says it, before fitting it to the page. System colours are
 * already those of the page: `current` is 2 for them. */
static int raw_color(CssCtx *cx, const CssTok *t, int n, CssColor *out) {
    int used = 1, ok = 1;
    if (n < 1) return 0;
    out->current = 0;
    out->v = 0;
    if (t->type == T_HASH) {
        if (!hex_color(t->s, &out->v)) return 0;
    } else if (css_func(t, "light-dark")) {
        int end = css_skip(t, n, 0), comma = css_comma(t, end - 1, 1);
        int from = cx->view->dark ? comma + 1 : 1, to = cx->view->dark ? end - 1 : comma;
        CssColor other;
        if (comma >= end - 1 || raw_color(cx, t + 1, comma - 1, &other) != comma - 1) return 0;
        if (raw_color(cx, t + from, to - from, out) != to - from) return 0;
        if (cx->view->dark && !out->current) out->current = 2; /* made for a dark page: stays */
        return end;
    } else if (css_func(t, "color-mix")) {
        return mix(cx, t, n, out);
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
                out->current = 2;
                return 1;
            }
            if (k_stricmp(t->s, "linktext")) return 0;
            out->v = cx->view->link;
            out->current = 2;
            return 1;
        }
    } else {
        return 0;
    }
    return used;
}

int css_color(CssCtx *cx, const CssTok *t, int n, CssColor *out) {
    int used = raw_color(cx, t, n, out);
    if (!used) return 0;
    if (!out->current && cx->author && cx->view->dark && out->v >> 24) out->v = css_dark_adapt(out->v, cx->view);
    out->current = out->current == 1;
    return used;
}
