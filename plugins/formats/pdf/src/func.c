/* PDF functions, types 0, 2, 3 and 4 (ISO 32000-1, 7.10). */
#include "color.h"

#include <math.h>

#define MAX_IN 8
#define PS_STACK 100

typedef enum {
    P_NUM, P_JZ, P_JMP, /* the compiled form of if and ifelse */
    P_ABS, P_ADD, P_AND, P_ATAN, P_BITSHIFT, P_CEILING, P_COPY, P_COS, P_CVI, P_CVR, P_DIV, P_DUP, P_EQ, P_EXCH, P_EXP,
    P_FALSE, P_FLOOR, P_GE, P_GT, P_IDIV, P_INDEX, P_LE, P_LN, P_LOG, P_LT, P_MOD, P_MUL, P_NE, P_NEG, P_NOT, P_OR, P_POP,
    P_ROLL, P_ROUND, P_SIN, P_SQRT, P_SUB, P_TRUE, P_TRUNCATE, P_XOR, P_COUNT
} PsOp;

static const char *const ps_names[P_COUNT] = {
    NULL, NULL, NULL, "abs", "add", "and", "atan", "bitshift", "ceiling", "copy", "cos", "cvi", "cvr", "div", "dup", "eq",
    "exch", "exp", "false", "floor", "ge", "gt", "idiv", "index", "le", "ln", "log", "lt", "mod", "mul", "ne", "neg", "not",
    "or", "pop", "roll", "round", "sin", "sqrt", "sub", "true", "truncate", "xor"};

typedef struct PsIns {
    PsOp op;
    float num;
    int to; /* jump target */
} PsIns;

struct Func {
    int type, m, n;
    int has_range;
    float domain[MAX_IN * 2], range[MAX_COMPS * 2];
    /* 0: sampled */
    int size[MAX_IN];
    float encode[MAX_IN * 2], decode[MAX_COMPS * 2];
    float *samples; /* already decoded to output values */
    /* 2: exponential */
    float c0[MAX_COMPS], c1[MAX_COMPS], exponent;
    /* 3: stitching */
    int k;
    Func **subs;
    float *bounds, *sub_encode;
    /* 4: calculator */
    PsIns *code;
    int ncode;
};

int func_inputs(const Func *f) { return f->m; }
int func_outputs(const Func *f) { return f->n; }

/* ---- loading ------------------------------------------------------------ */

static int load_sampled(Doc *d, KArena *a, const Obj *o, Func *f) {
    float size[MAX_IN];
    if (!f->has_range || get_floats(d, get(d, o, "Size"), size, f->m) < f->m) return 0;
    size_t total = (size_t)f->n;
    for (int i = 0; i < f->m; i++) {
        if (size[i] < 1 || size[i] > 65536) return 0;
        f->size[i] = (int)size[i];
        total *= (size_t)f->size[i];
        if (total > (size_t)1 << 24) return 0;
    }
    int bps = (int)get_int(d, o, "BitsPerSample", 8);
    if (bps < 1 || bps > 32) return 0;
    if (get_floats(d, get(d, o, "Encode"), f->encode, f->m * 2) < f->m * 2)
        for (int i = 0; i < f->m; i++) f->encode[i * 2] = 0, f->encode[i * 2 + 1] = (float)(f->size[i] - 1);
    if (get_floats(d, get(d, o, "Decode"), f->decode, f->n * 2) < f->n * 2) memcpy(f->decode, f->range, sizeof(f->decode));
    KBuf b = {0};
    stream_decode(d, o, &b, (size_t)1 << 27, NULL, NULL);
    f->samples = k_arena_alloc(a, total * sizeof(float));
    double top = bps == 32 ? 4294967295.0 : (double)((1u << bps) - 1);
    size_t bit = 0;
    for (size_t i = 0; i < total; i++) {
        u64 v = 0;
        for (int k = 0; k < bps;) {
            size_t at = bit >> 3;
            int have = 8 - (int)(bit & 7), take = K_MIN(have, bps - k);
            u32 byte = at < b.len ? b.data[at] : 0;
            v = v << take | (byte >> (have - take) & ((1u << take) - 1));
            k += take;
            bit += (size_t)take;
        }
        const float *dec = f->decode + i % (size_t)f->n * 2;
        f->samples[i] = dec[0] + (float)((double)v / top) * (dec[1] - dec[0]);
    }
    k_buf_free(&b);
    return 1;
}

static int load_exponential(Doc *d, const Obj *o, Func *f) {
    int n0 = get_floats(d, get(d, o, "C0"), f->c0, MAX_COMPS), n1 = get_floats(d, get(d, o, "C1"), f->c1, MAX_COMPS);
    if (!n1) f->c1[0] = 1;
    f->n = K_MAX(K_MAX(n0, n1), 1);
    f->exponent = (float)get_num(d, o, "N", 1);
    return f->m == 1;
}

static Func *load(Doc *d, KArena *a, const Obj *o, int depth);

static int load_stitching(Doc *d, KArena *a, const Obj *o, Func *f, int depth) {
    const Obj *subs = get(d, o, "Functions");
    if (subs->type != O_ARRAY || subs->n < 1 || subs->n > 4096 || f->m != 1) return 0;
    f->k = (int)subs->n;
    f->subs = k_arena_alloc(a, (size_t)f->k * sizeof(*f->subs));
    f->bounds = k_arena_alloc(a, (size_t)f->k * sizeof(float));
    f->sub_encode = k_arena_alloc(a, (size_t)f->k * 2 * sizeof(float));
    for (int i = 0; i < f->k; i++) {
        f->subs[i] = load(d, a, at(d, subs, (u32)i), depth + 1);
        if (!f->subs[i] || f->subs[i]->m != 1) return 0;
        f->n = i ? K_MIN(f->n, f->subs[i]->n) : f->subs[i]->n;
        f->sub_encode[i * 2 + 1] = 1;
    }
    get_floats(d, get(d, o, "Bounds"), f->bounds, f->k - 1);
    get_floats(d, get(d, o, "Encode"), f->sub_encode, f->k * 2);
    return 1;
}

typedef struct Compiler {
    Lexer l;
    PsIns *v;
    int n, cap, bad;
} Compiler;

static int emit(Compiler *c, PsOp op, float num) {
    PsIns i = {op, num, 0};
    K_PUSH(c->v, c->n, c->cap, i);
    return c->n - 1;
}

/* Compiles up to the closing brace. Blocks become conditional jumps. */
static void block(Compiler *c, int depth) {
    int jz = -1, jmp = -1;
    if (depth > 32) c->bad = 1;
    while (!c->bad && c->n < 20000) {
        Obj t;
        lex_next(&c->l, &t);
        if (obj_is_num(&t)) {
            emit(c, P_NUM, (float)obj_num(&t, 0));
        } else if (t.type == O_BOOL) {
            emit(c, t.u.i ? P_TRUE : P_FALSE, 0);
        } else if (obj_is_keyword(&t, "{")) {
            if (jz < 0) {
                jz = emit(c, P_JZ, 0);
            } else {
                jmp = emit(c, P_JMP, 0);
                c->v[jz].to = c->n;
            }
            block(c, depth + 1);
        } else if (obj_is_keyword(&t, "}")) {
            return;
        } else if (obj_is_keyword(&t, "if") && jz >= 0) {
            c->v[jz].to = c->n;
            jz = jmp = -1;
        } else if (obj_is_keyword(&t, "ifelse") && jmp >= 0) {
            c->v[jmp].to = c->n;
            jz = jmp = -1;
        } else if (t.type == O_KEYWORD) {
            int op = P_ABS;
            while (op < P_COUNT && strcmp(ps_names[op], t.u.s)) op++;
            if (op == P_COUNT) c->bad = 1;
            else emit(c, (PsOp)op, 0);
        } else {
            c->bad = 1;
        }
    }
}

static int load_calculator(Doc *d, KArena *a, const Obj *o, Func *f) {
    KBuf b = {0};
    KArena tmp = {0};
    Compiler c;
    Obj open;
    if (!f->has_range) return 0;
    stream_decode(d, o, &b, 1 << 20, NULL, NULL);
    memset(&c, 0, sizeof(c));
    lex_init(&c.l, &tmp, b.data, b.len, 0);
    lex_next(&c.l, &open);
    if (obj_is_keyword(&open, "{")) block(&c, 0);
    else c.bad = 1;
    f->ncode = c.n;
    f->code = k_arena_alloc(a, (size_t)c.n * sizeof(PsIns));
    if (c.n) memcpy(f->code, c.v, (size_t)c.n * sizeof(PsIns));
    k_free(c.v);
    k_arena_free(&tmp);
    k_buf_free(&b);
    return !c.bad;
}

static Func *load(Doc *d, KArena *a, const Obj *o, int depth) {
    if ((o->type != O_DICT && o->type != O_STREAM) || depth > 8) return NULL;
    Func *f = k_arena_alloc(a, sizeof(*f));
    f->type = (int)get_int(d, o, "FunctionType", -1);
    f->m = get_floats(d, get(d, o, "Domain"), f->domain, MAX_IN * 2) / 2;
    f->n = get_floats(d, get(d, o, "Range"), f->range, MAX_COMPS * 2) / 2;
    f->has_range = f->n > 0;
    if (f->m < 1) return NULL;
    int ok = 0, ranges = f->n;
    switch (f->type) {
    case 0: ok = o->type == O_STREAM && load_sampled(d, a, o, f); break;
    case 2: ok = load_exponential(d, o, f); break;
    case 3: ok = load_stitching(d, a, o, f, depth); break;
    case 4: ok = o->type == O_STREAM && load_calculator(d, a, o, f); break;
    default: break;
    }
    if (ranges < f->n) f->has_range = 0;
    return ok && f->n > 0 ? f : NULL;
}

Func *func_load(Doc *d, KArena *a, const Obj *o) { return load(d, a, o, 0); }

/* ---- evaluation --------------------------------------------------------- */

static float interpolate(float x, float x0, float x1, float y0, float y1) {
    return x1 != x0 ? y0 + (x - x0) * (y1 - y0) / (x1 - x0) : y0;
}

static void eval_sampled(const Func *f, const float *in, float *out) {
    int lo[MAX_IN];
    float t[MAX_IN];
    for (int i = 0; i < f->m; i++) {
        float e = interpolate(in[i], f->domain[i * 2], f->domain[i * 2 + 1], f->encode[i * 2], f->encode[i * 2 + 1]);
        e = K_CLAMP(e, 0.0f, (float)(f->size[i] - 1));
        lo[i] = K_MIN((int)e, K_MAX(f->size[i] - 2, 0));
        t[i] = e - (float)lo[i];
    }
    for (int j = 0; j < f->n; j++) out[j] = 0;
    for (int corner = 0; corner < 1 << f->m; corner++) {
        float w = 1;
        size_t at = 0, step = 1;
        for (int i = 0; i < f->m; i++) {
            int up = corner >> i & 1;
            w *= up ? t[i] : 1 - t[i];
            at += (size_t)K_MIN(lo[i] + up, f->size[i] - 1) * step;
            step *= (size_t)f->size[i];
        }
        if (w == 0) continue;
        const float *s = f->samples + at * (size_t)f->n;
        for (int j = 0; j < f->n; j++) out[j] += w * s[j];
    }
}

static double ps_round_int(double v) { return K_CLAMP(v, -2147483648.0, 2147483647.0); }

static void eval_calculator(const Func *f, const float *in, float *out) {
    double s[PS_STACK + 4];
    int n = 0;
    for (; n < f->m; n++) s[n] = in[n];
    for (int pc = 0; pc < f->ncode; pc++) {
        const PsIns *q = &f->code[pc];
        static const u8 needs[P_COUNT] = {
            [P_JZ] = 1, [P_ABS] = 1, [P_ADD] = 2, [P_AND] = 2, [P_ATAN] = 2, [P_BITSHIFT] = 2, [P_CEILING] = 1, [P_COPY] = 1,
            [P_COS] = 1, [P_CVI] = 1, [P_CVR] = 1, [P_DIV] = 2, [P_DUP] = 1, [P_EQ] = 2, [P_EXCH] = 2, [P_EXP] = 2,
            [P_FLOOR] = 1, [P_GE] = 2, [P_GT] = 2, [P_IDIV] = 2, [P_INDEX] = 1, [P_LE] = 2, [P_LN] = 1, [P_LOG] = 1,
            [P_LT] = 2, [P_MOD] = 2, [P_MUL] = 2, [P_NE] = 2, [P_NEG] = 1, [P_NOT] = 1, [P_OR] = 2, [P_POP] = 1, [P_ROLL] = 2,
            [P_ROUND] = 1, [P_SIN] = 1, [P_SQRT] = 1, [P_SUB] = 2, [P_TRUNCATE] = 1, [P_XOR] = 2};
        if (n < needs[q->op] || n >= PS_STACK) break;
        double *t = &s[n - 1], a = n > 1 ? s[n - 2] : 0, b = n ? *t : 0;
        i64 ia = (i64)ps_round_int(a), ib = (i64)ps_round_int(b);
        switch (q->op) {
        case P_NUM: s[n++] = q->num; break;
        case P_TRUE: s[n++] = 1; break;
        case P_FALSE: s[n++] = 0; break;
        case P_JZ:
            n--;
            if (b == 0) pc = q->to - 1;
            break;
        case P_JMP: pc = q->to - 1; break;
        case P_ABS: *t = fabs(b); break;
        case P_NEG: *t = -b; break;
        case P_CEILING: *t = ceil(b); break;
        case P_FLOOR: *t = floor(b); break;
        case P_ROUND: *t = floor(b + 0.5); break;
        case P_CVI: case P_TRUNCATE: *t = trunc(b); break;
        case P_CVR: break;
        case P_SQRT: *t = sqrt(fabs(b)); break;
        case P_SIN: *t = sin(b * K_PI / 180); break;
        case P_COS: *t = cos(b * K_PI / 180); break;
        case P_LN: *t = b > 0 ? log(b) : 0; break;
        case P_LOG: *t = b > 0 ? log10(b) : 0; break;
        case P_NOT: *t = b == 0 || b == 1 ? b == 0 : (double)~ib; break;
        case P_DUP: s[n++] = b; break;
        case P_POP: n--; break;
        case P_EXCH: t[-1] = b, *t = a; break;
        case P_ADD: t[-1] = a + b, n--; break;
        case P_SUB: t[-1] = a - b, n--; break;
        case P_MUL: t[-1] = a * b, n--; break;
        case P_DIV: t[-1] = b != 0 ? a / b : 0, n--; break;
        case P_IDIV: t[-1] = ib ? (double)(ia / ib) : 0, n--; break;
        case P_MOD: t[-1] = ib ? (double)(ia % ib) : 0, n--; break;
        case P_EXP: t[-1] = pow(a, b), n--; break;
        case P_ATAN: {
            double r = atan2(a, b) * 180 / K_PI;
            t[-1] = r < 0 ? r + 360 : r;
            n--;
            break;
        }
        case P_AND: t[-1] = (double)(ia & ib), n--; break;
        case P_OR: t[-1] = (double)(ia | ib), n--; break;
        case P_XOR: t[-1] = (double)(ia ^ ib), n--; break;
        case P_BITSHIFT:
            t[-1] = ib >= 0 ? (double)(i32)((u32)ia << K_MIN(ib, 31)) : (double)((i32)ia >> K_MIN(-ib, 31));
            n--;
            break;
        case P_EQ: t[-1] = a == b, n--; break;
        case P_NE: t[-1] = a != b, n--; break;
        case P_LT: t[-1] = a < b, n--; break;
        case P_LE: t[-1] = a <= b, n--; break;
        case P_GT: t[-1] = a > b, n--; break;
        case P_GE: t[-1] = a >= b, n--; break;
        case P_INDEX:
            if (ib >= 0 && ib < n - 1) *t = s[n - 2 - ib];
            break;
        case P_COPY:
            n--;
            for (i64 i = 0, base = n - ib; base >= 0 && i < ib && n < PS_STACK; i++) s[n++] = s[base + i];
            break;
        case P_ROLL: {
            n -= 2;
            if (ia < 1 || ia > n) break;
            double tmp[PS_STACK];
            i64 by = ((ib % ia) + ia) % ia;
            for (i64 i = 0; i < ia; i++) tmp[(i + by) % ia] = s[n - ia + i];
            memcpy(s + n - ia, tmp, (size_t)ia * sizeof(double));
            break;
        }
        default: break;
        }
    }
    for (int j = 0; j < f->n; j++) {
        int i = n - f->n + j;
        out[j] = i >= 0 ? (float)s[i] : 0;
    }
}

void func_eval(const Func *f, const float *input, float *out) {
    float in[MAX_IN];
    for (int i = 0; i < f->m; i++) {
        float lo = f->domain[i * 2], hi = f->domain[i * 2 + 1];
        in[i] = input[i] > lo ? K_MIN(input[i], hi) : lo; /* also catches NaN */
    }
    switch (f->type) {
    case 0: eval_sampled(f, in, out); break;
    case 2: {
        float p = f->exponent == 1 ? in[0] : powf(in[0], f->exponent);
        if (!(fabsf(p) < 1e30f)) p = 0;
        for (int j = 0; j < f->n; j++) out[j] = f->c0[j] + p * (f->c1[j] - f->c0[j]);
        break;
    }
    case 3: {
        int i = 0;
        while (i < f->k - 1 && in[0] >= f->bounds[i]) i++;
        float lo = i ? f->bounds[i - 1] : f->domain[0], hi = i < f->k - 1 ? f->bounds[i] : f->domain[1];
        float x = interpolate(in[0], lo, hi, f->sub_encode[i * 2], f->sub_encode[i * 2 + 1]);
        func_eval(f->subs[i], &x, out);
        break;
    }
    default: eval_calculator(f, in, out); break;
    }
    for (int j = 0; f->has_range && j < f->n; j++) {
        float lo = f->range[j * 2], hi = f->range[j * 2 + 1];
        out[j] = out[j] > lo ? K_MIN(out[j], hi) : lo;
    }
}
