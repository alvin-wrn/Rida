#include "views/reading_style.h"

#include "core/paths.h"
#include "core/settings.h"

#include <math.h>
#include <stdio.h>

ReadingStyle style;

static u32 color_setting(const char *key, u32 fallback) {
    const char *s = setting(key, "");
    u32 v = 0;
    if (strlen(s) != 6) return fallback;
    for (; *s; s++) {
        int c = *s | 32;
        if (*s >= '0' && *s <= '9') v = v << 4 | (u32)(*s - '0');
        else if (c >= 'a' && c <= 'f') v = v << 4 | (u32)(c - 'a' + 10);
        else return fallback;
    }
    return 0xFF000000u | v;
}

void style_load(void) {
    style.sheet = K_CLAMP((int)setting_num("read.sheet", 0), 0, SHEETS - 1);
    style.paper = color_setting("read.paper", 0xFFE8F0E4);
    style.ink = color_setting("read.ink", 0xFF20301F);
    style.contrast = (float)setting_num("read.contrast", 0);
    style.dim = (float)setting_num("read.dim", 0);
    style.warmth = (float)setting_num("read.warmth", 0);
    style.spread = K_CLAMP((int)setting_num("read.spread", 0), 0, 2);
    style.paged = setting_num("read.paged", 0) != 0;
    style.sheets = setting_num("read.sheets", 0) != 0;
    k_strlcpy(style.font, setting("read.font", ""), sizeof(style.font));
    style.line_height = (float)setting_num("read.line_height", 0);
    style.margin = (float)setting_num("read.margin", 0);
    style.letter = (float)setting_num("read.letter", 0);
    style.word = (float)setting_num("read.word", 0);
    style.align = K_CLAMP((int)setting_num("read.align", 0), 0, 2);
    style.remember = setting_num("read.remember", 1) != 0;
    style.stats = setting_num("read.stats", 1) != 0;
}

void style_save(void) {
    char hex[8];
    setting_set_num("read.sheet", style.sheet);
    snprintf(hex, sizeof(hex), "%06X", style.paper & 0xFFFFFF);
    setting_set("read.paper", hex);
    snprintf(hex, sizeof(hex), "%06X", style.ink & 0xFFFFFF);
    setting_set("read.ink", hex);
    setting_set_num("read.contrast", (double)style.contrast);
    setting_set_num("read.dim", (double)style.dim);
    setting_set_num("read.warmth", (double)style.warmth);
    setting_set_num("read.spread", style.spread);
    setting_set_num("read.paged", style.paged);
    setting_set_num("read.sheets", style.sheets);
    setting_set("read.font", style.font[0] ? style.font : NULL);
    setting_set_num("read.line_height", (double)style.line_height);
    setting_set_num("read.margin", (double)style.margin);
    setting_set_num("read.letter", (double)style.letter);
    setting_set_num("read.word", (double)style.word);
    setting_set_num("read.align", style.align);
    setting_set_num("read.remember", style.remember);
    setting_set_num("read.stats", style.stats);
}

static float luma(u32 c) { return ((float)(c >> 16 & 255) * 0.3f + (float)(c >> 8 & 255) * 0.59f + (float)(c & 255) * 0.11f) / 255; }

void style_colors(int sheet, int reflow, u32 *paper, u32 *ink, u32 *link) {
    static const u32 table[SHEETS][3] = {{0, 0, 0},
                                         {0xFFFFFFFF, 0xFF1A1A1A, 0xFF9A4F28},
                                         {0xFFF4E8D0, 0xFF46341F, 0xFF9A4F28},
                                         {0xFF3A3A3C, 0xFFD6D6D8, 0xFFE0A27E},
                                         {0xFF000000, 0xFFA8A29A, 0xFFB87850},
                                         {0xFFFFFFFF, 0xFF000000, 0xFF7A2E00},
                                         {0, 0, 0}};
    if (sheet == SHEET_AUTO && reflow) *paper = theme.paper, *ink = theme.paper_text, *link = theme.paper_link;
    else if (sheet == SHEET_AUTO) *paper = 0xFFFFFFFF, *ink = 0xFF000000, *link = 0xFF9A4F28;
    else if (sheet == SHEET_CUSTOM) *paper = style.paper, *ink = style.ink, *link = ui_mix(style.ink, 0xFFC37B52, 0.7f);
    else *paper = table[sheet][0], *ink = table[sheet][1], *link = table[sheet][2];
}

/* The sheet for strong light always asks for more. */
static float sheet_contrast(int sheet, float c) { return K_CLAMP(c + (sheet == SHEET_SUN ? 0.5f : 0), 0, 1); }

/* For text laid out by us more contrast is simply a stronger ink. */
static u32 stronger(u32 ink, u32 paper) {
    return ui_mix(ink, luma(paper) > 0.5f ? 0xFF000000 : 0xFFFFFFFF, sheet_contrast(style.sheet, style.contrast));
}

void style_layout(RidaLayout *l) {
    static wchar_t *fonts;
    u32 paper, ink, link;
    if (!fonts) fonts = path_join(path_data_dir(), L"fonts");
    style_colors(style.sheet, 1, &paper, &ink, &link);
    l->bg = paper;
    l->fg = stronger(ink, paper);
    l->link = link;
    l->dark = luma(paper) < 0.5f;
    l->font_family = style.font[0] ? style.font : NULL;
    l->font_folder = fonts;
    l->line_height = style.line_height;
    l->margin = style.margin;
    l->align = style.align;
    l->letter_spacing = style.letter;
    l->word_spacing = style.word;
}

void style_tint(R r) {
    if (style.warmth > 0.01f) ui_fill(r, ui_alpha(0xFFFF7A18, style.warmth * 0.28f), 0);
    if (style.dim > 0.01f) ui_fill(r, ui_alpha(0xFF000000, style.dim * 0.75f), 0);
}

Recolor style_recolor(int reflow) {
    Recolor c = {0, 0xFFFFFFFF, 0xFF000000, 0};
    u32 link;
    if (reflow) return c; /* the plugin already draws with these colours */
    style_colors(style.sheet, 0, &c.paper, &c.ink, &link);
    c.contrast = sheet_contrast(style.sheet, style.contrast);
    c.on = style.sheet > SHEET_WHITE || c.contrast > 0;
    if (style.sheet == SHEET_WHITE) c.ink = 0xFF000000;
    return c;
}

void recolor_pixels(u32 *px, int n, const Recolor *c) {
    /* Pages are mostly paper and ink, so each channel goes from ink (0) to
     * paper (255). On dark paper lightness is turned around first in a way that
     * keeps the hue: a red line stays red instead of becoming cyan. */
    int dark = luma(c->paper) < luma(c->ink);
    float k = 1 + c->contrast * 2.2f;
    u8 curve[256], out[3][256];
    for (int i = 0; i < 256; i++) {
        /* the pivot is high: faint grey text gets darker and paper stays */
        float v = ((float)i - 170) * k + 170;
        curve[i] = c->contrast > 0 ? (u8)K_CLAMP(v, 0, 255) : (u8)i;
        for (int s = 0; s < 3; s++) {
            int p = (int)(c->paper >> s * 8 & 255), q = (int)(c->ink >> s * 8 & 255);
            out[s][i] = (u8)(dark ? p + (q - p) * i / 255 : q + (p - q) * i / 255);
        }
    }
    u32 last = 0xFFFFFFFF, made = c->paper | 0xFF000000u; /* long runs of the same colour */
    for (int i = 0; i < n; i++) {
        u32 v = px[i];
        if (v != last) {
            int b = curve[v & 255], g = curve[v >> 8 & 255], r = curve[v >> 16 & 255];
            if (dark) {
                int turn = 255 - K_MAX(b, K_MAX(g, r)) - K_MIN(b, K_MIN(g, r));
                b = K_CLAMP(b + turn, 0, 255), g = K_CLAMP(g + turn, 0, 255), r = K_CLAMP(r + turn, 0, 255);
            }
            last = v;
            made = 0xFF000000u | (u32)out[2][r] << 16 | (u32)out[1][g] << 8 | out[0][b];
        }
        px[i] = made;
    }
}
