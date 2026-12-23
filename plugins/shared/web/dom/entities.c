/* Named character references: the HTML 4 set plus the common HTML 5 ones. */
#include "web/dom/dom.h"

/* U+00A0 .. U+00FF, in order. */
static const char latin1[] =
    "nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr deg plusmn sup2 sup3 acute micro "
    "para middot cedil sup1 ordm raquo frac14 frac12 frac34 iquest Agrave Aacute Acirc Atilde Auml Aring AElig Ccedil "
    "Egrave Eacute Ecirc Euml Igrave Iacute Icirc Iuml ETH Ntilde Ograve Oacute Ocirc Otilde Ouml times Oslash Ugrave "
    "Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc atilde auml aring aelig ccedil egrave eacute ecirc euml "
    "igrave iacute icirc iuml eth ntilde ograve oacute ocirc otilde ouml divide oslash ugrave uacute ucirc uuml yacute "
    "thorn yuml ";
/* U+0391 .. U+03C9; '-' marks code points without a name. */
static const char greek[] =
    "Alpha Beta Gamma Delta Epsilon Zeta Eta Theta Iota Kappa Lambda Mu Nu Xi Omicron Pi Rho - Sigma Tau Upsilon Phi Chi "
    "Psi Omega - - - - - - - alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho "
    "sigmaf sigma tau upsilon phi chi psi omega ";

static const struct { const char *name; u16 cp; } others[] = {
    {"amp", 38}, {"lt", 60}, {"gt", 62}, {"quot", 34}, {"apos", 39}, {"AMP", 38}, {"LT", 60}, {"GT", 62}, {"QUOT", 34},
    {"OElig", 0x152}, {"oelig", 0x153}, {"Scaron", 0x160}, {"scaron", 0x161}, {"Yuml", 0x178}, {"fnof", 0x192},
    {"circ", 0x2C6}, {"tilde", 0x2DC}, {"thetasym", 0x3D1}, {"upsih", 0x3D2}, {"piv", 0x3D6}, {"ensp", 0x2002},
    {"emsp", 0x2003}, {"thinsp", 0x2009}, {"hairsp", 0x200A}, {"puncsp", 0x2008}, {"numsp", 0x2007}, {"zwnj", 0x200C},
    {"zwj", 0x200D}, {"lrm", 0x200E}, {"rlm", 0x200F}, {"hyphen", 0x2010}, {"ndash", 0x2013}, {"mdash", 0x2014},
    {"horbar", 0x2015}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"sbquo", 0x201A}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
    {"bdquo", 0x201E}, {"dagger", 0x2020}, {"Dagger", 0x2021}, {"bull", 0x2022}, {"hellip", 0x2026}, {"mldr", 0x2026},
    {"permil", 0x2030}, {"prime", 0x2032}, {"Prime", 0x2033}, {"lsaquo", 0x2039}, {"rsaquo", 0x203A}, {"oline", 0x203E},
    {"frasl", 0x2044}, {"NoBreak", 0x2060}, {"euro", 0x20AC}, {"image", 0x2111}, {"numero", 0x2116}, {"weierp", 0x2118},
    {"real", 0x211C}, {"trade", 0x2122}, {"alefsym", 0x2135}, {"frac13", 0x2153}, {"frac23", 0x2154}, {"frac18", 0x215B},
    {"larr", 0x2190}, {"uarr", 0x2191}, {"rarr", 0x2192}, {"darr", 0x2193}, {"harr", 0x2194}, {"crarr", 0x21B5},
    {"lArr", 0x21D0}, {"uArr", 0x21D1}, {"rArr", 0x21D2}, {"dArr", 0x21D3}, {"hArr", 0x21D4}, {"forall", 0x2200},
    {"part", 0x2202}, {"exist", 0x2203}, {"empty", 0x2205}, {"nabla", 0x2207}, {"isin", 0x2208}, {"notin", 0x2209},
    {"ni", 0x220B}, {"prod", 0x220F}, {"sum", 0x2211}, {"minus", 0x2212}, {"lowast", 0x2217}, {"radic", 0x221A},
    {"prop", 0x221D}, {"infin", 0x221E}, {"ang", 0x2220}, {"and", 0x2227}, {"or", 0x2228}, {"cap", 0x2229}, {"cup", 0x222A},
    {"int", 0x222B}, {"there4", 0x2234}, {"sim", 0x223C}, {"cong", 0x2245}, {"asymp", 0x2248}, {"ne", 0x2260},
    {"equiv", 0x2261}, {"le", 0x2264}, {"ge", 0x2265}, {"sub", 0x2282}, {"sup", 0x2283}, {"nsub", 0x2284}, {"sube", 0x2286},
    {"supe", 0x2287}, {"oplus", 0x2295}, {"otimes", 0x2297}, {"perp", 0x22A5}, {"sdot", 0x22C5}, {"lceil", 0x2308},
    {"rceil", 0x2309}, {"lfloor", 0x230A}, {"rfloor", 0x230B}, {"lang", 0x27E8}, {"rang", 0x27E9}, {"loz", 0x25CA},
    {"star", 0x2606}, {"starf", 0x2605}, {"spades", 0x2660}, {"clubs", 0x2663}, {"hearts", 0x2665}, {"diams", 0x2666},
    {"check", 0x2713}, {"cross", 0x2717}, {"squ", 0x25A1}, {"Amacr", 0x100}, {"amacr", 0x101}, {"Emacr", 0x112},
    {"emacr", 0x113}, {"Imacr", 0x12A}, {"imacr", 0x12B}, {"Omacr", 0x14C}, {"omacr", 0x14D}, {"Umacr", 0x16A},
    {"umacr", 0x16B}, {"Zcaron", 0x17D}, {"zcaron", 0x17E}, {"Ccaron", 0x10C}, {"ccaron", 0x10D}, {"Lstrok", 0x141},
    {"lstrok", 0x142}, {"inodot", 0x131}, {"fflig", 0xFB00}, {"filig", 0xFB01}, {"fllig", 0xFB02}, {"num", 35},
    {"excl", 33}, {"dollar", 36}, {"percnt", 37}, {"lpar", 40}, {"rpar", 41}, {"ast", 42}, {"plus", 43}, {"comma", 44},
    {"period", 46}, {"sol", 47}, {"colon", 58}, {"semi", 59}, {"equals", 61}, {"quest", 63}, {"commat", 64}, {"lsqb", 91},
    {"bsol", 92}, {"rsqb", 93}, {"lowbar", 95}, {"grave", 96}, {"lcub", 123}, {"verbar", 124}, {"rcub", 125}, {"Tab", 9},
    {"NewLine", 10}};

static u32 in_list(const char *list, u32 base, const char *name, size_t n) {
    for (const char *s = list; *s; base++) {
        const char *e = strchr(s, ' ');
        if ((size_t)(e - s) == n && !memcmp(s, name, n)) return base;
        s = e + 1;
    }
    return 0;
}

u32 web_entity(const char *name, size_t n) {
    if (n == 0 || n > 12) return 0;
    for (int i = 0; i < K_COUNT(others); i++)
        if (!strncmp(others[i].name, name, n) && !others[i].name[n]) return others[i].cp;
    if (n == 1) return 0;
    u32 cp = in_list(latin1, 0xA0, name, n);
    return cp ? cp : in_list(greek, 0x391, name, n);
}
