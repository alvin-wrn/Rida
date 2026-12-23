#include "kit/regex.h"

#include "kit/base.h"

#define MAX_PROGRAM 6000
#define MAX_DEPTH 100
#define SLOTS (2 * K_REGEX_GROUPS)

typedef enum { N_EMPTY, N_CHAR, N_ANY, N_SET, N_START, N_END, N_WORD, N_NOT_WORD, N_GROUP, N_CAT, N_ALT, N_REPEAT } NodeKind;

typedef struct Node {
    NodeKind kind;
    int a, b;     /* children, or the range of a set in `ranges` */
    u32 c;        /* character; group number; set: negated */
    int min, max; /* max -1: no limit */
    int lazy;
} Node;

typedef enum { OP_CHAR, OP_ANY, OP_SET, OP_START, OP_END, OP_WORD, OP_NOT_WORD, OP_SAVE, OP_SPLIT, OP_JUMP, OP_MATCH } OpKind;
typedef struct Op { OpKind kind; int x, y; u32 c; } Op; /* SPLIT: x is tried first */

typedef struct Range { u32 lo, hi; } Range; /* lo 'd', 'w', 's'... with hi CLASS: a class */
#define CLASS 0xFFFFFFFFu

struct KRegex {
    Op *p;
    int n, cap;
    Range *ranges;
    int nranges, cranges;
    int fold;
};

typedef struct Parser {
    KRegex *r;
    const char *s;
    Node *v;
    int n, cap, groups, depth, bad;
    int steps; /* repeating nothing many times writes nothing, but takes time */
} Parser;

/* ---- characters ---- */

static u32 lower(u32 c) {
    if (c < 128) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F)) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) return c | 1;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return c + (c & 1);
    return c;
}

static int is_space(u32 c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x3000; }
static int is_word(u32 c) {
    if (c < 128) return (c >= '0' && c <= '9') || c == '_' || ((c | 32) >= 'a' && (c | 32) <= 'z');
    return c == 0xAA || c == 0xB5 || c == 0xBA || (c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c < 0x2C00) && !(c >= 0x3000 && c < 0x3040) && !(c >= 0xFF00 && c < 0xFF10));
}

static int in_class(u32 k, u32 c) {
    switch (k) {
    case 'd': return c >= '0' && c <= '9';
    case 'D': return !(c >= '0' && c <= '9');
    case 'w': return is_word(c);
    case 'W': return !is_word(c);
    case 's': return is_space(c);
    default: return !is_space(c);
    }
}

static int in_set(const KRegex *r, const Op *o, u32 c) {
    int in = 0;
    for (int i = o->x; i < o->y && !in; i++) {
        const Range *g = &r->ranges[i];
        if (g->hi == CLASS) {
            in = in_class(g->lo, c);
            continue;
        }
        in = c >= g->lo && c <= g->hi;
        if (!in && r->fold) { /* the letter in the other case may be the one inside */
            u32 l = lower(c);
            in = l >= g->lo && l <= g->hi;
            for (u32 u = g->lo; !in && u <= g->hi && u - g->lo < 256; u++) in = lower(u) == l;
        }
    }
    return in != (int)o->c;
}

/* ---- from text to a tree ---- */

static int node(Parser *p, NodeKind kind, int a, int b) {
    Node n;
    memset(&n, 0, sizeof(n));
    n.kind = kind;
    n.a = a;
    n.b = b;
    K_PUSH(p->v, p->n, p->cap, n);
    return p->n - 1;
}

static void range(Parser *p, u32 lo, u32 hi) {
    Range g = {lo, hi};
    K_PUSH(p->r->ranges, p->r->nranges, p->r->cranges, g);
}

/* After a backslash. Returns 1 for a class, 0 for the character in *c. */
static int escape(Parser *p, u32 *c) {
    *c = *p->s ? k_utf8_next(&p->s, NULL) : 0;
    if (!*c) p->bad = 1;
    if (*c < 128 && strchr("dDwWsS", (int)*c)) return 1;
    if (*c == 'n') *c = '\n';
    else if (*c == 't') *c = '\t';
    else if (*c == 'r') *c = '\r';
    else if (*c == 'x' || *c == 'u') {
        int digits = *c == 'x' ? 2 : 4;
        *c = 0;
        while (digits--) {
            char h = *p->s;
            if (!((h >= '0' && h <= '9') || ((h | 32) >= 'a' && (h | 32) <= 'f'))) {
                p->bad = 1;
                return 0;
            }
            *c = *c << 4 | (u32)(h <= '9' ? h - '0' : (h | 32) - 'a' + 10);
            p->s++;
        }
    } else if (is_word(*c)) p->bad = 1; /* a letter or a digit that means nothing here */
    return 0;
}

static int set(Parser *p) {
    int first = p->r->nranges, negated = *p->s == '^', any = 0;
    p->s += negated;
    while (*p->s && (*p->s != ']' || !any)) {
        u32 lo = k_utf8_next(&p->s, NULL), hi;
        any = 1;
        if (lo == '\\' && escape(p, &lo)) {
            range(p, lo, CLASS);
            continue;
        }
        hi = lo;
        if (p->s[0] == '-' && p->s[1] && p->s[1] != ']') {
            p->s++;
            hi = k_utf8_next(&p->s, NULL);
            if (hi == '\\' && escape(p, &hi)) p->bad = 1;
        }
        if (hi < lo) p->bad = 1;
        range(p, lo, hi);
    }
    if (*p->s != ']') p->bad = 1;
    else p->s++;
    int n = node(p, N_SET, first, p->r->nranges);
    p->v[n].c = (u32)negated;
    return n;
}

static int alternatives(Parser *p);

static int atom(Parser *p) {
    int n;
    u32 c = k_utf8_next(&p->s, NULL);
    switch (c) {
    case '.': return node(p, N_ANY, 0, 0);
    case '^': return node(p, N_START, 0, 0);
    case '$': return node(p, N_END, 0, 0);
    case '[': return set(p);
    case '(': {
        int group = -1;
        if (p->s[0] == '?' && p->s[1] == ':') {
            p->s += 2;
        } else {
            if (p->s[0] == '?') {
                if (p->s[1] == 'P') p->s++;
                if (p->s[1] != '<' || !is_word((u8)p->s[2])) {
                    p->bad = 1;
                    return 0;
                }
                for (p->s += 2; is_word((u8)*p->s); p->s++) {}
                if (*p->s != '>') p->bad = 1;
                else p->s++;
            }
            group = ++p->groups;
        }
        n = alternatives(p);
        if (*p->s != ')') p->bad = 1;
        else p->s++;
        if (group < 0 || group >= K_REGEX_GROUPS) return n;
        n = node(p, N_GROUP, n, 0);
        p->v[n].c = (u32)group;
        return n;
    }
    case '*': case '+': case '?': p->bad = 1; return 0; /* nothing to repeat */
    case '\\':
        if (*p->s == 'b' || *p->s == 'B') return node(p, *p->s++ == 'b' ? N_WORD : N_NOT_WORD, 0, 0);
        if (escape(p, &c)) {
            range(p, c, CLASS);
            return node(p, N_SET, p->r->nranges - 1, p->r->nranges);
        }
        break;
    default: break;
    }
    n = node(p, N_CHAR, 0, 0);
    p->v[n].c = p->r->fold ? lower(c) : c;
    return n;
}

static int number(const char **s) {
    int v = 0, any = 0;
    for (; **s >= '0' && **s <= '9'; (*s)++, any = 1) v = K_MIN(v * 10 + **s - '0', 100000);
    return any ? v : -1;
}

static int piece(Parser *p) {
    int n = atom(p);
    while (!p->bad) {
        int min = 0, max = -1;
        const char *s = p->s;
        if (*s == '*') s++;
        else if (*s == '+') min = 1, s++;
        else if (*s == '?') max = 1, s++;
        else if (*s == '{') { /* "{" that is not a count is a plain character */
            s++;
            min = max = number(&s);
            if (*s == ',') s++, max = number(&s);
            if (*s != '}' || min < 0) return n;
            s++;
            if (min > 500 || max > 500 || (max >= 0 && max < min)) p->bad = 1;
        } else {
            return n;
        }
        n = node(p, N_REPEAT, n, 0);
        p->v[n].min = min;
        p->v[n].max = max;
        if (*s == '?') p->v[n].lazy = 1, s++;
        p->s = s;
    }
    return n;
}

static int alternatives(Parser *p) {
    if (++p->depth > MAX_DEPTH) p->bad = 1;
    int all = -1;
    do {
        int seq = -1;
        if (all >= 0) p->s++;
        while (!p->bad && *p->s && *p->s != '|' && *p->s != ')') {
            int one = piece(p);
            seq = seq < 0 ? one : node(p, N_CAT, seq, one);
        }
        if (seq < 0) seq = node(p, N_EMPTY, 0, 0);
        all = all < 0 ? seq : node(p, N_ALT, all, seq);
    } while (!p->bad && *p->s == '|');
    p->depth--;
    return all;
}

/* ---- from the tree to a program ---- */

static int emit(Parser *p, OpKind kind, int x, int y, u32 c) {
    KRegex *r = p->r;
    Op o = {kind, x, y, c};
    if (r->n >= MAX_PROGRAM) {
        p->bad = 1;
        return 0;
    }
    K_PUSH(r->p, r->n, r->cap, o);
    return r->n - 1;
}

static void split(KRegex *r, int at, int go_on, int out, int lazy) {
    r->p[at].x = lazy ? out : go_on;
    r->p[at].y = lazy ? go_on : out;
}

static void compile(Parser *p, int i) {
    static const OpKind same[] = {OP_MATCH, OP_CHAR, OP_ANY, OP_SET, OP_START, OP_END, OP_WORD, OP_NOT_WORD};
    KRegex *r = p->r;
    int a, b;
    if (++p->steps > 20 * MAX_PROGRAM) p->bad = 1;
    if (p->bad) return; /* there may be no node at all */
    Node n = p->v[i];
    switch (n.kind) {
    case N_EMPTY: return;
    case N_CAT:
        compile(p, n.a);
        compile(p, n.b);
        return;
    case N_ALT:
        a = emit(p, OP_SPLIT, 0, 0, 0);
        compile(p, n.a);
        b = emit(p, OP_JUMP, 0, 0, 0);
        r->p[a].x = a + 1, r->p[a].y = r->n;
        compile(p, n.b);
        r->p[b].x = r->n;
        return;
    case N_GROUP:
        emit(p, OP_SAVE, (int)n.c * 2, 0, 0);
        compile(p, n.a);
        emit(p, OP_SAVE, (int)n.c * 2 + 1, 0, 0);
        return;
    case N_REPEAT:
        for (int k = 0; k < n.min && !p->bad; k++) compile(p, n.a);
        if (n.max < 0) {
            a = emit(p, OP_SPLIT, 0, 0, 0);
            compile(p, n.a);
            emit(p, OP_JUMP, a, 0, 0);
            split(r, a, a + 1, r->n, n.lazy);
        } else {
            for (int k = n.min; k < n.max && !p->bad; k++) { /* each one inside the one before */
                a = emit(p, OP_SPLIT, 0, 0, 0);
                compile(p, n.a);
                split(r, a, a + 1, r->n, n.lazy);
            }
        }
        return;
    default: emit(p, same[n.kind], n.a, n.b, n.c);
    }
}

KRegex *k_regex_new(const char *pattern, int ignore_case) {
    Parser p;
    memset(&p, 0, sizeof(p));
    p.r = k_alloc(sizeof(*p.r));
    p.r->fold = ignore_case;
    p.s = pattern;
    int top = alternatives(&p);
    if (*p.s) p.bad = 1; /* a ")" too many */
    emit(&p, OP_SAVE, 0, 0, 0);
    compile(&p, top);
    emit(&p, OP_SAVE, 1, 0, 0);
    emit(&p, OP_MATCH, 0, 0, 0);
    k_free(p.v);
    if (!p.bad) return p.r;
    k_regex_free(p.r);
    return NULL;
}

void k_regex_free(KRegex *r) {
    if (!r) return;
    k_free(r->p);
    k_free(r->ranges);
    k_free(r);
}

/* ---- running it ---- */

typedef struct Thread { int pc, at[SLOTS]; } Thread;
typedef struct List { Thread *v; int n; } List;

typedef struct Run {
    const KRegex *r;
    int *mark, stamp; /* where each instruction was last reached */
    int pos;
    u32 before, after;
    struct { int pc, slot, old; } *stack; /* slot -1: go to pc; otherwise put back the old value */
} Run;

/* Follows everything that needs no character. Without recursion: a program may
 * be thousands of instructions long. */
static void add(Run *u, List *l, int pc, int *at) {
    int n = 0;
    u->stack[n].pc = pc, u->stack[n++].slot = -1;
    while (n) {
        n--;
        if (u->stack[n].slot >= 0) {
            at[u->stack[n].slot] = u->stack[n].old;
            continue;
        }
        pc = u->stack[n].pc;
        if (u->mark[pc] == u->stamp) continue;
        u->mark[pc] = u->stamp;
        const Op *o = &u->r->p[pc];
        int edge = is_word(u->before) != is_word(u->after), next = -1;
        switch (o->kind) {
        case OP_JUMP: next = o->x; break;
        case OP_SPLIT:
            u->stack[n].pc = o->y, u->stack[n++].slot = -1;
            next = o->x;
            break;
        case OP_SAVE:
            u->stack[n].slot = o->x, u->stack[n++].old = at[o->x];
            at[o->x] = u->pos;
            next = pc + 1;
            break;
        case OP_START: next = !u->before ? pc + 1 : -1; break;
        case OP_END: next = !u->after ? pc + 1 : -1; break;
        case OP_WORD: next = edge ? pc + 1 : -1; break;
        case OP_NOT_WORD: next = !edge ? pc + 1 : -1; break;
        default:
            l->v[l->n].pc = pc;
            memcpy(l->v[l->n++].at, at, sizeof(l->v[0].at));
        }
        if (next >= 0) u->stack[n].pc = next, u->stack[n++].slot = -1;
    }
}

int k_regex_find(const KRegex *r, const char *s, int out[SLOTS]) {
    Run u;
    List now, then;
    int found = 0, none[SLOTS];
    memset(none, -1, sizeof(none));
    memset(&u, 0, sizeof(u));
    u.r = r;
    u.mark = k_alloc((size_t)r->n * sizeof(int));
    u.stack = k_alloc(((size_t)r->n * 2 + 2) * sizeof(*u.stack));
    now.v = k_alloc((size_t)r->n * sizeof(Thread));
    then.v = k_alloc((size_t)r->n * sizeof(Thread));
    now.n = then.n = 0;
    const char *p = s, *ahead = s;
    u.after = *ahead ? k_utf8_next(&ahead, NULL) : 0;
    u.stamp = 1;
    add(&u, &now, 0, none);
    for (;;) {
        u32 c = u.after;
        p = ahead;
        u.before = c;
        u.after = *ahead ? k_utf8_next(&ahead, NULL) : 0;
        u.pos = (int)(p - s);
        u.stamp++;
        then.n = 0;
        for (int i = 0; i < now.n; i++) {
            Thread *t = &now.v[i];
            const Op *o = &r->p[t->pc];
            if (o->kind == OP_MATCH) { /* those after it are worth less */
                memcpy(out, t->at, sizeof(t->at));
                found = 1;
                break;
            }
            int ok = c && (o->kind == OP_CHAR ? (r->fold ? lower(c) : c) == o->c : o->kind == OP_ANY ? c != '\n' : in_set(r, o, c));
            if (ok) add(&u, &then, t->pc + 1, t->at);
        }
        if (!c) break;
        if (!found) add(&u, &then, 0, none); /* it may also start here */
        List swap = now;
        now = then;
        then = swap;
        if (!now.n && found) break;
    }
    k_free(now.v);
    k_free(then.v);
    k_free(u.stack);
    k_free(u.mark);
    return found;
}
