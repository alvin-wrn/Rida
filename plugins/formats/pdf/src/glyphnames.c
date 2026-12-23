/* The meaning of glyph names: Adobe's naming rules plus the names found in
 * practice in Latin, Greek, Cyrillic and mathematical fonts. */
#include "encoding.h"

#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* "name hex" pairs. Single letters and rule-based names are not listed. */
static const char *const lists[] = {
    "space 20 exclam 21 quotedbl 22 numbersign 23 dollar 24 percent 25 ampersand 26 quotesingle 27 parenleft 28 "
    "parenright 29 asterisk 2A plus 2B comma 2C hyphen 2D period 2E slash 2F zero 30 one 31 two 32 three 33 four 34 "
    "five 35 six 36 seven 37 eight 38 nine 39 colon 3A semicolon 3B less 3C equal 3D greater 3E question 3F at 40 "
    "bracketleft 5B backslash 5C bracketright 5D asciicircum 5E underscore 5F grave 60 braceleft 7B bar 7C braceright 7D "
    "asciitilde 7E nbspace A0 nonbreakingspace A0 exclamdown A1 cent A2 sterling A3 currency A4 yen A5 brokenbar A6 "
    "section A7 dieresis A8 copyright A9 ordfeminine AA guillemotleft AB logicalnot AC sfthyphen AD softhyphen AD "
    "registered AE macron AF overscore AF degree B0 plusminus B1 twosuperior B2 threesuperior B3 acute B4 mu B5 mu1 B5 "
    "paragraph B6 periodcentered B7 middot B7 cedilla B8 onesuperior B9 ordmasculine BA guillemotright BB onequarter BC "
    "onehalf BD threequarters BE questiondown BF Agrave C0 Aacute C1 Acircumflex C2 Atilde C3 Adieresis C4 Aring C5 AE C6 "
    "Ccedilla C7 Egrave C8 Eacute C9 Ecircumflex CA Edieresis CB Igrave CC Iacute CD Icircumflex CE Idieresis CF Eth D0 "
    "Ntilde D1 Ograve D2 Oacute D3 Ocircumflex D4 Otilde D5 Odieresis D6 multiply D7 Oslash D8 Ugrave D9 Uacute DA "
    "Ucircumflex DB Udieresis DC Yacute DD Thorn DE germandbls DF agrave E0 aacute E1 acircumflex E2 atilde E3 "
    "adieresis E4 aring E5 ae E6 ccedilla E7 egrave E8 eacute E9 ecircumflex EA edieresis EB igrave EC iacute ED "
    "icircumflex EE idieresis EF eth F0 ntilde F1 ograve F2 oacute F3 ocircumflex F4 otilde F5 odieresis F6 divide F7 "
    "oslash F8 ugrave F9 uacute FA ucircumflex FB udieresis FC yacute FD thorn FE ydieresis FF ",
    /* Latin Extended */
    "Amacron 100 amacron 101 Abreve 102 abreve 103 Aogonek 104 aogonek 105 Cacute 106 cacute 107 Ccircumflex 108 "
    "ccircumflex 109 Cdotaccent 10A cdotaccent 10B Cdot 10A cdot 10B Ccaron 10C ccaron 10D Dcaron 10E dcaron 10F Dcroat 110 "
    "dcroat 111 Dslash 110 dmacron 111 Emacron 112 emacron 113 Ebreve 114 ebreve 115 Edotaccent 116 edotaccent 117 Edot 116 "
    "edot 117 Eogonek 118 eogonek 119 Ecaron 11A ecaron 11B Gcircumflex 11C gcircumflex 11D Gbreve 11E gbreve 11F "
    "Gdotaccent 120 gdotaccent 121 Gdot 120 gdot 121 Gcommaaccent 122 gcommaaccent 123 Hcircumflex 124 hcircumflex 125 "
    "Hbar 126 hbar 127 Itilde 128 itilde 129 Imacron 12A imacron 12B Ibreve 12C ibreve 12D Iogonek 12E iogonek 12F "
    "Idotaccent 130 Idot 130 dotlessi 131 IJ 132 ij 133 Jcircumflex 134 jcircumflex 135 Kcommaaccent 136 kcommaaccent 137 "
    "kgreenlandic 138 Lacute 139 lacute 13A Lcommaaccent 13B lcommaaccent 13C Lcaron 13D lcaron 13E Ldot 13F ldot 140 "
    "Lslash 141 lslash 142 Nacute 143 nacute 144 Ncommaaccent 145 ncommaaccent 146 Ncaron 147 ncaron 148 napostrophe 149 "
    "Eng 14A eng 14B Omacron 14C omacron 14D Obreve 14E obreve 14F Ohungarumlaut 150 ohungarumlaut 151 Odblacute 150 "
    "odblacute 151 OE 152 oe 153 Racute 154 racute 155 Rcommaaccent 156 rcommaaccent 157 Rcaron 158 rcaron 159 Sacute 15A "
    "sacute 15B Scircumflex 15C scircumflex 15D Scedilla 15E scedilla 15F Scaron 160 scaron 161 Tcommaaccent 162 "
    "tcommaaccent 163 Tcedilla 162 tcedilla 163 Tcaron 164 tcaron 165 Tbar 166 tbar 167 Utilde 168 utilde 169 Umacron 16A "
    "umacron 16B Ubreve 16C ubreve 16D Uring 16E uring 16F Uhungarumlaut 170 uhungarumlaut 171 Udblacute 170 udblacute 171 "
    "Uogonek 172 uogonek 173 Wcircumflex 174 wcircumflex 175 Ycircumflex 176 ycircumflex 177 Ydieresis 178 Zacute 179 "
    "zacute 17A Zdotaccent 17B zdotaccent 17C Zdot 17B zdot 17C Zcaron 17D zcaron 17E longs 17F florin 192 Ohorn 1A0 "
    "ohorn 1A1 Uhorn 1AF uhorn 1B0 Scommaaccent 218 scommaaccent 219 dotlessj 237 schwa 259 circumflex 2C6 caron 2C7 "
    "breve 2D8 dotaccent 2D9 ring 2DA ogonek 2DB tilde 2DC ilde 2DC hungarumlaut 2DD gravecomb 300 acutecomb 301 "
    "tildecomb 303 hookabovecomb 309 dotbelowcomb 323 ",
    /* Greek */
    "tonos 384 dieresistonos 385 Alphatonos 386 anoteleia 387 Epsilontonos 388 Etatonos 389 Iotatonos 38A Omicrontonos 38C "
    "Upsilontonos 38E Omegatonos 38F iotadieresistonos 390 Alpha 391 Beta 392 Gamma 393 Delta 394 Epsilon 395 Zeta 396 "
    "Eta 397 Theta 398 Iota 399 Kappa 39A Lambda 39B Mu 39C Nu 39D Xi 39E Omicron 39F Pi 3A0 Rho 3A1 Sigma 3A3 Tau 3A4 "
    "Upsilon 3A5 Phi 3A6 Chi 3A7 Psi 3A8 Omega 3A9 Iotadieresis 3AA Upsilondieresis 3AB alphatonos 3AC epsilontonos 3AD "
    "etatonos 3AE iotatonos 3AF upsilondieresistonos 3B0 alpha 3B1 beta 3B2 gamma 3B3 delta 3B4 epsilon 3B5 zeta 3B6 "
    "eta 3B7 theta 3B8 iota 3B9 kappa 3BA lambda 3BB nu 3BD xi 3BE omicron 3BF pi 3C0 rho 3C1 sigma1 3C2 sigmafinal 3C2 "
    "sigma 3C3 tau 3C4 upsilon 3C5 phi 3C6 chi 3C7 psi 3C8 omega 3C9 iotadieresis 3CA upsilondieresis 3CB omicrontonos 3CC "
    "upsilontonos 3CD omegatonos 3CE theta1 3D1 Upsilon1 3D2 phi1 3D5 omega1 3D6 pi1 3D6 rho1 3F1 epsilon1 3F5 "
    "varepsilon 3B5 vartheta 3D1 varphi 3C6 varrho 3F1 varpi 3D6 varsigma 3C2 ",
    /* punctuation and symbols */
    "enspace 2002 emspace 2003 thinspace 2009 figuredash 2012 endash 2013 emdash 2014 afii00208 2015 horizontalbar 2015 "
    "dblverticalbar 2016 underscoredbl 2017 quoteleft 2018 quoteright 2019 quotesinglbase 201A quotereversed 201B "
    "quotedblleft 201C quotedblright 201D quotedblbase 201E dagger 2020 daggerdbl 2021 bullet 2022 onedotenleader 2024 "
    "twodotenleader 2025 twodotleader 2025 ellipsis 2026 perthousand 2030 minute 2032 prime 2032 second 2033 "
    "guilsinglleft 2039 guilsinglright 203A exclamdbl 203C fraction 2044 foursuperior 2074 nsuperior 207F zeroinferior 2080 "
    "oneinferior 2081 twoinferior 2082 threeinferior 2083 fourinferior 2084 colonmonetary 20A1 franc 20A3 lira 20A4 "
    "peseta 20A7 dong 20AB Euro 20AC euro 20AC Ifraktur 2111 weierstrass 2118 Rfraktur 211C prescription 211E "
    "trademark 2122 estimated 212E aleph 2135 numero 2116 afii61352 2116 onethird 2153 twothirds 2154 oneeighth 215B "
    "threeeighths 215C fiveeighths 215D seveneighths 215E arrowleft 2190 arrowup 2191 arrowright 2192 arrowdown 2193 "
    "arrowboth 2194 arrowupdn 2195 arrowupdnbse 21A8 carriagereturn 21B5 arrowdblleft 21D0 arrowdblup 21D1 "
    "arrowdblright 21D2 arrowdbldown 21D3 arrowdblboth 21D4 arrownortheast 2197 arrowsoutheast 2198 arrownorthwest 2196 "
    "arrowsouthwest 2199 universal 2200 partialdiff 2202 existential 2203 emptyset 2205 increment 2206 gradient 2207 "
    "nabla 2207 element 2208 notelement 2209 suchthat 220B owner 220B product 220F coproduct 2210 summation 2211 minus 2212 "
    "minusplus 2213 asteriskmath 2217 ringoperator 2218 openbullet 2218 bulletoperator 2219 radical 221A proportional 221D "
    "infinity 221E orthogonal 221F angle 2220 divides 2223 bardbl 2225 parallel 2225 logicaland 2227 logicalor 2228 "
    "intersection 2229 union 222A integral 222B contintegral 222E therefore 2234 similar 223C similarequal 2243 "
    "congruent 2245 approxequal 2248 equivasymptotic 224D notequal 2260 equivalence 2261 lessequal 2264 greaterequal 2265 "
    "lessmuch 226A greatermuch 226B precedes 227A follows 227B propersubset 2282 propersuperset 2283 notsubset 2284 "
    "reflexsubset 2286 reflexsuperset 2287 unionmulti 228E circleplus 2295 circleminus 2296 circlemultiply 2297 "
    "circledivide 2298 circledot 2299 turnstileleft 22A2 turnstileright 22A3 latticetop 22A4 perpendicular 22A5 dotmath 22C5 "
    "diamondmath 22C4 house 2302 revlogicalnot 2310 ceilingleft 2308 ceilingright 2309 floorleft 230A floorright 230B "
    "integraltp 2320 integralbt 2321 angleleft 27E8 angleright 27E9 filledbox 25A0 blacksquare 25A0 H22073 25A1 square 25A1 "
    "H18543 25AA H18551 25AB filledrect 25AC triagup 25B2 triagrt 25BA triagdn 25BC triaglf 25C4 lozenge 25CA circle 25CB "
    "H18533 25CF invbullet 25D8 invcircle 25D9 smileface 263A invsmileface 263B sun 263C female 2640 male 2642 spade 2660 "
    "club 2663 heart 2665 diamond 2666 musicalnote 266A musicalnotedbl 266B ff FB00 fi FB01 fl FB02 ffi FB03 ffl FB04 "
    "slashlong 338 vector 20D7 lscript 2113 visiblespace 2423 star 22C6 check 2713 checkmark 2713 ",
    /* pieces of tall brackets in Symbol */
    "radicalex 203E arrowvertex 23D0 arrowhorizex 23AF registerserif AE copyrightserif A9 trademarkserif 2122 "
    "registersans AE copyrightsans A9 trademarksans 2122 parenlefttp 239B parenleftex 239C parenleftbt 239D "
    "bracketlefttp 23A1 bracketleftex 23A2 bracketleftbt 23A3 bracelefttp 23A7 braceleftmid 23A8 braceleftbt 23A9 "
    "braceex 23AA integralex 23AE parenrighttp 239E parenrightex 239F parenrightbt 23A0 bracketrighttp 23A4 "
    "bracketrightex 23A5 bracketrightbt 23A6 bracerighttp 23AB bracerightmid 23AC bracerightbt 23AD "
    /* the dingbats people actually use */
    "a1 2701 a2 2702 a4 260E a19 2713 a20 2714 a21 2715 a22 2716 a23 2717 a24 2718 a35 2605 a71 25CF a73 25A0 a74 274F "
    "a76 25B2 a77 25BC a78 25C6 a79 2756 a108 2767 a161 2192 a160 2794 ",
};

#define SLOTS 4096
static struct { const char *name; u32 len, cp; } table[SLOTS];
static INIT_ONCE once = INIT_ONCE_STATIC_INIT;

static u32 slot(const char *s, size_t n) { return (u32)(k_hash(s, n, 0) >> 20) % SLOTS; }

static BOOL CALLBACK fill(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o, (void)p, (void)c;
    for (int k = 0; k < K_COUNT(lists); k++) for (const char *s = lists[k]; *s;) {
        const char *sp = strchr(s, ' ');
        char *end;
        u32 cp = (u32)strtoul(sp + 1, &end, 16), i = slot(s, (size_t)(sp - s));
        while (table[i].name) i = (i + 1) % SLOTS;
        table[i].name = s;
        table[i].len = (u32)(sp - s);
        table[i].cp = cp;
        s = end + 1;
    }
    return TRUE;
}

static u32 lookup(const char *s, size_t n) {
    InitOnceExecuteOnce(&once, fill, NULL, NULL);
    for (u32 i = slot(s, n); table[i].name; i = (i + 1) % SLOTS)
        if (table[i].len == n && !memcmp(table[i].name, s, n)) return table[i].cp;
    return 0;
}

static int hex_value(const char *s, size_t n, u32 *v) {
    *v = 0;
    for (size_t i = 0; i < n; i++) {
        int c = s[i];
        if (c >= '0' && c <= '9') *v = *v << 4 | (u32)(c - '0');
        else if (c >= 'A' && c <= 'F') *v = *v << 4 | (u32)(c - 'A' + 10);
        else return 0;
    }
    return n > 0;
}

static u32 cyrillic(int n) { /* afii10017 and its neighbours, in alphabet order */
    static const u16 upper[14] = {0x490, 0x402, 0x403, 0x404, 0x405, 0x406, 0x407, 0x408, 0x409, 0x40A, 0x40B, 0x40C, 0x40E, 0};
    static const u16 lower[14] = {0x491, 0x452, 0x453, 0x454, 0x455, 0x456, 0x457, 0x458, 0x459, 0x45A, 0x45B, 0x45C, 0x45E, 0};
    if (n >= 10017 && n <= 10049) return n == 10023 ? 0x401 : 0x410u + (u32)(n - 10017 - (n > 10023));
    if (n >= 10065 && n <= 10097) return n == 10071 ? 0x451 : 0x430u + (u32)(n - 10065 - (n > 10071));
    if (n >= 10050 && n <= 10063) return upper[n - 10050];
    if (n >= 10098 && n <= 10111) return lower[n - 10098];
    return n == 10145 ? 0x40F : n == 10193 ? 0x45F : 0;
}

static u32 one(const char *s, size_t n) {
    u32 v;
    if (n == 1 && ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z'))) return (u32)*s;
    u32 cp = lookup(s, n);
    if (cp) return cp;
    if (n >= 7 && !memcmp(s, "uni", 3) && hex_value(s + 3, 4, &v)) return v;
    if (n >= 5 && n <= 7 && *s == 'u' && hex_value(s + 1, n - 1, &v)) return v <= 0x10FFFF ? v : 0;
    if (n == 9 && !memcmp(s, "afii", 4)) return cyrillic(atoi(s + 4));
    if (n > 5 && !memcmp(s + n - 5, "small", 5)) return one(s, n - 5); /* small capitals */
    if (n > 8 && !memcmp(s + n - 8, "oldstyle", 8)) return one(s, n - 8);
    return 0;
}

static size_t stem(const char *s) { /* "a.alt" is a kind of "a" */
    const char *dot = strchr(s, '.');
    return dot && dot != s ? (size_t)(dot - s) : strlen(s);
}

u32 glyph_unicode(const char *name) {
    size_t n = stem(name);
    const char *bar = memchr(name, '_', n);
    return one(name, bar && bar != name ? (size_t)(bar - name) : n);
}

int glyph_text(const char *name, char *out, int size) {
    size_t n = stem(name);
    int len = 0;
    if (n > 7 && !memcmp(name, "uni", 3) && (n - 3) % 4 == 0) { /* uniXXXXYYYY */
        for (size_t i = 3; i < n && len + 4 < size; i += 4) {
            u32 v;
            if (!hex_value(name + i, 4, &v)) break;
            len += k_utf8_put(out + len, v);
        }
        return len;
    }
    for (const char *s = name, *end = name + n; s < end && len + 4 < size;) {
        const char *bar = memchr(s, '_', (size_t)(end - s));
        size_t part = (size_t)((bar && bar != s ? bar : end) - s);
        u32 cp = one(s, part);
        if (cp) len += k_utf8_put(out + len, cp);
        s += part + 1;
    }
    return len;
}
