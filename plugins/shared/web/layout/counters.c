/* Numbers written in the predefined counter styles. */
#include "web/layout/counters.h"

static void roman(KBuf *b, int v, int upper) {
    static const struct { int v; const char *lo, *up; } r[] = {
        {1000, "m", "M"}, {900, "cm", "CM"}, {500, "d", "D"}, {400, "cd", "CD"}, {100, "c", "C"}, {90, "xc", "XC"}, {50, "l", "L"},
        {40, "xl", "XL"}, {10, "x", "X"}, {9, "ix", "IX"}, {5, "v", "V"}, {4, "iv", "IV"}, {1, "i", "I"}};
    for (int i = 0; i < K_COUNT(r); i++)
        for (; v >= r[i].v; v -= r[i].v) k_buf_str(b, upper ? r[i].up : r[i].lo);
}

/* a..z, aa..: letters from a table, or consecutive from `first` */
static void alphabetic(KBuf *b, int v, const u16 *letters, u32 first, int n) {
    u32 out[32];
    int k = 0;
    for (; v > 0 && k < 32; v = (v - 1) / n) out[k++] = letters ? letters[(v - 1) % n] : first + (u32)((v - 1) % n);
    while (k--) k_buf_utf8(b, out[k]);
}

static const u16 cjk_digit[] = {0x3007, 0x4E00, 0x4E8C, 0x4E09, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D};

static void chinese(KBuf *b, int v) {
    static const u16 unit[] = {0, 0x5341, 0x767E, 0x5343};
    int d[4] = {v % 10, v / 10 % 10, v / 100 % 10, v / 1000 % 10}, zero = 0, any = 0;
    if (!v) k_buf_utf8(b, cjk_digit[0]);
    for (int i = 3; i >= 0; i--) {
        if (!d[i]) {
            zero = any;
            continue;
        }
        if (zero) k_buf_utf8(b, cjk_digit[0]);
        zero = 0;
        if (!(i == 1 && d[i] == 1 && !any)) k_buf_utf8(b, cjk_digit[d[i]]);
        if (unit[i]) k_buf_utf8(b, unit[i]);
        any = 1;
    }
}

static void digits(KBuf *b, int v, const u16 *table, u32 zero) {
    int d[12], k = 0;
    if (v < 0) {
        k_buf_byte(b, '-');
        v = -v;
    }
    do d[k++] = v % 10; while ((v /= 10) > 0);
    while (k--) k_buf_utf8(b, table ? table[d[k]] : zero + (u32)d[k]);
}

void web_counter_text(KBuf *b, int v, int style) {
    static const u16 greek[] = {0x3B1, 0x3B2, 0x3B3, 0x3B4, 0x3B5, 0x3B6, 0x3B7, 0x3B8, 0x3B9, 0x3BA, 0x3BB, 0x3BC,
                                0x3BD, 0x3BE, 0x3BF, 0x3C0, 0x3C1, 0x3C3, 0x3C4, 0x3C5, 0x3C6, 0x3C7, 0x3C8, 0x3C9};
    static const u16 gojuon[] = {0x3042, 0x3044, 0x3046, 0x3048, 0x304A, 0x304B, 0x304D, 0x304F, 0x3051, 0x3053, 0x3055, 0x3057,
                                 0x3059, 0x305B, 0x305D, 0x305F, 0x3061, 0x3064, 0x3066, 0x3068, 0x306A, 0x306B, 0x306C, 0x306D,
                                 0x306E, 0x306F, 0x3072, 0x3075, 0x3078, 0x307B, 0x307E, 0x307F, 0x3080, 0x3081, 0x3082, 0x3084,
                                 0x3086, 0x3088, 0x3089, 0x308A, 0x308B, 0x308C, 0x308D, 0x308F, 0x3090, 0x3091, 0x3092, 0x3093};
    static const u16 iroha[] = {0x3044, 0x308D, 0x306F, 0x306B, 0x307B, 0x3078, 0x3068, 0x3061, 0x308A, 0x306C, 0x308B, 0x3092,
                                0x308F, 0x304B, 0x3088, 0x305F, 0x308C, 0x305D, 0x3064, 0x306D, 0x306A, 0x3089, 0x3080, 0x3046,
                                0x3090, 0x306E, 0x304A, 0x304F, 0x3084, 0x307E, 0x3051, 0x3075, 0x3053, 0x3048, 0x3066, 0x3042,
                                0x3055, 0x304D, 0x3086, 0x3081, 0x307F, 0x3057, 0x3091, 0x3072, 0x3082, 0x305B, 0x3059};
    static const u16 earthly[] = {0x5B50, 0x4E11, 0x5BC5, 0x536F, 0x8FB0, 0x5DF3, 0x5348, 0x672A, 0x7533, 0x9149, 0x620C, 0x4EA5};
    static const u16 heavenly[] = {0x7532, 0x4E59, 0x4E19, 0x4E01, 0x620A, 0x5DF1, 0x5E9A, 0x8F9B, 0x58EC, 0x7678};
    static const u16 hangul[] = {0xAC00, 0xB098, 0xB2E4, 0xB77C, 0xB9C8, 0xBC14, 0xC0AC,
                                 0xC544, 0xC790, 0xCC28, 0xCE74, 0xD0C0, 0xD30C, 0xD558};
    static const u16 hebrew[][2] = {{400, 0x5EA}, {300, 0x5E9}, {200, 0x5E8}, {100, 0x5E7}, {90, 0x5E6}, {80, 0x5E4}, {70, 0x5E2},
                                    {60, 0x5E1}, {50, 0x5E0}, {40, 0x5DE}, {30, 0x5DC}, {20, 0x5DB}, {10, 0x5D9}, {9, 0x5D8},
                                    {8, 0x5D7}, {7, 0x5D6}, {6, 0x5D5}, {5, 0x5D4}, {4, 0x5D3}, {3, 0x5D2}, {2, 0x5D1}, {1, 0x5D0}};
    if (style == LS_DECIMAL_ZERO) {
        k_buf_fmt(b, "%s%02d", v < 0 ? "-" : "", v < 0 ? -v : v);
        return;
    }
    if (style == LS_CJK || style == LS_ARABIC_INDIC) {
        digits(b, v, style == LS_CJK ? cjk_digit : NULL, 0x660);
        return;
    }
    /* outside the range of a style, or unknown to us: decimal */
    int ok = v > 0;
    if (ok) switch (style) {
    case LS_LOWER_ROMAN: case LS_UPPER_ROMAN: if ((ok = v < 4000)) roman(b, v, style == LS_UPPER_ROMAN); break;
    case LS_LOWER_ALPHA: alphabetic(b, v, NULL, 'a', 26); break;
    case LS_UPPER_ALPHA: alphabetic(b, v, NULL, 'A', 26); break;
    case LS_LOWER_GREEK: alphabetic(b, v, greek, 0, K_COUNT(greek)); break;
    case LS_HIRAGANA: alphabetic(b, v, gojuon, 0, K_COUNT(gojuon)); break;
    case LS_HIRAGANA_IROHA: alphabetic(b, v, iroha, 0, K_COUNT(iroha)); break;
    case LS_KATAKANA: case LS_KATAKANA_IROHA: {
        const u16 *from = style == LS_KATAKANA ? gojuon : iroha;
        int n = style == LS_KATAKANA ? K_COUNT(gojuon) : K_COUNT(iroha);
        u16 kata[48];
        for (int i = 0; i < n; i++) kata[i] = (u16)(from[i] + 0x60);
        alphabetic(b, v, kata, 0, n);
        break;
    }
    case LS_CJK_EARTHLY: if ((ok = v <= 12)) k_buf_utf8(b, earthly[v - 1]); break;
    case LS_CJK_HEAVENLY: if ((ok = v <= 10)) k_buf_utf8(b, heavenly[v - 1]); break;
    case LS_KOREAN_HANGUL: alphabetic(b, v, hangul, 0, K_COUNT(hangul)); break;
    case LS_SIMP_CHINESE: if ((ok = v < 10000)) chinese(b, v); break;
    case LS_HEBREW:
        ok = v < 1000;
        for (int i = 0; ok && i < K_COUNT(hebrew); i++)
            for (; v >= hebrew[i][0]; v -= hebrew[i][0]) k_buf_utf8(b, hebrew[i][1]);
        break;
    case LS_ARMENIAN:
        ok = v < 10000;
        for (int unit = 1000, k = 3; ok && k >= 0; unit /= 10, k--)
            if (v / unit % 10) k_buf_utf8(b, (u32)(0x531 + k * 9 + v / unit % 10 - 1));
        break;
    default: ok = 0;
    }
    if (!ok) k_buf_fmt(b, "%d", v);
}

void web_marker_text(KBuf *b, int v, const CssListType *t) {
    switch (t->type) {
    case LS_NONE: return;
    case LS_DISC: k_buf_utf8(b, 0x2022); break;
    case LS_CIRCLE: k_buf_utf8(b, 0x25E6); break;
    case LS_SQUARE: k_buf_utf8(b, 0x25AA); break;
    case LS_DISCLOSURE_CLOSED: k_buf_utf8(b, 0x25B8); break;
    case LS_DISCLOSURE_OPEN: k_buf_utf8(b, 0x25BE); break;
    case LS_STRING: k_buf_str(b, t->string); return;
    default:
        web_counter_text(b, v, t->type);
        if (t->type == LS_CJK || t->type == LS_CJK_EARTHLY || t->type == LS_CJK_HEAVENLY || t->type == LS_SIMP_CHINESE ||
            (t->type >= LS_HIRAGANA && t->type <= LS_KATAKANA_IROHA)) {
            k_buf_utf8(b, 0x3001);
            return;
        }
        k_buf_byte(b, '.');
    }
    k_buf_byte(b, ' ');
}
