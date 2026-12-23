/* The operator dictionary, in groups, and the alphabets of mathematics. */
#include "web/layout/math.h"

typedef struct Range { u16 lo, hi; } Range;

static int among(const Range *r, int n, u32 cp) {
    for (int i = 0; i < n; i++)
        if (cp >= r[i].lo && cp <= r[i].hi) return 1;
    return 0;
}
#define AMONG(r, cp) among(r, K_COUNT(r), cp)

int web_math_operator(u32 cp, int form, float *before, float *after) {
    static const Range fences[] = {{'(', ')'}, {'[', '['}, {']', ']'}, {'{', '}'}, {0x2016, 0x2016}, {0x2308, 0x230B}, {0x2329, 0x232A},
                                   {0x2772, 0x2773}, {0x27E6, 0x27EF}, {0x2980, 0x2980}, {0x2983, 0x2998}, {0x29FC, 0x29FD}};
    static const Range large[] = {{0x220F, 0x2211}, {0x22C0, 0x22C3}, {0x2A00, 0x2A0A}, {0x2AFC, 0x2AFC}, {0x2AFF, 0x2AFF}, {0x2A1D, 0x2A1E}};
    static const Range integrals[] = {{0x222B, 0x2233}, {0x2A0B, 0x2A1C}};
    static const Range arrows[] = {{0x2190, 0x2195}, {0x219A, 0x21AE}, {0x21B0, 0x21B5}, {0x21BC, 0x21D5}, {0x21DA, 0x21FF}, {0x27F0, 0x27FF}, {0x290C, 0x2910}, {0x294A, 0x2961}};
    static const Range upright[] = {{0x2191, 0x2191}, {0x2193, 0x2193}, {0x2195, 0x2195}, {0x21D1, 0x21D1}, {0x21D3, 0x21D3}, {0x21D5, 0x21D5}};
    static const Range binary[] = {{'*', '+'}, {'-', '-'}, {0xB1, 0xB1}, {0xB7, 0xB7}, {0xD7, 0xD7}, {0xF7, 0xF7}, {0x2212, 0x2214}, {0x2216, 0x2219},
                                   {0x2227, 0x222A}, {0x2238, 0x2238}, {0x2240, 0x2240}, {0x228C, 0x228E}, {0x2293, 0x22A1}, {0x22BA, 0x22BD}, {0x22C4, 0x22C7},
                                   {0x22C9, 0x22CC}, {0x22CE, 0x22CF}, {0x22D2, 0x22D3}, {0x2A1F, 0x2A2E}, {0x2A30, 0x2A65}, {0x2022, 0x2022}};
    static const Range flat[] = {{0xAF, 0xAF}, {'^', '_'}, {'~', '~'}, {0x2C6, 0x2C7}, {0x2C9, 0x2C9}, {0x2CD, 0x2CD}, {0x2DC, 0x2DC}, {0x203E, 0x203E}, {0x302, 0x302},
                                 {0x303, 0x305}, {0x332, 0x332}, {0x23B4, 0x23B5}, {0x23DC, 0x23E1}, {0x2F7, 0x2F7}};
    static const Range accents[] = {{'`', '`'}, {0xA8, 0xA8}, {0xB0, 0xB0}, {0xB4, 0xB4}, {0xB8, 0xB8}, {0x2D8, 0x2DD}, {0x300, 0x314}, {0x20D0, 0x20DC}, {'.', '.'}};
    static const Range signs[] = {{0xAC, 0xAC}, {0x2200, 0x2204}, {0x2207, 0x2207}, {0x221A, 0x221C}, {0x221F, 0x2222}, {0x2234, 0x2235}};
    int infix = form == MO_INFIX;
    *before = *after = 0;
    if (cp >= 0x2061 && cp <= 0x2064) return MO_OPERATOR;
    if (cp == '|' || cp == 0x2223 || cp == 0x2225) {
        if (!infix || cp == '|') return MO_OPERATOR | MO_STRETCHY | MO_SYMMETRIC | (infix ? 0 : MO_FENCE);
        *before = *after = 5 / 18.0f;
        return MO_OPERATOR | MO_BREAK;
    }
    if (AMONG(fences, cp)) return MO_OPERATOR | MO_STRETCHY | MO_SYMMETRIC | MO_FENCE;
    if (AMONG(large, cp)) {
        *before = *after = 3 / 18.0f;
        return MO_OPERATOR | MO_LARGE | MO_SYMMETRIC | MO_MOVABLE;
    }
    if (AMONG(integrals, cp)) {
        *before = 3 / 18.0f;
        return MO_OPERATOR | MO_LARGE | MO_SYMMETRIC;
    }
    if (AMONG(flat, cp)) return MO_OPERATOR | MO_STRETCHY | MO_SIDEWAYS | MO_ACCENT;
    if (cp == ',' || cp == ';') {
        *after = 3 / 18.0f;
        return MO_OPERATOR | MO_BREAK;
    }
    if (AMONG(accents, cp)) return MO_OPERATOR | MO_ACCENT;
    if (cp == '!' || cp == '\'' || (cp >= 0x2032 && cp <= 0x2037) || cp == 0x2026 || cp == 0x22EF || cp == 0x22EE || cp == 0x22F1 || cp == '%' || cp == '?' || cp == 0x2057)
        return MO_OPERATOR;
    if (cp == '/' || cp == 0x2215 || cp == '\\' || cp == 0x2044) return MO_OPERATOR | (cp == 0x2044 ? MO_STRETCHY | MO_SYMMETRIC : 0);
    if (AMONG(signs, cp)) return MO_OPERATOR;
    if (!infix && (cp == '+' || cp == '-' || cp == 0xB1 || cp == 0x2212 || cp == 0x2213)) return MO_OPERATOR; /* a sign, not a sum */
    if (AMONG(binary, cp)) {
        *before = *after = 4 / 18.0f;
        return MO_OPERATOR | MO_BREAK;
    }
    *before = *after = 5 / 18.0f;
    if (AMONG(arrows, cp)) return MO_OPERATOR | MO_BREAK | MO_STRETCHY | (AMONG(upright, cp) ? 0 : MO_SIDEWAYS);
    return MO_OPERATOR | (cp ? MO_BREAK : 0);
}

float web_math_length(const char *v, float em, float otherwise) {
    static const char *const names[] = {"veryverythinmathspace", "verythinmathspace", "thinmathspace", "mediummathspace", "thickmathspace",
                                        "verythickmathspace", "veryverythickmathspace"};
    const char *e;
    if (!v) return otherwise;
    v += strspn(v, " \t\n");
    int minus = !strncmp(v, "negative", 8);
    for (int i = 0; i < K_COUNT(names); i++)
        if (!strncmp(v + 8 * minus, names[i], strlen(names[i]))) return (float)(minus ? -i - 1 : i + 1) / 18 * em;
    double d = k_strtod(v, &e);
    if (e == v) return otherwise;
    e += strspn(e, " ");
    d *= !strncmp(e, "px", 2) ? 1 : !strncmp(e, "pt", 2) ? 4 / 3.0 : !strncmp(e, "pc", 2) ? 16 : !strncmp(e, "cm", 2) ? 37.8 : !strncmp(e, "mm", 2) ? 3.78
       : !strncmp(e, "in", 2) ? 96 : !strncmp(e, "ex", 2) ? em / 2 : *e == '%' ? em / 100 : em;
    return (float)K_CLAMP(d, -1e4, 1e4);
}

/* ---- letters ------------------------------------------------------------------------- */

static const char *const variants[] = {"normal", "bold", "italic", "bold-italic", "double-struck", "script", "bold-script", "fraktur", "bold-fraktur",
                                       "sans-serif", "bold-sans-serif", "sans-serif-italic", "sans-serif-bold-italic", "monospace"};

int web_math_variant(const char *name) {
    for (int i = 0; name && i < K_COUNT(variants); i++)
        if (!strcmp(variants[i], name)) return i;
    return name ? 0 : -1;
}

u32 web_math_letter(u32 cp, int variant) {
    /* those that had their place before the rest came */
    static const struct { u8 variant, letter; u16 cp; } old[] = {
        {2, 'h', 0x210E}, {5, 'B', 0x212C}, {5, 'E', 0x2130}, {5, 'F', 0x2131}, {5, 'H', 0x210B}, {5, 'I', 0x2110}, {5, 'L', 0x2112}, {5, 'M', 0x2133},
        {5, 'R', 0x211B}, {5, 'e', 0x212F}, {5, 'g', 0x210A}, {5, 'o', 0x2134}, {7, 'C', 0x212D}, {7, 'H', 0x210C}, {7, 'I', 0x2111}, {7, 'R', 0x211C},
        {7, 'Z', 0x2128}, {4, 'C', 0x2102}, {4, 'H', 0x210D}, {4, 'N', 0x2115}, {4, 'P', 0x2119}, {4, 'Q', 0x211A}, {4, 'R', 0x211D}, {4, 'Z', 0x2124}};
    static const u16 latin[] = {0, 0x000, 0x034, 0x068, 0x138, 0x09C, 0x0D0, 0x104, 0x16C, 0x1A0, 0x1D4, 0x208, 0x23C, 0x270};
    static const u16 greek[] = {0, 0x2A8, 0x2E2, 0x31C, 0, 0, 0, 0, 0, 0, 0x356, 0, 0x390, 0};
    static const u16 digits[] = {0, 0x3CE, 0, 0, 0x3D8, 0, 0, 0, 0, 0x3E2, 0x3EC, 0, 0, 0x3F6};
    static const u16 tail[] = {0x2202, 0x3F5, 0x3D1, 0x3F0, 0x3D5, 0x3F1, 0x3D6};
    if (variant <= 0 || variant >= K_COUNT(latin)) return cp;
    for (int i = 0; i < K_COUNT(old); i++)
        if (old[i].variant == variant && old[i].letter == cp) return old[i].cp;
    if (cp >= 'A' && cp <= 'Z') return 0x1D400u + latin[variant] + cp - 'A';
    if (cp >= 'a' && cp <= 'z') return 0x1D400u + latin[variant] + 26 + cp - 'a';
    if (cp >= '0' && cp <= '9') return digits[variant] ? 0x1D400u + digits[variant] + cp - '0' : cp;
    if (!greek[variant]) return cp;
    if (cp >= 0x391 && cp <= 0x3A9) return 0x1D400u + greek[variant] + cp - 0x391;
    if (cp == 0x2207) return 0x1D400u + greek[variant] + 25;
    if (cp >= 0x3B1 && cp <= 0x3C9) return 0x1D400u + greek[variant] + 26 + cp - 0x3B1;
    for (int i = 0; i < K_COUNT(tail); i++)
        if (tail[i] == cp) return 0x1D400u + greek[variant] + 51 + (u32)i;
    return cp;
}
