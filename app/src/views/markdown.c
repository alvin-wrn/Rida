/*
 * Markdown for the pages of add-ons and for what an agent writes: headings,
 * paragraphs, lists, quotes, code, tables, images and, inside a line, bold,
 * italic, struck text, code, links and formulas (app/src/formula).
 *
 * It is read again in every frame, and the same code measures and draws.
 */
#include "core/i18n.h"
#include "core/jobs.h"
#include "formula/formula.h"
#include "kit/tex.h"
#include "platform/fetch.h"
#include "platform/shell.h"
#include "ui/icon.h"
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

/* ---- a line of text ---- */

typedef struct Doc {
    const char *base; /* of the images; NULL: they are not loaded */
    int how;          /* MD_* */
    int paint;
    u32 id;           /* tells apart what can be clicked */
    int links;
    float drop;       /* how far down the first line of the last text is: a formula may be tall */
} Doc;

typedef struct Piece {
    const char *s;
    size_t n;
    UiFont font;
    const Formula *f;
    const char *link; /* its address, up to `link_n` */
    size_t link_n;
    int code, struck;
    const TexDoubt *doubt; /* a warning about the formula written in s, n */
    float x, w;
} Piece;

typedef struct Line {
    Piece v[96];
    int n, unit;  /* where what cannot be separated starts */
    float x;      /* where the next goes */
    float widest; /* of the lines before */
    R r;
    float y;
    u32 color;
} Line;

#define FORMULA_SCALE 1.16f /* its letters are smaller than those of the interface */

/* Beside a formula that may not say what was written. A click copies its source. */
static void warn(Doc *d, R c, const TexDoubt *t, const char *s, size_t n) {
    char tip[160];
    float over;
    int click = ui_click(ui_id("markdown.doubt", (int)(d->id * 31u) + d->links++), c, &over);
    ui_icon(c, ICON_WARNING, 15, ui_mix(theme.muted, theme.accent, over));
    if (over > 0) ui_tooltip(c, t->broken ? T(FORMULA_BROKEN) : tr_fill(tip, sizeof(tip), T(FORMULA_UNKNOWN), t->what, NULL));
    if (!click) return;
    char *copy = k_strndup(s, n);
    clipboard_set(copy);
    k_free(copy);
    ui_toast(T(COPIED));
}

static void flush(Doc *d, Line *l, UiFont font, int n) {
    float lh = ui_line_height(font), asc = 0, desc = 0, mid = lh / 2, cap = font.size * 0.35f, end = 0;
    for (int i = 0; i < n; i++) {
        const Piece *p = &l->v[i];
        end = p->x + p->w;
        if (p->f) asc = K_MAX(asc, p->f->asc - cap - mid + 2), desc = K_MAX(desc, p->f->desc + cap - mid + 2);
    }
    l->widest = K_MAX(l->widest, end);
    float h = ceilf(lh + K_MAX(asc, 0) + K_MAX(desc, 0)), y = l->y + ceilf(K_MAX(asc, 0));
    if (l->y == l->r.y) d->drop = y - l->y;
    for (int i = 0; i < n && d->paint; i++) {
        const Piece *p = &l->v[i];
        R c = r_make(l->r.x + p->x, y, p->w, lh);
        u32 color = l->color;
        float over = 0;
        if (p->doubt) {
            warn(d, c, p->doubt, p->s, p->n);
            continue;
        }
        if (p->link) {
            char to[512];
            size_t k = K_MIN(p->link_n, sizeof(to) - 1);
            memcpy(to, p->link, k);
            to[k] = 0;
            if (ui_click(ui_id("markdown.link", (int)(d->id * 31u) + d->links++), c, &over)) open_external(to);
            if (over > 0 && d->how & MD_CHAT) ui_tooltip(c, to); /* somebody else wrote it: where it goes is seen first */
            color = ui_mix(theme.accent, theme.accent_hover, over);
        }
        if (p->f) {
            ui_formula(p->f, c.x, y + mid + cap, color);
            continue;
        }
        if (p->code) ui_fill(r_make(c.x - 2, c.y + 2, p->w + 4, lh - 4), theme.hover, 4);
        ui_text_n(r_make(c.x, c.y, p->w + 1, lh), p->s, p->n, p->font, color);
        if (p->struck) ui_fill(r_make(c.x, c.y + lh / 2, p->w, 1), color, 0);
    }
    l->y += h;
    /* what did not fit starts the next one */
    float back = n < l->n ? l->v[n].x : l->x;
    memmove(l->v, l->v + n, (size_t)(l->n - n) * sizeof(*l->v));
    l->n -= n;
    l->unit = 0;
    for (int i = 0; i < l->n; i++) l->v[i].x -= back;
    l->x = K_MAX(l->x - back, 0);
}

/* One more piece, stuck to the one before unless there was a space. */
static void push(Doc *d, Line *l, UiFont font, Piece p) {
    if (l->n == K_COUNT(l->v)) flush(d, l, font, l->n);
    if (l->x + p.w > l->r.w && l->unit > 0) flush(d, l, font, l->unit);
    if (l->x + p.w > l->r.w && l->n) flush(d, l, font, l->n);
    p.x = l->x;
    l->v[l->n++] = p;
    l->x += p.w;
}

/* A word too long for a line is cut wherever it gets to the end. */
static void push_text(Doc *d, Line *l, UiFont font, Piece p) {
    while (p.n) {
        p.w = ui_text_width_n(p.s, p.n, p.font);
        if (p.w <= l->r.w) break;
        if (l->n) flush(d, l, font, l->n);
        size_t k = p.n;
        const char *q = p.s, *end = p.s + p.n;
        while (q < end) {
            const char *before = q;
            k_utf8_next(&q, end);
            if (ui_text_width_n(p.s, (size_t)(q - p.s), p.font) > l->r.w && before > p.s) {
                k = (size_t)(before - p.s);
                break;
            }
        }
        Piece part = p;
        part.n = k;
        part.w = ui_text_width_n(part.s, k, part.font);
        push(d, l, font, part);
        p.s += k, p.n -= k;
        if (p.n) flush(d, l, font, l->n);
    }
    if (p.n) push(d, l, font, p);
}

static int blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

/* Code, word by word. */
static void push_code(Doc *d, Line *l, UiFont font, Piece p, const char *a, const char *end, float space) {
    p.code = p.font.mono = 1, p.font.size -= 1;
    l->x += l->n ? 2 : 0; /* its ground is a little wider */
    while (a < end) {
        const char *b = a;
        while (b < end && !blank(*b)) b++;
        p.s = a, p.n = (size_t)(b - a);
        if (p.n) push_text(d, l, font, p);
        if (b < end) {
            l->x += space;
            l->unit = l->n;
            while (b < end && blank(*b)) b++;
        }
        a = b;
    }
    l->x += 2;
}
static int wordy(int c) { return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z') || c >= 0x80; }
static int punctuation(char c) { return c > 32 && c < 127 && !wordy(c); }

/* The same run of marks, closing: after a letter and before end. */
static const char *closing(const char *s, const char *end, char c, int n) {
    for (const char *p = s; p + n <= end; p++) {
        if (*p == '\\' && p + 1 < end) {
            p++;
            continue;
        }
        if (*p == '`') { /* not inside code */
            const char *z = memchr(p + 1, '`', (size_t)(end - p - 1));
            if (z) p = z;
            continue;
        }
        if (*p != c) continue;
        int k = 0;
        while (p + k < end && p[k] == c) k++;
        if ((k == n || k == 3) && p > s && !blank(p[-1]) && (c != '_' || p + k == end || !wordy((u8)p[k]))) return p;
        p += k - 1;
    }
    return NULL;
}

static float code_block(Doc *d, R r, const char *b, const char *z);

/* A formula on a line of its own. One that does not fit is made a little smaller
 * and, if it still does not, moves sideways. */
static float display(Doc *d, R r, const char *a, const char *b, UiFont font, u32 color, float *widest) {
    static struct { u32 id; float at; } moved[16];
    static int turn;
    const Formula *f = formula_get(a, (size_t)(b - a), font.size * FORMULA_SCALE, 1);
    R side = r_right(&r, f->doubt.broken || f->doubt.unknown ? 22 : 0);
    if (f->doubt.broken) { /* what it says is not certain: its source is */
        float h = code_block(d, r, a, b);
        if (widest) *widest = K_MAX(*widest, K_MIN(ui_text_width_n(a, (size_t)(b - a), FONT_MONO) + 48, 420));
        if (d->paint) warn(d, r_make(side.x + 2, side.y + 9, 20, 20), &f->doubt, a, (size_t)(b - a));
        return h + 6;
    }    if (f->w > r.w) f = formula_get(a, (size_t)(b - a), font.size * FORMULA_SCALE * K_MAX(r.w / f->w, 0.82f), 1);
    int wide = f->w > r.w + 0.5f;
    float h = ceilf(f->asc + f->desc) + 14, x = r.x + (r.w - f->w) / 2, all = h + (wide ? 12 : 0);
    if (widest) *widest = K_MAX(*widest, f->w + side.w);
    if (!d->paint) return all;
    if (side.w > 0) warn(d, r_make(side.x + 2, r.y + (h - 20) / 2, 20, 20), &f->doubt, a, (size_t)(b - a));
    R c = r_make(r.x, r.y, r.w, h);
    if (wide) {
        u32 id = ui_id("markdown.formula", (int)(d->id * 31u) + d->links++);
        int i = 0;
        while (i < K_COUNT(moved) && moved[i].id != id) i++;
        if (i == K_COUNT(moved)) i = turn++ % K_COUNT(moved), moved[i].id = id, moved[i].at = 0;
        float *at = &moved[i].at;
        R area = r_make(r.x, r.y, r.w, all);
        if (!ui.blocked && r_has(area, ui.mx, ui.my)) {
            float by = ui.wheel_x - (ui.shift ? ui.wheel : 0);
            if (by != 0) *at += by * 60, ui.wheel_x = 0, ui.animating = 1;
            if (ui.shift) ui.wheel = 0;
        }
        *at = K_CLAMP(*at, 0, f->w - r.w);
        ui_scrollbar(id, r_make(r.x, r.y + h - 1, r.w, 11), at, r.w, f->w);
        x = r.x - *at;
    }
    if (ui_visible(c)) {
        ui_clip_push(c);
        ui_formula(f, x, r.y + 7 + ceilf(f->asc), color);
        ui_clip_pop();
    }
    return all;
}

/* One block of text. *widest gets the length of its longest line. */
static float inline_text(Doc *d, R r, const char *s, const char *end, UiFont font, u32 color, float *widest) {
    static Line line; /* large, and one at a time */
    Line *l = &line;
    float space = ui_text_width(" ", font);
    int bold = font.weight >= 600, strong = 0, italic = 0, struck = 0, plain = d->how & MD_PLAIN;
    const char *bold_end = NULL, *italic_end = NULL, *struck_end = NULL, *link = NULL, *link_end = NULL, *start = s;
    size_t link_n = 0;
    l->n = l->unit = 0;
    l->x = l->widest = 0;
    l->r = r, l->y = r.y;
    l->color = color;
    d->drop = 0;
    while (s < end) {
        if (blank(*s)) {
            int breaks = 0;
            const char *p = s;
            for (; s < end && blank(*s); s++) breaks += *s == '\n';
            if (breaks && (d->how & (MD_CHAT | MD_PLAIN) || (s - p > 2 && p[0] == ' ' && p[1] == ' ')) && s < end) {
                do flush(d, l, font, l->n);
                while (--breaks > 0 && plain);
            } else if (l->n) {
                l->x += space;
                l->unit = l->n;
            }
            continue;
        }
        if (s == bold_end && s == italic_end) bold_end = s + 1; /* "***": the inner one first */
        if (s == bold_end) {
            strong = 0, bold_end = NULL, s += 2;
            continue;
        }
        if (s == italic_end) {
            italic = 0, italic_end = NULL, s += 1;
            continue;
        }
        if (s == struck_end) {
            struck = 0, struck_end = NULL, s += 2;
            continue;
        }
        if (s == link_end) { /* skip "](url)" */
            s = link + link_n;
            while (s < end && *s != ')') s++;
            s += s < end;
            link = link_end = NULL;
            continue;
        }
        Piece p;
        memset(&p, 0, sizeof(p));
        p.font = font;
        if (bold || strong) p.font.weight = 600;
        p.font.italic = italic;
        p.struck = struck;
        p.link = link, p.link_n = link_n;
        const char *a, *b, *z;
        int alone;
        const Formula *f = NULL;
        if ((*s == '$' || *s == '\\') && (z = k_tex_find(s, end, &a, &b, &alone)) != NULL &&
            (!(f = formula_get(a, (size_t)(b - a), font.size * FORMULA_SCALE, alone))->doubt.broken || !plain)) {
            int broken = f->doubt.broken;
            p.w = f->w + 1;
            if (alone || (p.w > r.w && !broken)) {
                if (l->n) flush(d, l, font, l->n);
                l->x = 0;
                l->y += display(d, r_make(r.x, l->y, r.w, 0), a, b, font, color, &l->widest);
                while (z < end && blank(*z)) z++;
            } else {
                if (broken) push_code(d, l, font, p, s, z, space);
                else p.f = f, push(d, l, font, p);
                if (broken || f->doubt.unknown) {
                    p.f = NULL, p.doubt = &f->doubt;
                    p.s = a, p.n = (size_t)(b - a), p.w = 18;
                    push(d, l, font, p);
                }
            }
            s = z;
            continue;
        }
        if (!plain) {
            if (*s == '\\' && s + 1 < end && punctuation(s[1])) { /* as it is */
                p.s = s + 1, p.n = 1;
                push_text(d, l, font, p);
                s += 2;
                continue;
            }
            if (*s == '`') {
                int k = 0;
                while (s + k < end && s[k] == '`') k++;
                for (z = s + k; z + k <= end && (strncmp(z, "``````", (size_t)K_MIN(k, 6)) || z[-1] == '`' || (z + k < end && z[k] == '`')); z++) {}
                if (z + k <= end && z > s + k) {
                    push_code(d, l, font, p, s + k, z, space);
                    s = z + k;

                    continue;
                }
            }
            char before = s > start ? s[-1] : ' ', after = s + 1 < end ? s[1] : ' ';
            if ((*s == '*' || *s == '_') && after == *s && s + 2 < end && !blank(s[2]) && !strong && (*s == '*' || !wordy((u8)before)) && (z = closing(s + 2, end, *s, 2)) != NULL) {
                strong = 1, bold_end = z, s += 2;
                if (z[2] == *z && z + 2 < end && *s == *z) bold_end = z + 1; /* ***both*** */
                continue;
            }
            if ((*s == '*' || *s == '_') && after != *s && !blank(after) && !italic && (*s == '*' || !wordy((u8)before)) && (z = closing(s + 1, end, *s, 1)) != NULL) {
                italic = 1, italic_end = z, s += 1;
                continue;
            }
            if (*s == '~' && after == '~' && !struck && (z = closing(s + 2, end, '~', 2)) != NULL) {
                struck = 1, struck_end = z, s += 2;
                continue;
            }
            int image = *s == '!' && after == '[';
            if ((*s == '[' || image) && !link) {
                const char *m = s + image + 1, *e;
                for (int deep = 1; m < end && (deep += *m == '[' ? 1 : *m == ']' ? -1 : 0) > 0;) m++;
                if (m + 1 < end && m[1] == '(' && (e = memchr(m, ')', (size_t)(end - m))) != NULL) {
                    s += image + 1;
                    link = m + 2, link_end = m;
                    link_n = (size_t)(e - m - 2);
                    continue;
                }
            }
        }
        const char *w = s;
        u32 cp = k_utf8_next(&s, end);
        int wide = cp >= 0x2E80 && cp < 0xFF60; /* these may be separated */
        if (wide) {
            if (cp != 0x3001 && cp != 0x3002) l->unit = l->n;
        } else {
            while (s < end && !blank(*s) && s != link_end && s != bold_end && s != italic_end && s != struck_end && *s != '$' && *s != '\\' && (u8)*s < 0xE2 &&
                   (plain || (*s != '`' && *s != '*' && *s != '[' && *s != '~' && *s != '!' && (*s != '_' || wordy((u8)s[-1])))))
                s++;
            while (s < end && (*s & 0xC0) == 0x80) s++; /* whole characters */
        }
        p.s = w, p.n = (size_t)(s - w);
        push_text(d, l, font, p);
    }
    if (l->n) flush(d, l, font, l->n);
    if (widest) *widest = K_MAX(*widest, l->widest);
    return l->y - r.y;
}

/* ---- blocks ---- */

static const char *line_end(const char *s) {
    const char *e = strchr(s, '\n');
    return e ? e : s + strlen(s);
}

static const char *next_line(const char *e) { return *e ? e + 1 : e; }

static int indent(const char *s) {
    int n = 0;
    for (; *s == ' ' || *s == '\t'; s++) n += *s == '\t' ? 4 : 1;
    return n;
}

/* Length of "- ", "* ", "+ " or "12. " at s, 0 if it is not an item. */
static int item(const char *s) {
    int n = 0;
    if ((*s == '-' || *s == '*' || *s == '+') && s[1] == ' ') return 2;
    while (n < 4 && s[n] >= '0' && s[n] <= '9') n++;
    return n && (s[n] == '.' || s[n] == ')') && s[n + 1] == ' ' ? n + 2 : 0;
}

static int heading(const char *s) {
    int n = 0;
    while (s[n] == '#') n++;
    return n <= 6 && s[n] == ' ' ? n : 0;
}

static int rule(const char *s) {
    int n = 0;
    char c = *s;
    if (c != '-' && c != '*' && c != '_') return 0;
    for (; *s && *s != '\n' && *s != '\r'; s++)
        if (*s == c) n++;
        else if (*s != ' ') return 0;
    return n >= 3;
}

/* A row of a table, and the one below says how its columns are. */
static int table(const char *s) {
    const char *e = line_end(s), *p = next_line(e);
    int dashes = 0;
    if (!memchr(s, '|', (size_t)(e - s))) return 0;
    for (; *p && *p != '\n' && *p != '\r'; p++)
        if (*p == '-') dashes = 1;
        else if (!strchr("|: \t", *p)) return 0;
    return dashes;
}

/* "$$" or "\[" that starts a line: up to where it ends. */
static const char *formula_block(const char *s, const char **a, const char **b) {
    int alone;
    if (strncmp(s, "$$", 2) && strncmp(s, "\\[", 2) && strncmp(s, "\\begin{", 7)) return NULL;
    const char *z = k_tex_find(s, s + strlen(s), a, b, &alone);
    return z && alone ? z : NULL;
}

static int starts_block(const char *s) {
    const char *a, *b;
    s += strspn(s, " \t");
    return heading(s) || *s == '>' || *s == '\n' || *s == '\r' || !*s || !strncmp(s, "```", 3) || !strncmp(s, "~~~", 3) || item(s) || !strncmp(s, "![", 2) || rule(s) || table(s) || formula_block(s, &a, &b);
}

static float code_block(Doc *d, R r, const char *b, const char *z) {
    float y = r.y + 10, lh = 19;
    int open = d->paint ? ui_fill_open(r, d->how & MD_CHAT ? theme.surface : theme.raised, 8) : 0;
    while (b < z) {
        const char *e = line_end(b);
        if (e > z) e = z;
        char *t = k_strndup(b, (size_t)(e - b)), *p;
        if ((p = strchr(t, '\r')) != NULL) *p = 0;
        for (p = t; *p == '\t'; p++) *p = ' ';
        const char *at = t, *rest;
        do {
            size_t n = ui_text_break(at, FONT_MONO, r.w - 24, &rest);
            if (d->paint) ui_text_n(r_make(r.x + 12, y, r.w - 24, lh), at, n, FONT_MONO, theme.text);
            y += lh;
            at = rest;
        } while (*at);
        k_free(t);
        b = e + 1;
    }
    y += 10;
    if (d->paint) ui_fill_close(open, y - r.y);
    return y - r.y;
}

/* The next cell of a row; returns where the one after starts, NULL at the end. */
static const char *cell(const char *s, const char *end, const char **a, const char **b) {
    const char *p = s, *x, *y, *z;
    int alone;
    while (p < end && *p != '|') {
        if (*p == '`' && (z = memchr(p + 1, '`', (size_t)(end - p - 1))) != NULL) p = z;
        else if ((*p == '$' || *p == '\\') && (z = k_tex_find(p, end, &x, &y, &alone)) != NULL) p = z - 1;
        else if (*p == '\\' && p + 1 < end) p++;
        p++;
    }
    *a = s, *b = p = K_MIN(p, end);
    while (*a < *b && blank(**a)) ++*a;
    while (*b > *a && blank((*b)[-1])) --*b;
    return p < end ? p + 1 : NULL;
}

static const char *row_start(const char *s) {
    s += strspn(s, " \t");
    return *s == '|' ? s + 1 : s;
}

static const char *row_end(const char *s) {
    const char *e = line_end(s);
    while (e > s && blank(e[-1])) e--;
    return e > s && e[-1] == '|' ? e - 1 : e;
}

static float table_block(Doc *d, R r, const char *s, const char **after) {
    enum { COLS = 12 };
    float w[COLS], least[COLS], y = r.y, total = 0;
    char side[COLS];
    int cols = 0, line = 0, paint = d->paint;
    const char *end = s, *a, *b, *p;
    memset(w, 0, sizeof(w));
    memset(side, 0, sizeof(side));
    d->paint = 0;
    for (; *end && memchr(end, '|', (size_t)(line_end(end) - end)); end = next_line(line_end(end)), line++) {
        const char *e = row_end(end);
        p = row_start(end);
        for (int i = 0; p && i < COLS; i++) {
            p = cell(p, e, &a, &b);
            if (line == 1) {
                side[i] = b > a && b[-1] == ':' ? (*a == ':' ? 1 : 2) : 0;
                continue;
            }
            if (p || b > a || !i) cols = K_MAX(cols, i + 1);
            float has = 0;
            inline_text(d, r_make(0, 0, 1e5f, 0), a, b, line ? FONT_BODY : FONT_STRONG, 0, &has);
            w[i] = K_MAX(w[i], has + 1);
        }
    }
    *after = end;
    d->paint = paint;
    float room = r.w - 20 * (float)cols, wide = 0;
    for (int i = 0; i < cols; i++) total += w[i];
    if (total > room) { /* the narrow ones stay, the wide ones share what is left */
        float fair = room / (float)cols, spare = 0;
        for (int i = 0; i < cols; i++) {
            least[i] = K_MIN(w[i], fair);
            if (w[i] <= fair) spare += fair - w[i];
            else wide += w[i] - fair;
        }
        for (int i = 0; i < cols; i++) w[i] = K_MAX(least[i] + (w[i] > fair ? spare * (w[i] - fair) / wide : 0), 12);
        total = room;
    }
    line = 0;
    for (; s < end; s = next_line(line_end(s)), line++) {
        if (line == 1) continue;
        const char *e = row_end(s);
        float x = r.x, h = ui_line_height(FONT_BODY);
        int open = paint ? ui_fill_open(r_make(r.x, y, total + 20 * (float)cols, 0), !line ? theme.accent_soft : line % 2 ? theme.hover : ui_alpha(theme.hover, 0.35f), 6) : 0;
        p = row_start(s);
        for (int i = 0; p && i < cols; i++) {
            p = cell(p, e, &a, &b);
            float has = 0, shift = 0;
            if (side[i]) {
                d->paint = 0;
                inline_text(d, r_make(0, 0, w[i], 0), a, b, line ? FONT_BODY : FONT_STRONG, 0, &has);
                d->paint = paint;
                shift = K_MAX(w[i] - has, 0) / (side[i] == 1 ? 2 : 1);
            }
            h = K_MAX(h, inline_text(d, r_make(x + 10 + shift, y + 5, w[i] - shift + (shift > 0 ? 1 : 0), 0), a, b, line ? FONT_BODY : FONT_STRONG, theme.text, NULL));
            x += w[i] + 20;
        }
        if (paint) ui_fill_close(open, h + 10);
        y += h + 12;
    }
    return y - r.y;
}

static float blocks(Doc *d, R r, const char *s) {
    float y = r.y;
    int chat = d->how & MD_CHAT, listed = 0;
    float gap = chat ? 8 : 12;
    if (d->how & MD_PLAIN) return inline_text(d, r, s, s + strlen(s), FONT_BODY, theme.text, NULL);
    while (*s) {
        const char *e = line_end(s), *a, *b, *z;
        int in = indent(s);
        if (s[strspn(s, " \t\r")] == '\n' || !s[strspn(s, " \t\r")]) {
            s = next_line(e);
            continue;
        }
        s += strspn(s, " \t");
        if (listed && !item(s) && in < 2) y += gap - 4; /* the list has ended */
        listed = item(s) || (listed && in >= 2);
        if (!strncmp(s, "```", 3) || !strncmp(s, "~~~", 3)) {
            char mark[4] = {*s, *s, *s, 0};
            const char *from = next_line(e);
            for (z = from; *z && strncmp(z + strspn(z, " \t"), mark, 3);) z = next_line(line_end(z));
            const char *lang = s + 3 + strspn(s + 3, " ");
            if (!strncmp(lang, "math", 4) || !strncmp(lang, "latex", 5) || !strncmp(lang, "tex", 3)) {
                a = from, b = z;
                while (a < b && blank(*a)) a++;
                while (b > a && blank(b[-1])) b--;
                const char *x, *w;
                int alone;
                if (a < b && k_tex_find(a, b, &x, &w, &alone) == b) a = x, b = w; /* with its own $$ */
                y += display(d, r_make(r.x, y, r.w, 0), a, b, FONT_BODY, theme.text, NULL) + 4;
            } else {
                y += code_block(d, r_make(r.x, y, r.w, 0), from, z) + gap;
            }
            s = next_line(line_end(z));
            continue;
        }
        if ((z = formula_block(s, &a, &b)) != NULL) {
            y += display(d, r_make(r.x, y, r.w, 0), a, b, FONT_BODY, theme.text, NULL) + 4;
            s = z + strspn(z, " \t\r");
            if (*s == '\n') s++;
            continue;
        }
        if (!strncmp(s, "![", 2) && d->base) {
            a = strstr(s, "]("), z = a ? strchr(a, ')') : NULL;
            if (z && z <= e && d->paint) {
                Picture *p = picture(d->base, a + 2, (size_t)(z - a - 2));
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
            s = next_line(e);
            continue;
        }
        int level = heading(s);
        if (level) {
            UiFont f = chat ? (level <= 2 ? FONT_HEADING : FONT_STRONG) : level == 1 ? FONT_TITLE : level == 2 ? FONT_HEADING : FONT_STRONG;
            s += level;
            y += y > r.y ? (chat ? 4 : 10) : 0;
            y += inline_text(d, r_make(r.x, y, r.w, 0), s, e, f, theme.text, NULL) + (chat ? 4 : 8);
            s = next_line(e);
            continue;
        }
        if (rule(s)) { /* no lines in here: some air */
            y += 10;
            s = next_line(e);
            continue;
        }
        if (table(s)) {
            y += table_block(d, r_make(r.x, y, r.w, 0), s, &z) + gap;
            s = z;
            continue;
        }
        int bullet = item(s), quote = *s == '>';
        float dx = 0;
        char number[8] = "";
        if (bullet) {
            if (*s >= '0' && *s <= '9') k_strlcpy(number, s, K_MIN((size_t)bullet, sizeof(number)));
            dx = 20 + 16 * (float)K_MIN(in / 2, 4) + (strlen(number) > 2 ? 8 : 0);
            s += bullet;
        } else if (quote) {
            s += 1;
            dx = 14;
        } else if (in >= 2 && y > r.y && chat) {
            dx = 20 + 16 * (float)K_MIN(in / 2 - 1, 4); /* goes on with the item above */
        }
        /* the block goes on over the following lines until something else starts */
        KBuf t = {0};
        const char *from = s;
        while (*e && !starts_block(e + 1)) e = line_end(e + 1);
        if (quote) { /* its lines, without their mark */
            for (const char *p = from;;) {
                const char *q = line_end(p);
                k_buf_append(&t, p, (size_t)(q - p));
                e = q;
                if (!*q || q[1] != '>') break;
                k_buf_byte(&t, '\n');
                p = q + 2;
            }
            k_buf_byte(&t, 0);
        }
        float h = quote ? inline_text(d, r_make(r.x + dx, y, r.w - dx, 0), (char *)t.data + strspn((char *)t.data, " "), (char *)t.data + t.len - 1, FONT_BODY, theme.muted, NULL)
                        : inline_text(d, r_make(r.x + dx, y, r.w - dx, 0), s, e, FONT_BODY, theme.text, NULL);
        k_buf_free(&t);
        if (d->paint && *number) ui_text(r_make(r.x + dx - 30, y + d->drop, 24, ui_line_height(FONT_BODY)), number, FONT_BODY, theme.accent, UI_RIGHT);
        else if (d->paint && bullet) ui_fill(r_make(r.x + dx - 14, y + d->drop + 8, 5, 5), theme.accent, 2.5f);
        else if (d->paint && quote) ui_fill(r_make(r.x, y + 2, 3, K_MAX(h - 4, 4)), ui_mix(theme.accent_soft, theme.accent, 0.5f), 1.5f);
        y += h + (bullet ? 4 : gap);
        s = next_line(e);
    }
    return K_MAX(y - r.y - (chat ? gap : 0), 0);
}

float markdown_draw(R r, const char *s, const char *base) {
    Doc d = {base, 0, 1, 0, 0, 0};
    return blocks(&d, r, s);
}

float markdown_say(R r, const char *s, int how, u32 id) {
    Doc d = {NULL, how, 1, id, 0, 0};
    return blocks(&d, r, s);
}

float markdown_measure(float w, const char *s, int how) {
    Doc d = {NULL, how, 0, 0, 0, 0};
    return blocks(&d, r_make(0, 0, w, 0), s);
}

/* What it says without the marks, for one line or a voice. Formulas stay as they
 * are written. */
char *markdown_flat(const char *s) {
    KBuf b = {0};
    int start = 1;
    while (*s) {
        const char *a, *c, *z, *end = s + strlen(s);
        int alone;
        if (start) {
            const char *p = s + strspn(s, " \t");
            int n = heading(p);
            if (!strncmp(p, "```", 3)) {
                s = next_line(line_end(p));
                continue;
            }
            if (*p == '|') { /* the cells of a table, one after another */
                const char *e = row_end(p), *next;
                for (next = row_start(p); next && next[strspn(next, "-: |")] != '\r' && next[strspn(next, "-: |")] != '\n' && next[strspn(next, "-: |")];) {
                    next = cell(next, e, &a, &c);
                    k_buf_append(&b, a, (size_t)(c - a));
                    k_buf_str(&b, next ? ", " : "");
                }
                s = line_end(p);
                if (b.len && b.data[b.len - 1] != '\n' && *s) k_buf_byte(&b, '\n');
                s = next_line(s);
                continue;
            }
            if (n) s = p + n + 1;
            else if (*p == '>') s = p + 1 + (p[1] == ' ');
            else if (item(p) == 2) s = p + 2;
            start = 0;
            continue;
        }
        if ((*s == '$' || *s == '\\') && (z = k_tex_find(s, end, &a, &c, &alone)) != NULL) {
            k_buf_append(&b, s, (size_t)(z - s));
            s = z;
        } else if ((*s == '[' || (*s == '!' && s[1] == '[')) && (a = strchr(s, ']')) != NULL && a[1] == '(' && (c = strchr(a, ')')) != NULL && a < line_end(s)) { /* the words of a link */
            const char *w = s + (*s == '!') + 1;
            k_buf_append(&b, w, (size_t)(a - w));
            s = c + 1;
        } else if (*s == '\\' && punctuation(s[1])) {
            k_buf_byte(&b, (u8)s[1]);
            s += 2;
        } else if ((s[0] == '*' && s[1] == '*') || (s[0] == '_' && s[1] == '_') || (s[0] == '~' && s[1] == '~')) {
            s += 2;
        } else if (*s == '`' || (*s == '*' && !blank(s[1]) && s[1])) {
            s++;
        } else if (*s == '*' && b.len && !blank((char)b.data[b.len - 1])) {
            s++;
        } else {
            start = *s == '\n';
            k_buf_byte(&b, (u8)*s++);
        }
    }
    return k_buf_cstr(&b);
}

/* ---- */

int markdown_doubts(const char *s, void (*fn)(void *user, const char *tex, size_t n, const TexDoubt *t), void *user) {
    const char *end = s + strlen(s), *start = s, *a, *b, *z;
    int found = 0, alone;
    while (s < end) {
        a = NULL, z = NULL;
        if (*s == '`' || (*s == '~' && !strncmp(s, "~~~", 3))) { /* code; the same number of marks closes it */
            size_t k = strspn(s, *s == '`' ? "`" : "~");
            const char *lang = s + k + strspn(s + k, " ");
            int block = k > 2 && (s == start || s[-1] == '\n');
            for (z = s + k; z < end && strspn(z, *s == '`' ? "`" : "~") != k; z++) z += *z == *s ? strspn(z, *s == '`' ? "`" : "~") - 1 : 0;
            if (block && (!strncmp(lang, "math", 4) || !strncmp(lang, "latex", 5) || !strncmp(lang, "tex", 3))) {
                a = next_line(line_end(s)), b = z;
                if (a > b) a = b;
                const char *x, *y, *from = a;
                while (from < b && blank(*from)) from++;
                if (from < b && (x = k_tex_find(from, b, &a, &y, &alone)) != NULL) b = y; /* with its own $$ */
            }
            z = z < end ? z + k : a ? end : s + k;
        } else if (*s == '$' || *s == '\\') {
            z = k_tex_find(s, end, &a, &b, &alone);
            if (!z) a = NULL, z = s + (*s == '\\' && s + 1 < end ? 2 : 1);
        } else {
            s++;
            continue;
        }
        if (a && a < b) {
            const Formula *f = formula_get(a, (size_t)(b - a), 16, 1);
            if (f->doubt.broken || f->doubt.unknown) {
                if (fn) fn(user, a, (size_t)(b - a), &f->doubt);
                found++;
            }
        }
        s = z;
    }
    return found;
}