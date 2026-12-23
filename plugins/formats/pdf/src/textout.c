/* Turns the glyphs of a page into words and lines. */
#include "interp.h"

#include <math.h>

struct TextSink {
    RidaTextFn fn;
    void *user;
    int stopped;
    KBuf run;                 /* the word being built */
    float x0, y0, x1, y1;     /* its box */
    KBuf ready;               /* the finished word before it: whether it ends a line is not known yet */
    float rx0, ry0, rx1, ry1;
    KPt end;                  /* where the pen was left */
    KPt dir;                  /* direction of writing */
    float size;
    float spacing, gap;       /* intended room after the last character; least gap seen in the word (ems) */
    float w, h;               /* of the page; what is outside cannot be seen */
    char last[8];             /* previous character, to spot fake bold */
    KPt last_at;
    int any;
};

TextSink *sink_new(RidaTextFn fn, void *user, float w, float h) {
    TextSink *s = k_alloc(sizeof(*s));
    s->fn = fn;
    s->user = user;
    s->w = w;
    s->h = h;
    return s;
}

static void emit_ready(TextSink *s, int line_end) {
    if (s->ready.len && !s->stopped) {
        RidaTextRun r = {k_buf_cstr(&s->ready), s->rx0, s->ry0, s->rx1 - s->rx0, s->ry1 - s->ry0, line_end};
        if (!s->fn(s->user, &r)) s->stopped = 1;
    }
    s->ready.len = 0;
}

static void end_word(TextSink *s) {
    if (!s->run.len) return;
    emit_ready(s, 0);
    KBuf t = s->ready;
    s->ready = s->run;
    s->run = t;
    s->run.len = 0;
    s->rx0 = s->x0, s->ry0 = s->y0, s->rx1 = s->x1, s->ry1 = s->y1;
}

static void end_line(TextSink *s) {
    end_word(s);
    emit_ready(s, 1);
}

static int ends_in_space(const TextSink *s) {
    const KBuf *b = s->run.len ? &s->run : &s->ready;
    return b->len && b->data[b->len - 1] == ' ';
}

void sink_char(TextSink *s, const char *t, int n, KMat m, float advance, float spacing, float ascent, float descent, int vertical) {
    KPt o = k_mat_apply(m, 0, 0), e = vertical ? k_mat_apply(m, 0, -advance) : k_mat_apply(m, advance, 0);
    float size = hypotf(m.c, m.d);
    if (s->stopped || !(size > 1e-3f) || !(fabsf(o.x) < 1e6f && fabsf(o.y) < 1e6f)) return;
    KPt dir = vertical ? k_mat_apply(m, 0, -1) : k_mat_apply(m, 1, 0);
    float dx = dir.x - o.x, dy = dir.y - o.y, l = hypotf(dx, dy);
    if (!(l > 0)) return;
    dx /= l, dy /= l;
    if (vertical) advance = fabsf(advance);
    if ((o.x < -1 && e.x < -1) || (o.x > s->w + 1 && e.x > s->w + 1) || o.y < -1 || o.y - size > s->h + 1) return;

    int blank = n == 1 && *t == ' ';
    if (n == 2 && !memcmp(t, "\xC2\xA0", 2)) t = " ", n = blank = 1;
    if (s->any) {
        float gx = o.x - s->end.x, gy = o.y - s->end.y, unit = K_MAX(K_MIN(size, s->size), 0.01f);
        float along = gx * s->dir.x + gy * s->dir.y, across = gx * -s->dir.y + gy * s->dir.x;
        /* the same letter again, a hair away: bold made by printing twice */
        if (n && n < 8 && !blank && !memcmp(t, s->last, (size_t)n) && !s->last[n] && hypotf(o.x - s->last_at.x, o.y - s->last_at.y) < size * 0.08f)
            return;
        /* Where letters touch, as in set type, a narrow gap is a tight space. */
        float room = s->gap < 0.02f ? 0.12f : 0.17f + K_MIN(s->spacing, s->gap);
        int turned = dx * s->dir.x + dy * s->dir.y < 0.95f;
        if (turned || fabsf(across) > 0.6f * K_MAX(size, s->size) || along < -K_MAX(size, s->size) * 0.9f) {
            end_line(s);
        } else if (along > room * unit && !blank && !ends_in_space(s)) {
            if (s->run.len) {
                k_buf_byte(&s->run, ' ');
                if (along < 3 * unit) { /* the gap belongs to the space */
                    s->x0 = K_MIN(s->x0, o.x), s->x1 = K_MAX(s->x1, dx > 0.9f ? o.x : s->x1);
                    s->y0 = K_MIN(s->y0, o.y), s->y1 = K_MAX(s->y1, dy > 0.9f ? o.y : s->y1);
                }
            }
            end_word(s);
        } else if (fabsf(across) > 0.12f * unit || fabsf(size - s->size) > 0.2f * unit) {
            end_word(s); /* superscripts have their own box */
        } else if (s->run.len && !blank) {
            s->gap = K_MIN(s->gap, K_MAX(along / unit, 0.0f));
        }
    }
    s->any = 1;
    s->end = e;
    s->dir.x = dx, s->dir.y = dy;
    s->size = size;
    s->spacing = spacing;
    s->last_at = o;
    memset(s->last, 0, sizeof(s->last));
    if (n < 8) memcpy(s->last, t, (size_t)n);
    if (!n || (blank && (ends_in_space(s) || !(s->run.len || s->ready.len)))) return;

    float lo = vertical ? -0.5f : 0, hi = vertical ? 0.5f : advance;
    KPt q[4] = {k_mat_apply(m, lo, vertical ? 0 : -descent), k_mat_apply(m, hi, vertical ? 0 : -descent),
                k_mat_apply(m, lo, vertical ? -advance : ascent), k_mat_apply(m, hi, vertical ? -advance : ascent)};
    if (!s->run.len) s->gap = 1, s->x0 = s->y0 = 1e30f, s->x1 = s->y1 = -1e30f;
    for (int i = 0; i < 4; i++) {
        s->x0 = K_MIN(s->x0, q[i].x), s->x1 = K_MAX(s->x1, q[i].x);
        s->y0 = K_MIN(s->y0, q[i].y), s->y1 = K_MAX(s->y1, q[i].y);
    }
    k_buf_append(&s->run, t, (size_t)n);
    if (blank) end_word(s);
}

void sink_free(TextSink *s) {
    end_line(s);
    k_buf_free(&s->run);
    k_buf_free(&s->ready);
    k_free(s);
}
