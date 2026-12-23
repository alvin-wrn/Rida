/* Annotations: Lisp-like lists, of which hyperlinks and metadata matter here. */
#include "djvu.h"

typedef struct Node Node;
struct Node {
    const char *atom; /* NULL for a list */
    int quoted;
    Node *child, *next;
};

typedef struct Parser {
    const char *p, *end;
    KArena arena;
} Parser;

static const char *read_string(Parser *s) {
    KBuf b = {0};
    s->p++;
    while (s->p < s->end && *s->p != '"') {
        char c = *s->p++;
        if (c == '\\' && s->p < s->end) {
            c = *s->p++;
            if (c >= '0' && c <= '7') {
                int v = c - '0';
                for (int i = 0; i < 2 && s->p < s->end && *s->p >= '0' && *s->p <= '7'; i++) v = v * 8 + *s->p++ - '0';
                c = (char)v;
            } else if (c == 'n') c = '\n';
            else if (c == 't') c = '\t';
            else if (c == 'r') c = '\r';
        }
        k_buf_byte(&b, (u8)c);
    }
    if (s->p < s->end) s->p++;
    const char *r = k_arena_strdup(&s->arena, k_buf_cstr(&b));
    k_buf_free(&b);
    return r;
}

/* Reads siblings up to the closing parenthesis. */
static Node *read_list(Parser *s, int depth) {
    Node *head = NULL, **tail = &head;
    while (s->p < s->end) {
        char c = *s->p;
        if ((u8)c <= ' ') {
            s->p++;
            continue;
        }
        if (c == ')') {
            s->p++;
            break;
        }
        Node *n = k_arena_alloc(&s->arena, sizeof(*n));
        *tail = n;
        tail = &n->next;
        if (c == '(') {
            s->p++;
            if (depth > 32) { /* not something a real annotation does */
                s->p = s->end;
                break;
            }
            n->child = read_list(s, depth + 1);
        } else if (c == '"') {
            n->atom = read_string(s);
            n->quoted = 1;
        } else {
            const char *from = s->p;
            while (s->p < s->end && (u8)*s->p > ' ' && !strchr("()\"", *s->p)) s->p++;
            n->atom = k_arena_strndup(&s->arena, from, (size_t)(s->p - from));
        }
    }
    return head;
}

static int is_list(const Node *n, const char *name) {
    return n && !n->atom && n->child && n->child->atom && !strcmp(n->child->atom, name);
}

typedef struct LinkSink {
    RidaDoc *d;
    int page;
    RidaLinkFn fn;
    void *user;
} LinkSink;

/* (maparea URL COMMENT (rect X Y W H) ...), with URL "x" or (url "x" "target"). */
static int emit_link(const LinkSink *k, const Node *n) {
    const Node *url = n->child->next, *shape = url && url->next ? url->next->next : NULL;
    if (is_list(url, "url")) url = url->child->next;
    if (!url || !url->atom || !*url->atom || !shape || shape->atom || !shape->child || !shape->child->atom) return 1;
    double v[4] = {0, 0, 0, 0};
    int count = 0, poly = !strcmp(shape->child->atom, "poly") || !strcmp(shape->child->atom, "line");
    for (const Node *a = shape->child->next; a && a->atom; a = a->next, count++) {
        double x = K_CLAMP(k_strtod(a->atom, NULL), -1e6, 1e6);
        if (!poly) {
            if (count < 4) v[count] = x;
            continue;
        }
        int axis = count & 1; /* the box around the polygon */
        if (count < 2 || x < v[axis]) v[axis] = x;
        if (count < 2 || x > v[axis + 2]) v[axis + 2] = x;
    }
    if (count < 4) return 1;
    if (!poly) v[2] += v[0], v[3] += v[1];
    Box b = page_box(&k->d->meta[k->page], v[0], v[1], v[2], v[3]);
    RidaLink l = {b.x, b.y, b.w, b.h, djvu_resolve(k->d, url->atom, k->page), 0, NULL};
    if (l.page < 0) {
        if (*url->atom == '#') return 1; /* to nowhere */
        l.uri = url->atom;
    }
    return k->fn(k->user, &l);
}

/* Parses the annotations of a component, then those of its INCLudes. `visit`
 * gets every top level expression and returns 0 to stop. */
static int walk(RidaDoc *d, int comp, int depth, int (*visit)(void *ctx, const Node *n), void *ctx) {
    size_t size;
    if (depth > 4) return 1;
    u8 *data = doc_load(d, comp, &size);
    Chunks it;
    Chunk c;
    char type[5];
    int go = 1;
    if (data && iff_open(&it, data, size, type))
        while (go && iff_next(&it, &c)) {
            if (!strcmp(c.id, "ANTa") || !strcmp(c.id, "ANTz")) {
                KBuf b = {0};
                chunk_payload(&c, &b);
                Parser s = {(const char *)b.data, (const char *)b.data + b.len, {0}};
                for (const Node *n = b.len ? read_list(&s, 0) : NULL; n && go; n = n->next) go = visit(ctx, n);
                k_arena_free(&s.arena);
                k_buf_free(&b);
            } else if (!strcmp(c.id, "INCL")) {
                /* Dictionaries have no annotations and are big; skip what can be told apart. */
                int inc = doc_find(d, (const char *)c.d, c.n);
                if (inc >= 0 && inc != comp && d->comp[inc].kind == 'A') go = walk(d, inc, depth + 1, visit, ctx);
            }
        }
    k_free(data);
    return go;
}

static int visit_link(void *ctx, const Node *n) { return is_list(n, "maparea") ? emit_link(ctx, n) : 1; }

int djvu_links(RidaDoc *d, int page, RidaLinkFn fn, void *user) {
    if (!doc_meta(d, page)) return RIDA_ERR_FORMAT;
    LinkSink k = {d, page, fn, user};
    walk(d, d->pages[page], 0, visit_link, &k);
    return RIDA_OK;
}

typedef struct MetaSink {
    const char *key;
    char *buf;
    int size;
} MetaSink;

static int visit_meta(void *ctx, const Node *n) {
    MetaSink *k = ctx;
    if (!is_list(n, "metadata")) return 1;
    for (const Node *e = n->child->next; e; e = e->next)
        if (!e->atom && e->child && e->child->atom && !k_stricmp(e->child->atom, k->key) && e->child->next &&
            e->child->next->atom && *e->child->next->atom) {
            k_strlcpy(k->buf, e->child->next->atom, (size_t)k->size);
            return 0;
        }
    return 1;
}

int djvu_metadata(RidaDoc *d, const char *key, char *buf, int size) {
    if (size < 1) return 0;
    MetaSink k = {key, buf, size};
    buf[0] = 0;
    for (int i = 0; i < d->ncomp; i++) /* one component at most is shared by all the pages */
        if (d->comp[i].kind == 'A' && !walk(d, i, 0, visit_meta, &k)) return (int)strlen(buf);
    walk(d, d->pages[0], 0, visit_meta, &k);
    return (int)strlen(buf);
}
