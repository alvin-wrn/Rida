/* Formulas inside a text. */
#include "kit/tex.h"

static int blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static const char *seek(const char *s, const char *end, const char *what) {
    size_t n = strlen(what);
    for (; s + n <= end; s++) {
        if (!strncmp(s, what, n)) return s;
        if (*s == '\\' && s + 1 < end) s++;
    }
    return NULL;
}

/* \begin{itemize} is LaTeX, but not a formula. */
static int mathematical(const char *name, size_t n) {
    static const char *const all[] = {"align", "matrix", "cases", "equation", "gather", "array", "split", "multline", "math"}; /* or with something more */
    for (int i = 0; i < K_COUNT(all); i++)
        for (size_t k = strlen(all[i]), at = 0; at + k <= n; at++)
            if (!strncmp(name + at, all[i], k)) return 1;
    return 0;
}

const char *k_tex_find(const char *s, const char *end, const char **a, const char **b, int *display) {
    if (end - s < 3) return NULL;
    *display = 0;
    *a = s + 2;
    if (*s == '\\') {
        if (s[1] == '(' || s[1] == '[') {
            *display = s[1] == '[';
            *b = seek(s + 2, end, s[1] == '(' ? "\\)" : "\\]");
            return *b ? *b + 2 : NULL;
        }
        if (end - s < 14 || strncmp(s, "\\begin{", 7)) return NULL;
        const char *z = memchr(s, '}', (size_t)(end - s));
        size_t n = z ? (size_t)(z - s) - 7 : 0;
        if (!n || n > 20 || !mathematical(s + 7, n)) return NULL;
        int deep = 0;
        *a = s;
        *display = 1;
        for (const char *p = s; p + n + 5 < end; p++) {
            if (*p != '\\') continue;
            if ((size_t)(end - p) > n + 7 && !strncmp(p, "\\begin{", 7) && !strncmp(p + 7, s + 7, n + 1)) deep++;
            else if (!strncmp(p, "\\end{", 5) && !strncmp(p + 5, s + 7, n + 1) && !--deep) return *b = p + n + 6;
            else if (p[1] == '\\') p++;
        }
        return NULL;
    }
    if (*s != '$') return NULL;
    if (s[1] == '$') {
        *display = 1;
        *b = seek(s + 2, end, "$$");
        return *b && *b > *a ? *b + 2 : NULL;
    }
    if (blank(s[1])) return NULL;
    *a = s + 1;
    int deep = 0;
    for (const char *p = s + 1; p < end; p++) {
        if (*p == '\\' && p + 1 < end) p++;
        else if (*p == '{') deep++;
        else if (*p == '}') deep -= deep > 0;
        else if (*p == '\n' && p + 1 < end && p[1] == '\n') return NULL;
        else if (*p == '$' && !deep) {
            if (blank(p[-1]) || (p + 1 < end && p[1] >= '0' && p[1] <= '9')) return NULL; /* it was money */
            *b = p;
            return p + 1;
        }
    }
    return NULL;
}
