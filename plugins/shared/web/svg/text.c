/*
 * Text in drawings. Letters are shaped while the document is laid out, one text
 * node at a time; painting places them: positions per letter, anchors, paths.
 */
#include "web/svg/draw.h"
#include "web/text/text.h"

#include <math.h>

typedef struct SvgGlyph {
    u16 face, glyph;
    int at;            /* which character of the node, white space collapsed */
    float adv, x, y;   /* in ems */
    u8 space, head;    /* head: first glyph of its character */
} SvgGlyph;
typedef struct SvgRun { SvgGlyph *v; int n, chars; } SvgRun;

/* The run of a text node is kept where elements have their box. */
static const SvgRun *run_of(const WebNode *n) { return (const SvgRun *)(const void *)n->box; }

/* ---- shaping --------------------------------------------------------------------- */

static void shape_node(WebDoc *d, WebNode *n) {
    const Style *st = n->parent->style;
    const char *p = n->text, *e = p + n->text_len, *lang = NULL;
    KGlyphs all = {0}, g = {0};
    int *faces = NULL, nf = 0, cf = 0, space = 0, has_rtl = 0;
    for (const WebNode *q = n->parent; q && !lang; q = q->parent) lang = web_attr(q, "lang");
    while (p < e) {
        u32 cp = k_utf8_next(&p, e);
        int pre = st->white_space == WS_PRE || st->white_space == WS_PRE_WRAP;
        if (cp <= ' ') {
            if (space && !pre) continue;
            cp = ' ';
        }
        space = cp == ' ';
        KGlyph one;
        memset(&one, 0, sizeof(one));
        int f = web_face_for(d, st, NULL, cp, -1);
        one.cp = cp;
        one.cluster = all.n;
        one.glyph = k_font_glyph(d->faces[f]->font, cp);
        has_rtl |= web_bidi_class(cp) == BD_R;
        K_PUSH(all.v, all.n, all.cap, one);
        K_PUSH(faces, nf, cf, f);
    }
    SvgRun *r = k_arena_alloc(&d->arena, sizeof(*r));
    SvgGlyph *out = NULL;
    int no = 0, co = 0;
    r->chars = all.n;
    for (int i = 0, j; i < all.n; i = j) {
        KScript script = k_script_of(all.v[i].cp);
        for (j = i + 1; j < all.n && faces[j] == faces[i]; j++) {
            KScript t = k_script_of(all.v[j].cp);
            if (t != K_SCRIPT_COMMON && script != K_SCRIPT_COMMON && t != script) break;
            if (script == K_SCRIPT_COMMON) script = t;
        }
        int rtl = script >= K_SCRIPT_HEBREW && script <= K_SCRIPT_NKO, from = no;
        while (rtl && j > i + 1 && all.v[j - 1].cp == ' ') j--;
        g.n = 0;
        for (int k = i; k < j; k++) K_PUSH(g.v, g.n, g.cap, all.v[k]);
        k_shape(web_shaper(d, st, faces[i], script, lang, rtl), &g, i ? all.v[i - 1].cp : 0, j < all.n ? all.v[j].cp : 0);
        for (int k = 0; k < g.n; k++) {
            const KGlyph *q = &g.v[k];
            SvgGlyph s = {(u16)faces[i], (u16)q->glyph, q->cluster, q->adv, q->x, q->y, all.v[q->cluster].cp == ' ', !k || g.v[k - 1].cluster != q->cluster};
            for (int b = k - q->back; b >= 0 && b < k && !rtl; b++) s.x -= g.v[b].adv;
            K_PUSH(out, no, co, s);
        }
        for (int a = from, z = no - 1; rtl && a < z; a++, z--) {
            SvgGlyph t = out[a];
            out[a] = out[z];
            out[z] = t;
        }
    }
    /* right-to-left stretches of several runs change places as a whole */
    for (int i = 0, j; has_rtl && i < no; i = j) {
        int last = -1;
        for (j = i; j < no; j++) {
            BidiClass c = web_bidi_class(all.v[out[j].at].cp);
            if (c == BD_R) last = j;
            else if (c == BD_L) break;
        }
        if (last < 0) {
            j = K_MAX(j, i + 1);
            continue;
        }
        int a = i, z = last;
        while (a < z && web_bidi_class(all.v[out[a].at].cp) != BD_R) a++;
        /* reverse the runs, keeping the order inside each */
        SvgGlyph *t = k_alloc((size_t)(z - a + 1) * sizeof(*t));
        int k = z - a + 1;
        for (int b = a, w; b <= z; b = w) {
            int in = web_bidi_class(all.v[out[b].at].cp) == BD_R;
            for (w = b; w <= z && (web_bidi_class(all.v[out[w].at].cp) == BD_R) == in; w++) {}
            k -= w - b;
            memcpy(t + k, out + b, (size_t)(w - b) * sizeof(*t));
        }
        memcpy(out + a, t, (size_t)(z - a + 1) * sizeof(*t));
        k_free(t);
        j = last + 1;
    }
    r->n = no;
    r->v = k_arena_alloc(&d->arena, (size_t)no * sizeof(*r->v) + 1);
    if (no) memcpy(r->v, out, (size_t)no * sizeof(*r->v));
    n->box = (struct Box *)(void *)r;
    k_free(out);
    k_free(all.v);
    k_free(g.v);
    k_free(faces);
}

void svg_shape_text(WebDoc *d) {
    for (WebNode *n = d->root; n; n = web_next_node(n, d->root)) {
        const WebNode *up = n->parent;
        if (n->name || !up || up->ns != WEB_NS_SVG || !up->style || up->style->display == DISP_NONE || !n->text_len) continue;
        int in_text = 0;
        for (const WebNode *q = up; q && q->ns == WEB_NS_SVG && !in_text; q = q->parent) in_text = !strcmp(q->name, "text");
        if (in_text) shape_node(d, n);
    }
}

/* ---- placing ------------------------------------------------------------------------ */

typedef struct Spot {
    const WebNode *el, *path;
    const SvgGlyph *g;
    float x, y, turn, adv, wide;
    int chunk;
} Spot;

typedef struct Lists {   /* positions given letter by letter */
    const struct Lists *up;
    float *v[5];         /* x y dx dy rotate */
    int n[5], used;      /* characters so far */
} Lists;

typedef struct Placing {
    Svg *s;
    Spot *v;
    int n, cap;
    float x, y;
    int space, chunk;
    const WebNode *path;
    int fresh;           /* the first letter on a path starts there */
} Placing;

static float *list(const Svg *s, const WebNode *n, const char *name, float basis, int *count) {
    const char *p = web_attr(n, name), *e;
    float *v = NULL;
    int k = 0, cap = 0;
    while (p && *p && k < 10000) {
        while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\t' || *p == '\r') p++;
        float x = svg_unit_length(p, &e, basis, n->style->font_size);
        if (e == p) break;
        K_PUSH(v, k, cap, x);
        p = e;
    }
    (void)s;
    *count = k;
    return v;
}

static int given(const Lists *l, int which, float *out) {
    for (; l; l = l->up) {
        int i = l->used;
        if (which == 4 && l->n[4]) i = K_MIN(i, l->n[4] - 1); /* the last angle goes on */
        if (i < l->n[which]) return *out = l->v[which][i], 1;
    }
    return 0;
}

static float rise(const Placing *q, const WebNode *el, const KFontMetrics *m) {
    float y = 0, size = el->style->font_size;
    int kw = el->style->dominant_baseline;
    if (kw == 1) y = m->x_height / 2 * size;
    else if (kw == 2) y = (0.88f - 0.12f) / 2 * size;
    else if (kw == 3) y = m->ascent * 0.8f * size;
    else if (kw == 4) y = -m->descent * size;
    else if (kw == 5) y = m->ascent * size;
    for (const WebNode *n = el; n && n->style && strcmp(n->name, "text"); n = n->parent) {
        const CssVAlign *a = &n->style->baseline_shift;
        float up = n->parent && n->parent->style ? n->parent->style->font_size : size;
        y -= a->kw == VA_SUB ? -0.2f * up : a->kw == VA_SUPER ? 0.4f * up : a->kw == VA_LEN ? css_px(a->len, up) : 0;
    }
    (void)q;
    return y;
}

static void letters(Placing *q, const WebNode *el, const WebNode *n, Lists *l) {
    const SvgRun *r = run_of(n);
    const Style *st = el->style;
    float size = st->font_size, v;
    for (int i = 0; r && i < r->n && q->n < 200000; i++) {
        const SvgGlyph *g = &r->v[i];
        if (g->space && q->space && st->white_space != WS_PRE) continue;
        q->space = g->space;
        Spot o = {el, q->path, g, 0, 0, 0, g->adv * size, 1, 0};
        if (g->head) {
            int moved = given(l, 0, &v) && !q->path;
            if (moved) q->x = v;
            if (given(l, 1, &v) && !q->path) q->y = v, moved = 1;
            if (moved || q->fresh) q->chunk++;
            q->fresh = 0;
            if (given(l, 2, &v)) q->x += v;
            if (given(l, 3, &v)) q->y += v;
            if (given(l, 4, &v)) o.turn = v * (float)K_PI / 180;
            for (Lists *k = l; k; k = (Lists *)k->up) k->used++;
            o.adv += css_px(st->letter_spacing, 0) + (g->space ? css_px(st->word_spacing, 0) : 0);
        }
        o.x = q->x;
        o.y = q->y;
        o.chunk = q->chunk;
        q->x += o.adv;
        K_PUSH(q->v, q->n, q->cap, o);
    }
}

/* textLength: the room it must take. */
static void stretch(Placing *q, const WebNode *n, int from) {
    float want = svg_len(q->s, n, "textlength", q->s->vw, 0), is = 0;
    const char *how = web_attr(n, "lengthadjust");
    int k = q->n - from;
    if (want <= 0 || k < 1) return;
    for (int i = from; i < q->n; i++) is += q->v[i].adv;
    if (is <= 0) return;
    if (how && !strcmp(how, "spacingAndGlyphs")) {
        float x0 = q->v[from].x, by = want / is;
        for (int i = from; i < q->n; i++) q->v[i].x = x0 + (q->v[i].x - x0) * by, q->v[i].adv *= by, q->v[i].wide *= by;
        q->x += want - is;
        return;
    }
    if (k < 2) return;
    float add = (want - is) / (float)(k - 1);
    for (int i = from; i < q->n; i++) q->v[i].x += add * (float)(i - from), q->v[i].adv += i + 1 < q->n ? add : 0;
    q->x += want - is;
}

static void place(Placing *q, const WebNode *n, Lists *up, int depth) {
    static const char *const names[] = {"x", "y", "dx", "dy", "rotate"};
    if (!n->style || n->style->display == DISP_NONE || depth > 40) return;
    if (n->ns != WEB_NS_SVG || !svg_spend(q->s->p, 1)) return;
    Lists l = {up, {NULL, NULL, NULL, NULL, NULL}, {0, 0, 0, 0, 0}, 0};
    const WebNode *path = q->path;
    int from = q->n, on_path = !strcmp(n->name, "textpath");
    for (int i = 0; i < 5; i++) l.v[i] = list(q->s, n, names[i], i & 1 ? q->s->vh : q->s->vw, &l.n[i]);
    if (on_path) {
        q->path = svg_find(q->s->d, svg_href(n)) ? n : NULL;
        q->x = q->y = 0;
        q->fresh = 1;
    }
    for (const WebNode *c = n->first; c; c = c->next) {
        if (c->name) place(q, c, &l, depth + 1);
        else letters(q, n, c, &l);
    }
    if (web_attr(n, "textlength")) stretch(q, n, from);
    if (on_path) q->path = path, q->fresh = 1;
    for (int i = 0; i < 5; i++) k_free(l.v[i]);
}

static void anchor(Placing *q) {
    for (int i = 0, j; i < q->n; i = j) {
        const Style *st = q->v[i].el->style;
        float x1 = q->v[i].x;
        int last = i;
        for (j = i; j < q->n && q->v[j].chunk == q->v[i].chunk; j++)
            if (!q->v[j].g->space) last = j;
        x1 = q->v[last].x + q->v[last].adv;
        int a = st->direction == DIR_RTL ? 2 - st->text_anchor : st->text_anchor;
        float dx = a ? (x1 - q->v[i].x) * (a == 1 ? 0.5f : 1) : 0;
        for (int k = i; k < j && dx != 0; k++) q->v[k].x -= dx;
    }
}

/* ---- along a path ----------------------------------------------------------------------- */

typedef struct Track { KPt *p; float *at; int n, cap, cap2; } Track;

static void step(Track *t, KPt q, int jump) {
    float at = t->n ? t->at[t->n - 1] + (jump ? 0 : hypotf(q.x - t->p[t->n - 1].x, q.y - t->p[t->n - 1].y)) : 0;
    int n = t->n;
    K_PUSH(t->p, t->n, t->cap, q);
    K_PUSH(t->at, n, t->cap2, at);
}

static void track(const Svg *s, const WebNode *n, Track *t) {
    const WebNode *shape = svg_find(s->d, svg_href(n));
    KPath raw = {0}, p = {0};
    memset(t, 0, sizeof(*t));
    if (!shape || !svg_shape(s, shape, &raw)) {
        k_path_free(&raw);
        return;
    }
    k_path_append(&p, &raw, svg_transform(web_attr(shape, "transform")));
    const KPt *q = p.pts;
    KPt first = {0, 0};
    for (int i = 0; i < p.nverbs && t->n < 100000; i++) {
        if (p.verbs[i] == K_MOVE) step(t, first = *q++, 1);
        else if (p.verbs[i] == K_LINE) step(t, *q++, 0);
        else if (p.verbs[i] == K_CLOSE) step(t, first, 0);
        else {
            KPt a = t->n ? t->p[t->n - 1] : q[0];
            for (int k = 1; k <= 24; k++) {
                float u = (float)k / 24, v = 1 - u, c0 = v * v * v, c1 = 3 * v * v * u, c2 = 3 * v * u * u, c3 = u * u * u;
                KPt b = {c0 * a.x + c1 * q[0].x + c2 * q[1].x + c3 * q[2].x, c0 * a.y + c1 * q[0].y + c2 * q[1].y + c3 * q[2].y};
                step(t, b, 0);
            }
            q += 3;
        }
    }
    k_path_free(&raw);
    k_path_free(&p);
}

static int on_track(const Track *t, float at, KPt *q, float *turn) {
    if (t->n < 2 || at < 0 || at > t->at[t->n - 1]) return 0;
    int lo = 0, hi = t->n - 1;
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (t->at[mid] <= at) lo = mid;
        else hi = mid;
    }
    float len = t->at[hi] - t->at[lo], k = len > 0 ? (at - t->at[lo]) / len : 0;
    q->x = t->p[lo].x + (t->p[hi].x - t->p[lo].x) * k;
    q->y = t->p[lo].y + (t->p[hi].y - t->p[lo].y) * k;
    *turn = atan2f(t->p[hi].y - t->p[lo].y, t->p[hi].x - t->p[lo].x);
    return 1;
}

/* ---- painting ------------------------------------------------------------------------------- */

static int decoration(const WebNode *n) {
    int d = 0;
    for (; n && n->style; n = n->parent) {
        d |= n->style->deco_line;
        if (!strcmp(n->name, "text")) break;
    }
    return d;
}

void svg_text(Svg *s, const WebNode *n, KMat m) {
    Placing q;
    Track t;
    const WebNode *path = NULL;
    memset(&q, 0, sizeof(q));
    memset(&t, 0, sizeof(t));
    q.s = s;
    q.space = 1;
    place(&q, n, NULL, 0);
    anchor(&q);
    for (int i = 0, j; i < q.n; i = j) {
        KPath out = {0};
        const WebNode *el = q.v[i].el;
        const Style *st = el->style;
        int deco = decoration(el);
        for (j = i; j < q.n && q.v[j].el == el; j++) {
            const Spot *o = &q.v[j];
            const Face *f = s->d->faces[o->g->face];
            const KFontMetrics *k = k_font_metrics(f->font);
            float z = st->font_size, turn = o->turn, y = o->y + rise(&q, el, k), along = o->x;
            KMat to = k_mat(z * o->wide, 0, f->oblique ? z * 0.2f : 0, -z, o->g->x * z * o->wide, -o->g->y * z);
            if (o->path) {
                if (o->path != path) {
                    k_free(t.p);
                    k_free(t.at);
                    track(s, path = o->path, &t);
                }
                KPt at;
                float bend, len = t.n ? t.at[t.n - 1] : 0, start = svg_len(s, path, "startoffset", len, 0);
                if (!on_track(&t, start + along + o->adv / 2, &at, &bend)) continue;
                to = k_mat_mul(to, k_mat(1, 0, 0, 1, -o->adv / 2, y));
                float c = cosf(bend), v = sinf(bend);
                to = k_mat_mul(to, k_mat(c, v, -v, c, at.x, at.y));
            } else {
                float c = cosf(turn), v = sinf(turn);
                to = k_mat_mul(to, k_mat(c, v, -v, c, along, y));
            }
            KPath one = {0};
            if (!o->g->space && k_font_outline(f->font, o->g->glyph, &one)) k_path_append(&out, &one, to);
            k_path_free(&one);
            for (int b = 1; b <= 4 && deco; b <<= 1) {
                if (!(deco & b) || o->path) continue;
                float thick = K_CLAMP(k->underline_size, 0.03f, 0.12f) * z;
                float at = b == DECO_UNDERLINE ? K_CLAMP(-k->underline_pos, 0.08f, 0.2f) * z : b == DECO_OVERLINE ? -k->ascent * z : -0.3f * z;
                k_path_rect(&out, along, y + at - thick / 2, o->adv, thick);
            }
        }
        if (out.nverbs && st->visibility == VIS_VISIBLE) svg_draw_path(s, st, &out, m);
        k_path_free(&out);
    }
    k_free(t.p);
    k_free(t.at);
    k_free(q.v);
}
