#include "library/titles.h"

#include "kit/base.h"

#include <string.h>

static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (u8)c >= 0x80; }
static int digit(char c) { return c >= '0' && c <= '9'; }

/* The whole of it, with nothing after but a number: "Untitled-2". */
static int is_filler(const char *s) {
    static const char *const v[] = {
        "untitled", "sin t\xC3\xADtulo", "sin titulo", "no title", "title", "title page", "document", "documento", "new document", "djvu document", "pdf document",
        "presentation", "powerpoint presentation", "microsoft word", "microsoft powerpoint", "slide", "book", "ebook", "cover", "front cover", "cubierta", "portada", "front matter", "contents",
        "table of contents", "index", "published by", "scribd", "scan", "scanned document", "print", "unknown", "none", "null", "j2p and p2j ver",
    };
    for (int i = 0; i < K_COUNT(v); i++) {
        size_t n = strlen(v[i]);
        if (k_strnicmp(s, v[i], n)) continue;
        while (s[n] && !letter(s[n])) n++;
        if (!s[n]) return 1;
    }
    return 0;
}

static int is_file_name(const char *s) {
    static const char *const ends[] = {
        ".doc", ".docx", ".rtf", ".odt", ".wpd", ".txt", ".pdf", ".djvu", ".epub", ".xls", ".xlsx", ".ppt", ".pptx", ".indd", ".qxd", ".qxp", ".pmd", ".p65", ".fm",
        ".tex", ".dvi", ".ps", ".eps", ".cdr", ".psd", ".tif", ".tiff", ".bmp", ".png", ".jpg", ".jpeg", ".gif", ".htm", ".html",
    };
    int dots = 0;
    for (int i = 0; i < K_COUNT(ends); i++)
        if (k_ends_with_i(s, ends[i])) return 1;
    if (!k_strnicmp(s, "microsoft word - ", 17) || !k_strnicmp(s, "microsoft powerpoint - ", 23)) return 1;
    if (!k_strnicmp(s, "http://", 7) || !k_strnicmp(s, "https://", 8) || !k_strnicmp(s, "www.", 4) || !k_strnicmp(s, "file:", 5)) return 1;
    if (letter(s[0]) && s[1] == ':' && (s[2] == '\\' || s[2] == '/')) return 1;
    for (const char *p = s; *p; p++) {
        if (*p == ' ') return 0;
        dots += *p == '.' && letter(p[1]);
    }
    return dots >= 3; /* Words.Joined.By.Dots */
}

/* Letters and digits only, in small letters. */
static void bare(const char *s, char *out, size_t size) {
    size_t n = 0;
    for (; *s && n + 1 < size; s++)
        if (letter(*s) || digit(*s)) out[n++] = *s >= 'A' && *s <= 'Z' ? (char)(*s + 32) : *s;
    out[n] = 0;
}

/* "AFM" or "lop_final", in a file whose name says much more and does not have
 * that word. In other alphabets it may well be the title in its own language. */
static int is_code(const char *s, const char *file) {
    char a[400], b[800];
    int words = 0;
    for (const char *p = s; *p; p++)
        if (*p == ' ' || (u8)*p >= 0x80) return 0;
    for (const char *p = file; *p; p++) words += letter(*p) && (p == file || !(letter(p[-1]) || digit(p[-1]) || p[-1] == '\''));
    if (words < 3) return 0;
    bare(s, a, sizeof(a)), bare(file, b, sizeof(b));
    return !strstr(b, a);
}

int title_is_real(const char *title, const char *file) {
    char s[400];
    int letters = 0, others = 0;
    while (*title == ' ') title++;
    k_strlcpy(s, title, sizeof(s));
    size_t n = strlen(s);
    while (n && (u8)s[n - 1] <= ' ') s[--n] = 0;
    for (size_t i = 0; i < n; i++)
        if (letter(s[i])) letters++;
        else if ((u8)s[i] > ' ') others++;
    if (letters < 3 || others > letters) return 0;  /* a number, a date, a stamp */
    if (s[n - 1] == ':') return 0;                  /* the label of a form */
    return !is_filler(s) && !is_file_name(s) && !is_code(s, file);
}
