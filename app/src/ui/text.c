/* Text of the interface: measuring, one-line and wrapped drawing. */
#include "formula/formula.h"
#include "render/atlas.h"
#include "ui/ui.h"

#include <math.h>

const UiFont FONT_TITLE = {24, 600, 0, 0}, FONT_HEADING = {17, 600, 0, 0}, FONT_BODY = {14, 400, 0, 0}, FONT_STRONG = {14, 600, 0, 0},
             FONT_SMALL = {12.5f, 400, 0, 0}, FONT_MONO = {13, 400, 1, 0};

static const KFont *cache[5]; /* usual, bold, monospaced, and the two first in italics */
static char family[80];

/* Letters are what makes a font fit for this: many only have symbols. */
int ui_font(const char *name) {
    const KFont *k = *name ? k_sysfont(name, 400, 0) : NULL;
    int good = k != NULL;
    for (const char *s = "aeinorstEALR0123456789"; good && *s; s++) good = k_font_glyph(k, (u32)*s) > 0;
    k_strlcpy(family, good ? name : "", sizeof(family));
    cache[0] = cache[1] = cache[3] = cache[4] = NULL;
    ui_redraw();
    return good;
}

static const KFont *face(UiFont f) {
    int i = f.mono ? 2 : (f.weight >= 600) + 3 * (f.italic != 0), lean = i > 2;
    if (!cache[i] && !f.mono && *family) cache[i] = k_sysfont(family, f.weight, lean);
    if (!cache[i]) cache[i] = k_sysfont(f.mono ? "Consolas" : "Segoe UI", f.weight, lean);
    if (!cache[i]) cache[i] = k_sysfont("Arial", f.weight, lean);
    if (!cache[i]) cache[i] = k_sysfont_for_char('a', 400, 0);
    return cache[i];
}

/* Fallback lookups walk many fonts, so their results are remembered. */
static const KFont *font_for(const KFont *base, u32 cp, int weight, int *glyph) {
    static struct { u32 cp; int weight; const KFont *f; } memo[512];
    *glyph = base ? k_font_glyph(base, cp) : 0;
    if (*glyph || cp < 0x250) return base;
    u32 i = (cp * 31u + (u32)weight) % K_COUNT(memo);
    if (memo[i].cp != cp || memo[i].weight != weight) {
        memo[i].cp = cp;
        memo[i].weight = weight;
        memo[i].f = k_sysfont_for_char(cp, weight, 0);
    }
    if (!memo[i].f) return base;
    *glyph = k_font_glyph(memo[i].f, cp);
    return memo[i].f;
}

typedef struct Cursor {
    const KFont *base, *prev;
    int prev_glyph;
    float x;
} Cursor;

/* Advances over one character; returns where its glyph starts. */
static float step(Cursor *c, u32 cp, UiFont f, const KFont **font, int *glyph) {
    *font = font_for(c->base, cp, f.weight, glyph);
    if (!*font) return c->x;
    if (*font == c->prev) c->x += k_font_kern(*font, c->prev_glyph, *glyph) * f.size;
    float at = c->x;
    c->x += k_font_advance(*font, *glyph) * f.size;
    c->prev = *font;
    c->prev_glyph = *glyph;
    return at;
}

float ui_text_width_n(const char *s, size_t n, UiFont f) {
    Cursor c = {face(f), NULL, 0, 0};
    const char *end = s + n;
    while (s < end && *s) {
        const KFont *k;
        int g;
        step(&c, k_utf8_next(&s, end), f, &k, &g);
    }
    return c.x;
}

float ui_text_width(const char *s, UiFont f) { return ui_text_width_n(s, strlen(s), f); }
float ui_line_height(UiFont f) { return floorf(f.size * 1.45f + 0.5f); }

static GfxQuad glyphs(u32 color) {
    R clip = ui_clip();
    GfxQuad q;
    memset(&q, 0, sizeof(q));
    q.clip[0] = floorf(clip.x * ui.scale + 0.5f);
    q.clip[1] = floorf(clip.y * ui.scale + 0.5f);
    q.clip[2] = floorf((clip.x + clip.w) * ui.scale + 0.5f);
    q.clip[3] = floorf((clip.y + clip.h) * ui.scale + 0.5f);
    q.color = color;
    q.kind = QUAD_GLYPH;
    return q;
}

/* All in physical pixels. */
static void put(GfxQuad *q, GfxTexture *t, const KFont *k, int g, float size, float at, float by) {
    float px = floorf(at * 4 + 0.5f) / 4, whole = floorf(px);
    const AtlasItem *it = atlas_glyph(k, g, size, (int)((px - whole) * 4 + 0.5f));
    if (!it->w || !it->h) return;
    q->x = whole + (float)it->ox;
    q->y = floorf(by + 0.5f) + (float)it->oy;
    q->w = (float)it->w;
    q->h = (float)it->h;
    q->u0 = (float)it->x / (float)t->w;
    q->v0 = (float)it->y / (float)t->h;
    q->u1 = (float)(it->x + it->w) / (float)t->w;
    q->v1 = (float)(it->y + it->h) / (float)t->h;
    gfx_push(&ui.frame, q, t);
}

static void draw(float x, float baseline, const char *s, size_t n, UiFont f, u32 color) {
    Cursor c = {face(f), NULL, 0, 0};
    const char *end = s + n;
    GfxTexture *t = atlas_texture();
    if (!t) return;
    GfxQuad q = glyphs(color);
    while (s < end && *s) {
        const KFont *k;
        int g;
        float at = (x + step(&c, k_utf8_next(&s, end), f, &k, &g)) * ui.scale;
        if (!k) continue;
        if (at > q.clip[2]) break;
        put(&q, t, k, g, f.size * ui.scale, at, baseline * ui.scale);
    }
}

void ui_formula(const Formula *f, float x, float y, u32 color) {
    GfxTexture *t = atlas_texture();
    R clip = ui_clip();
    if (!t || !ui_visible(r_make(x, y - f->asc - 1, f->w + 1, f->asc + f->desc + 2))) return;
    GfxQuad q = glyphs(color);
    y = floorf(y * ui.scale + 0.5f) / ui.scale; /* so that the parts keep their distances */
    for (int i = 0; i < f->n; i++) {
        const FormulaMark *m = &f->v[i];
        if (m->font && x + m->x < clip.x + clip.w && x + m->x + m->size * 3 > clip.x) put(&q, t, m->font, m->glyph, m->size * ui.scale, (x + m->x) * ui.scale, (y + m->y) * ui.scale);
        else if (!m->font) ui_fill(r_make(x + m->x, y + m->y, K_MAX(m->w, 1 / ui.scale), K_MAX(m->h, 1 / ui.scale)), color, 0);
    }
}

/* Centres the capitals, which looks better than centring the line box. */
static float baseline(R r, UiFont f) {
    const KFont *k = face(f);
    float cap = k ? k_font_metrics(k)->cap_height : 0.7f;
    return r.y + (r.h + cap * f.size) / 2;
}

/* Longest prefix, in whole characters, no wider than w. */
static size_t fitting(const char *s, size_t n, UiFont f, float w) {
    Cursor c = {face(f), NULL, 0, 0};
    const char *p = s, *end = s + n;
    while (p < end && *p) {
        const char *q = p;
        const KFont *k;
        int g;
        step(&c, k_utf8_next(&q, end), f, &k, &g);
        if (c.x > w) break;
        p = q;
    }
    return (size_t)(p - s);
}

void ui_text(R r, const char *s, UiFont f, u32 color, UiAlign align) {
    if (!s || !*s || !ui_visible(r)) return;
    size_t n = strlen(s);
    float w = ui_text_width_n(s, n, f), y = baseline(r, f);
    if (w > r.w + 0.5f) {
        float dots = ui_text_width("\xE2\x80\xA6", f);
        n = fitting(s, n, f, r.w - dots);
        while (n && s[n - 1] == ' ') n--;
        draw(r.x, y, s, n, f, color);
        draw(r.x + ui_text_width_n(s, n, f), y, "\xE2\x80\xA6", 3, f, color);
        return;
    }
    if (align == UI_CENTER) r.x += (r.w - w) / 2;
    else if (align == UI_RIGHT) r.x += r.w - w;
    draw(r.x, y, s, n, f, color);
}

static int breaks_anywhere(u32 cp) { return cp >= 0x2E80 && cp < 0xFF60 && cp != 0x3001 && cp != 0x3002; }

/* Length of the next line, and where the one after it starts. */
static size_t next_line(const char *s, UiFont f, float w, const char **rest) {
    Cursor c = {face(f), NULL, 0, 0};
    const char *p = s, *brk = NULL, *brk_next = NULL;
    while (*p && *p != '\n') {
        const char *q = p;
        const KFont *k;
        int g;
        u32 cp = k_utf8_next(&q, NULL);
        if (cp == ' ') brk = p, brk_next = q;
        else if (breaks_anywhere(cp) && p > s) brk = brk_next = p;
        step(&c, cp, f, &k, &g);
        if (c.x > w && p > s && cp != ' ') {
            if (!brk) brk = brk_next = p;
            *rest = brk_next;
            return (size_t)(brk - s);
        }
        p = q;
    }
    *rest = *p ? p + 1 : p;
    return (size_t)(p - s);
}

static float wrap(R r, const char *s, UiFont f, u32 color, int max_lines, int paint) {
    float lh = ui_line_height(f), y = r.y;
    int lines = 0;
    while (s && *s) {
        const char *rest;
        size_t n = next_line(s, f, r.w, &rest);
        lines++;
        R line = r_make(r.x, y, r.w, lh);
        int last = max_lines && lines == max_lines;
        if (paint && ui_visible(line)) {
            if (last && *rest) ui_text(line, s, f, color, UI_LEFT);
            else draw(r.x, baseline(line, f), s, n, f, color);
        }
        y += lh;
        if (last) break;
        s = rest;
    }
    return y - r.y;
}

size_t ui_text_break(const char *s, UiFont f, float w, const char **rest) { return next_line(s, f, w, rest); }
void ui_text_n(R r, const char *s, size_t n, UiFont f, u32 color) {
    if (n && ui_visible(r)) draw(r.x, baseline(r, f), s, n, f, color);
}
float ui_text_wrap(R r, const char *s, UiFont f, u32 color, int max_lines) { return wrap(r, s, f, color, max_lines, 1); }
float ui_text_measure(float w, const char *s, UiFont f, int max_lines) {
    return wrap(r_make(0, 0, w, 0), s, f, 0, max_lines, 0);
}
