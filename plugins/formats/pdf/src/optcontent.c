/* Optional content (layers) in the state the document opens with. */
#include "doc.h"

struct OptContent {
    int base_off;
    int *on, *off; /* object numbers */
    int non, noff;
};

static int *numbers(const Obj *a, int *n) {
    *n = 0;
    if (a->type != O_ARRAY || !a->n) return NULL;
    int *v = k_alloc((size_t)a->n * sizeof(int));
    for (u32 i = 0; i < a->n; i++)
        if (a->u.a[i].type == O_REF) v[(*n)++] = (int)a->u.a[i].u.i;
    return v;
}

void oc_open(Doc *d) {
    const Obj *props = get(d, d->catalog, "OCProperties");
    if (props->type != O_DICT) return;
    const Obj *def = get(d, props, "D");
    OptContent *o = k_alloc(sizeof(*o));
    o->base_off = obj_is_name(get(d, def, "BaseState"), "OFF");
    o->on = numbers(get(d, def, "ON"), &o->non);
    o->off = numbers(get(d, def, "OFF"), &o->noff);
    d->oc = o;
}

void oc_free(OptContent *o) {
    if (!o) return;
    k_free(o->on);
    k_free(o->off);
    k_free(o);
}

static int group_visible(const OptContent *oc, int num) {
    if (oc->base_off) {
        for (int i = 0; i < oc->non; i++)
            if (oc->on[i] == num) return 1;
        return 0;
    }
    for (int i = 0; i < oc->noff; i++)
        if (oc->off[i] == num) return 0;
    return 1;
}

static int expression(Doc *d, const Obj *raw, int depth) {
    const Obj *e = resolve(d, raw);
    if (e->type != O_ARRAY) return oc_visible(d, raw);
    if (depth > 16 || !e->n) return 1;
    const char *op = obj_name(at(d, e, 0));
    if (!strcmp(op, "Not")) return e->n < 2 || !expression(d, &e->u.a[1], depth + 1);
    int any = !strcmp(op, "Or");
    for (u32 i = 1; i < e->n && i < 1000; i++)
        if (expression(d, &e->u.a[i], depth + 1) == any) return any;
    return !any;
}

int oc_visible(Doc *d, const Obj *raw) {
    const Obj *o = resolve(d, raw);
    if (!d->oc || o->type != O_DICT) return 1;
    if (!obj_is_name(get(d, o, "Type"), "OCMD")) return raw->type != O_REF || group_visible(d->oc, (int)raw->u.i);
    const Obj *ve = obj_raw(o, "VE");
    if (resolve(d, ve)->type == O_ARRAY) return expression(d, ve, 0);
    const Obj *groups = obj_raw(o, "OCGs"), *list = resolve(d, groups);
    const char *policy = obj_name(get(d, o, "P"));
    int all = !strncmp(policy, "All", 3), want_off = strstr(policy, "Off") != NULL;
    const Obj *v = list->type == O_ARRAY ? list->u.a : groups;
    u32 n = list->type == O_ARRAY ? list->n : list->type == O_DICT;
    int seen = 0;
    for (u32 i = 0; i < n; i++) {
        if (v[i].type != O_REF || resolve(d, &v[i])->type != O_DICT) continue;
        int match = group_visible(d->oc, (int)v[i].u.i) != want_off;
        seen = 1;
        if (match != all) return !all;
    }
    return !seen || all;
}
