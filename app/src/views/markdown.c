/*
 * Markdown for the presentation pages of add-ons: headings, paragraphs, lists,
 * quotes, code, images, and bold, code and links inside a line.
 */
#include "core/jobs.h"
#include "platform/fetch.h"
#include "platform/shell.h"
#include "ui/ui.h"
#include "views/views.h"

#include <math.h>

/* ---- pictures ---- */

typedef struct Picture {
    char *url;
    GfxTexture *tex;
    u32 generation;
    int state; /* 0 free, 1 loading, 2 ready, 3 failed */
} Picture;
static Picture pictures[16];
static int next_picture;

typedef struct Load { char *url; KImage *im; } Load;

static void load_work(void *arg) {
    Load *l = arg;
    KBuf b = {0};
    if (fetch(l->url, &b, (size_t)8 << 20, NULL)) l->im = k_image_decode(b.data, b.len);
    k_buf_free(&b);
}

static void load_done(void *arg) {
    Load *l = arg;
    for (int i = 0; i < K_COUNT(pictures); i++) {
        Picture *p = &pictures[i];
        if (p->state != 1 || strcmp(p->url, l->url)) continue;
        if (l->im && l->im->w <= 8192 && l->im->h <= 8192)
            p->tex = gfx_texture_new(l->im->w, l->im->h, 0, l->im->opaque, l->im->px, l->im->w * 4);
        p->generation = gfx_generation();
        p->state = p->tex ? 2 : 3;
    }
    k_image_free(l->im);
    k_free(l->url);
    k_free(l);
}

static Picture *picture(const char *base, const char *ref, size_t n) {
    char *r = k_strndup(ref, n), *url = fetch_resolve(base, r);
    Picture *p = NULL;
    k_free(r);
    for (int i = 0; i < K_COUNT(pictures) && !p; i++)
        if (pictures[i].state && !strcmp(pictures[i].url, url)) p = &pictures[i];
    if (p && p->state == 2 && p->generation != gfx_generation()) p->state = 0, p->tex = NULL, k_free(p->url), p->url = NULL, p = NULL;
    if (!p) {
        p = &pictures[next_picture++ % K_COUNT(pictures)];
        gfx_texture_free(p->generation == gfx_generation() ? p->tex : NULL);
        k_free(p->url);
        p->url = k_strdup(url);
        p->tex = NULL;
        p->state = 1;
        Load *l = k_alloc(sizeof(*l));
        l->url = k_strdup(url);
        job_run(JOB_SOON, load_work, load_done, l);
    }
    k_free(url);
    return p;
}

/* ---- text ---- */

/* Lays out one block of text with inline styles, word by word. */
static float inline_text(R r, const char *s, const char *end, UiFont font, u32 color) {
    float x = r.x, y = r.y, lh = ui_line_height(font), space = ui_text_width(" ", font);
    int bold = 0, code = 0;
    char link[512] = "";
    const char *link_end = NULL;
    while (s < end) {
        if (*s == ' ' || *s == '\n' || *s == '\r') {
            x += x > r.x ? space : 0;
            while (s < end && (*s == ' ' || *s == '\n' || *s == '\r')) s++;
            continue;
        }
        if (s == link_end) { /* skip "](url)" */
            const char *e = memchr(s, ')', (size_t)(end - s));
            s = e ? e + 1 : end;
            link[0] = 0;
            link_end = NULL;
            continue;
        }
        if (!code && end - s > 1 && s[0] == '*' && s[1] == '*') {
            bold = !bold;
            s += 2;
            continue;
        }
        if (*s == '`') {
            code = !code;
            s++;
            continue;
        }
        if (!code && *s == '[' && !link[0]) {
            const char *m = s, *e;
            while (m < end && *m != ']') m++;
            if (m + 1 < end && m[1] == '(' && (e = memchr(m, ')', (size_t)(end - m))) != NULL) {
                size_t n = K_MIN((size_t)(e - m - 2), sizeof(link) - 1);
                memcpy(link, m + 2, n);
                link[n] = 0;
                link_end = m;
                s++;
                continue;
            }
        }
        const char *w = s;
        while (s < end && *s != ' ' && *s != '\n' && *s != '\r' && s != link_end && (*s != '`' || s == w) &&
               (code || s == w || !(s[0] == '*' && s + 1 < end && s[1] == '*')))
            s++;
        UiFont f = font;
        if (bold) f.weight = 600;
        if (code) f.mono = 1, f.size -= 1;
        char word[256];
        size_t n = K_MIN((size_t)(s - w), sizeof(word) - 1);
        memcpy(word, w, n);
        word[n] = 0;
        float ww = ui_text_width(word, f);
        if (x + ww > r.x + r.w && x > r.x) x = r.x, y += lh;
        R c = r_make(x, y, ww + 1, lh);
        if (link[0]) {
            float h;
            if (ui_click(ui_id(link, (int)(c.x * 7 + c.y * 131)), c, &h)) open_external(link);
            ui_text(c, word, f, ui_mix(theme.accent, theme.accent_hover, h), UI_LEFT);
        } else {
            if (code) ui_fill(r_make(c.x - 2, c.y + 2, ww + 4, lh - 4), theme.hover, 4);
            ui_text(c, word, f, color, UI_LEFT);
        }
        x += ww;
    }
    return y + lh - r.y;
}

static const char *line_end(const char *s) {
    const char *e = strchr(s, '\n');
    return e ? e : s + strlen(s);
}

static int starts_block(const char *s) {
    return *s == '#' || *s == '>' || *s == '\n' || *s == '\r' || !*s || !strncmp(s, "```", 3) || !strncmp(s, "- ", 2) || !strncmp(s, "* ", 2) ||
           !strncmp(s, "![", 2);
}

float markdown_draw(R r, const char *s, const char *base) {
    float y = r.y;
    while (*s) {
        const char *e = line_end(s);
        if (*s == '\n' || *s == '\r') {
            s = *e ? e + 1 : e;
            continue;
        }
        if (!strncmp(s, "```", 3)) {
            const char *b = *e ? e + 1 : e, *z = strstr(b, "```");
            if (!z) z = b + strlen(b);
            int lines = 0;
            for (const char *p = b; p < z; p++) lines += *p == '\n';
            float h = (float)lines * 20 + 24;
            ui_fill(r_make(r.x, y, r.w, h), theme.raised, 10);
            float ly = y + 12;
            while (b < z) {
                const char *le = line_end(b);
                if (le > z) le = z;
                char *t = k_strndup(b, (size_t)(le - b));
                ui_text(r_make(r.x + 14, ly, r.w - 28, 20), t, FONT_MONO, theme.text, UI_LEFT);
                k_free(t);
                ly += 20;
                b = le + 1;
            }
            y += h + 14;
            s = *z ? line_end(z) : z;
            continue;
        }
        if (!strncmp(s, "![", 2)) {
            const char *a = strstr(s, "]("), *z = a ? strchr(a, ')') : NULL;
            if (z && z <= e) {
                Picture *p = picture(base, a + 2, (size_t)(z - a - 2));
                if (p->state == 2) {
                    float k = K_MIN(r.w / (float)p->tex->w, 1), h = (float)p->tex->h * k;
                    ui_image(r_make(r.x, y, (float)p->tex->w * k, h), p->tex, 10, 1);
                    y += h + 16;
                } else if (p->state == 1) {
                    ui_fill(r_make(r.x, y, r.w, 160), theme.raised, 10);
                    ui_spinner(r_make(r.x, y, r.w, 160), theme.accent);
                    y += 176;
                }
            }
            s = *e ? e + 1 : e;
            continue;
        }
        if (*s == '#') {
            int level = 0;
            while (*s == '#') s++, level++;
            y += y > r.y ? 10 : 0;
            y += inline_text(r_make(r.x, y, r.w, 0), s, e, level == 1 ? FONT_TITLE : level == 2 ? FONT_HEADING : FONT_STRONG, theme.text) + 8;
            s = *e ? e + 1 : e;
            continue;
        }
        int bullet = !strncmp(s, "- ", 2) || !strncmp(s, "* ", 2), quote = *s == '>';
        if (bullet) s += 2;
        else if (quote) s += 1;
        /* the block goes on over the following lines until something else starts */
        while (*e && !starts_block(e + 1)) e = line_end(e + 1);
        float in = bullet || quote ? 20.0f : 0;
        float h = inline_text(r_make(r.x + in, y, r.w - in, 0), s, e, FONT_BODY, quote ? theme.muted : theme.text);
        if (bullet) ui_fill(r_make(r.x + 6, y + 8, 5, 5), theme.accent, 2.5f);
        y += h + (bullet ? 4 : 12);
        s = *e ? e + 1 : e;
    }
    return y - r.y;
}
