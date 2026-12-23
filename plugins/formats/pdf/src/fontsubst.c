/* Chooses an installed font for one that is not embedded. */
#include "encoding.h"
#include "pdffont.h"

enum { FLAG_FIXED = 1, FLAG_SERIF = 2, FLAG_SCRIPT = 8, FLAG_ITALIC = 64, FLAG_BOLD = 1 << 18 };

static const char *skip_tag(const char *s) { /* "ABCDEF+Name" */
    for (int i = 0; i < 6; i++)
        if (s[i] < 'A' || s[i] > 'Z') return s;
    return s[6] == '+' ? s + 7 : s;
}

static int contains(const char *s, const char *word) {
    size_t n = strlen(word);
    for (; *s; s++)
        if (!k_strnicmp(s, word, n)) return 1;
    return 0;
}

int subst_special(const char *name) {
    name = skip_tag(name);
    if (!k_strnicmp(name, "Symbol", 6) && !contains(name, "Mono")) return ENC_SYMBOL;
    return contains(name, "Dingbats") ? ENC_DINGBATS : ENC_NONE;
}

/* "TrebuchetMS-BoldItalic" -> "Trebuchet MS" */
static void family_of(const char *s, char *out, size_t size) {
    size_t n = 0;
    for (const char *p = s; *p && *p != ',' && *p != '-' && n + 2 < size; p++) {
        int up = *p >= 'A' && *p <= 'Z';
        int prev_low = p > s && p[-1] >= 'a' && p[-1] <= 'z';
        if (up && prev_low) out[n++] = ' ';
        out[n++] = *p;
    }
    out[n] = 0;
    static const char *const tails[] = {" PSMT", " MT", " PS", "PSMT", "MT"};
    for (int i = 0; i < K_COUNT(tails); i++) {
        size_t t = strlen(tails[i]);
        if (n > t && !strcmp(out + n - t, tails[i])) {
            out[n - t] = 0;
            break;
        }
    }
}

Subst subst_find(const char *name, int flags) {
    static const struct { const char *word, *family; int exact; } known[] = {
        {"ArialNarrow", "Arial Narrow", 1}, {"Arial Narrow", "Arial Narrow", 1}, {"ArialBlack", "Arial Black", 1},
        {"Arial", "Arial", 1},              {"Helvetica", "Arial", 1},           {"CourierStd", "Courier New", 1},
        {"Courier", "Courier New", 1},      {"TimesNewRoman", "Times New Roman", 1}, {"Times", "Times New Roman", 1},
        {"Consol", "Consolas", 0},          {"Mono", "Courier New", 0},          {"Typewriter", "Courier New", 0},
        {"Garamond", "Times New Roman", 0}, {"Minion", "Times New Roman", 0},    {"Palatino", "Palatino Linotype", 1},
        {"BookAntiqua", "Palatino Linotype", 1}, {"Bookman", "Georgia", 0},      {"Schoolbook", "Georgia", 0},
        {"Century", "Times New Roman", 0},  {"Roman", "Times New Roman", 0},     {"Serif", "Times New Roman", 0},
        {"Myriad", "Segoe UI", 0},          {"Frutiger", "Segoe UI", 0},         {"Futura", "Arial", 0}};
    Subst s = {NULL, 0, 400, 0};
    char family[96];
    name = skip_tag(name);
    if (contains(name, "Bold") || contains(name, "Demi") || contains(name, "Heavy") || (flags > 0 && (flags & FLAG_BOLD)))
        s.weight = contains(name, "Semi") || contains(name, "Demi") ? 600 : 700;
    if (contains(name, "Black")) s.weight = 900;
    if (contains(name, "Light")) s.weight = 300;
    s.italic = contains(name, "Italic") || contains(name, "Oblique") || (flags > 0 && (flags & FLAG_ITALIC));

    family_of(name, family, sizeof(family));
    if (*family && (s.font = k_sysfont(family, s.weight, s.italic)) != NULL) {
        s.exact = 1;
        return s;
    }
    for (int i = 0; i < K_COUNT(known); i++) {
        if (!contains(name, known[i].word)) continue;
        s.font = k_sysfont(known[i].family, s.weight, s.italic);
        s.exact = known[i].exact;
        if (s.font) return s;
    }
    const char *generic = "Arial";
    if (flags > 0 && (flags & FLAG_FIXED)) generic = "Courier New";
    else if (flags > 0 && (flags & FLAG_SERIF)) generic = "Times New Roman";
    else if (flags > 0 && (flags & FLAG_SCRIPT)) generic = "Segoe Script";
    s.font = k_sysfont(generic, s.weight, s.italic);
    if (!s.font) s.font = k_sysfont("Segoe UI", s.weight, s.italic);
    return s;
}

const KFont *subst_glyph(const Subst *s, u32 cp, int *glyph) {
    *glyph = 0;
    if (!cp) return NULL;
    if (s->font && (*glyph = k_font_glyph(s->font, cp)) > 0) return s->font;
    const KFont *f = k_sysfont_for_char(cp, s->weight, s->italic);
    if (f) *glyph = k_font_glyph(f, cp);
    return f;
}
