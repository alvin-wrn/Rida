/* What goes inside a paragraph: emphasis, links, code, pictures. */
#include "markdown.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* The text is cut in pieces. Those of emphasis are resolved when the whole is
 * known, which only adds tags at their sides. */
typedef struct Piece {
    const char *s;      /* HTML */
    int n;
    char ch;            /* * _ ~, or '[' and '!' for a bracket that is open */
    int count, original, can_open, can_close;
    int at;             /* bracket: where its text starts */
    int off;            /* bracket: a link around it already closed */
    KBuf before, after;
} Piece;

typedef struct In {
    Md *m;
    Piece *p;
    int n, cap;
    KBuf text;          /* being gathered */
} In;

static int space(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
static int punct(int c) { return (c > ' ' && c < '0') || (c > '9' && c < 'A') || (c > 'Z' && c < 'a') || (c > 'z' && c < 127); }
static int alnum(int c) { return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z'); }

const char *md_label(Md *m, const char *s, int n) {
    KBuf b = {0};
    for (int i = 0; i < n; i++) {
        if (!space(s[i])) k_buf_byte(&b, (u8)s[i]);
        else if (b.len && b.data[b.len - 1] != ' ') k_buf_byte(&b, ' ');
    }
    while (b.len && b.data[b.len - 1] == ' ') b.len--;
    wchar_t *w = k_utf8_to_wide(k_buf_cstr(&b));
    CharLowerW(w);
    char *low = k_wide_to_utf8(w);
    const char *r = k_arena_strdup(m->a, low);
    k_free(low);
    k_free(w);
    k_buf_free(&b);
    return r;
}

static const Ref *find_ref(Md *m, const char *s, int n) {
    if (n < 1 || n > 999) return NULL;
    const char *l = md_label(m, s, n);
    for (const Ref *r = m->refs[k_hash(l, strlen(l), 7) & 255]; r && *l; r = r->next)
        if (!strcmp(r->label, l)) return r;
    return NULL;
}

Note *md_note(Md *m, const char *label) {
    for (Note *t = m->notes; t; t = t->next)
        if (!strcmp(t->label, label)) return t;
    return NULL;
}

/* ---- pieces of syntax ---- */

/* A backslash before a sign, and entities, mean the character. */
static const char *plain(Md *m, const char *s, int n) {
    KBuf b = {0}, d = {0};
    for (int i = 0; i < n; i++) {
        if (s[i] == '\\' && i + 1 < n && punct(s[i + 1])) {
            i++;
            if (s[i] == '&') {
                k_buf_str(&b, "&amp;");
                continue;
            }
        }
        k_buf_byte(&b, (u8)s[i]);
    }
    k_xml_decode(&d, k_buf_cstr(&b), b.len);
    const char *r = k_arena_strdup(m->a, k_buf_cstr(&d));
    k_buf_free(&b);
    k_buf_free(&d);
    return r;
}

int md_destination(Md *m, const char *s, int n, int i, const char **out) {
    int from = i;
    if (i < n && s[i] == '<') {
        for (i++; i < n && s[i] != '>'; i++) {
            if (s[i] == '\n' || s[i] == '<') return -1;
            if (s[i] == '\\' && i + 1 < n) i++;
        }
        if (i >= n) return -1;
        *out = plain(m, s + from + 1, i - from - 1);
        return i + 1;
    }
    int depth = 0;
    for (; i < n && (u8)s[i] > ' '; i++) {
        if (s[i] == '\\' && i + 1 < n && punct(s[i + 1])) i++;
        else if (s[i] == '(' && ++depth > 32) return -1;
        else if (s[i] == ')' && --depth < 0) break;
    }
    if (depth > 0) return -1;
    *out = plain(m, s + from, i - from);
    return i;
}

int md_title(Md *m, const char *s, int n, int i, const char **out) {
    if (i >= n || (s[i] != '"' && s[i] != '\'' && s[i] != '(')) return -1;
    int close = s[i] == '(' ? ')' : s[i], from = ++i;
    for (; i < n && s[i] != close; i++)
        if (s[i] == '\\' && i + 1 < n) i++;
    if (i >= n) return -1;
    *out = plain(m, s + from, i - from);
    return i + 1;
}

static int until(const char *s, int n, int i, const char *what) {
    int k = (int)strlen(what);
    for (; i + k <= n; i++)
        if (!memcmp(s + i, what, (size_t)k)) return i + k;
    return 0;
}

int md_tag(const char *s, int n) {
    int i = 1;
    if (n < 3 || s[0] != '<') return 0;
    if (n > 3 && !memcmp(s, "<!--", 4)) return until(s, n, 4, "-->");
    if (s[1] == '?') return until(s, n, 2, "?>");
    if (n > 8 && !memcmp(s, "<![CDATA[", 9)) return until(s, n, 9, "]]>");
    if (s[1] == '!') return until(s, n, 2, ">");
    int closing = s[1] == '/';
    i += closing;
    if (!((s[i] | 32) >= 'a' && (s[i] | 32) <= 'z')) return 0;
    while (i < n && (alnum(s[i]) || s[i] == '-')) i++;
    for (;;) {
        int gap = i;
        while (i < n && space(s[i])) i++;
        if (i >= n) return 0;
        if (s[i] == '>') return i + 1;
        if (closing) return 0;
        if (s[i] == '/') return i + 1 < n && s[i + 1] == '>' ? i + 2 : 0;
        if (gap == i || !(alnum(s[i]) || s[i] == '_' || s[i] == ':')) return 0;
        while (i < n && s[i] && (alnum(s[i]) || strchr("_:.-", s[i]))) i++;
        int k = i;
        while (k < n && space(s[k])) k++;
        if (k >= n || s[k] != '=') continue;
        for (k++; k < n && space(s[k]); k++) {}
        if (k >= n) return 0;
        if (s[k] == '"' || s[k] == '\'') {
            int q = s[k++];
            while (k < n && s[k] != q) k++;
            if (k >= n) return 0;
            i = k + 1;
        } else {
            int from = k;
            while (k < n && !space(s[k]) && s[k] && !strchr("\"'=<>`", s[k])) k++;
            if (k == from) return 0;
            i = k;
        }
    }
}

/* ---- the list of pieces ---- */

static Piece *push(In *in, const char *s, int n) {
    Piece p;
    memset(&p, 0, sizeof(p));
    p.s = s;
    p.n = n;
    K_PUSH(in->p, in->n, in->cap, p);
    return &in->p[in->n - 1];
}

static void flush(In *in) {
    if (!in->text.len) return;
    push(in, k_arena_strndup(in->m->a, (char *)in->text.data, in->text.len), (int)in->text.len);
    in->text.len = 0;
}

static void prepend(KBuf *b, const char *s) {
    KBuf n = {0};
    k_buf_str(&n, s);
    k_buf_append(&n, b->data, b->len);
    k_buf_free(b);
    *b = n;
}

static int pairs(const Piece *open, const Piece *close) {
    if (open->ch != close->ch || !open->can_open || open->count < 1) return 0;
    if (close->ch == '~') return open->count == close->count;
    int both = open->can_close || close->can_open;
    return !both || (open->original + close->original) % 3 || (open->original % 3 == 0 && close->original % 3 == 0);
}

/* "Process emphasis" of CommonMark, for what comes from `bottom` on. */
static void emphasis(In *in, int bottom) {
    int lowest[3][3][2]; /* below it there is nothing for a closer of that kind */
    for (int i = 0; i < 18; i++) lowest[i / 6][i / 2 % 3][i % 2] = bottom;
    for (int c = bottom; c < in->n; c++) {
        Piece *k = &in->p[c];
        while (k->can_close && k->count > 0) {
            int kind = k->ch == '*' ? 0 : k->ch == '_' ? 1 : 2, *low = &lowest[kind][k->original % 3][k->can_open], o = c - 1;
            while (o >= *low && !pairs(&in->p[o], k)) o--;
            if (o < *low) {
                *low = c;
                break;
            }
            Piece *q = &in->p[o];
            int use = k->ch == '~' ? k->count : q->count > 1 && k->count > 1 ? 2 : 1;
            const char *tag = k->ch == '~' ? "del" : use == 2 ? "strong" : "em";
            char open[12], close[12];
            strcat(strcat(strcpy(open, "<"), tag), ">");
            strcat(strcat(strcpy(close, "</"), tag), ">");
            prepend(&q->after, open);
            k_buf_str(&k->before, close);
            q->count -= use;
            k->count -= use;
            for (int i = o + 1; i < c; i++) in->p[i].can_open = in->p[i].can_close = 0;
        }
    }
    for (int i = bottom; i < in->n; i++) in->p[i].can_open = in->p[i].can_close = 0;
}

static void put_pieces(const In *in, int from, KBuf *o) {
    for (int i = from; i < in->n; i++) {
        const Piece *p = &in->p[i];
        k_buf_append(o, p->before.data, p->before.len);
        if (p->ch == '*' || p->ch == '_' || p->ch == '~')
            for (int k = 0; k < p->count; k++) k_buf_byte(o, (u8)p->ch);
        else k_buf_append(o, p->s, (size_t)p->n);
        k_buf_append(o, p->after.data, p->after.len);
    }
}

/* Leaves the pieces from `from` as a single one. */
static void join(In *in, int from, KBuf *b) {
    for (int i = from; i < in->n; i++) k_buf_free(&in->p[i].before), k_buf_free(&in->p[i].after);
    in->n = from;
    push(in, k_arena_strndup(in->m->a, k_buf_cstr(b), b->len), (int)b->len);
    k_buf_free(b);
}

static void address(KBuf *o, const char *url) {
    for (; *url; url++) {
        if ((u8)*url <= ' ') k_buf_fmt(o, "%%%02X", (u8)*url);
        else flow_escape(o, url, 1);
    }
}

static int is_space(u32 c) { return c < 128 ? space((int)c) : c == 0xA0 || c == 0x3000 || c == 0x2003 || c == 0x2002 || c == 0x2009; }
static int is_punct(u32 c) {
    return c < 128 ? punct((int)c) : (c >= 0x2010 && c < 0x2030) || c == 0xAB || c == 0xBB || c == 0xBF || c == 0xA1 || (c >= 0x3001 && c < 0x3012);
}

static void delimiter(In *in, const char *s, int n, int *at) {
    int i = *at, from = i;
    while (i < n && s[i] == s[from]) i++;
    const char *next = s + i, *prev = s + from;
    u32 a = ' ', b = i < n ? k_utf8_next(&next, s + n) : ' ';
    if (from) {
        do prev--;
        while (prev > s && ((u8)*prev & 0xC0) == 0x80);
        a = k_utf8_next(&prev, s + n);
    }
    int left = !is_space(b) && (!is_punct(b) || is_space(a) || is_punct(a));
    int right = !is_space(a) && (!is_punct(a) || is_space(b) || is_punct(b));
    flush(in);
    Piece *p = push(in, s + from, i - from);
    p->ch = s[from];
    p->count = p->original = i - from;
    p->can_open = s[from] == '_' ? left && (!right || is_punct(a)) : left;
    p->can_close = s[from] == '_' ? right && (!left || is_punct(b)) : right;
    if (s[from] == '~' && p->count > 2) p->can_open = p->can_close = 0;
    *at = i;
}

/* A ']' at i: the link, picture or note it closes. Returns the index past it,
 * 0 if it is only a bracket. */
static int bracket(In *in, const char *s, int n, int i, int *open) {
    Md *m = in->m;
    flush(in);
    int o = in->n - 1;
    while (o >= 0 && in->p[o].ch != '[' && in->p[o].ch != '!') o--;
    if (o < 0) return 0;
    int image = in->p[o].ch == '!', at = in->p[o].at, end = 0;
    const char *url = NULL, *title = NULL;
    --*open;
    if (in->p[o].off) {
        in->p[o].ch = 0;
        return 0;
    }
    if (!image && at < i && s[at] == '^') { /* a footnote */
        Note *t = md_note(m, md_label(m, s + at + 1, i - at - 1));
        if (t && (t->number || m->norder < K_COUNT(m->order))) {
            if (!t->number) m->order[m->norder++] = t, t->number = m->norder;
            KBuf b = {0};
            t->uses++;
            k_buf_fmt(&b, "<sup class=\"note\"><a href=\"#note-%d\"", t->number);
            if (t->uses == 1) k_buf_fmt(&b, " id=\"mention-%d\"", t->number);
            k_buf_fmt(&b, ">%d</a></sup>", t->number);
            join(in, o, &b);
            return i + 1;
        }
    }
    if (i + 1 < n && s[i + 1] == '(') {
        int k = i + 2, t;
        while (k < n && space(s[k])) k++;
        k = md_destination(m, s, n, k, &url);
        if (k >= 0) {
            int gap = k;
            while (k < n && space(s[k])) k++;
            if (k > gap && (t = md_title(m, s, n, k, &title)) >= 0) k = t;
            while (k < n && space(s[k])) k++;
            if (k < n && s[k] == ')') end = k + 1;
        }
    }
    if (!end) {
        const Ref *r = NULL;
        int k = i + 1;
        if (k < n && s[k] == '[') {
            int from = ++k;
            while (k < n && k - from < 1000 && s[k] != ']' && s[k] != '[') k += s[k] == '\\' && k + 1 < n ? 2 : 1;
            if (k < n && s[k] == ']') {
                r = k > from ? find_ref(m, s + from, k - from) : find_ref(m, s + at, i - at);
                if (r) end = k + 1;
            }
        }
        if (!r && (r = find_ref(m, s + at, i - at)) != NULL) end = i + 1;
        if (!r) {
            in->p[o].ch = 0;
            return 0;
        }
        url = r->url;
        title = r->title;
    }
    emphasis(in, o + 1);
    KBuf inner = {0}, b = {0};
    put_pieces(in, o + 1, &inner);
    k_buf_str(&b, image ? "<img src=\"" : "<a href=\"");
    address(&b, url);
    k_buf_byte(&b, '"');
    if (title && *title) {
        k_buf_str(&b, " title=\"");
        flow_escape(&b, title, strlen(title));
        k_buf_byte(&b, '"');
    }
    if (image) {
        k_buf_str(&b, " alt=\"");
        for (size_t k = 0; k < inner.len; k++) { /* its text, without tags */
            if (inner.data[k] != '<') k_buf_byte(&b, inner.data[k]);
            else while (k < inner.len && inner.data[k] != '>') k++;
        }
        k_buf_str(&b, "\">");
    } else {
        k_buf_byte(&b, '>');
        k_buf_append(&b, inner.data, inner.len);
        k_buf_str(&b, "</a>");
        for (int k = 0; k < o; k++)
            if (in->p[k].ch == '[') in->p[k].off = 1; /* no links inside links */
    }
    k_buf_free(&inner);
    join(in, o, &b);
    return end;
}

/* https://..., www. ... written as they are. Returns the length, 0 = no. */
static int bare(const char *s, int n, int i) {
    int k = i;
    if (i && (alnum(s[i - 1]) || s[i - 1] == '/' || s[i - 1] == '_')) return 0;
    if (n - i > 8 && !memcmp(s + i, "https://", 8)) k += 8;
    else if (n - i > 7 && !memcmp(s + i, "http://", 7)) k += 7;
    else if (n - i > 5 && !memcmp(s + i, "www.", 4)) k += 4;
    else return 0;
    if (!alnum(s[k]) && (u8)s[k] < 128) return 0;
    int depth = 0;
    while (k < n && !space(s[k]) && s[k] != '<') {
        depth += s[k] == '(' ? 1 : s[k] == ')' ? -1 : 0;
        k++;
    }
    for (;; k--) { /* the full stop belongs to the sentence */
        int c = s[k - 1];
        if (c == ')' && depth < 0) depth++;
        else if (!c || !strchr("?!.,:*_~'\";", c)) break;
    }
    return k - i;
}

static void link_text(In *in, const char *prefix, const char *s, int n) {
    KBuf b = {0};
    char *url = k_strndup(s, (size_t)n);
    k_buf_fmt(&b, "<a href=\"%s", prefix);
    address(&b, url);
    k_buf_str(&b, "\">");
    flow_escape(&b, s, (size_t)n);
    k_buf_str(&b, "</a>");
    k_free(url);
    flush(in);
    push(in, k_arena_strndup(in->m->a, k_buf_cstr(&b), b.len), (int)b.len);
    k_buf_free(&b);
}

/* <https://...> and <me@there.org> */
static int angle(In *in, const char *s, int n, int i) {
    int k = i + 1, mail = 0, colon = 0;
    for (; k < n && s[k] != '>'; k++) {
        if (space(s[k]) || s[k] == '<') return 0;
        if (s[k] == ':' && !colon) colon = k;
        if (s[k] == '@') mail++;
    }
    if (k >= n) return 0;
    int scheme = colon - i - 1 >= 2 && colon - i - 1 <= 32 && (s[i + 1] | 32) >= 'a' && (s[i + 1] | 32) <= 'z';
    for (int j = i + 1; scheme && j < colon; j++) scheme = alnum(s[j]) || s[j] == '+' || s[j] == '.' || s[j] == '-';
    if (scheme) link_text(in, "", s + i + 1, k - i - 1);
    else if (mail == 1 && s[i + 1] != '@' && s[k - 1] != '@' && !colon) link_text(in, "mailto:", s + i + 1, k - i - 1);
    else return 0;
    return k + 1;
}

static int code(In *in, const char *s, int n, int i) {
    int from = i;
    while (i < n && s[i] == '`') i++;
    int ticks = i - from;
    for (int k = i; k < n;) {
        if (s[k] != '`') {
            k++;
            continue;
        }
        int e = k;
        while (e < n && s[e] == '`') e++;
        if (e - k == ticks) {
            int a = i, b = k, blank = 1;
            for (int j = a; j < b; j++) blank &= space(s[j]);
            if (!blank && b - a > 1 && space(s[a]) && space(s[b - 1])) a++, b--;
            k_buf_str(&in->text, "<code>");
            for (; a < b; a++) flow_escape(&in->text, s[a] == '\n' ? " " : s + a, 1);
            k_buf_str(&in->text, "</code>");
            return e;
        }
        k = e;
    }
    for (int j = 0; j < ticks; j++) k_buf_byte(&in->text, '`');
    return i;
}

void md_inline(Md *m, KBuf *o, const char *s, int n) {
    In in;
    memset(&in, 0, sizeof(in));
    in.m = m;
    /* what never closes would each time read all that follows */
    int open = 0, codes = 1000, tags = 1000, formulas = 200, apart;
    const char *a, *b;
    for (int i = 0; i < n;) {
        int c = s[i], k;
        if ((c == '$' || c == '\\') && formulas && (c == '$' || (i + 1 < n && strchr("([b", s[i + 1])))) {
            if ((k = md_find_math(s, n, i, &a, &b, &apart)) != 0) {
                md_math(m, &in.text, a, (size_t)(b - a), apart);
                i = k;
                continue;
            }
            formulas--;
        }
        if (c == '\\' && i + 1 < n && (punct(s[i + 1]) || s[i + 1] == '\n')) {
            if (s[i + 1] == '\n') k_buf_str(&in.text, "<br>\n");
            else flow_escape(&in.text, s + i + 1, 1);
            i += 2;
        } else if (c == '`' && codes) {
            codes--;
            i = code(&in, s, n, i);
        } else if (c == '*' || c == '_' || c == '~') {
            delimiter(&in, s, n, &i);
        } else if ((c == '[' || (c == '!' && i + 1 < n && s[i + 1] == '[')) && open < 500) {
            k = 1 + (c == '!');
            flush(&in);
            Piece *p = push(&in, s + i, k);
            p->ch = (char)c;
            p->at = i + k;
            open++;
            i += k;
        } else if (c == ']' && open && (k = bracket(&in, s, n, i, &open)) != 0) {
            i = k;
        } else if (c == '<' && tags && (k = angle(&in, s, n, i)) != 0) {
            i = k;
        } else if (c == '<' && tags && (k = md_tag(s + i, n - i)) != 0) {
            k_buf_append(&in.text, s + i, (size_t)k);
            i += k;
        } else if ((c == 'h' || c == 'w') && (k = bare(s, n, i)) != 0) {
            link_text(&in, c == 'w' ? "http://" : "", s + i, k);
            i += k;
        } else if (c == '&') { /* an entity, or the sign */
            for (k = i + 1; k < n && k - i < 34 && (alnum(s[k]) || s[k] == '#'); k++) {}
            k_buf_str(&in.text, k < n && s[k] == ';' && k > i + 1 ? "&" : "&amp;");
            i++;
        } else if (c == '\n') {
            int spaces = 0;
            while (in.text.len && in.text.data[in.text.len - 1] == ' ') in.text.len--, spaces++;
            k_buf_str(&in.text, spaces > 1 ? "<br>\n" : "\n");
            for (i++; i < n && s[i] == ' '; i++) {}
        } else {
            tags -= c == '<';
            flow_escape(&in.text, s + i, 1);
            i++;
        }
    }
    flush(&in);
    emphasis(&in, 0);
    put_pieces(&in, 0, o);
    for (int i = 0; i < in.n; i++) k_buf_free(&in.p[i].before), k_buf_free(&in.p[i].after);
    k_free(in.p);
    k_buf_free(&in.text);
}
