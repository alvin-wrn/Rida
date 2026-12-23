/* Predefined encodings (ISO 32000-1, annex D) as tables of glyph names. */
#include "encoding.h"

#include "kit/font.h"

/* Codes 0x80 to 0xFF. NULL where nothing is defined. */
static const char *const win_high[] = {
    "Euro", "bullet", "quotesinglbase", "florin", "quotedblbase", "ellipsis", "dagger", "daggerdbl", "circumflex",
    "perthousand", "Scaron", "guilsinglleft", "OE", "bullet", "Zcaron", "bullet", "bullet", "quoteleft", "quoteright",
    "quotedblleft", "quotedblright", "bullet", "endash", "emdash", "tilde", "trademark", "scaron", "guilsinglright", "oe",
    "bullet", "zcaron", "Ydieresis", "space", "exclamdown", "cent", "sterling", "currency", "yen", "brokenbar", "section",
    "dieresis", "copyright", "ordfeminine", "guillemotleft", "logicalnot", "hyphen", "registered", "macron", "degree",
    "plusminus", "twosuperior", "threesuperior", "acute", "mu", "paragraph", "periodcentered", "cedilla", "onesuperior",
    "ordmasculine", "guillemotright", "onequarter", "onehalf", "threequarters", "questiondown", "Agrave", "Aacute",
    "Acircumflex", "Atilde", "Adieresis", "Aring", "AE", "Ccedilla", "Egrave", "Eacute", "Ecircumflex", "Edieresis",
    "Igrave", "Iacute", "Icircumflex", "Idieresis", "Eth", "Ntilde", "Ograve", "Oacute", "Ocircumflex", "Otilde",
    "Odieresis", "multiply", "Oslash", "Ugrave", "Uacute", "Ucircumflex", "Udieresis", "Yacute", "Thorn", "germandbls",
    "agrave", "aacute", "acircumflex", "atilde", "adieresis", "aring", "ae", "ccedilla", "egrave", "eacute", "ecircumflex",
    "edieresis", "igrave", "iacute", "icircumflex", "idieresis", "eth", "ntilde", "ograve", "oacute", "ocircumflex",
    "otilde", "odieresis", "divide", "oslash", "ugrave", "uacute", "ucircumflex", "udieresis", "yacute", "thorn",
    "ydieresis"};

static const char *const mac_high[] = {
    "Adieresis", "Aring", "Ccedilla", "Eacute", "Ntilde", "Odieresis", "Udieresis", "aacute", "agrave", "acircumflex",
    "adieresis", "atilde", "aring", "ccedilla", "eacute", "egrave", "ecircumflex", "edieresis", "iacute", "igrave",
    "icircumflex", "idieresis", "ntilde", "oacute", "ograve", "ocircumflex", "odieresis", "otilde", "uacute", "ugrave",
    "ucircumflex", "udieresis", "dagger", "degree", "cent", "sterling", "section", "bullet", "paragraph", "germandbls",
    "registered", "copyright", "trademark", "acute", "dieresis", "notequal", "AE", "Oslash", "infinity", "plusminus",
    "lessequal", "greaterequal", "yen", "mu", "partialdiff", "summation", "product", "pi", "integral", "ordfeminine",
    "ordmasculine", "Omega", "ae", "oslash", "questiondown", "exclamdown", "logicalnot", "radical", "florin", "approxequal",
    "Delta", "guillemotleft", "guillemotright", "ellipsis", "space", "Agrave", "Atilde", "Otilde", "OE", "oe", "endash",
    "emdash", "quotedblleft", "quotedblright", "quoteleft", "quoteright", "divide", "lozenge", "ydieresis", "Ydieresis",
    "fraction", "currency", "guilsinglleft", "guilsinglright", "fi", "fl", "daggerdbl", "periodcentered", "quotesinglbase",
    "quotedblbase", "perthousand", "Acircumflex", "Ecircumflex", "Aacute", "Edieresis", "Egrave", "Iacute", "Icircumflex",
    "Idieresis", "Igrave", "Oacute", "Ocircumflex", "apple", "Ograve", "Uacute", "Ucircumflex", "Ugrave", "dotlessi",
    "circumflex", "tilde", "macron", "breve", "dotaccent", "ring", "cedilla", "hungarumlaut", "ogonek", "caron"};

/* A wrong count would shift every name after the mistake. */
typedef char check_high[K_COUNT(win_high) == 128 && K_COUNT(mac_high) == 128 ? 1 : -1];

static const u16 symbol_low[95] = { /* 0x20 to 0x7E */
    0x20,  0x21,  0x2200, 0x23,  0x2203, 0x25,  0x26,  0x220B, 0x28,  0x29,  0x2217, 0x2B,  0x2C,  0x2212, 0x2E,  0x2F,
    0x30,  0x31,  0x32,   0x33,  0x34,   0x35,  0x36,  0x37,   0x38,  0x39,  0x3A,   0x3B,  0x3C,  0x3D,   0x3E,  0x3F,
    0x2245, 0x391, 0x392, 0x3A7, 0x394,  0x395, 0x3A6, 0x393,  0x397, 0x399, 0x3D1,  0x39A, 0x39B, 0x39C,  0x39D, 0x39F,
    0x3A0, 0x398, 0x3A1,  0x3A3, 0x3A4,  0x3A5, 0x3C2, 0x3A9,  0x39E, 0x3A8, 0x396,  0x5B,  0x2234, 0x5D,  0x22A5, 0x5F,
    0x203E, 0x3B1, 0x3B2, 0x3C7, 0x3B4,  0x3B5, 0x3C6, 0x3B3,  0x3B7, 0x3B9, 0x3D5,  0x3BA, 0x3BB, 0x3BC,  0x3BD, 0x3BF,
    0x3C0, 0x3B8, 0x3C1,  0x3C3, 0x3C4,  0x3C5, 0x3D6, 0x3C9,  0x3BE, 0x3C8, 0x3B6,  0x7B,  0x7C,  0x7D,   0x223C};

static const u16 symbol_high[95] = { /* 0xA0 to 0xFE */
    0x20AC, 0x3D2,  0x2032, 0x2264, 0x2044, 0x221E, 0x192,  0x2663, 0x2666, 0x2665, 0x2660, 0x2194, 0x2190, 0x2191, 0x2192,
    0x2193, 0xB0,   0xB1,   0x2033, 0x2265, 0xD7,   0x221D, 0x2202, 0x2022, 0xF7,   0x2260, 0x2261, 0x2248, 0x2026, 0x23D0,
    0x23AF, 0x21B5, 0x2135, 0x2111, 0x211C, 0x2118, 0x2297, 0x2295, 0x2205, 0x2229, 0x222A, 0x2283, 0x2287, 0x2284, 0x2282,
    0x2286, 0x2208, 0x2209, 0x2220, 0x2207, 0xAE,   0xA9,   0x2122, 0x220F, 0x221A, 0x22C5, 0xAC,   0x2227, 0x2228, 0x21D4,
    0x21D0, 0x21D1, 0x21D2, 0x21D3, 0x25CA, 0x2329, 0xAE,   0xA9,   0x2122, 0x2211, 0x239B, 0x239C, 0x239D, 0x23A1, 0x23A2,
    0x23A3, 0x23A7, 0x23A8, 0x23A9, 0x23AA, 0,      0x232A, 0x222B, 0x2320, 0x23AE, 0x2321, 0x239E, 0x239F, 0x23A0, 0x23A4,
    0x23A5, 0x23A6, 0x23AB, 0x23AC, 0x23AD};

static u32 dingbat(int c) {
    /* the Unicode block follows the font, except for shapes it already had */
    static const struct { u8 code; u16 cp; } odd[] = {
        {0x20, 0x20},   {0x25, 0x260E}, {0x2A, 0x261B}, {0x2B, 0x261E}, {0x48, 0x2605}, {0x6C, 0x25CF}, {0x6E, 0x25A0},
        {0x73, 0x25B2}, {0x74, 0x25BC}, {0x75, 0x25C6}, {0x77, 0x25D7}, {0xA8, 0x2663}, {0xA9, 0x2666}, {0xAA, 0x2665},
        {0xAB, 0x2660}, {0xD5, 0x2192}, {0xD6, 0x2194}, {0xD7, 0x2195}};
    for (int i = 0; i < K_COUNT(odd); i++)
        if (odd[i].code == c) return odd[i].cp;
    if (c >= 0xAC && c <= 0xB5) return 0x2460u + (u32)(c - 0xAC);
    if (c > 0x20 && c < 0x7F) return 0x2700u + (u32)(c - 0x20);
    return c > 0xA0 && c < 0xFF && c != 0xF0 ? 0x2700u + (u32)(c - 0x40) : 0;
}

Encoding encoding_by_name(const char *s) {
    if (!strcmp(s, "WinAnsiEncoding")) return ENC_WIN;
    if (!strcmp(s, "MacRomanEncoding")) return ENC_MAC;
    return !strcmp(s, "StandardEncoding") ? ENC_STANDARD : ENC_NONE;
}

const char *encoding_glyph(Encoding e, int c) {
    if (c < 0 || c > 255 || (e != ENC_STANDARD && e != ENC_WIN && e != ENC_MAC)) return NULL;
    if (e != ENC_STANDARD) {
        if (c == 0x27) return "quotesingle";
        if (c == 0x60) return "grave";
        if (c >= 0x80) return (e == ENC_WIN ? win_high : mac_high)[c - 0x80];
        if (c == 0x7F && e == ENC_WIN) return "bullet";
    }
    int sid = k_cff_standard_encoding[c];
    return sid ? k_cff_standard_string(sid) : NULL;
}

u32 encoding_unicode(Encoding e, int c) {
    if (e == ENC_SYMBOL) return c >= 0x20 && c < 0x7F ? symbol_low[c - 0x20] : c >= 0xA0 && c < 0xFF ? symbol_high[c - 0xA0] : 0;
    if (e == ENC_DINGBATS) return dingbat(c);
    const char *g = encoding_glyph(e, c);
    return g ? glyph_unicode(g) : 0;
}

int encoding_mac_code(const char *name) {
    for (int c = 0x20; c < 256; c++) {
        const char *g = encoding_glyph(ENC_MAC, c);
        if (g && !strcmp(g, name)) return c;
    }
    return -1;
}
