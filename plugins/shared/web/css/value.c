/* Numbers, lengths, angles, calc() and positions. */
#include "web/css/css.h"

#include <math.h>

/* ---- units -------------------------------------------------------------- */

static int absolute(int unit, float *px) {
    switch (unit) {
    case U_PX: *px = 1; return 1;
    case U_PT: *px = 96.0f / 72; return 1;
    case U_PC: *px = 16; return 1;
    case U_IN: *px = 96; return 1;
    case U_CM: *px = 96 / 2.54f; return 1;
    case U_MM: *px = 96 / 25.4f; return 1;
    case U_Q: *px = 96 / 101.6f; return 1;
    }
    return 0;
}

static int to_px(CssCtx *cx, const CssTok *t, float *out) {
    float k;
    if (absolute(t->unit, &k)) {
        /* The reader's text size also applies to sizes given in points. */
        *out = t->num * k * (cx->font_size_prop ? cx->view->font_scale : 1);
        return 1;
    }
    float em = cx->font_size_prop ? cx->parent->font_size : cx->style->font_size;
    float w = cx->view->width / 100, h = cx->view->height / 100;
    switch (t->unit) {
    case U_EM: case U_IC: k = em; break;
    case U_REM: k = cx->root_size; break;
    case U_EX: case U_CH: k = em * 0.5f; break;
    case U_REX: k = cx->root_size * 0.5f; break;
    case U_CAP: k = em * 0.7f; break;
    case U_LH: {
        CssLen lh = cx->font_size_prop ? cx->parent->line_height : cx->style->line_height;
        k = lh.kind == L_FR ? lh.v * em : lh.kind == L_LEN ? lh.v : em * 1.2f;
        break;
    }
    case U_RLH: k = cx->root_size * 1.2f; break;
    case U_VW: k = w; break;
    case U_VH: k = h; break;
    case U_VMIN: k = K_MIN(w, h); break;
    case U_VMAX: k = K_MAX(w, h); break;
    case U_CQW: case U_CQH: case U_CQMIN: case U_CQMAX: {
        cx->used_container = 1;
        if (cx->container) w = cx->container[0] / 100, h = cx->container[1] / 100;
        k = t->unit == U_CQW ? w : t->unit == U_CQH ? h : t->unit == U_CQMIN ? K_MIN(w, h) : K_MAX(w, h);
        break;
    }
    default: return 0;
    }
    *out = t->num * k;
    return 1;
}

/* ---- calc() --------------------------------------------------------------- */

/* Functions of numbers and angles (kept in degrees). */
enum { FN_SIN, FN_COS, FN_TAN, FN_ASIN, FN_ACOS, FN_ATAN, FN_ATAN2, FN_POW, FN_SQRT, FN_HYPOT, FN_LOG, FN_EXP, FN_SIGN, FN_ROUND,
       FN_MOD, FN_REM };
static const char *const math_names[] = {"sin", "cos", "tan", "asin", "acos", "atan", "atan2", "pow", "sqrt", "hypot", "log", "exp",
                                         "sign", "round", "mod", "rem", NULL};
static const char *const calc_names[] = {"calc", "min", "max", "clamp", "-webkit-calc", "abs", "env", NULL};
static const char *const roundings[] = {"nearest", "up", "down", "to-zero", NULL};

static int func_index(const CssTok *t, const char *const *names) {
    for (int i = 0; t->type == T_FUNC && names[i]; i++)
        if (!k_stricmp(names[i], t->s)) return i;
    return -1;
}

static int apply_math(int fn, int how, const float *v, int k, float *out) {
    double a = v[0], b = k > 1 ? v[1] : 0, rad = a * K_PI / 180, r;
    static const u8 args[][2] = {{1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {2, 2}, {2, 2}, {1, 1}, {1, 16}, {1, 2}, {1, 1}, {1, 1},
                                 {1, 2}, {2, 2}, {2, 2}};
    if (k < args[fn][0] || k > args[fn][1]) return 0;
    switch (fn) {
    case FN_SIN: r = sin(rad); break;
    case FN_COS: r = cos(rad); break;
    case FN_TAN: r = tan(rad); break;
    case FN_ASIN: r = asin(K_CLAMP(a, -1, 1)) * 180 / K_PI; break;
    case FN_ACOS: r = acos(K_CLAMP(a, -1, 1)) * 180 / K_PI; break;
    case FN_ATAN: r = atan(a) * 180 / K_PI; break;
    case FN_ATAN2: r = atan2(a, b) * 180 / K_PI; break;
    case FN_POW: r = pow(a, b); break;
    case FN_SQRT: r = a > 0 ? sqrt(a) : 0; break;
    case FN_HYPOT:
        r = 0;
        for (int i = 0; i < k; i++) r += (double)v[i] * v[i];
        r = sqrt(r);
        break;
    case FN_LOG: r = a > 0 ? log(a) / (k > 1 && b > 0 && b != 1 ? log(b) : 1) : -1e6; break;
    case FN_EXP: r = exp(K_MIN(a, 60)); break;
    case FN_SIGN: r = (a > 0) - (a < 0); break;
    case FN_ROUND: {
        b = k < 2 ? 1 : fabs(b);
        if (b == 0) return 0;
        double q = a / b;
        r = b * (how == 1 ? ceil(q) : how == 2 ? floor(q) : how == 3 ? (q < 0 ? ceil(q) : floor(q)) : floor(q + 0.5));
        break;
    }
    default:
        if (b == 0) return 0;
        r = a - b * (fn == FN_MOD || a / b >= 0 ? floor(a / b) : ceil(a / b));
    }
    *out = r > -1e30 && r < 1e30 ? (float)r : 0; /* also NaN */
    return 1;
}

typedef struct Calc {
    CssCtx *cx;
    const CssTok *t;
    int n, i, nodes;
} Calc;

typedef struct Val {
    int is_num; /* 2 = an angle */
    CssLen v; /* for numbers, v.v */
} Val;

static int calc_sum(Calc *c, int depth, Val *out);

static const CssCalc *node_of(Calc *c, CssLen v) {
    if (v.kind == L_CALC) return v.calc;
    CssCalc *k = k_arena_alloc(c->cx->arena, sizeof(*k));
    k->op = '=';
    k->leaf = v;
    c->nodes++;
    return k;
}

static CssLen node(Calc *c, char op, CssLen a, CssLen b, float k) {
    CssCalc *r = k_arena_alloc(c->cx->arena, sizeof(*r));
    r->op = op;
    r->k = k;
    r->a = node_of(c, a);
    if (op != '*') r->b = node_of(c, b);
    c->nodes++;
    CssLen l = {0, 0, r, L_CALC};
    return l;
}

float css_len_eval(const CssCalc *c, float basis) {
    if (c->op == '=') return c->leaf.v + c->leaf.pct * basis;
    float a = css_len_eval(c->a, basis);
    if (c->op == '*') return a * c->k;
    float b = css_len_eval(c->b, basis);
    return c->op == '+' ? a + b : c->op == 'm' ? K_MIN(a, b) : K_MAX(a, b);
}

static CssLen scale_len(Calc *c, CssLen a, float k) {
    if (a.kind == L_CALC) return node(c, '*', a, a, k);
    a.v *= k;
    a.pct *= k;
    return a;
}

static CssLen add_len(Calc *c, CssLen a, CssLen b) {
    if (a.kind == L_CALC || b.kind == L_CALC) return node(c, '+', a, b, 0);
    a.v += b.v;
    a.pct += b.pct;
    return a;
}

static int calc_args(Calc *c, int depth, Val *v, int max) {
    int k = 0;
    while (k < max) {
        if (!calc_sum(c, depth, &v[k++])) return 0;
        if (c->i < c->n && c->t[c->i].type == T_COMMA) c->i++;
        else break;
    }
    if (c->i >= c->n || c->t[c->i].type != T_RPAREN) return 0;
    c->i++;
    for (int j = 1; j < k; j++)
        if (v[j].is_num != v[0].is_num) return 0;
    return k;
}

static Val extreme(Calc *c, char op, Val a, Val b) {
    if (a.v.kind != L_CALC && b.v.kind != L_CALC && a.v.pct == b.v.pct) {
        int first = op == 'm' ? a.v.v <= b.v.v : a.v.v >= b.v.v;
        return first ? a : b;
    }
    a.v = node(c, op, a.v, b.v, 0);
    return a;
}

static int calc_value(Calc *c, int depth, Val *out) {
    memset(out, 0, sizeof(*out));
    if (c->i >= c->n || depth > 16 || c->nodes > 200) return 0;
    const CssTok *t = &c->t[c->i];
    switch (t->type) {
    case T_NUMBER:
        out->is_num = 1;
        out->v.v = t->num;
        c->i++;
        return 1;
    case T_PERCENT:
        out->v.pct = t->num / 100;
        c->i++;
        return 1;
    case T_DIM: {
        float deg;
        if (css_angle(t, &deg)) out->v.v = deg, out->is_num = 2;
        else if (!to_px(c->cx, t, &out->v.v)) return 0;
        c->i++;
        return 1;
    }
    case T_IDENT:
        out->is_num = 1;
        if (css_is(t, "pi")) out->v.v = (float)K_PI;
        else if (css_is(t, "e")) out->v.v = 2.7182818f;
        else if (css_is(t, "infinity")) out->v.v = 1e9f;
        else return 0;
        c->i++;
        return 1;
    case T_LPAREN: c->i++; return calc_args(c, depth + 1, out, 1) == 1;
    case T_FUNC: {
        Val v[16];
        int fn = func_index(t, math_names), how = 0;
        c->i++;
        if (css_func(t, "calc") || css_func(t, "-webkit-calc")) return calc_args(c, depth + 1, out, 1) == 1;
        if (css_func(t, "env")) {
            c->i = css_skip(c->t, c->n, c->i - 1);
            return 1; /* safe areas: there are none */
        }
        if (fn == FN_ROUND && c->i + 1 < c->n && (how = css_keyword(&c->t[c->i], roundings)) >= 0) c->i += 2;
        int k = calc_args(c, depth + 1, v, 16);
        if (!k) return 0;
        *out = v[0];
        if (fn >= 0) {
            float x[16];
            for (int j = 0; j < k; j++) {
                /* a percentage has to be known already, and only alone */
                if (v[j].v.kind == L_CALC || (v[j].v.pct != 0 && (fn < FN_ROUND || v[j].v.v != 0))) return 0;
                x[j] = v[j].v.pct != 0 ? v[j].v.pct : v[j].v.v;
            }
            if (fn <= FN_TAN && v[0].is_num == 1) x[0] *= 180 / (float)K_PI; /* a bare number is in radians */
            if (!apply_math(fn, K_MAX(how, 0), x, k, v[0].v.pct != 0 ? &out->v.pct : &out->v.v)) return 0;
            if (fn <= FN_TAN || fn == FN_SIGN) out->is_num = 1;
            else if (fn <= FN_ATAN2) out->is_num = 2;
            return 1;
        }
        if (css_func(t, "min") || css_func(t, "max")) {
            for (int j = 1; j < k; j++) *out = extreme(c, css_func(t, "min") ? 'm' : 'M', *out, v[j]);
            return 1;
        }
        if (css_func(t, "clamp") && k == 3) {
            *out = extreme(c, 'M', v[0], extreme(c, 'm', v[1], v[2]));
            return 1;
        }
        if (css_func(t, "abs") && k == 1 && out->v.kind == L_LEN) {
            out->v.v = fabsf(out->v.v);
            out->v.pct = fabsf(out->v.pct);
            return 1;
        }
        return 0;
    }
    }
    return 0;
}

static int calc_product(Calc *c, int depth, Val *out) {
    if (!calc_value(c, depth, out)) return 0;
    while (c->i < c->n && c->t[c->i].type == T_DELIM && (c->t[c->i].ch == '*' || c->t[c->i].ch == '/')) {
        char op = c->t[c->i++].ch;
        Val b;
        if (!calc_value(c, depth, &b)) return 0;
        if (op == '/') {
            if (!b.is_num || b.v.v == 0) return 0;
            out->v = scale_len(c, out->v, 1 / b.v.v);
            if (b.is_num == 2) out->is_num = 1;
        } else if (b.is_num == 1) {
            out->v = scale_len(c, out->v, b.v.v);
        } else if (out->is_num == 1) {
            b.v = scale_len(c, b.v, out->v.v);
            *out = b;
        } else {
            return 0;
        }
    }
    return 1;
}

static int calc_sum(Calc *c, int depth, Val *out) {
    if (!calc_product(c, depth, out)) return 0;
    while (c->i < c->n) {
        const CssTok *t = &c->t[c->i];
        float sign;
        if (t->type == T_DELIM && (t->ch == '+' || t->ch == '-')) {
            sign = t->ch == '-' ? -1.0f : 1.0f;
            c->i++;
        } else {
            break;
        }
        Val b;
        if (!calc_product(c, depth, &b) || b.is_num != out->is_num) return 0;
        out->v = add_len(c, out->v, scale_len(c, b.v, sign));
    }
    return 1;
}

static int is_math(const CssTok *t) { return func_index(t, calc_names) >= 0 || func_index(t, math_names) >= 0; }

static int math(CssCtx *cx, const CssTok *t, int n, Val *out) {
    Calc c = {cx, t, n, 0, 0};
    return calc_value(&c, 0, out) ? c.i : 0;
}

/* ---- public ---------------------------------------------------------------- */

int css_number(CssCtx *cx, const CssTok *t, int n, float *out) {
    if (n < 1) return 0;
    if (t->type == T_NUMBER) {
        *out = t->num;
        return 1;
    }
    Val v;
    if (!is_math(t)) return 0;
    int used = math(cx, t, n, &v);
    if (!used || v.is_num != 1) return 0;
    *out = v.v.v;
    return used;
}

int css_angle_calc(CssCtx *cx, const CssTok *t, int n, float *deg) {
    Val v;
    if (n < 1) return 0;
    if (!is_math(t)) return css_angle(t, deg);
    int used = math(cx, t, n, &v);
    if (!used || !v.is_num || (v.is_num == 1 && v.v.v != 0)) return 0;
    *deg = v.v.v;
    return used;
}

int css_angle(const CssTok *t, float *deg) {
    if (t->type == T_NUMBER && t->num == 0) {
        *deg = 0;
        return 1;
    }
    if (t->type != T_DIM) return 0;
    switch (t->unit) {
    case U_DEG: *deg = t->num; return 1;
    case U_RAD: *deg = t->num * 180 / (float)K_PI; return 1;
    case U_GRAD: *deg = t->num * 0.9f; return 1;
    case U_TURN: *deg = t->num * 360; return 1;
    }
    return 0;
}

int css_length(CssCtx *cx, const CssTok *t, int n, int flags, CssLen *out) {
    CssLen l = {0, 0, NULL, L_LEN};
    int used = 1;
    if (n < 1) return 0;
    switch (t->type) {
    case T_NUMBER:
        if (t->num != 0 && !(flags & LEN_NUMBER)) return 0;
        l.v = t->num;
        break;
    case T_PERCENT:
        if (!(flags & LEN_PCT)) return 0;
        l.pct = t->num / 100;
        break;
    case T_DIM:
        if (!to_px(cx, t, &l.v)) return 0;
        break;
    case T_FUNC: {
        if (css_func(t, "fit-content") && (flags & LEN_SIZE)) {
            l.kind = L_FIT_CONTENT;
            used = css_skip(t, n, 0);
            break;
        }
        Val v;
        if (!is_math(t) || !(used = math(cx, t, n, &v))) return 0;
        if (v.is_num == 2 || (v.is_num && v.v.v != 0 && !(flags & LEN_NUMBER))) return 0;
        if (!(flags & LEN_PCT) && css_has_pct(v.v)) return 0;
        *out = v.v;
        return used;
    }
    case T_IDENT:
        if ((flags & LEN_AUTO) && css_is(t, "auto")) l.kind = L_AUTO;
        else if ((flags & LEN_NONE) && css_is(t, "none")) l.kind = L_NONE;
        else if ((flags & LEN_NORMAL) && css_is(t, "normal")) l.kind = L_NORMAL;
        else if ((flags & LEN_SIZE) && (css_is(t, "min-content") || css_is(t, "-webkit-min-content"))) l.kind = L_MIN_CONTENT;
        else if ((flags & LEN_SIZE) && (css_is(t, "max-content") || css_is(t, "-webkit-max-content"))) l.kind = L_MAX_CONTENT;
        else if ((flags & LEN_SIZE) && (css_is(t, "fit-content") || css_is(t, "-webkit-fit-content") || css_is(t, "stretch")))
            l.kind = L_FIT_CONTENT;
        else return 0;
        break;
    default: return 0;
    }
    if ((flags & LEN_POSITIVE) && l.kind == L_LEN && (l.v < 0 || l.pct < 0)) return 0;
    /* keeps layout arithmetic far from overflow whatever the book says */
    l.v = K_CLAMP(l.v, -1e6f, 1e6f);
    l.pct = K_CLAMP(l.pct, -1e4f, 1e4f);
    *out = l;
    return used;
}

int css_keyword(const CssTok *t, const char *const *names) {
    if (t->type != T_IDENT) return -1;
    for (int i = 0; names[i]; i++)
        if (!k_stricmp(names[i], t->s)) return i;
    return -1;
}

/* <position>: one to four components. */
int css_position(CssCtx *cx, const CssTok *t, int n, CssLen out[2]) {
    static const char *const words[] = {"left", "right", "top", "bottom", "center", NULL};
    CssLen half = {0, 0.5f, NULL, L_LEN}, v[2];
    int set[2] = {0, 0}, i = 0;
    v[0] = v[1] = half;
    int center = 0;
    while (i < n && i < 8) {
        int w = css_keyword(&t[i], words);
        if (w == 4) {
            center++;
            i++;
            continue;
        }
        if (w >= 0) {
            int axis = w >= 2, far_side = w & 1;
            if (set[axis]) return 0;
            set[axis] = 1;
            CssLen l = {0, far_side ? 1.0f : 0.0f, NULL, L_LEN}, off;
            i++;
            int k = i < n ? css_length(cx, t + i, n - i, LEN_PCT, &off) : 0;
            /* "left 20px" is an offset from that side only in the 3 or 4 value
             * form; "left 20px" alone means x = left, y = 20px */
            int more = 0;
            for (int j = i + k; j < n; j++) more |= css_keyword(&t[j], words) >= 0;
            if (k && (more || (axis == 1 && set[0]) || (axis == 0 && set[1])) && off.kind == L_LEN) {
                l.v = far_side ? -off.v : off.v;
                l.pct += far_side ? -off.pct : off.pct;
                i += k;
            }
            v[axis] = l;
            continue;
        }
        CssLen l;
        int k = css_length(cx, t + i, n - i, LEN_PCT, &l), axis = set[0] || center ? 1 : 0;
        if (!k) break;
        if (set[axis]) break;
        v[axis] = l;
        set[axis] = 1;
        i += k;
    }
    if (!i || center > 2) return 0;
    out[0] = v[0];
    out[1] = v[1];
    return i;
}
