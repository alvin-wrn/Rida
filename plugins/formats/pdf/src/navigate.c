/* Destinations, actions, the outline and link annotations. */
#include "doc.h"

#define MAX_ITEMS 200000

/* Looks a string up in a name tree (ISO 32000-1, 7.9.6). */
static const Obj *name_tree(Doc *d, const Obj *node, const char *key, u32 len, int depth, int *budget) {
    if (node->type != O_DICT || depth > 32 || --*budget < 0) return &obj_null;
    const Obj *names = get(d, node, "Names"), *kids = get(d, node, "Kids");
    if (names->type == O_ARRAY) {
        for (u32 i = 0; i + 1 < names->n; i += 2) {
            const Obj *k = at(d, names, i);
            if (k->type == O_STRING && k->n == len && !memcmp(k->u.s, key, len)) return at(d, names, i + 1);
        }
    }
    for (u32 i = 0; kids->type == O_ARRAY && i < kids->n; i++) {
        const Obj *kid = at(d, kids, i), *limits = get(d, kid, "Limits"), *lo = at(d, limits, 0), *hi = at(d, limits, 1);
        if (lo->type == O_STRING && hi->type == O_STRING) {
            int a = memcmp(key, lo->u.s, K_MIN(len, lo->n)), b = memcmp(key, hi->u.s, K_MIN(len, hi->n));
            if (a < 0 || (!a && len < lo->n) || b > 0 || (!b && len > hi->n)) continue;
        }
        const Obj *o = name_tree(d, kid, key, len, depth + 1, budget);
        if (o->type != O_NULL) return o;
    }
    return &obj_null;
}

Dest dest_resolve(Doc *d, const Obj *o) {
    Dest r = {-1, 0};
    for (int i = 0; i < 4 && (o->type == O_NAME || o->type == O_STRING || o->type == O_DICT); i++) {
        if (o->type == O_DICT) {
            o = get(d, o, "D");
            continue;
        }
        const Obj *named = get(d, get(d, d->catalog, "Dests"), o->u.s);
        if (named->type == O_NULL) {
            int budget = 20000;
            named = name_tree(d, get(d, get(d, d->catalog, "Names"), "Dests"), o->u.s, o->n, 0, &budget);
        }
        o = named;
    }
    if (o->type != O_ARRAY || !o->n) return r;
    r.page = page_index(d, &o->u.a[0]);
    if (r.page < 0) return r;
    const char *how = obj_name(at(d, o, 1));
    int xyz = !strcmp(how, "XYZ"), fit_r = !strcmp(how, "FitR");
    u32 which = xyz ? 3 : fit_r ? 5 : !strcmp(how, "FitH") || !strcmp(how, "FitBH") ? 2 : 0;
    const Obj *top = at(d, o, which);
    if (!which || !obj_is_num(top)) return r;
    const Page *p = page_get(d, r.page);
    if (!p) return r;
    KPt q = k_mat_apply(p->to_css, xyz || fit_r ? (float)obj_num(at(d, o, 2), p->box[0]) : p->box[0], (float)obj_num(top, 0));
    r.y = K_CLAMP(q.y, 0.0f, p->h);
    return r;
}

Dest action_target(Doc *d, const Obj *holder, char **uri) {
    Dest none = {-1, 0};
    const Obj *dest = get(d, holder, "Dest"), *a = get(d, holder, "A");
    *uri = NULL;
    if (dest->type != O_NULL) return dest_resolve(d, dest);
    const char *kind = obj_name(get(d, a, "S"));
    if (!strcmp(kind, "GoTo")) return dest_resolve(d, get(d, a, "D"));
    if (!strcmp(kind, "URI")) {
        const Obj *u = get(d, a, "URI");
        if (u->type == O_STRING && u->n) {
            const Obj *base = get(d, get(d, d->catalog, "URI"), "Base");
            char *s = text_string(u);
            if (base->type == O_STRING && !strchr(s, ':')) {
                KBuf b = {0};
                char *t = text_string(base);
                k_buf_str(&b, t);
                k_buf_str(&b, s);
                k_free(t);
                k_free(s);
                s = k_buf_cstr(&b);
            }
            *uri = s;
        }
    }
    return none;
}

/* ---- outline ------------------------------------------------------------- */

/* Items already listed. Objects never move, so their addresses will do. */
typedef struct Seen {
    const Obj **slot;
    size_t n, cap; /* a power of two */
} Seen;

/* Returns 0 when it was there already. */
static int seen_add(Seen *s, const Obj *o) {
    if (s->n * 2 >= s->cap) {
        Seen bigger = {NULL, 0, s->cap ? s->cap * 2 : 256};
        bigger.slot = k_alloc(bigger.cap * sizeof(*bigger.slot));
        for (size_t i = 0; i < s->cap; i++)
            if (s->slot[i]) seen_add(&bigger, s->slot[i]);
        k_free(s->slot);
        *s = bigger;
    }
    size_t i = (size_t)k_hash(&o, sizeof(o), 0) & (s->cap - 1);
    for (; s->slot[i]; i = (i + 1) & (s->cap - 1))
        if (s->slot[i] == o) return 0;
    s->slot[i] = o;
    s->n++;
    return 1;
}

int outline_walk(Doc *d, RidaOutlineFn fn, void *user) {
    /* An explicit stack and a list of what was visited: damaged files link
     * items in circles. */
    Seen seen = {NULL, 0, 0};
    const Obj *stack[32];
    int depth = 0, budget = MAX_ITEMS;
    const Obj *o = get(d, get(d, d->catalog, "Outlines"), "First");
    while (budget-- > 0) {
        if (o->type != O_DICT || !seen_add(&seen, o)) {
            if (!depth) break;
            o = get(d, stack[--depth], "Next");
            continue;
        }
        char *title = text_string(get(d, o, "Title")), *uri;
        for (char *s = title; *s; s++)
            if ((u8)*s < 0x20) *s = ' ';
        Dest t = action_target(d, o, &uri);
        RidaOutlineItem item = {title, depth, t.page, t.y};
        int more = fn(user, &item);
        k_free(uri);
        k_free(title);
        if (!more) break;
        const Obj *child = get(d, o, "First");
        if (child->type == O_DICT && depth < K_COUNT(stack)) {
            stack[depth++] = o;
            o = child;
        } else {
            o = get(d, o, "Next");
        }
    }
    k_free(seen.slot);
    return RIDA_OK;
}

/* ---- links --------------------------------------------------------------- */

static int emit(const Page *p, const float r[4], const Dest *t, const char *uri, RidaLinkFn fn, void *user) {
    KPt a = k_mat_apply(p->to_css, r[0], r[1]), b = k_mat_apply(p->to_css, r[2], r[3]);
    RidaLink l = {K_MIN(a.x, b.x), K_MIN(a.y, b.y), 0, 0, uri ? -1 : t->page, uri ? 0 : t->y, uri};
    l.w = K_MAX(a.x, b.x) - l.x;
    l.h = K_MAX(a.y, b.y) - l.y;
    return l.w > 0 && l.h > 0 ? fn(user, &l) : 1;
}

int links_walk(Doc *d, const Page *p, RidaLinkFn fn, void *user) {
    const Obj *annots = get(d, p->dict, "Annots");
    int more = 1;
    for (u32 i = 0; annots->type == O_ARRAY && i < annots->n && more; i++) {
        const Obj *a = at(d, annots, i);
        float r[4];
        char *uri;
        if (!obj_is_name(get(d, a, "Subtype"), "Link") || !get_rect(d, get(d, a, "Rect"), r)) continue;
        if (get_int(d, a, "F", 0) & 2) continue; /* hidden */
        Dest t = action_target(d, a, &uri);
        if (uri || t.page >= 0) {
            /* a link that wraps has a quadrilateral for every line */
            const Obj *quads = get(d, a, "QuadPoints");
            u32 n = quads->type == O_ARRAY ? quads->n / 8 : 0;
            if (n > 1 && n < 1000) {
                for (u32 k = 0; k < n && more; k++) {
                    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                    for (u32 j = 0; j < 4; j++) {
                        float x = (float)obj_num(at(d, quads, k * 8 + j * 2), 0), y = (float)obj_num(at(d, quads, k * 8 + j * 2 + 1), 0);
                        x0 = K_MIN(x0, x), x1 = K_MAX(x1, x), y0 = K_MIN(y0, y), y1 = K_MAX(y1, y);
                    }
                    float q[4] = {x0, y0, x1, y1};
                    more = emit(p, q, &t, uri, fn, user);
                }
            } else {
                more = emit(p, r, &t, uri, fn, user);
            }
        }
        k_free(uri);
    }
    return RIDA_OK;
}
