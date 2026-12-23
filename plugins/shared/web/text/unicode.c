#include "web/text/unicode.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* ---- line breaking (UAX 14, with the Japanese rules of JIS X 4051) --------- */

static int one_of(const u16 *set, int n, u32 cp) {
    for (int i = 0; i < n; i++)
        if (set[i] == cp) return 1;
    return 0;
}
#undef IN
#define IN(set, cp) one_of(set, K_COUNT(set), cp)

LineClass web_line_class(u32 cp, int loose) {
    if (cp < 0x80) {
        if ((cp | 32) >= 'a' && (cp | 32) <= 'z') return LB_AL;
        if (cp >= '0' && cp <= '9') return LB_NU;
        switch (cp) {
        case ' ': case '\t': case '\n': case '\r': return LB_SP;
        case '-': return LB_HY;
        case '(': case '[': case '{': return LB_OP;
        case ')': case ']': case '}': return LB_CL;
        case '!': case '?': return LB_EX;
        case ',': case '.': case ':': case ';': return LB_IS;
        case '/': return LB_SY;
        case '"': case '\'': return LB_QU;
        case '$': case '+': case '\\': return LB_PR;
        case '%': return LB_PO;
        case '|': return LB_BA;
        }
        return LB_AL;
    }
    static const u16 open[] = {0xA1, 0xBF, 0x201A, 0x201E, 0x2045, 0x207D, 0x208D, 0x2329, 0x27E6, 0x27E8, 0x27EA, 0x3008, 0x300A,
                               0x300C, 0x300E, 0x3010, 0x3014, 0x3016, 0x3018, 0x301A, 0x301D, 0xFF08, 0xFF3B, 0xFF5B, 0xFF5F, 0xFF62};
    static const u16 close[] = {0x2046, 0x207E, 0x208E, 0x232A, 0x27E7, 0x27E9, 0x27EB, 0x3001, 0x3002, 0x3009, 0x300B, 0x300D, 0x300F,
                                0x3011, 0x3015, 0x3017, 0x3019, 0x301B, 0x301E, 0x301F, 0xFF09, 0xFF0C, 0xFF0E, 0xFF3D, 0xFF5D,
                                0xFF60, 0xFF61, 0xFF63, 0xFF64};
    static const u16 nonstarter[] = {0x203C, 0x2047, 0x2048, 0x2049, 0x3005, 0x301C, 0x303B, 0x309B, 0x309C, 0x309D, 0x309E, 0x30A0,
                                     0x30FB, 0x30FD, 0x30FE, 0xFF1A, 0xFF1B, 0xFF65, 0xFF9E, 0xFF9F};
    static const u16 small_kana[] = {0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308E, 0x3095, 0x3096,
                                     0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE, 0x30F5, 0x30F6,
                                     0x30FC, 0xFF70};
    static const u16 quote[] = {0xAB, 0xBB, 0x2018, 0x2019, 0x201B, 0x201C, 0x201D, 0x201F, 0x2039, 0x203A};
    static const u16 prefix[] = {0xA3, 0xA4, 0xA5, 0xB1, 0x20AC, 0x2116, 0xFF04, 0xFFE1, 0xFFE5};
    static const u16 postfix[] = {0xA2, 0xB0, 0x2030, 0x2032, 0x2033, 0x2103, 0xFF05, 0xFFE0};
    if (web_is_combining(cp)) return LB_CM;
    if (cp == 0xA0 || cp == 0x202F || cp == 0x2007 || cp == 0x2011 || cp == 0x2060 || cp == 0xFEFF) return LB_GL;
    if (cp == 0x200B) return LB_ZW;
    if (cp == 0x200D || cp == 0x200C || cp == 0x200E || cp == 0x200F) return LB_CM;
    if (cp == 0xAD || cp == 0x2010 || cp == 0x2012 || cp == 0x2013) return LB_BA;
    if ((cp >= 0x2000 && cp <= 0x200A) || cp == 0x3000 || cp == 0x1680) return LB_BA;
    if (cp == 0x2014 || cp == 0x2015 || cp == 0x2E3A) return LB_B2;
    if (cp >= 0x2024 && cp <= 0x2026) return LB_IN;
    if (cp == 0xFF01 || cp == 0xFF1F) return LB_EX;
    if (IN(quote, cp)) return LB_QU;
    if (IN(open, cp)) return LB_OP;
    if (IN(close, cp)) return LB_CL;
    if (IN(nonstarter, cp)) return LB_NS;
    if (IN(small_kana, cp)) return loose ? LB_ID : LB_NS;
    if (IN(prefix, cp)) return LB_PR;
    if (IN(postfix, cp)) return LB_PO;
    if (web_is_cjk(cp)) return LB_ID;
    if (cp >= 0x1F000 && cp < 0x1FB00) return LB_ID;
    return LB_AL;
}

static int opens(u32 cp) { return cp == 0x2018 || cp == 0x201C || cp == 0xAB || cp == 0x2039; }

int web_line_break(LineClass a, LineClass b, u32 ca, u32 cb) {
    if (b == LB_SP || b == LB_ZW || b == LB_CM) return 0;
    if (a == LB_ZW) return 1;
    if (a == LB_SP) return b != LB_CL && b != LB_EX;
    if (a == LB_GL || (b == LB_GL && a != LB_HY && a != LB_BA)) return 0;
    if (a == LB_OP) return 0;
    if (b == LB_CL || b == LB_EX || b == LB_NS || b == LB_IS || b == LB_SY) return 0;
    if (b == LB_QU) return a == LB_ID && opens(cb);
    if (a == LB_QU) return b == LB_ID && !opens(ca);
    if (a == LB_B2 && b == LB_B2) return 0;
    if (a == LB_B2 || b == LB_B2) return b != LB_IN;
    if (b == LB_BA || b == LB_HY) return 0;
    if (a == LB_BA) return 1;
    if (a == LB_HY) return b != LB_NU;
    if (b == LB_IN) return 0;
    if (a == LB_SY) return b != LB_NU;
    if (a == LB_PR && (b == LB_ID || b == LB_NU || b == LB_OP || b == LB_AL)) return 0;
    if (b == LB_PO && (a == LB_ID || a == LB_NU || a == LB_CL)) return 0;
    if (a == LB_ID || b == LB_ID) return 1;
    if (a == LB_NS || a == LB_CL || a == LB_EX || a == LB_IN) return web_is_cjk(ca) || web_is_cjk(cb);
    return 0;
}

int web_is_cjk(u32 cp) {
    return cp >= 0x1100 && (cp <= 0x115F || (cp >= 0x2E80 && cp <= 0xA4CF && cp != 0x303F) || (cp >= 0xAC00 && cp <= 0xD7A3) ||
                            (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
                            (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x20000 && cp <= 0x3FFFD));
}

int web_is_upright(u32 cp) {
    /* these are turned with the line although they are full width */
    static const u16 turned[] = {0x3008, 0x3009, 0x300A, 0x300B, 0x300C, 0x300D, 0x300E, 0x300F, 0x3010, 0x3011, 0x3014, 0x3015,
                                 0x3016, 0x3017, 0x3018, 0x3019, 0x301A, 0x301B, 0x301C, 0x30FC, 0x30A0, 0xFF08, 0xFF09, 0xFF3B,
                                 0xFF3D, 0xFF5B, 0xFF5D, 0xFF5E, 0xFF1D, 0xFF0D, 0xFF5C};
    return (web_is_cjk(cp) && !IN(turned, cp)) || cp >= 0x1F000 || cp == 0xA7 || cp == 0xA9 || cp == 0xAE || cp == 0x2020 ||
           (cp >= 0x2190 && cp <= 0x21FF) || (cp >= 0x2460 && cp <= 0x24FF) || (cp >= 0x25A0 && cp <= 0x27BF);
}

/* Vowels and signs of the scripts of India and their neighbours: part of the letter before. */
static int in_syllable(u32 cp) {
    u32 o = cp & 0x7F;
    if (cp < 0xD80) return o <= 3 || (o >= 0x3A && o <= 0x4F && o != 0x3D) || (o >= 0x51 && o <= 0x57) || o == 0x62 || o == 0x63 || cp == 0xA70 || cp == 0xA71;
    if (cp < 0xE00) return cp <= 0xD83 || (cp >= 0xDCA && cp <= 0xDDF) || cp == 0xDF2 || cp == 0xDF3;
    if (cp < 0xF00) return cp == 0xEB1 || (cp >= 0xEB4 && cp <= 0xEBC) || (cp >= 0xEC8 && cp <= 0xECD);
    if (cp < 0x1000) return (cp >= 0xF71 && cp <= 0xF84) || (cp >= 0xF8D && cp <= 0xFBC) || cp == 0xF35 || cp == 0xF37 || cp == 0xF39;
    if (cp < 0x10A0) return (cp >= 0x102B && cp <= 0x103E) || (cp >= 0x1056 && cp <= 0x1059) || (cp >= 0x105E && cp <= 0x1064) ||
                            (cp >= 0x1067 && cp <= 0x106D) || (cp >= 0x1071 && cp <= 0x1074) || (cp >= 0x1082 && cp <= 0x108D);
    return (cp >= 0x17B4 && cp <= 0x17D3) || cp == 0x17DD;
}

int web_is_combining(u32 cp) {
    return (cp >= 0x300 && cp <= 0x36F) || (cp >= 0x483 && cp <= 0x489) || (cp >= 0x591 && cp <= 0x5C7 && cp != 0x5BE && cp != 0x5C0 && cp != 0x5C3) ||
           (cp >= 0x610 && cp <= 0x61A) || (cp >= 0x64B && cp <= 0x65F) || cp == 0x670 || (cp >= 0x6D6 && cp <= 0x6ED && cp != 0x6DD) ||
           (cp >= 0x1AB0 && cp <= 0x1AFF) || (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) || cp == 0x3099 ||
           cp == 0x309A || (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xFE20 && cp <= 0xFE2F) || (cp >= 0xE0100 && cp <= 0xE01EF) ||
           (cp >= 0xE31 && cp <= 0xE3A && cp != 0xE32 && cp != 0xE33) || (cp >= 0xE47 && cp <= 0xE4E) ||
           (cp >= 0x1F3FB && cp <= 0x1F3FF) || (cp >= 0x900 && cp < 0x1900 && in_syllable(cp));
}

int web_is_punct(u32 cp) {
    if (cp < 0x80) return cp > ' ' && !((cp | 32) >= 'a' && (cp | 32) <= 'z') && !(cp >= '0' && cp <= '9') && cp != '$' && cp != '+' &&
                          cp != '<' && cp != '=' && cp != '>' && cp != '^' && cp != '`' && cp != '|' && cp != '~';
    return cp == 0xA1 || cp == 0xAB || cp == 0xBB || cp == 0xBF || cp == 0xB7 || (cp >= 0x2010 && cp <= 0x2027) ||
           (cp >= 0x2030 && cp <= 0x205E) || (cp >= 0x3001 && cp <= 0x3003) || (cp >= 0x3008 && cp <= 0x3011) ||
           (cp >= 0x3014 && cp <= 0x301F) || cp == 0xFF01 || cp == 0xFF08 || cp == 0xFF09 || cp == 0xFF1F;
}

/* ---- case ----------------------------------------------------------------------- */

static u32 convert(u32 cp, DWORD how) {
    WCHAR in = (WCHAR)cp, out[4];
    if (cp < 0x80) {
        if (how == LCMAP_UPPERCASE) return cp >= 'a' && cp <= 'z' ? cp - 32 : cp;
        return cp >= 'A' && cp <= 'Z' ? cp + 32 : cp;
    }
    if (cp > 0xFFFF || (cp >= 0x2E80 && cp < 0xA640)) return cp;
    return LCMapStringEx(LOCALE_NAME_INVARIANT, how, &in, 1, out, 4, NULL, NULL, 0) == 1 ? out[0] : cp;
}
u32 web_upper(u32 cp) { return convert(cp, LCMAP_UPPERCASE); }
u32 web_lower(u32 cp) { return convert(cp, LCMAP_LOWERCASE); }

/* ---- right to left --------------------------------------------------------------- */

BidiClass web_bidi_class(u32 cp) {
    if (cp < 0x80) {
        if ((cp | 32) >= 'a' && (cp | 32) <= 'z') return BD_L;
        if (cp >= '0' && cp <= '9') return BD_EN;
        return cp <= ' ' ? BD_WS : BD_ON;
    }
    if (web_is_combining(cp)) return BD_NSM;
    if ((cp >= 0x660 && cp <= 0x669) || cp == 0x66B || cp == 0x66C) return BD_AN;
    if (cp >= 0x6F0 && cp <= 0x6F9) return BD_EN;
    if ((cp >= 0x590 && cp <= 0x8FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFE) || cp == 0x200F ||
        (cp >= 0x10800 && cp <= 0x10FFF) || (cp >= 0x1E800 && cp <= 0x1EFFF))
        return BD_R;
    if (cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x3000) return BD_WS;
    if ((cp >= 0x2010 && cp <= 0x2070) || (cp >= 0x2190 && cp <= 0x2BFF) || (cp >= 0x3001 && cp <= 0x3004) ||
        (cp >= 0x3008 && cp <= 0x3020) || (cp >= 0xA1 && cp <= 0xBF && cp != 0xAA && cp != 0xB5 && cp != 0xBA))
        return BD_ON;
    return BD_L;
}

u32 web_mirror(u32 cp) {
    static const u16 pairs[][2] = {{'(', ')'}, {'[', ']'}, {'{', '}'}, {'<', '>'}, {0xAB, 0xBB}, {0x2039, 0x203A}, {0x3008, 0x3009},
                                   {0x300A, 0x300B}, {0x300C, 0x300D}, {0x300E, 0x300F}, {0x3010, 0x3011}, {0x2264, 0x2265}};
    for (int i = 0; i < K_COUNT(pairs); i++) {
        if (pairs[i][0] == cp) return pairs[i][1];
        if (pairs[i][1] == cp) return pairs[i][0];
    }
    return cp;
}

/* First presentation form (isolated) and how many there are: 4 = joins on both
 * sides, 2 = only to the letter before. Order: isolated, final, initial, medial. */
static const struct { u16 cp, form; u8 n; } arabic[] = {
    {0x621, 0xFE80, 1}, {0x622, 0xFE81, 2}, {0x623, 0xFE83, 2}, {0x624, 0xFE85, 2}, {0x625, 0xFE87, 2}, {0x626, 0xFE89, 4},
    {0x627, 0xFE8D, 2}, {0x628, 0xFE8F, 4}, {0x629, 0xFE93, 2}, {0x62A, 0xFE95, 4}, {0x62B, 0xFE99, 4}, {0x62C, 0xFE9D, 4},
    {0x62D, 0xFEA1, 4}, {0x62E, 0xFEA5, 4}, {0x62F, 0xFEA9, 2}, {0x630, 0xFEAB, 2}, {0x631, 0xFEAD, 2}, {0x632, 0xFEAF, 2},
    {0x633, 0xFEB1, 4}, {0x634, 0xFEB5, 4}, {0x635, 0xFEB9, 4}, {0x636, 0xFEBD, 4}, {0x637, 0xFEC1, 4}, {0x638, 0xFEC5, 4},
    {0x639, 0xFEC9, 4}, {0x63A, 0xFECD, 4}, {0x641, 0xFED1, 4}, {0x642, 0xFED5, 4}, {0x643, 0xFED9, 4}, {0x644, 0xFEDD, 4},
    {0x645, 0xFEE1, 4}, {0x646, 0xFEE5, 4}, {0x647, 0xFEE9, 4}, {0x648, 0xFEED, 2}, {0x649, 0xFEEF, 2}, {0x64A, 0xFEF1, 4},
    {0x67E, 0xFB56, 4}, {0x686, 0xFB7A, 4}, {0x698, 0xFB8A, 2}, {0x6A9, 0xFB8E, 4}, {0x6AF, 0xFB92, 4}, {0x6CC, 0xFBFC, 4}};

static int arabic_index(u32 cp) {
    for (int i = 0; cp >= 0x621 && cp <= 0x6CC && i < K_COUNT(arabic); i++)
        if (arabic[i].cp == cp) return i;
    return -1;
}

int web_arabic_joins(u32 cp, int after) {
    if (cp == 0x640 || cp == 0x200D) return 1;
    int i = arabic_index(cp);
    return i >= 0 && arabic[i].n >= (after ? 4 : 2);
}

u32 web_arabic_form(u32 cp, int before, int after) {
    int i = arabic_index(cp);
    if (i < 0) return 0;
    before = before && arabic[i].n >= 2;
    after = after && arabic[i].n == 4;
    return (u32)arabic[i].form + (u32)(before ? (after ? 3 : 1) : after ? 2 : 0);
}
