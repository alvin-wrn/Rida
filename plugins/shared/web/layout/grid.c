/* Grids: explicit and implicit tracks, areas, spans, automatic placement. */
#include "web/layout/box.h"

#define MAX_TRACKS 256

typedef struct Track {
    CssLen min, max;
    float size, limit, pos;
} Track;

typedef struct Axis {
    Track v[MAX_TRACKS];
    int n, given;          /* all, and those of the template */
    const char *names[MAX_TRACKS + 1];
} Axis;

typedef struct GItem {
    Box *b;
    int at[2], span[2];    /* row, column; at < 0 = automatic */
    int order;
    float edge[2];         /* what is around it besides its margins: subgrids; or pushes it down to a baseline */
    u8 lent[2];            /* its own items take part in the tracks instead */
} GItem;

#define MAX_SUBGRIDS 6
/* What a grid lends to one inside it, per axis. */
typedef struct SubGrid {
    int n[2];              /* 0 = that axis is its own */
    float *size[2], gap[2];
    int measuring;         /* the rows are not known yet */
} SubGrid;

typedef struct Grid {
    Axis axis[2];          /* rows, columns */
    GItem *items;
    int n, cap;
    GItem *guests[2];      /* items of subgrids, for the size of the tracks */
    int nguests[2], cguests[2];
    float gap[2];
} Grid;

/* ---- the template --------------------------------------------------------------- */

static void add_track(Axis *a, const CssTrack *t) {
    if (a->n >= MAX_TRACKS) return;
    if (t->names) a->names[a->n] = t->names;
    a->v[a->n].min = t->min;
    a->v[a->n++].max = t->max;
}

static float track_length(const CssTrack *t, float room) {
    float hi = css_is_len(t->max) ? css_px(t->max, room) : 0, lo = css_is_len(t->min) ? css_px(t->min, room) : 0;
    return K_MAX(K_MAX(hi, lo), 1);
}

static void read_template(Axis *a, const CssList *list, float room, float gap) {
    const CssTrack *t = list->v;
    float used = 0;
    int autos = 0;
    for (int i = 0; i < list->n; i++) {
        if (t[i].autos) autos++;
        else used += track_length(&t[i], room) + gap;
    }
    for (int i = 0; i < list->n; i++) {
        int times = 1;
        if (t[i].autos) {
            times = room > 0 ? (int)K_CLAMP((room - used + gap) / ((track_length(&t[i], room) + gap) * (float)autos), 1, MAX_TRACKS) : 1;
        }
        while (times--) add_track(a, &t[i]);
    }
    a->given = a->n;
}

/* ---- lines ----------------------------------------------------------------------------- */

static int word_in(const char *list, const char *w) {
    size_t n = strlen(w);
    for (const char *s = list; s && *s;) {
        size_t k = strcspn(s, " ");
        if (k == n && !strncmp(s, w, n)) return 1;
        s += k;
        while (*s == ' ') s++;
    }
    return 0;
}

/* Rectangle of a named area: r[0] first row, r[1] first column, then the ends. */
static int find_area(const Style *s, const char *name, int r[4]) {
    int found = 0;
    for (int row = 0; row < s->grid_areas.n; row++) {
        const char *p = ((const char *const *)s->grid_areas.v)[row];
        for (int col = 0; *p; col++) {
            while (*p == ' ') p++;
            size_t k = strcspn(p, " ");
            if (!k) break;
            if (k == strlen(name) && !strncmp(p, name, k)) {
                if (!found) r[0] = row, r[1] = col;
                r[2] = row + 1;
                r[3] = found ? K_MAX(r[3], col + 1) : col + 1;
                found = 1;
            }
            p += k;
        }
    }
    return found;
}

/* 0-based line, or -1. `end`: 0 or 1; axis 0 = rows. */
static int line_of(const Style *s, const Axis *a, const CssGridLine *g, int axis, int end) {
    int r[4];
    if (!g->set || g->span) return -1;
    if (g->name) {
        if (find_area(s, g->name, r)) return r[axis + end * 2];
        int want = g->n ? g->n : 1;
        for (int i = 0; i <= a->given; i++)
            if (word_in(a->names[i], g->name) && --want == 0) return i;
        return -1;
    }
    if (g->n > 0) return K_MIN(g->n - 1, MAX_TRACKS - 1);
    return g->n < 0 ? K_MAX(a->given + 1 + g->n, 0) : -1;
}

static void placement(const Style *s, Grid *g, GItem *it) {
    const CssGridLine *l = it->b->style->grid_line;
    for (int axis = 0; axis < 2; axis++) {
        int a = line_of(s, &g->axis[axis], &l[axis], axis, 0), z = line_of(s, &g->axis[axis], &l[axis + 2], axis, 1);
        int span = l[axis].span ? l[axis].n : l[axis + 2].span ? l[axis + 2].n : 1;
        span = K_CLAMP(span, 1, MAX_TRACKS);
        if (a >= 0 && z >= 0) {
            if (z < a) { int t = a; a = z; z = t; }
            span = K_MAX(z - a, 1);
        } else if (z >= 0) {
            a = K_MAX(z - span, 0);
        }
        it->at[axis] = a >= 0 ? K_MIN(a, MAX_TRACKS - 1) : -1;
        it->span[axis] = a >= 0 ? K_MIN(span, MAX_TRACKS - it->at[axis]) : span;
    }
}

/* ---- automatic placement ------------------------------------------------------------------- */

static int is_free(const u8 *used, const GItem *it, int r, int c) {
    if (r + it->span[0] > MAX_TRACKS || c + it->span[1] > MAX_TRACKS) return 0;
    for (int y = r; y < r + it->span[0]; y++)
        for (int x = c; x < c + it->span[1]; x++)
            if (used[y * MAX_TRACKS + x]) return 0;
    return 1;
}

static void occupy(u8 *used, GItem *it, int r, int c) {
    it->at[0] = K_MIN(r, MAX_TRACKS - it->span[0]);
    it->at[1] = K_MIN(c, MAX_TRACKS - it->span[1]);
    for (int y = it->at[0]; y < it->at[0] + it->span[0]; y++)
        for (int x = it->at[1]; x < it->at[1] + it->span[1]; x++) used[y * MAX_TRACKS + x] = 1;
}

static void place_all(const Style *s, Grid *g) {
    u8 *used = k_alloc(MAX_TRACKS * MAX_TRACKS);
    int minor = s->grid_flow_column ? 0 : 1, major = !minor; /* axis that fills first */
    int width = K_MAX(g->axis[minor].given, s->grid_areas.n && minor ? 1 : 1);
    for (int i = 0; i < g->n; i++) {
        GItem *it = &g->items[i];
        width = K_MAX(width, (it->at[minor] >= 0 ? it->at[minor] : 0) + it->span[minor]);
        if (it->at[0] >= 0 && it->at[1] >= 0) occupy(used, it, it->at[0], it->at[1]);
    }
    int cur[2] = {0, 0};
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < g->n; i++) {
            GItem *it = &g->items[i];
            if (it->at[0] >= 0 && it->at[1] >= 0) continue;
            int locked = it->at[major] >= 0; /* its row (in row flow) is given: goes first */
            if (locked != !pass) continue;
            int p[2] = {0, 0}, ok = 0;
            if (locked) {
                p[major] = it->at[major];
                for (p[minor] = 0; p[minor] < MAX_TRACKS && !ok; p[minor]++) ok = is_free(used, it, p[0], p[1]);
                p[minor]--;
            } else {
                if (!s->grid_dense) p[0] = cur[0], p[1] = cur[1];
                if (it->at[minor] >= 0) {
                    if (it->at[minor] < p[minor]) p[major]++;
                    p[minor] = it->at[minor];
                    for (; p[major] < MAX_TRACKS; p[major]++)
                        if (is_free(used, it, p[0], p[1])) break;
                } else {
                    for (; p[major] < MAX_TRACKS && !ok; p[major]++) {
                        for (; p[minor] + it->span[minor] <= width && !ok; p[minor]++) ok = is_free(used, it, p[0], p[1]);
                        if (ok) break;
                        p[minor] = 0;
                    }
                    p[minor] -= ok;
                }
                cur[0] = p[0];
                cur[1] = p[1];
            }
            occupy(used, it, K_CLAMP(p[0], 0, MAX_TRACKS - 1), K_CLAMP(p[1], 0, MAX_TRACKS - 1));
        }
    }
    k_free(used);
}

static void implicit(Axis *a, const CssList *list, int need) {
    static const CssTrack plain = {{0, 0, NULL, L_AUTO}, {0, 0, NULL, L_AUTO}, NULL, 0};
    int first = a->n;
    while (a->n < need && a->n < MAX_TRACKS)
        add_track(a, list->n ? &((const CssTrack *)list->v)[(a->n - first) % list->n] : &plain);
}

/* ---- sizes ------------------------------------------------------------------------------------ */

static float contribution(Layout *L, const Grid *g, const GItem *it, int axis, int max) {
    Box *c = it->b;
    if (axis) {
        web_intrinsic(L, c);
        return (max ? c->max_w : c->min_w) + c->margin[1] + c->margin[3] + it->edge[1];
    }
    (void)g;
    return c->h + c->margin[0] + c->margin[2] + it->edge[0];
}

static void size_tracks(Layout *L, Grid *g, int axis, float room, int stretch) {
    Axis *a = &g->axis[axis];
    float gap = g->gap[axis];
    int total = g->n + g->nguests[axis];
    for (int i = 0; i < a->n; i++) {
        Track *t = &a->v[i];
        t->size = css_is_len(t->min) && !(css_has_pct(t->min) && room < 0) ? K_MAX(css_px(t->min, room), 0) : 0;
        t->limit = css_is_len(t->max) && !(css_has_pct(t->max) && room < 0) ? K_MAX(css_px(t->max, room), t->size) : -1;
    }
    for (int span = 1; span <= a->n; span++) {
        for (int i = 0; i < total; i++) {
            const GItem *it = i < g->n ? &g->items[i] : &g->guests[axis][i - g->n];
            if (it->span[axis] != span || it->at[axis] + span > a->n || it->lent[axis]) continue;
            float have = gap * (float)(span - 1);
            int flexible = 0, growable = 0;
            for (int k = it->at[axis]; k < it->at[axis] + span; k++) {
                const Track *t = &a->v[k];
                have += t->size;
                flexible += t->max.kind == L_FR;
                growable += !css_is_len(t->min) || (css_has_pct(t->min) && room < 0);
            }
            if (!growable || (flexible && span > 1)) continue;
            float need[2] = {contribution(L, g, it, axis, 0), contribution(L, g, it, axis, 1)};
            for (int k = it->at[axis]; k < it->at[axis] + span; k++) {
                Track *t = &a->v[k];
                if (css_is_len(t->min) && !(css_has_pct(t->min) && room < 0)) continue;
                float lo = t->min.kind == L_MAX_CONTENT ? need[1] : need[0];
                if (lo > have) t->size += (lo - have) / (float)growable;
                if (t->max.kind != L_FR && !css_is_len(t->max)) {
                    float hi = t->max.kind == L_MIN_CONTENT ? need[0] : need[1];
                    t->limit = K_MAX(K_MAX(t->limit, t->size), t->size + (hi - K_MAX(have, lo)) / (float)growable);
                }
            }
        }
        if (span > 1 && span < a->n && span > 16) span = a->n - 1; /* very wide items: only the full ones still matter */
    }
    float used = gap * (float)(a->n - 1), fr = 0;
    for (int i = 0; i < a->n; i++) {
        used += a->v[i].size;
        if (a->v[i].max.kind == L_FR) fr += a->v[i].max.v;
    }
    /* grow up to the limits */
    for (int pass = 0; pass < 8; pass++) {
        int open = 0;
        float left = room < 0 ? 1e9f : room - used;
        for (int i = 0; i < a->n; i++) open += a->v[i].limit > a->v[i].size + 0.01f;
        if (!open || left <= 0.01f) break;
        for (int i = 0; i < a->n; i++) {
            Track *t = &a->v[i];
            float add = K_MIN(t->limit - t->size, left / (float)open);
            if (add <= 0) continue;
            t->size += add;
            used += add;
        }
    }
    if (fr > 0) {
        float unit = 0, left = room - gap * (float)(a->n - 1);
        if (room >= 0) {
            u8 fixed[MAX_TRACKS] = {0};
            for (int pass = 0; pass < a->n + 1; pass++) {
                float sum = 0, free = left;
                int again = 0;
                for (int i = 0; i < a->n; i++) {
                    if (a->v[i].max.kind == L_FR && !fixed[i]) sum += a->v[i].max.v;
                    else free -= a->v[i].size;
                }
                unit = K_MAX(free, 0) / K_MAX(sum, 1);
                for (int i = 0; i < a->n; i++)
                    if (a->v[i].max.kind == L_FR && !fixed[i] && a->v[i].size > unit * a->v[i].max.v) fixed[i] = 1, again = 1;
                if (!again) break;
            }
        } else {
            for (int i = 0; i < a->n; i++)
                if (a->v[i].max.kind == L_FR) unit = K_MAX(unit, a->v[i].size / K_MAX(a->v[i].max.v, 1));
            for (int i = 0; i < total; i++) {
                const GItem *it = i < g->n ? &g->items[i] : &g->guests[axis][i - g->n];
                if (it->span[axis] == 1 && !it->lent[axis] && it->at[axis] < a->n && a->v[it->at[axis]].max.kind == L_FR)
                    unit = K_MAX(unit, contribution(L, g, it, axis, 1) / K_MAX(a->v[it->at[axis]].max.v, 1));
            }
        }
        for (int i = 0; i < a->n; i++)
            if (a->v[i].max.kind == L_FR) a->v[i].size = K_MAX(a->v[i].size, unit * a->v[i].max.v);
    } else if (stretch && room > used) {
        int autos = 0;
        for (int i = 0; i < a->n; i++) autos += a->v[i].max.kind == L_AUTO;
        for (int i = 0; i < a->n; i++)
            if (a->v[i].max.kind == L_AUTO) a->v[i].size += (room - used) / (float)autos;
    }
}

/* Positions of the tracks; returns the length of them all. */
static float line_up(Axis *a, float gap, float room, int how) {
    float used = gap * (float)K_MAX(a->n - 1, 0), at = 0, between = 0, n = (float)K_MAX(a->n, 1);
    for (int i = 0; i < a->n; i++) used += a->v[i].size;
    float free = room >= 0 ? room - used : 0;
    if (how == AL_CENTER) at = free / 2;
    else if (how == AL_END || how == AL_RIGHT) at = free;
    else if (how == AL_BETWEEN && free > 0 && a->n > 1) between = free / (n - 1);
    else if (how == AL_AROUND && free > 0) between = free / n, at = between / 2;
    else if (how == AL_EVENLY && free > 0) between = free / (n + 1), at = between;
    for (int i = 0; i < a->n; i++) {
        a->v[i].pos = at;
        at += a->v[i].size + gap + between;
    }
    return used;
}

static int is_sub(const Box *b, int axis) { return b->sub && b->sub->n[axis] > 0; }

static int wants_sub(const Box *b, int axis) {
    const CssList *l = axis ? &b->style->grid_columns : &b->style->grid_rows;
    return b->type == BOX_GRID && l->n && ((const CssTrack *)l->v)[0].autos == SUBGRID;
}

static Grid *start(Layout *L, Box *b, float w, float h);

static void finish(Grid *g) {
    k_free(g->items);
    k_free(g->guests[0]);
    k_free(g->guests[1]);
    k_free(g);
}

/* An item that is a subgrid: its items count for the tracks of this one. */
static void adopt(Layout *L, Grid *g, GItem *it) {
    Box *c = it->b;
    int want[2] = {wants_sub(c, 0), wants_sub(c, 1)};
    int level = 0;
    if ((!want[0] && !want[1]) || L->depth > WEB_MAX_NESTING) return;
    for (const Box *up = c->parent; up; up = up->parent) level += up->sub != NULL;
    if (level >= MAX_SUBGRIDS) return; /* each level doubles the work */
    if (!c->sub) c->sub = k_arena_alloc(&L->d->arena, sizeof(*c->sub));
    for (int i = 0; i < 2; i++) {
        int n = want[i] ? it->span[i] : 0;
        c->sub->gap[i] = g->gap[i];
        if (c->sub->n[i] == n) continue;
        c->sub->n[i] = n;
        c->sub->size[i] = NULL;
        c->settled = 0;
    }
    L->depth++;
    Grid *in = start(L, c, -1, -1);
    L->depth--;
    web_resolve_edges(c, 0);
    for (int i = 0; i < 2; i++) {
        if (!want[i]) continue;
        float around[2] = {i ? c->margin[3] + c->border[3] + c->pad[3] : c->margin[0] + c->border[0] + c->pad[0],
                           i ? c->margin[1] + c->border[1] + c->pad[1] : c->margin[2] + c->border[2] + c->pad[2]};
        it->lent[i] = in->n > 0;
        for (int k = 0; k < in->n + in->nguests[i]; k++) {
            GItem one = k < in->n ? in->items[k] : in->guests[i][k - in->n];
            if (one.lent[i]) continue;
            one.edge[i] += one.at[i] == 0 ? around[0] : (in->gap[i] - g->gap[i]) / 2;
            one.edge[i] += one.at[i] + one.span[i] == it->span[i] ? around[1] : (in->gap[i] - g->gap[i]) / 2;
            one.at[i] += it->at[i];
            K_PUSH(g->guests[i], g->nguests[i], g->cguests[i], one);
        }
    }
    finish(in);
}

/* The sizes of its part of the tracks, for a subgrid about to be laid out. */
static void lend(Layout *L, const Grid *g, const GItem *it, int rows_known) {
    Box *c = it->b;
    if (!c->sub) return;
    for (int i = 0; i < 2; i++) {
        const Track *v = &g->axis[i].v[it->at[i]];
        int n = c->sub->n[i];
        if (!n || it->at[i] + n > g->axis[i].n) continue;
        if (!i && c->sub->measuring != !rows_known) c->settled = 0;
        if (!i && !rows_known) continue;
        float *size = c->sub->size[i], own = c->style->gap[i].kind == L_NORMAL ? g->gap[i] : K_MAX(css_px(c->style->gap[i], 0), 0);
        if (!size) size = c->sub->size[i] = k_arena_alloc(&L->d->arena, (size_t)n * sizeof(*size)), c->settled = 0;
        for (int k = 0; k < n; k++) {
            float after = k + 1 < n ? v[k + 1].pos - v[k].pos - v[k].size : 0, before = k ? v[k].pos - v[k - 1].pos - v[k - 1].size : 0;
            float now = v[k].size + (k ? (before - own) / 2 : 0) + (k + 1 < n ? (after - own) / 2 : 0);
            if (!k) now -= i ? c->margin[3] + c->border[3] + c->pad[3] : c->margin[0] + c->border[0] + c->pad[0];
            if (k == n - 1) now -= i ? c->margin[1] + c->border[1] + c->pad[1] : c->margin[2] + c->border[2] + c->pad[2];
            now = K_MAX(now, 0);
            if (now != size[k]) size[k] = now, c->settled = 0;
        }
    }
    c->sub->measuring = !rows_known;
}

static Grid *start(Layout *L, Box *b, float w, float h) {
    const Style *s = b->style;
    Grid *g = k_alloc(sizeof(*g));
    for (int i = 0; i < 2; i++) {
        const CssList *l = i ? &s->grid_columns : &s->grid_rows;
        g->gap[i] = is_sub(b, i) && s->gap[i].kind == L_NORMAL ? b->sub->gap[i] : K_MAX(css_px(s->gap[i], w), 0);
        if (!is_sub(b, i)) {
            if (l->n && ((const CssTrack *)l->v)[0].autos != SUBGRID) read_template(&g->axis[i], l, i ? w : h, g->gap[i]);
            continue;
        }
        Axis *a = &g->axis[i]; /* borrowed */
        a->n = a->given = K_MIN(b->sub->n[i], MAX_TRACKS);
        for (int k = 0; k <= a->n && k < l->n; k++) a->names[k] = ((const CssTrack *)l->v)[k].names;
        for (int k = 0; k < a->n; k++) {
            if (b->sub->size[i] && (i || !b->sub->measuring)) a->v[k].min.v = a->v[k].max.v = b->sub->size[i][k];
            else a->v[k].min.kind = a->v[k].max.kind = L_AUTO;
        }
    }
    for (Box *c = b->first; c; c = c->next) {
        if (c->abs) {
            c->static_x = web_inner_x(b);
            c->static_y = web_inner_y(b);
            continue;
        }
        GItem it;
        memset(&it, 0, sizeof(it));
        it.b = c;
        it.order = c->style->order;
        placement(s, g, &it);
        K_PUSH(g->items, g->n, g->cap, it);
    }
    for (int i = 1; i < g->n; i++) {
        GItem t = g->items[i];
        int k = i;
        for (; k && g->items[k - 1].order > t.order; k--) g->items[k] = g->items[k - 1];
        g->items[k] = t;
    }
    int cols = 0;
    for (int i = 0; i < s->grid_areas.n; i++) {
        int k = 0;
        for (const char *p = ((const char *const *)s->grid_areas.v)[i]; *p;) {
            while (*p == ' ') p++;
            k += *p != 0;
            p += strcspn(p, " ");
        }
        cols = K_MAX(cols, k);
    }
    int need[2] = {s->grid_areas.n, cols};
    implicit(&g->axis[0], &s->grid_auto_rows, need[0]);
    implicit(&g->axis[1], &s->grid_auto_columns, need[1]);
    g->axis[0].given = K_MAX(g->axis[0].given, K_MIN(need[0], MAX_TRACKS));
    g->axis[1].given = K_MAX(g->axis[1].given, K_MIN(need[1], MAX_TRACKS));
    place_all(s, g);
    for (int i = 0; i < g->n; i++)
        for (int k = 0; k < 2; k++) need[k] = K_MAX(need[k], g->items[i].at[k] + g->items[i].span[k]);
    for (int i = 0; i < 2; i++) {
        if (!is_sub(b, i)) {
            implicit(&g->axis[i], i ? &s->grid_auto_columns : &s->grid_auto_rows, need[i]);
            continue;
        }
        for (int k = 0; k < g->n; k++) { /* it cannot make more: what goes over stays in the last */
            GItem *it = &g->items[k];
            it->at[i] = K_MIN(it->at[i], g->axis[i].n - 1);
            it->span[i] = K_MIN(it->span[i], g->axis[i].n - it->at[i]);
        }
    }
    /* auto-fit: what nothing uses at the end is not there */
    for (int i = 0; i < 2; i++) {
        const CssList *l = i ? &s->grid_columns : &s->grid_rows;
        Axis *a = &g->axis[i];
        if (l->n && ((const CssTrack *)l->v)[l->n - 1].autos == 2 && a->n == a->given && need[i] >= 1) {
            int used = 1;
            for (int k = 0; k < g->n; k++) used = K_MAX(used, g->items[k].at[i] + g->items[k].span[i]);
            a->n = a->given = K_MIN(a->n, used);
        }
    }
    for (int i = 0; i < g->n; i++) adopt(L, g, &g->items[i]);
    return g;
}

/* Items of a row that share a baseline go down to that of the lowest. */
static void baselines(const Style *s, Grid *g) {
    for (int i = 0; i < g->n; i++) {
        GItem *it = &g->items[i];
        float lowest = 0;
        it->edge[0] = 0;
        for (int k = 0; k < g->n; k++) {
            const Box *c = g->items[k].b;
            int as = c->style->align_self == AL_AUTO ? s->align_items : c->style->align_self;
            if (g->items[k].at[0] != it->at[0] || as != AL_BASELINE) continue;
            float base = web_box_baseline(c, 0);
            base = c->margin[0] + (base < 0 ? c->h : base);
            lowest = K_MAX(lowest, base);
            if (k == i) it->edge[0] = -base;
        }
        if (it->edge[0] < 0) it->edge[0] += lowest;
    }
}

static int shares_baseline(const Style *s, const Grid *g) {
    if (s->align_items == AL_BASELINE) return 1;
    for (int i = 0; i < g->n; i++)
        if (g->items[i].b->style->align_self == AL_BASELINE) return 1;
    return 0;
}

void web_grid_intrinsic(Layout *L, Box *b, float *min, float *max) {
    Grid *g = start(L, b, -1, -1);
    size_tracks(L, g, 1, 0, 0);
    *min = line_up(&g->axis[1], g->gap[1], -1, AL_START);
    size_tracks(L, g, 1, -1, 0);
    *max = K_MAX(line_up(&g->axis[1], g->gap[1], -1, AL_START), *min);
    finish(g);
}

static float extent(const Axis *a, int at, int span) {
    const Track *z = &a->v[K_MIN(at + span, a->n) - 1];
    return z->pos + z->size - a->v[at].pos;
}

float web_layout_grid(Layout *L, Box *b, float w, float h, float fy) {
    const Style *s = b->style;
    Grid *g = start(L, b, w, h);
    Axis *rows = &g->axis[0], *cols = &g->axis[1];
    (void)fy;
    size_tracks(L, g, 1, w, s->justify_content <= AL_STRETCH);
    line_up(cols, g->gap[1], w, s->justify_content);
    for (int pass = 0; pass < 2; pass++) { /* widths give heights, heights give the rows, rows stretch the items */
        for (int i = 0; i < g->n; i++) {
            GItem *it = &g->items[i];
            Box *c = it->b;
            const Style *cs = c->style;
            Place p = web_place();
            float cw = extent(cols, it->at[1], it->span[1]), ch = pass ? extent(rows, it->at[0], it->span[0]) : -1;
            int js = cs->justify_self == AL_AUTO ? s->justify_items : cs->justify_self;
            int as = cs->align_self == AL_AUTO ? s->align_items : cs->align_self;
            web_resolve_edges(c, cw);
            float mx = c->margin[1] + c->margin[3], my = c->margin[0] + c->margin[2];
            int autos = cs->margin[1].kind == L_AUTO || cs->margin[3].kind == L_AUTO, plain = c->type != BOX_REPLACED;
            p.shrink = 1;
            p.cb_h = ch;
            if (js <= AL_STRETCH && !autos && plain && cs->width.kind == L_AUTO) p.force_w = K_MAX(web_clamp_size(c, cw - mx, cw, ch, 0), 0);
            if (pass && as <= AL_STRETCH && plain && cs->height.kind == L_AUTO) p.force_h = K_MAX(web_clamp_size(c, ch - my, cw, ch, 1), 0);
            lend(L, g, it, pass);
            web_layout_box(L, c, cw, &p);
            if (!pass) continue;
            float x = c->margin[3], y = c->margin[0], fx = cw - c->w - mx, fh = ch - c->h - my, dx, dy;
            if (autos) x += cs->margin[3].kind != L_AUTO ? 0 : cs->margin[1].kind == L_AUTO ? fx / 2 : fx;
            else if (js == AL_CENTER) x += fx / 2;
            else if (js == AL_END || js == AL_RIGHT) x += fx;
            if (cs->margin[0].kind == L_AUTO) y += cs->margin[2].kind == L_AUTO ? fh / 2 : fh;
            else if (as == AL_CENTER) y += fh / 2;
            else if (as == AL_END) y += fh;
            else if (as == AL_BASELINE) y += it->edge[0];
            web_relative_offset(c, cw, ch, &dx, &dy);
            x += cols->v[it->at[1]].pos;
            if (s->direction == DIR_RTL) x = w - cols->v[it->at[1]].pos - cw + (x - cols->v[it->at[1]].pos);
            c->x = web_inner_x(b) + x + dx;
            c->y = web_inner_y(b) + rows->v[it->at[0]].pos + y + dy;
        }
        if (pass || (b->sub && b->sub->measuring && b->sub->n[0])) break;
        if (shares_baseline(s, g)) baselines(s, g);
        size_tracks(L, g, 0, h, s->align_content <= AL_STRETCH);
        line_up(rows, g->gap[0], h, s->align_content);
    }
    float used = g->gap[0] * (float)K_MAX(rows->n - 1, 0);
    for (int i = 0; i < rows->n; i++) used += rows->v[i].size;
    finish(g);
    return h >= 0 ? h : used;
}
