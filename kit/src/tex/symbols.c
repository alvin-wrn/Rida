/* The names of LaTeX that stand for one character. */
#include "kit/tex.h"

/* in the tables, what is not said is 0 */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

static const TexSymbol symbols[] = {
    /* Greek */
    {"alpha", 0x3B1}, {"beta", 0x3B2}, {"gamma", 0x3B3}, {"delta", 0x3B4}, {"epsilon", 0x3F5}, {"varepsilon", 0x3B5}, {"zeta", 0x3B6}, {"eta", 0x3B7},
    {"theta", 0x3B8}, {"vartheta", 0x3D1}, {"iota", 0x3B9}, {"kappa", 0x3BA}, {"varkappa", 0x3F0}, {"lambda", 0x3BB}, {"mu", 0x3BC}, {"nu", 0x3BD},
    {"xi", 0x3BE}, {"omicron", 0x3BF}, {"pi", 0x3C0}, {"varpi", 0x3D6}, {"rho", 0x3C1}, {"varrho", 0x3F1}, {"sigma", 0x3C3}, {"varsigma", 0x3C2},
    {"tau", 0x3C4}, {"upsilon", 0x3C5}, {"phi", 0x3D5}, {"varphi", 0x3C6}, {"chi", 0x3C7}, {"psi", 0x3C8}, {"omega", 0x3C9},
    {"Gamma", 0x393}, {"Delta", 0x394}, {"Theta", 0x398}, {"Lambda", 0x39B}, {"Xi", 0x39E}, {"Pi", 0x3A0}, {"Sigma", 0x3A3}, {"Upsilon", 0x3A5},
    {"Phi", 0x3A6}, {"Psi", 0x3A8}, {"Omega", 0x3A9},
    /* signs */
    {"partial", 0x2202}, {"nabla", 0x2207}, {"infty", 0x221E}, {"hbar", 0x210F}, {"hslash", 0x210F}, {"ell", 0x2113}, {"wp", 0x2118}, {"Re", 0x211C}, {"Im", 0x2111},
    {"aleph", 0x2135}, {"beth", 0x2136}, {"gimel", 0x2137}, {"daleth", 0x2138}, {"digamma", 0x3DD}, {"eth", 0xF0}, {"lozenge", 0x25CA}, {"blacktriangle", 0x25B2}, {"triangledown", 0x25BD}, {"sphericalangle", 0x2222}, {"diagup", 0x2571}, {"diagdown", 0x2572}, {"ulcorner", 0x231C, C_OPEN}, {"urcorner", 0x231D, C_CLOSE}, {"llcorner", 0x231E, C_OPEN}, {"lrcorner", 0x231F, C_CLOSE}, {"forall", 0x2200}, {"exists", 0x2203}, {"nexists", 0x2204}, {"emptyset", 0x2205}, {"varnothing", 0x2205}, {"neg", 0xAC}, {"lnot", 0xAC},
    {"top", 0x22A4}, {"bot", 0x22A5}, {"angle", 0x2220}, {"measuredangle", 0x2221}, {"triangle", 0x25B3}, {"square", 0x25A1}, {"Box", 0x25A1}, {"blacksquare", 0x25A0},
    {"qed", 0x25A1}, {"prime", 0x2032}, {"degree", 0xB0}, {"surd", 0x221A}, {"imath", 0x131}, {"jmath", 0x237}, {"complement", 0x2201}, {"mho", 0x2127}, {"ohm", 0x3A9},
    {"ldots", 0x2026, C_INNER}, {"dots", 0x2026, C_INNER}, {"dotsc", 0x2026, C_INNER}, {"cdots", 0x22EF, C_INNER}, {"dotsb", 0x22EF, C_INNER}, {"dotsm", 0x22EF, C_INNER},
    {"dotsi", 0x22EF, C_INNER}, {"vdots", 0x22EE}, {"ddots", 0x22F1, C_INNER}, {"checkmark", 0x2713}, {"dagger", 0x2020, C_BIN}, {"ddagger", 0x2021, C_BIN},
    {"S", 0xA7}, {"P", 0xB6}, {"pounds", 0xA3}, {"euro", 0x20AC}, {"copyright", 0xA9}, {"clubsuit", 0x2663}, {"diamondsuit", 0x2662}, {"heartsuit", 0x2661}, {"spadesuit", 0x2660},
    {"sharp", 0x266F}, {"flat", 0x266D}, {"natural", 0x266E}, {"bigstar", 0x2605}, {"backslash", '\\'}, {"vert", '|'}, {"Vert", 0x2016}, {"|", 0x2016},
    {"AA", 0xC5}, {"aa", 0xE5}, {"ss", 0xDF}, {"ae", 0xE6}, {"oe", 0x153}, {"o", 0xF8}, {"O", 0xD8}, {"i", 0x131}, {"colon", ':', C_PUNCT},
    /* large operators */
    {"sum", 0x2211, C_OP, 2}, {"prod", 0x220F, C_OP, 2}, {"coprod", 0x2210, C_OP, 2}, {"int", 0x222B, C_OP, 1}, {"smallint", 0x222B, C_OP}, {"iint", 0x222C, C_OP, 1}, {"iiint", 0x222D, C_OP, 1},
    {"iiiint", 0x2A0C, C_OP, 1}, {"oint", 0x222E, C_OP, 1}, {"oiint", 0x222F, C_OP, 1}, {"oiiint", 0x2230, C_OP, 1}, {"bigcup", 0x22C3, C_OP, 2}, {"bigcap", 0x22C2, C_OP, 2}, {"bigsqcup", 0x2A06, C_OP, 2},
    {"bigvee", 0x22C1, C_OP, 2}, {"bigwedge", 0x22C0, C_OP, 2}, {"bigoplus", 0x2A01, C_OP, 2}, {"bigotimes", 0x2A02, C_OP, 2}, {"bigodot", 0x2A00, C_OP, 2}, {"biguplus", 0x2A04, C_OP, 2},
    /* operations */
    {"pm", 0xB1, C_BIN}, {"mp", 0x2213, C_BIN}, {"times", 0xD7, C_BIN}, {"div", 0xF7, C_BIN}, {"cdot", 0x22C5, C_BIN}, {"centerdot", 0x22C5, C_BIN}, {"cdotp", 0x22C5, C_PUNCT}, {"ast", 0x2217, C_BIN}, {"star", 0x22C6, C_BIN},
    {"circ", 0x2218, C_BIN}, {"bullet", 0x2219, C_BIN}, {"cap", 0x2229, C_BIN}, {"cup", 0x222A, C_BIN}, {"uplus", 0x228E, C_BIN}, {"sqcap", 0x2293, C_BIN}, {"sqcup", 0x2294, C_BIN},
    {"vee", 0x2228, C_BIN}, {"lor", 0x2228, C_BIN}, {"wedge", 0x2227, C_BIN}, {"land", 0x2227, C_BIN}, {"setminus", 0x2216, C_BIN}, {"smallsetminus", 0x2216, C_BIN}, {"wr", 0x2240, C_BIN},
    {"diamond", 0x22C4, C_BIN}, {"oplus", 0x2295, C_BIN}, {"ominus", 0x2296, C_BIN}, {"otimes", 0x2297, C_BIN}, {"oslash", 0x2298, C_BIN}, {"odot", 0x2299, C_BIN}, {"amalg", 0x2A3F, C_BIN},
    {"ltimes", 0x22C9, C_BIN}, {"rtimes", 0x22CA, C_BIN}, {"dotplus", 0x2214, C_BIN}, {"bigcirc", 0x25EF, C_BIN}, {"boxminus", 0x229F, C_BIN}, {"boxdot", 0x22A1, C_BIN}, {"curlyvee", 0x22CE, C_BIN}, {"curlywedge", 0x22CF, C_BIN}, {"Cup", 0x22D3, C_BIN}, {"Cap", 0x22D2, C_BIN}, {"intercal", 0x22BA, C_BIN}, {"boxplus", 0x229E, C_BIN}, {"boxtimes", 0x22A0, C_BIN}, {"barwedge", 0x22BC, C_BIN}, {"veebar", 0x22BB, C_BIN},
    {"triangleleft", 0x25C3, C_BIN}, {"triangleright", 0x25B9, C_BIN}, {"bigtriangleup", 0x25B3, C_BIN}, {"bigtriangledown", 0x25BD, C_BIN},
    /* relations */
    {"le", 0x2264, C_REL}, {"leq", 0x2264, C_REL}, {"leqslant", 0x2A7D, C_REL}, {"ge", 0x2265, C_REL}, {"geq", 0x2265, C_REL}, {"geqslant", 0x2A7E, C_REL}, {"lt", '<', C_REL}, {"gt", '>', C_REL},
    {"ll", 0x226A, C_REL}, {"gg", 0x226B, C_REL}, {"lll", 0x22D8, C_REL}, {"ggg", 0x22D9, C_REL}, {"ne", 0x2260, C_REL}, {"neq", 0x2260, C_REL}, {"equiv", 0x2261, C_REL}, {"sim", 0x223C, C_REL}, {"nsim", 0x2241, C_REL},
    {"simeq", 0x2243, C_REL}, {"approx", 0x2248, C_REL}, {"thickapprox", 0x2248, C_REL}, {"approxeq", 0x224A, C_REL}, {"cong", 0x2245, C_REL}, {"ncong", 0x2247, C_REL}, {"asymp", 0x224D, C_REL}, {"doteq", 0x2250, C_REL},
    {"triangleq", 0x225C, C_REL}, {"coloneqq", 0x2254, C_REL}, {"coloneq", 0x2254, C_REL}, {"eqqcolon", 0x2255, C_REL}, {"propto", 0x221D, C_REL}, {"varpropto", 0x221D, C_REL}, {"lesssim", 0x2272, C_REL}, {"gtrsim", 0x2273, C_REL},
    {"lessgtr", 0x2276, C_REL}, {"nless", 0x226E, C_REL}, {"ngtr", 0x226F, C_REL}, {"nleq", 0x2270, C_REL}, {"ngeq", 0x2271, C_REL}, {"prec", 0x227A, C_REL}, {"succ", 0x227B, C_REL}, {"preceq", 0x2AAF, C_REL}, {"succeq", 0x2AB0, C_REL},
    {"in", 0x2208, C_REL}, {"notin", 0x2209, C_REL}, {"ni", 0x220B, C_REL}, {"subset", 0x2282, C_REL}, {"supset", 0x2283, C_REL}, {"subseteq", 0x2286, C_REL}, {"supseteq", 0x2287, C_REL}, {"subsetneq", 0x228A, C_REL}, {"supsetneq", 0x228B, C_REL},
    {"nsubseteq", 0x2288, C_REL}, {"sqsubseteq", 0x2291, C_REL}, {"sqsupseteq", 0x2292, C_REL}, {"mid", 0x2223, C_REL}, {"nmid", 0x2224, C_REL}, {"parallel", 0x2225, C_REL}, {"nparallel", 0x2226, C_REL}, {"perp", 0x22A5, C_REL},
    {"vdash", 0x22A2, C_REL}, {"dashv", 0x22A3, C_REL}, {"models", 0x22A8, C_REL}, {"vDash", 0x22A8, C_REL}, {"Vdash", 0x22A9, C_REL}, {"bowtie", 0x22C8, C_REL}, {"smile", 0x2323, C_REL}, {"frown", 0x2322, C_REL},
    {"nsupseteq", 0x2289, C_REL}, {"sqsubset", 0x228F, C_REL}, {"sqsupset", 0x2290, C_REL}, {"subseteqq", 0x2AC5, C_REL}, {"supseteqq", 0x2AC6, C_REL}, {"lesseqgtr", 0x22DA, C_REL}, {"gtreqless", 0x22DB, C_REL}, {"gtrless", 0x2277, C_REL}, {"nprec", 0x2280, C_REL}, {"nsucc", 0x2281, C_REL}, {"precsim", 0x227E, C_REL}, {"succsim", 0x227F, C_REL}, {"leqq", 0x2266, C_REL}, {"geqq", 0x2267, C_REL}, {"backsim", 0x223D, C_REL}, {"eqsim", 0x2242, C_REL}, {"bumpeq", 0x224F, C_REL}, {"doteqdot", 0x2251, C_REL}, {"nvdash", 0x22AC, C_REL}, {"nvDash", 0x22AD, C_REL}, {"owns", 0x220B, C_REL}, {"shortmid", 0x2223, C_REL}, {"shortparallel", 0x2225, C_REL},
    {"therefore", 0x2234, C_REL}, {"because", 0x2235, C_REL}, {"between", 0x226C, C_REL}, {"trianglelefteq", 0x22B4, C_REL}, {"trianglerighteq", 0x22B5, C_REL}, {"vartriangleleft", 0x22B2, C_REL}, {"vartriangleright", 0x22B3, C_REL},
    /* arrows */
    {"to", 0x2192, C_REL}, {"rightarrow", 0x2192, C_REL}, {"gets", 0x2190, C_REL}, {"leftarrow", 0x2190, C_REL}, {"leftrightarrow", 0x2194, C_REL}, {"Rightarrow", 0x21D2, C_REL}, {"Leftarrow", 0x21D0, C_REL},
    {"Leftrightarrow", 0x21D4, C_REL}, {"implies", 0x27F9, C_REL}, {"impliedby", 0x27F8, C_REL}, {"iff", 0x27FA, C_REL}, {"longrightarrow", 0x27F6, C_REL}, {"longleftarrow", 0x27F5, C_REL}, {"longleftrightarrow", 0x27F7, C_REL},
    {"Longrightarrow", 0x27F9, C_REL}, {"Longleftarrow", 0x27F8, C_REL}, {"Longleftrightarrow", 0x27FA, C_REL}, {"mapsto", 0x21A6, C_REL}, {"longmapsto", 0x27FC, C_REL}, {"hookrightarrow", 0x21AA, C_REL}, {"hookleftarrow", 0x21A9, C_REL},
    {"uparrow", 0x2191, C_REL}, {"downarrow", 0x2193, C_REL}, {"updownarrow", 0x2195, C_REL}, {"Uparrow", 0x21D1, C_REL}, {"Downarrow", 0x21D3, C_REL}, {"Updownarrow", 0x21D5, C_REL}, {"nearrow", 0x2197, C_REL}, {"searrow", 0x2198, C_REL},
    {"swarrow", 0x2199, C_REL}, {"nwarrow", 0x2196, C_REL}, {"rightharpoonup", 0x21C0, C_REL}, {"rightharpoondown", 0x21C1, C_REL}, {"leftharpoonup", 0x21BC, C_REL}, {"leftharpoondown", 0x21BD, C_REL}, {"rightleftharpoons", 0x21CC, C_REL},
    {"leftrightharpoons", 0x21CB, C_REL}, {"rightleftarrows", 0x21C4, C_REL}, {"rightrightarrows", 0x21C9, C_REL}, {"rightsquigarrow", 0x21DD, C_REL}, {"leadsto", 0x21DD, C_REL}, {"circlearrowleft", 0x21BA, C_REL}, {"circlearrowright", 0x21BB, C_REL},
    {"nrightarrow", 0x219B, C_REL}, {"nleftarrow", 0x219A, C_REL}, {"nRightarrow", 0x21CF, C_REL}, {"twoheadrightarrow", 0x21A0, C_REL}, {"leftleftarrows", 0x21C7, C_REL}, {"upuparrows", 0x21C8, C_REL}, {"downdownarrows", 0x21CA, C_REL}, {"leftrightarrows", 0x21C6, C_REL}, {"curvearrowleft", 0x21B6, C_REL}, {"curvearrowright", 0x21B7, C_REL}, {"dashrightarrow", 0x21E2, C_REL}, {"nLeftarrow", 0x21CD, C_REL}, {"nLeftrightarrow", 0x21CE, C_REL}, {"upharpoonright", 0x21BE, C_REL}, {"upharpoonleft", 0x21BF, C_REL}, {"restriction", 0x21BE, C_REL},
    /* what goes around */
    {"{", '{', C_OPEN}, {"}", '}', C_CLOSE}, {"lbrace", '{', C_OPEN}, {"rbrace", '}', C_CLOSE}, {"lbrack", '[', C_OPEN}, {"rbrack", ']', C_CLOSE}, {"lparen", '(', C_OPEN}, {"rparen", ')', C_CLOSE},
    {"langle", 0x27E8, C_OPEN}, {"rangle", 0x27E9, C_CLOSE}, {"lfloor", 0x230A, C_OPEN}, {"rfloor", 0x230B, C_CLOSE}, {"lceil", 0x2308, C_OPEN}, {"rceil", 0x2309, C_CLOSE}, {"lvert", '|', C_OPEN}, {"rvert", '|', C_CLOSE},
    {"lVert", 0x2016, C_OPEN}, {"rVert", 0x2016, C_CLOSE}, {"llbracket", 0x27E6, C_OPEN}, {"rrbracket", 0x27E7, C_CLOSE}, {"lgroup", '(', C_OPEN}, {"rgroup", ')', C_CLOSE},
    {"$", '$'}, {"%", '%'}, {"&", '&'}, {"#", '#'}, {"_", '_'}};

const TexSymbol *k_tex_symbol(const char *name) {
    for (int i = 0; i < K_COUNT(symbols); i++)
        if (!strcmp(symbols[i].name, name)) return &symbols[i];
    return NULL;
}

TexClass k_tex_class(u32 cp, int *large) {
    *large = 0;
    if (cp < 0x80) {
        if (strchr("+-*", (int)cp)) return C_BIN;
        if (strchr("=<>:", (int)cp)) return C_REL;
        if (strchr("([{", (int)cp)) return C_OPEN;
        if (strchr(")]}!?", (int)cp)) return C_CLOSE;
        return cp == ',' || cp == ';' ? C_PUNCT : C_ORD;
    }
    for (int i = 0; i < K_COUNT(symbols); i++) {
        if (symbols[i].cp != cp) continue;
        *large = symbols[i].large;
        return (TexClass)symbols[i].cls;
    }
    return C_ORD;
}
