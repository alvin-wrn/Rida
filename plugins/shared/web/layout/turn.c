/*
 * Writing modes. Layout only knows horizontal lines, one below another. A box
 * with vertical text gets styles with its sides renamed, and is painted turned.
 * Where the direction changes in the middle of a page, a BOX_TURN stands
 * between both worlds: outside it is a box of the page, inside it holds one
 * box laid out in its own coordinates.
 *
 * Lines that go from left to right with their letters turned clockwise
 * (vertical-lr) are no rotation of anything: they are laid out like
 * vertical-rl, and then every box is put at the same distance from the other
 * end of its parent.
 */
#include "web/paint/paint.h"

static int turns_of(int orient) { return orient == OR_CCW ? 3 : orient != OR_NONE; } /* quarters, clockwise */

int web_orient(int writing_mode) {
    static const u8 v[] = {OR_NONE, OR_RL, OR_LR, OR_RL, OR_CCW}; /* as WM_* */
    return v[writing_mode];
}

int web_turn_between(int outer, int inner) { return (turns_of(inner) - turns_of(outer)) & 3; }

/* ---- styles ------------------------------------------------------------------- */

static void turn_style(KArena *a, Style *s, int orient) {
    /* physical side of the start of the block, end of the line, end of the block, start of the line */
    static const u8 sides[][4] = {{0, 1, 2, 3}, {1, 2, 3, 0}, {3, 2, 1, 0}, {3, 0, 1, 2}};
    const u8 *from = sides[orient];
    s->turned = 1;
    if (!orient) return;
    Style *up = k_arena_alloc(a, sizeof(*up));
    *up = *s;
    s->orient = (u8)orient;
    s->upright = up;
    for (int i = 0; i < 4; i++) {
        s->margin[i] = up->margin[from[i]];
        s->padding[i] = up->padding[from[i]];
        s->border_width[i] = up->border_width[from[i]];
        s->border_style[i] = up->border_style[from[i]];
        s->border_color[i] = up->border_color[from[i]];
        s->inset[i] = up->inset[from[i]];
    }
    s->width = up->height;
    s->height = up->width;
    s->min_width = up->min_height;
    s->min_height = up->min_width;
    s->max_width = up->max_height;
    s->max_height = up->max_width;
    if (up->aspect > 0) s->aspect = 1 / up->aspect;
}

Style *web_oriented(KArena *a, const Style *s, int orient) {
    Style *o = k_arena_alloc(a, sizeof(*o));
    *o = s->upright ? *s->upright : *s;
    o->display = s->display;
    o->flt = s->flt;
    o->upright = NULL;
    turn_style(a, o, orient);
    return o;
}

void web_turn_styles(WebDoc *d) {
    Style *root = d->root->style;
    const WebNode *body = web_find_tag(d->root, TAG_body);
    if (!d->is_image && !d->view.fixed && d->view.page_height <= 0) { /* the page takes the direction of the body */
        if (body && body->style) root->writing_mode = body->style->writing_mode;
        d->vertical = web_orient(root->writing_mode);
    }
    if (!d->is_image) turn_style(&d->arena, root, d->vertical);
    for (WebNode *n = d->root; n; n = web_next_node(n, d->root)) {
        if (!n->name || !n->style || n->ns) continue;
        if (n->style->writing_mode && !n->style->turned) turn_style(&d->arena, n->style, web_orient(n->style->writing_mode));
        for (int p = 0; n->pseudo && p < PSEUDO_COUNT; p++) {
            Style *s = n->pseudo->v[p];
            if (s && s->writing_mode && !s->turned) turn_style(&d->arena, s, web_orient(s->writing_mode));
        }
    }
}

/* The box of the page that stands for one written in another direction, and the
 * style left for that one. */
Style *web_outer_style(KArena *a, const Style *s, int orient, Style *inner) {
    Style *from = web_oriented(a, s, orient), *o = css_anonymous_style(a, from, s->display);
    o->orient = from->orient;
    o->position = s->position;
    o->flt = s->flt;
    o->clear = s->clear;
    memcpy(o->margin, from->margin, sizeof(o->margin));
    memcpy(o->inset, from->inset, sizeof(o->inset));
    o->z_index = s->z_index;
    o->vertical_align = s->vertical_align;
    o->break_before = s->break_before;
    o->break_after = s->break_after;
    o->break_inside = BRK_AVOID;
    o->column_span_all = s->column_span_all;
    o->align_self = s->align_self;
    o->justify_self = s->justify_self;
    o->flex_grow = s->flex_grow;
    o->flex_shrink = s->flex_shrink;
    o->order = s->order;
    memcpy(o->grid_line, s->grid_line, sizeof(o->grid_line));
    if (css_is_len(from->width)) o->width.kind = L_FIT_CONTENT; /* it is decided inside */
    if (css_is_len(from->height)) o->height.kind = L_FIT_CONTENT;
    *inner = *s;
    memset(inner->margin, 0, sizeof(inner->margin));
    for (int i = 0; i < 4; i++) inner->inset[i].kind = L_AUTO;
    inner->position = POS_STATIC;
    inner->flt = FLOAT_NONE;
    inner->clear = 0;
    inner->z_index.is_auto = 1;
    inner->display = css_blockify(s->display);
    inner->break_before = inner->break_after = BRK_AUTO;
    inner->column_span_all = 0;
    return o;
}

/* ---- coordinates ------------------------------------------------------------------ */

/* From a box as seen on the page to the same box as laid out, w x h there. */
KMat web_upright_mat(int orient, float w, float h) {
    if (orient == OR_CCW) return k_mat(0, 1, -1, 0, w, 0);
    return orient ? k_mat(0, -1, 1, 0, 0, h) : k_mat_identity();
}

void web_upright_sides(int orient, const float in[4], float out[4]) {
    static const u8 from[][4] = {{0, 1, 2, 3}, {3, 0, 1, 2}, {3, 0, 1, 2}, {1, 2, 3, 0}};
    for (int i = 0; i < 4; i++) out[i] = in[from[orient][i]];
}

/* From the inside of a BOX_TURN to the outside. */
KMat web_turn_mat(const Box *b) {
    const Box *c = b->first;
    switch (b->turn) {
    case 1: return k_mat(0, 1, -1, 0, c->h, 0);
    case 2: return k_mat(-1, 0, 0, -1, c->w, c->h);
    case 3: return k_mat(0, -1, 1, 0, 0, c->w);
    }
    return k_mat_identity();
}

/* A vertical document is a strip cut in screenfuls. Slice `k` of it: where it is painted, and where it starts. */
KMat web_strip_mat(const WebDoc *d, int k, float *from) {
    float at = (float)k * d->page_h, top = (float)k * d->view.height, side = d->view.margin_y;
    *from = at;
    if (d->vertical == OR_CCW) return k_mat(0, -1, 1, 0, side - at, top + d->view.height);
    if (d->vertical == OR_RL) return k_mat(0, 1, -1, 0, d->view.width - side + at, top);
    *from = d->root_box->h - at - d->page_h;
    return k_mat(0, 1, -1, 0, side + d->root_box->h - at, top);
}

int web_strip_at(const WebDoc *d, float y, float h) {
    if (d->vertical == OR_LR) y = d->root_box->h - y - h;
    return K_MAX((int)((y + 0.01f) / d->page_h), 0);
}

/* ---- layout --------------------------------------------------------------------------- */

void web_layout_turn(Layout *L, Box *b, float cb_w, const Place *p) {
    Layout in = *L;
    Place q = web_place();
    Box *c = b->first;
    int across = b->turn & 1;
    const WebView *v = &L->d->view;
    float screen = b->style->orient ? v->width : v->page_height > 0 ? v->page_height : v->height;
    float room = p->cb_h >= 0 ? p->cb_h : K_MAX(screen - 2 * v->margin_y, 50);
    in.page_h = 0;
    in.rows = NULL;
    in.notes_ok = 0;
    q.force_w = across ? p->force_h : p->force_w;
    q.force_h = across ? p->force_w : p->force_h;
    q.cb_h = across ? cb_w : p->cb_h;
    q.shrink = across || p->shrink;
    web_layout_box(&in, c, across ? room : K_MAX(cb_w - b->margin[1] - b->margin[3], 0), &q);
    L->budget = in.budget;
    c->x = c->y = 0;
    b->w = across ? c->h : c->w;
    b->h = across ? c->w : c->h;
}

/* ---- left to right --------------------------------------------------------------------- */

static void swap_ends(float v[4]) {
    float t = v[0];
    v[0] = v[2];
    v[2] = t;
}

static void mirror_children(Box *b, const Box *in, float h) {
    for (Box *c = b->first; c; c = c->next) {
        if (c->type == BOX_INLINE) mirror_children(c, in, h);
        else if (c->type >= BOX_TABLE && (!in->lines || c->abs || c->flt)) c->y = h - c->y - c->h;
        else if (c->type == BOX_BLOCK && (!in->lines || c->abs || c->flt)) c->y = h - c->y - c->h;
    }
}

static void mirror(Box *b, int depth) {
    if (depth > 2 * WEB_MAX_NESTING) return;
    if (b->style->orient == OR_LR && b->type != BOX_INLINE && b->type != BOX_TEXT) {
        if (b->type != BOX_RUBY && b->type != BOX_TURN) mirror_children(b, b, b->h);
        Inline *in = b->lines ? b->inl : NULL;
        for (int i = 0; in && i < in->nlines; i++) {
            Line *l = &in->lines[i];
            float dy = b->h - 2 * l->y - l->h;
            l->y += dy;
            l->baseline += dy;
            for (int k = l->f0; k < l->f1; k++) {
                in->frags[k].y += dy;
                if (in->frags[k].type == FRAG_OBJECT) in->frags[k].box->y += dy;
            }
        }
        for (int i = 0, j = in ? in->nlines - 1 : 0; i < j; i++, j--) { /* painting looks for them from the top */
            Line t = in->lines[i];
            in->lines[i] = in->lines[j];
            in->lines[j] = t;
        }
        if (b->marker_box) b->marker_box->y = b->h - b->marker_box->y - b->marker_box->h;
        if (b->slices) b->slices->mirror = b->h;
        if (b->table) {
            Table *t = b->table;
            t->grid_y = b->h - t->grid_y - t->grid_h;
            swap_ends(t->edge);
            for (Box *c = t->captions; c; c = c->next) c->y = b->h - c->y - c->h;
        }
        if (b->cell) {
            Edge e = b->cell->edge[0];
            b->cell->edge[0] = b->cell->edge[2];
            b->cell->edge[2] = e;
        }
        swap_ends(b->margin);
        swap_ends(b->pad);
        swap_ends(b->border);
    }
    for (Box *c = b->first; c; c = c->next) mirror(c, depth + 1);
    if (b->marker_box) mirror(b->marker_box, depth + 1);
    for (Box *c = b->table ? b->table->captions : NULL; c; c = c->next) mirror(c, depth + 1);
}

void web_exchange_ends(WebDoc *d) {
    int any = 0;
    for (const WebNode *n = d->root; n && !any; n = web_next_node(n, d->root)) any = n->name && n->style && n->style->writing_mode == WM_VERTICAL_LR;
    if (!any) return;
    if (d->root_box) mirror(d->root_box, 0);
    for (int i = 0; i < d->nforeign; i++) mirror(d->foreign[i], 0);
}