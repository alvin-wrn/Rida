/* Colours of the interface. A theme plugin is a JSON file naming them. */
#ifndef APP_THEME_H
#define APP_THEME_H

#include "kit/base.h"

/* X(name, dark value, light value) - the built-in values are the ones used when
 * a theme leaves a colour out, and the whole theme when none is installed. */
#define THEME_COLORS(X)                      \
    X(window, 0xFF141210, 0xFFEFEAE5)        \
    X(surface, 0xFF1C1917, 0xFFF8F5F1)       \
    X(raised, 0xFF272320, 0xFFFFFFFF)        \
    X(hover, 0xFF322D29, 0xFFEAE3DC)         \
    X(active, 0xFF3D3732, 0xFFDFD6CD)        \
    X(text, 0xFFEFE8E1, 0xFF2A2420)          \
    X(muted, 0xFFA0958B, 0xFF786C62)         \
    X(accent, 0xFFC37B52, 0xFFC37B52)        \
    X(accent_hover, 0xFFD18D65, 0xFFB36C44)  \
    X(on_accent, 0xFF1C110A, 0xFFFFFFFF)     \
    X(accent_soft, 0xFF3A2A20, 0xFFF1DDD0)   \
    X(danger, 0xFFD0503F, 0xFFC2402F)        \
    X(on_danger, 0xFFFFFFFF, 0xFFFFFFFF)     \
    X(shadow, 0xFF000000, 0xFF4A3A2E)        \
    X(desk, 0xFF100E0C, 0xFFE4DDD6)          \
    X(paper, 0xFF1C1917, 0xFFFFFDFA)         \
    X(paper_text, 0xFFDDD5CC, 0xFF241F1B)    \
    X(paper_link, 0xFFE09A70, 0xFFA2572E)    \
    X(selection, 0x66C37B52, 0x55C37B52)     \
    X(found, 0x66E0B050, 0x66E0B050)

typedef struct Theme {
    char id[64];
    int dark;
#define X(name, d, l) u32 name;
    THEME_COLORS(X)
#undef X
} Theme;

extern Theme theme;

void theme_builtin(int dark);
/* Loads theme.json of the installed theme; 0 leaves the current one. */
int theme_load(const char *id, const wchar_t *file);
int theme_parse(Theme *out, const char *json, size_t n);
int theme_color(const char *name, u32 *argb);

#endif
