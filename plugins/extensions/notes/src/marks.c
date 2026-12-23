/* A small mark in the margin beside each note, which opens it. */
#include "notes.h"

#include <math.h>
#include <stdlib.h>

static const char icon[] = "M6.500 4h11A1.500 1.500 0 0 1 19 5.500V15l-5 5H6.500A1.500 1.500 0 0 1 5 18.500v-13A1.500 1.500 0 0 1 6.500 4zM19 15h-5v5";

typedef struct Mark { u32 note, layout; int page; float x, y, side; } Mark;
static Mark *shown;
static int nshown, cshown;

static int cmp(const void *a, const void *b) { return (((const Mark *)a)->y > ((const Mark *)b)->y) - (((const Mark *)a)->y < ((const Mark *)b)->y); }

/* The same colour, to be read on that paper. */
static u32 legible(u32 c, u32 paper) {
    if ((paper >> 16 & 255) + (paper >> 8 & 255) * 2 + (paper & 255) < 512) return c;
    return 0xFF000000u | (c >> 1 & 0x7F7F7F);
}

static void draw(void *user, const RidaPaint *p) {
    (void)user;
    for (int i = nshown - 1; i >= 0; i--)
        if (shown[i].page == p->page || shown[i].layout != p->layout) shown[i] = shown[--nshown];
    if (!marks) return;
    int first = nshown;
    float side = K_MIN(24 / p->zoom, p->width * 0.08f);
    for (int i = 0; i < count; i++) {
        Note *n = &notes[i];
        RidaPlace at;
        if (n->gone || n->scope == WHOLE || !here(n) || app->anchor_page(app->ctx, &n->at) != p->page) continue;
        note_refine(n);
        if (!app->anchor_find(app->ctx, &n->at, &at) || at.page != p->page) continue;
        Mark m = {n->id, p->layout, p->page, p->width - side * 0.8f, at.y + side / 2, side};
        K_PUSH(shown, nshown, cshown, m);
    }
    qsort(shown + first, (size_t)(nshown - first), sizeof(Mark), cmp);
    for (int i = first; i < nshown; i++) {
        Mark *m = &shown[i];
        if (i > first && m->y < m[-1].y + side) m->y = m[-1].y + side; /* one below the other */
        const Note *n = note_find(m->note);
        u32 c = palette[n->color];
        p->rect(p->ctx, m->x - side / 2, m->y - side / 2, side, side, side * 0.3f, (c & 0xFFFFFF) | (edit_is(n, 1) ? 0x90000000u : 0x48000000u));
        p->icon(p->ctx, icon, m->x, m->y, side * p->zoom * 0.72f, legible(c, p->paper));
    }
}

static int pointer(void *user, RidaPointer *p) {
    static char tip[300];
    (void)user;
    if (p->type != RIDA_POINTER_HOVER && p->type != RIDA_POINTER_CLICK) return 0;
    for (int i = 0; i < nshown && marks; i++) {
        const Mark *m = &shown[i];
        if (m->page != p->page || fabsf(p->x - m->x) > m->side / 2 || fabsf(p->y - m->y) > m->side / 2) continue;
        Note *n = note_find(m->note);
        if (!n || n->gone) return 0;
        if (p->type == RIDA_POINTER_CLICK) {
            const RidaFloating f = {sizeof(f), RIDA_FLOAT_POINT, m->page, m->x, m->y + m->side / 2, 360, 0};
            edit_open(n, 2);
            app->show_floating(app->ctx, "editor", &f);
        }
        note_name(n, tip, sizeof(tip));
        if (!edit_is(n, 1)) p->tip = tip;
        return 1;
    }
    return 0;
}

void marks_start(void) {
    const RidaLayer l = {sizeof(l), "marks", draw, pointer, NULL};
    app->add_layer(app->ctx, &l);
}
