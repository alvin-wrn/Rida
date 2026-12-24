/* The structure of the document: headings, lists, quotes, tables, code, formulas. Each
 * container takes its own lines, without what marks them, and is read again. */
#include "markdown.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DEEP 40
#define COLUMNS 64

typedef struct Lines { Line *v; int n, cap; } Lines;

static void blocks(Md *m, KBuf *o, const Line *l, int n, int tight, int depth);

/* ---- lines ---- */

static const Line none = {"", 0};

static int indent(Line l) {
    int i = 0;
    while (i < l.n && l.s[i] == ' ') i++;
    return i;
}
static int blank(Line l) { return indent(l) == l.n; }
static Line cut(Line l, int k) {
    k = K_MIN(k, l.n);
    Line r = {l.s + k, l.n - k};
    return r;
}
static Line trim(Line l) {
    l = cut(l, indent(l));
    while (l.n && (l.s[l.n - 1] == ' ' || l.s[l.n - 1] == '\t')) l.n--;
    return l;
}

/* The tabs it starts with, as spaces; they count from the column it is at. */
static Line untab(Md *m, Line l, int column) {
    int i = 0, tabs = 0;
    for (; i < l.n && (l.s[i] == ' ' || l.s[i] == '\t'); i++) tabs |= l.s[i] == '\t';
    if (!tabs) return l;
    KBuf b = {0};
    for (int k = 0; k < i; k++) {
        int w = l.s[k] == '\t' ? 4 - column % 4 : 1;
        column += w;
        while (w--) k_buf_byte(&b, ' ');
    }
    k_buf_append(&b, l.s + i, (size_t)(l.n - i));
    Line r = {k_arena_strndup(m->a, (char *)b.data, b.len), (int)b.len};
    k_buf_free(&b);
    return r;
}

/* ---- what starts a block ---- */

static int rule(Line l) {
    l = trim(l);
    int count = 0, c = l.n ? l.s[0] : 0;
    if (c != '-' && c != '*' && c != '_') return 0;
    for (int i = 0; i < l.n; i++) {
        if (l.s[i] == c) count++;
        else if (l.s[i] != ' ' && l.s[i] != '\t') return 0;
    }
    return count > 2;
}

static int heading(Line l) {
    int i = 0;
    l = cut(l, indent(l));
    while (i < l.n && l.s[i] == '#') i++;
    return i && i < 7 && (i == l.n || l.s[i] == ' ' || l.s[i] == '\t') ? i : 0;
}

/* How long the row of ``` or ~~~ is; 0 = it is not one. */
static int fence(Line l, int *ch) {
    int i = 0;
    l = cut(l, indent(l));
    if (!l.n || (l.s[0] != '`' && l.s[0] != '~')) return 0;
    while (i < l.n && l.s[i] == l.s[0]) i++;
    if (i < 3 || (l.s[0] == '`' && memchr(l.s + i, '`', (size_t)(l.n - i)))) return 0;
    *ch = l.s[0];
    return i;
}

typedef struct Marker { int ok, ordered, ch, start, width; } Marker; /* width: without what is before it */

static Marker marker(Line l) {
    Marker k = {0, 0, 0, 0, 0};
    int i = 0;
    l = cut(l, indent(l));
    if (!l.n) return k;
    if (l.s[0] == '-' || l.s[0] == '*' || l.s[0] == '+') {
        i = 1;
    } else {
        while (i < l.n && i < 9 && l.s[i] >= '0' && l.s[i] <= '9') k.start = k.start * 10 + l.s[i++] - '0';
        if (!i || i >= l.n || (l.s[i] != '.' && l.s[i] != ')')) return k;
        k.ordered = 1;
        i++;
    }
    k.ch = l.s[i - 1];
    k.width = i;
    k.ok = (i == l.n || l.s[i] == ' ' || l.s[i] == '\t') && !rule(l);
    return k;
}

/* The seven kinds of CommonMark; the last cannot interrupt a paragraph. */
static int html_kind(Line l) {
    static const char tags[] =
        " address article aside base basefont blockquote body caption center col colgroup dd details dialog dir div dl dt "
        "fieldset figcaption figure footer form frame frameset h1 h2 h3 h4 h5 h6 head header hr html iframe legend li link main menu "
        "menuitem nav noframes ol optgroup option p param picture search section summary table tbody td tfoot th thead title tr track ul video ";
    static const char *const raw[] = {"pre", "script", "style", "textarea"};
    l = trim(l);
    if (l.n < 2 || l.s[0] != '<') return 0;
    if (l.n > 3 && !memcmp(l.s, "<!--", 4)) return 2;
    if (l.s[1] == '?') return 3;
    if (l.n > 8 && !memcmp(l.s, "<![CDATA[", 9)) return 5;
    if (l.s[1] == '!') return 4;
    char name[20] = " ";
    int i = 1 + (l.s[1] == '/'), k = 1;
    for (; i < l.n && k < 17; i++) {
        int c = l.s[i];
        if (c >= 'A' && c <= 'Z') c |= 32;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) break;
        name[k++] = (char)c;
    }
    if (k > 1 && (i == l.n || strchr(" \t>/", l.s[i]))) {
        for (int r = 0; r < K_COUNT(raw); r++)
            if (!strcmp(name + 1, raw[r]) && l.s[1] != '/') return 1;
        name[k] = ' ';
        name[k + 1] = 0;
        if (strstr(tags, name)) return 6;
    }
    return md_tag(l.s, l.n) == l.n ? 7 : 0;
}

static int html_ends(Line l, int kind) {
    static const char *const ends[] = {"-->", "?>", ">", "]]>"};
    static const char *const raw[] = {"</pre>", "</script>", "</style>", "</textarea>"};
    const char *const *list = kind == 1 ? raw : ends + kind - 2;
    for (int i = 0; i < l.n; i++)
        for (int r = 0; r < (kind == 1 ? 4 : 1); r++)
            if (i + (int)strlen(list[r]) <= l.n && !k_strnicmp(l.s + i, list[r], strlen(list[r]))) return 1;
    return 0;
}

/* Whether the line ends the paragraph that comes before it. */
static int interrupts(Line l) {
    int ch;
    if (blank(l)) return 1;
    if (indent(l) > 3) return 0;
    Marker k = marker(l);
    int html = html_kind(l);
    return rule(l) || heading(l) || fence(l, &ch) || l.s[indent(l)] == '>' || (html && html < 7) ||
           (k.ok && (!k.ordered || k.start == 1) && !blank(cut(l, indent(l) + k.width)));
}

/* ---- headings ---- */

/* The address GitHub gives it: lower case, hyphens, no signs. */
static void write_slug(Md *m, KBuf *o, const KBuf *html) {
    KBuf t = {0}, d = {0};
    for (size_t i = 0; i < html->len; i++) {
        if (html->data[i] != '<') k_buf_byte(&t, html->data[i]);
        else while (i < html->len && html->data[i] != '>') i++;
    }
    k_xml_decode(&d, k_buf_cstr(&t), t.len);
    wchar_t *w = k_utf8_to_wide(k_buf_cstr(&d));
    CharLowerW(w);
    int k = 0;
    for (int i = 0; w[i]; i++) {
        if (w[i] == ' ') w[k++] = '-';
        else if (w[i] == '-' || w[i] == '_' || w[i] >= 0xD800 || IsCharAlphaNumericW(w[i])) w[k++] = w[i];
    }
    w[k] = 0;
    char *s = k_wide_to_utf8(w);
    Slug **h = &m->slugs[k_hash(s, strlen(s), 3) & 255], *g = *h;
    while (g && strcmp(g->s, s)) g = g->next;
    if (!g) {
        g = k_arena_alloc(m->a, sizeof(*g));
        g->s = k_arena_strdup(m->a, s);
        g->next = *h;
        *h = g;
    }
    k_buf_str(o, *s ? s : "section");
    if (g->n++) k_buf_fmt(o, "-%d", g->n - 1);
    k_free(s);
    k_free(w);
    k_buf_free(&t);
    k_buf_free(&d);
}

static void write_heading(Md *m, KBuf *o, int level, const char *s, int n) {
    KBuf b = {0};
    md_inline(m, &b, s, n);
    k_buf_fmt(o, "<h%d id=\"", level);
    write_slug(m, o, &b);
    k_buf_str(o, "\">");
    k_buf_append(o, b.data, b.len);
    k_buf_fmt(o, "</h%d>\n", level);
    k_buf_free(&b);
}

/* ---- tables ---- */

/* The cells of a row: `|` cuts, unless a backslash is before it or it is in a
 * formula, as in $|x|$. */
static int cells(Md *m, Line l, Line *out) {
    int n = 0;
    l = trim(l);
    if (l.n && l.s[0] == '|') l = cut(l, 1);
    if (l.n && l.s[l.n - 1] == '|' && !(l.n > 1 && l.s[l.n - 2] == '\\')) l.n--;
    KBuf b = {0};
    int in = 0, formulas = 100, e, apart; /* in: up to where it is a formula, or code, which has none */
    const char *x, *y;
    for (int i = 0; i <= l.n && n < COLUMNS; i++) {
        if (i >= in && i < l.n && l.s[i] == '`') {
            int w = 1;
            while (i + w < l.n && l.s[i + w] == '`') w++;
            for (e = in = i + w; e < l.n; e++) {
                int k = 0;
                while (e + k < l.n && l.s[e + k] == '`') k++;
                if (k == w) {
                    in = e + w;
                    break;
                }
                e += k;
            }
        } else if (i >= in && i < l.n && l.s[i] == '$' && formulas) {
            if ((e = md_find_math(l.s, l.n, i, &x, &y, &apart)) != 0) {
                for (; i < e; i++)
                    if (i + 1 >= e || l.s[i] != '\\' || l.s[i + 1] != '|') k_buf_byte(&b, (u8)l.s[i]);
                i--;
                continue;
            }
            formulas--;
        }
        if (i + 1 < l.n && l.s[i] == '\\' && l.s[i + 1] == '|') {
            k_buf_byte(&b, '|');
            i++;
        } else if (i == l.n || l.s[i] == '|') {
            Line c = {k_arena_strndup(m->a, k_buf_cstr(&b), b.len), (int)b.len};
            out[n++] = trim(c);
            b.len = 0;
        } else {
            k_buf_byte(&b, (u8)l.s[i]);
        }
    }
    k_buf_free(&b);
    return n;
}

/* |---|:-:| : how many columns, with their alignment. */
static int table_rule(Md *m, Line l, int align[COLUMNS]) {
    Line c[COLUMNS];
    int dash = 0;
    for (int i = 0; i < l.n; i++) {
        if (!l.s[i] || !strchr("|-: \t", l.s[i])) return 0;
        dash |= l.s[i] == '-';
    }
    if (!dash || indent(l) > 3) return 0;
    int n = cells(m, l, c);
    for (int i = 0; i < n; i++) {
        int a = c[i].n && c[i].s[0] == ':', b = c[i].n > 1 && c[i].s[c[i].n - 1] == ':';
        if (c[i].n - a - b < 1) return 0;
        for (int k = a; k < c[i].n - b; k++)
            if (c[i].s[k] != '-') return 0;
        align[i] = b ? a ? 2 : 3 : a;
    }
    return n;
}

static void table_row(Md *m, KBuf *o, Line l, const char *tag, const int *align, int n) {
    static const char *const how[] = {"", " style=\"text-align:left\"", " style=\"text-align:center\"", " style=\"text-align:right\""};
    Line c[COLUMNS];
    int k = cells(m, l, c);
    k_buf_str(o, "<tr>");
    for (int i = 0; i < n; i++) {
        k_buf_fmt(o, "<%s%s>", tag, how[align[i]]);
        if (i < k) md_inline(m, o, c[i].s, c[i].n);
        k_buf_fmt(o, "</%s>", tag);
    }
    k_buf_str(o, "</tr>\n");
}

static int table_starts(Md *m, const Line *l, int n, int align[COLUMNS]) {
    Line c[COLUMNS];
    int k = n > 1 && memchr(l[0].s, '|', (size_t)l[0].n) ? table_rule(m, l[1], align) : 0;
    return k && cells(m, l[0], c) == k ? k : 0;
}

static int table(Md *m, KBuf *o, const Line *l, int n) {
    int align[COLUMNS], k = table_starts(m, l, n, align), i = 2;
    if (!k) return 0;
    k_buf_str(o, "<table><thead>\n");
    table_row(m, o, l[0], "th", align, k);
    k_buf_str(o, "</thead><tbody>\n");
    for (; i < n && !interrupts(l[i]); i++) table_row(m, o, l[i], "td", align, k);
    k_buf_str(o, "</tbody></table>\n");
    return i;
}

/* ---- lists ---- */

typedef struct Item { Lines in; int task; } Item;

static int same_list(Line l, const Marker *first) {
    Marker k = marker(l);
    return k.ok && k.ordered == first->ordered && k.ch == first->ch && indent(l) < 4;
}

/* The lines of the item that starts at l[0], without what is before them.
 * Returns how many it takes, blank ones at the end included. */
static int take_item(Md *m, const Line *l, int n, Item *it) {
    Marker k = marker(l[0]);
    int at = indent(l[0]) + k.width, width, ch = 0, c2 = 0, i = 1;
    Line rest = untab(m, cut(l[0], at), at);
    int gap = indent(rest);
    if (blank(rest)) {
        width = at + 1;
        rest = none;
    } else {
        gap = gap > 4 ? 1 : gap;
        width = at + gap;
        rest = cut(rest, gap);
    }
    if (rest.n > 3 && rest.s[0] == '[' && rest.s[2] == ']' && rest.s[3] == ' ' && (rest.s[1] == ' ' || (rest.s[1] | 32) == 'x')) {
        it->task = rest.s[1] == ' ' ? 1 : 2;
        rest = cut(rest, 4);
    }
    K_PUSH(it->in.v, it->in.n, it->in.cap, rest);
    int code = fence(rest, &ch), empty = !rest.n, after_blank = empty;
    for (; i < n; i++) {
        Line x = cut(l[i], K_MIN(width, indent(l[i])));
        if (blank(l[i])) {
            if (empty && it->in.n == 1) break; /* it may start with one blank line, not two */
            K_PUSH(it->in.v, it->in.n, it->in.cap, code ? x : none);
            after_blank = 1;
            continue;
        }
        if (indent(l[i]) >= width) {
            int f = fence(x, &c2);
            if (code && f >= code && c2 == ch) code = 0;
            else if (!code && f) code = f, ch = c2;
        } else if (after_blank || code || marker(l[i]).ok || interrupts(l[i])) {
            break;
        } /* else a paragraph that goes on without its indentation */
        K_PUSH(it->in.v, it->in.n, it->in.cap, x);
        after_blank = empty = 0;
    }
    return i;
}

/* A blank line between two blocks of the item itself. */
static int is_loose(const Lines *in) {
    for (int i = 0, code = 0, ch = 0, c2; i < in->n; i++) {
        int f = fence(in->v[i], &c2);
        if (f && !code) code = f, ch = c2;
        else if (f && f >= code && c2 == ch) code = 0;
        if (!code && i && i + 1 < in->n && blank(in->v[i]) && indent(in->v[i + 1]) < 2) return 1;
    }
    return 0;
}

static int list(Md *m, KBuf *o, const Line *l, int n, int depth) {
    const Marker first = marker(l[0]);
    Item *items = NULL;
    int nitems = 0, citems = 0, i = 0, loose = 0;
    while (i < n && same_list(l[i], &first)) {
        Item it;
        memset(&it, 0, sizeof(it));
        i += take_item(m, l + i, n - i, &it);
        int gap = i && blank(l[i - 1]);
        while (i < n && blank(l[i])) i++, gap = 1;
        while (it.in.n && blank(it.in.v[it.in.n - 1])) it.in.n--;
        loose |= is_loose(&it.in) || (gap && i < n && same_list(l[i], &first));
        K_PUSH(items, nitems, citems, it);
    }
    if (!first.ordered) k_buf_str(o, "<ul>\n");
    else if (first.start == 1) k_buf_str(o, "<ol>\n");
    else k_buf_fmt(o, "<ol start=\"%d\">\n", first.start);
    for (int k = 0; k < nitems; k++) {
        static const char *const box[] = {"<li>", "<li class=\"task\"><span class=\"box\">\xE2\x98\x90</span> ", "<li class=\"task\"><span class=\"box\">\xE2\x98\x91</span> "};
        k_buf_str(o, box[items[k].task]);
        blocks(m, o, items[k].in.v, items[k].in.n, !loose, depth + 1);
        k_buf_str(o, "</li>\n");
        k_free(items[k].in.v);
    }
    k_buf_str(o, first.ordered ? "</ol>\n" : "</ul>\n");
    k_free(items);
    return i;
}

/* ---- quotes and code ---- */

static int quote(Md *m, KBuf *o, const Line *l, int n, int depth) {
    static const char *const kinds[][2] = {{"[!NOTE]", "Note"}, {"[!TIP]", "Tip"}, {"[!IMPORTANT]", "Important"}, {"[!WARNING]", "Warning"}, {"[!CAUTION]", "Caution"}};
    Lines in = {0};
    int i = 0, text = 0, ch;
    for (; i < n; i++) {
        int k = indent(l[i]);
        if (k < 4 && k < l[i].n && l[i].s[k] == '>') {
            Line x = untab(m, cut(l[i], k + 1), k + 1);
            if (x.n && x.s[0] == ' ') x = cut(x, 1);
            text = !blank(x) && indent(x) < 4 && !fence(x, &ch) && !heading(x) && !rule(x);
            K_PUSH(in.v, in.n, in.cap, x);
        } else if (text && !interrupts(l[i])) {
            K_PUSH(in.v, in.n, in.cap, l[i]);
        } else {
            break;
        }
    }
    const char *kind = NULL;
    Line t = trim(in.v[0]);
    for (int k = 0; k < K_COUNT(kinds); k++)
        if (t.n == (int)strlen(kinds[k][0]) && !k_strnicmp(t.s, kinds[k][0], (size_t)t.n)) kind = kinds[k][1];
    if (kind) k_buf_fmt(o, "<blockquote class=\"alert\"><p><strong>%s</strong></p>\n", kind);
    else k_buf_str(o, "<blockquote>\n");
    blocks(m, o, in.v + (kind != NULL), in.n - (kind != NULL), 0, depth + 1);
    k_buf_str(o, "</blockquote>\n");
    k_free(in.v);
    return i;
}

static void code_line(KBuf *o, Line l) {
    flow_escape(o, l.s, (size_t)l.n);
    k_buf_byte(o, '\n');
}

/* A formula that takes whole lines. In the middle of it they may start as those of
 * a list or a heading do: that is why it is looked for before. Returns how many. */
static int formula(Md *m, KBuf *o, const Line *l, int n) {
    Line t = trim(l[0]);
    const char *a, *b;
    int apart, e, lines = 0;
    if (t.n < 2 || !((t.s[0] == '$' && t.s[1] == '$') || (t.s[0] == '\\' && (t.s[1] == '[' || t.s[1] == 'b'))) || m->budget < 0) return 0;
    KBuf all = {0};
    for (int i = 0; i < n && i < 200 && !blank(l[i]); i++) {
        t = trim(l[i]);
        k_buf_append(&all, t.s, (size_t)t.n);
        k_buf_byte(&all, '\n');
    }
    const char *s = k_buf_cstr(&all);
    e = md_find_math(s, (int)all.len, 0, &a, &b, &apart);
    if (e && apart && s[e] == '\n') {
        for (int i = 0; i <= e; i++) lines += s[i] == '\n';
        if (o) {
            md_math(m, o, a, (size_t)(b - a), 1);
            k_buf_byte(o, '\n');
        }
    } else {
        m->budget -= 10;
    }
    k_buf_free(&all);
    return lines;
}

static int fenced(Md *m, KBuf *o, const Line *l, int n) {
    int ch = 0, c2 = 0, width = fence(l[0], &ch), in = indent(l[0]), i = 1;
    Line info = trim(cut(l[0], in + width));
    int math = info.n == 4 && !memcmp(info.s, "math", 4);
    KBuf tex = {0};
    if (!math) k_buf_str(o, "<pre><code>");
    for (; i < n; i++) {
        int w = indent(l[i]) < 4 ? fence(l[i], &c2) : 0;
        if (w >= width && c2 == ch && trim(l[i]).n == w) {
            i++;
            break;
        }
        Line x = cut(l[i], K_MIN(in, indent(l[i])));
        if (!math) {
            code_line(o, x);
            continue;
        }
        k_buf_append(&tex, x.s, (size_t)x.n);
        k_buf_byte(&tex, '\n');
    }
    if (math) md_math(m, o, k_buf_cstr(&tex), tex.len, 1);
    k_buf_free(&tex);
    k_buf_str(o, math ? "\n" : "</code></pre>\n");
    return i;
}

static int indented(KBuf *o, const Line *l, int n) {
    int end = 0;
    for (int i = 0; i < n && (blank(l[i]) || indent(l[i]) > 3); i++)
        if (!blank(l[i])) end = i + 1;
    k_buf_str(o, "<pre><code>");
    for (int i = 0; i < end; i++) code_line(o, cut(l[i], 4));
    k_buf_str(o, "</code></pre>\n");
    return end;
}

static int html(KBuf *o, const Line *l, int n, int kind) {
    int i = 0;
    while (i < n && !(kind > 5 && i && blank(l[i]))) {
        k_buf_append(o, l[i].s, (size_t)l[i].n);
        k_buf_byte(o, '\n');
        if (kind < 6 && html_ends(l[i], kind)) return i + 1;
        i++;
    }
    return i;
}

/* ---- all of them ---- */

/* A paragraph, or a heading if === or --- comes below. */
static int paragraph(Md *m, KBuf *o, const Line *l, int n, int tight) {
    KBuf b = {0};
    int level = 0, align[COLUMNS], i = 0;
    for (; i < n && !level; i++) {
        if (i) {
            Line u = trim(l[i]);
            int same = u.n && indent(l[i]) < 4 && (u.s[0] == '=' || u.s[0] == '-');
            for (int q = 1; same && q < u.n; q++) same = u.s[q] == u.s[0];
            if (same) {
                level = u.s[0] == '=' ? 1 : 2;
                continue;
            }
            if (interrupts(l[i]) || table_starts(m, l + i, n - i, align) || formula(m, NULL, l + i, n - i)) break;
            k_buf_byte(&b, '\n');
        }
        Line x = cut(l[i], indent(l[i]));
        k_buf_append(&b, x.s, (size_t)x.n);
    }
    while (b.len && b.data[b.len - 1] == ' ') b.len--;
    if (level) {
        write_heading(m, o, level, k_buf_cstr(&b), (int)b.len);
    } else {
        if (!tight) k_buf_str(o, "<p>");
        md_inline(m, o, k_buf_cstr(&b), (int)b.len);
        k_buf_str(o, tight ? "\n" : "</p>\n");
    }
    k_buf_free(&b);
    return i;
}

static void blocks(Md *m, KBuf *o, const Line *l, int n, int tight, int depth) {
    if (depth > DEEP || --m->budget < 0) {
        for (int i = 0; i < n; i++) code_line(o, l[i]);
        return;
    }
    for (int i = 0; i < n;) {
        int k, ch;
        Line t = trim(l[i]);
        if (!t.n) {
            i++;
        } else if (indent(l[i]) > 3) {
            i += indented(o, l + i, n - i);
        } else if ((k = formula(m, o, l + i, n - i)) != 0) {
            i += k;
        } else if (rule(l[i])) {
            k_buf_str(o, "<hr>\n");
            i++;
        } else if ((k = heading(l[i])) != 0) {
            t = trim(cut(t, k));
            int e = t.n;
            while (e && t.s[e - 1] == '#') e--;
            if (!e || t.s[e - 1] == ' ' || t.s[e - 1] == '\t') t.n = e;
            t = trim(t);
            write_heading(m, o, k, t.s, t.n);
            i++;
        } else if (fence(l[i], &ch)) {
            i += fenced(m, o, l + i, n - i);
        } else if (t.s[0] == '>') {
            i += quote(m, o, l + i, n - i, depth);
        } else if (marker(l[i]).ok) {
            i += list(m, o, l + i, n - i, depth);
        } else if ((k = html_kind(l[i])) != 0) {
            i += html(o, l + i, n - i, k);
        } else if ((k = table(m, o, l + i, n - i)) != 0) {
            i += k;
        } else {
            i += paragraph(m, o, l + i, n - i, tight);
        }
    }
}

/* ---- definitions, which may come after they are used ---- */

/* [label]: address "title"   Returns how many lines it takes. */
static int definition(Md *m, const Line *l, int n) {
    Line t = trim(l[0]);
    if (indent(l[0]) > 3 || t.n < 4 || t.s[0] != '[' || t.s[1] == '^') return 0;
    int k = 1, used = 1;
    while (k < t.n && t.s[k] != ']' && t.s[k] != '[') k += t.s[k] == '\\' && k + 1 < t.n ? 2 : 1;
    if (k + 1 >= t.n || t.s[k] != ']' || t.s[k + 1] != ':' || k < 2) return 0;
    const char *label = md_label(m, t.s + 1, k - 1), *url = NULL, *title = NULL;
    Line rest = trim(cut(t, k + 2));
    if (!rest.n && n > 1) rest = trim(l[1]), used = 2;
    if (!*label || !rest.n) return 0;
    int e = md_destination(m, rest.s, rest.n, 0, &url);
    if (e < 1) return 0;
    Line more = trim(cut(rest, e));
    if (more.n) {
        if (md_title(m, more.s, more.n, 0, &title) != more.n) return 0;
    } else if (used < n) {
        more = trim(l[used]);
        if (more.n && md_title(m, more.s, more.n, 0, &title) == more.n) used++;
        else title = NULL;
    }
    Ref **h = &m->refs[k_hash(label, strlen(label), 7) & 255];
    for (const Ref *r = *h; r; r = r->next)
        if (!strcmp(r->label, label)) return used; /* the first one counts */
    Ref *r = k_arena_alloc(m->a, sizeof(*r));
    r->label = label;
    r->url = url;
    r->title = title;
    r->next = *h;
    *h = r;
    return used;
}

/* [^label]: text, going on while it is indented */
static int footnote(Md *m, const Line *l, int n) {
    Line t = trim(l[0]);
    if (indent(l[0]) > 3 || t.n < 5 || t.s[0] != '[' || t.s[1] != '^') return 0;
    const char *e = memchr(t.s, ']', (size_t)t.n);
    if (!e || e - t.s < 3 || e + 1 >= t.s + t.n || e[1] != ':') return 0;
    Lines in = {0};
    int i = 1;
    K_PUSH(in.v, in.n, in.cap, trim(cut(t, (int)(e - t.s) + 2)));
    for (; i < n; i++) {
        if (blank(l[i])) K_PUSH(in.v, in.n, in.cap, none);
        else if (indent(l[i]) > 1) K_PUSH(in.v, in.n, in.cap, cut(l[i], K_MIN(indent(l[i]), 4)));
        else if (!blank(l[i - 1]) && !interrupts(l[i]) && l[i].s[0] != '[') K_PUSH(in.v, in.n, in.cap, l[i]);
        else break;
    }
    while (in.n > 1 && blank(in.v[in.n - 1])) in.n--, i--;
    const char *label = md_label(m, t.s + 2, (int)(e - t.s) - 2);
    if (!md_note(m, label)) {
        Note *k = k_arena_alloc(m->a, sizeof(*k));
        k->label = label;
        k->n = in.n;
        k->lines = memcpy(k_arena_alloc(m->a, (size_t)in.n * sizeof(Line)), in.v, (size_t)in.n * sizeof(Line));
        k->next = m->notes;
        m->notes = k;
    }
    k_free(in.v);
    return i;
}

static int dashes(Line l, int dots) {
    l = trim(l);
    return l.n == 3 && (!memcmp(l.s, "---", 3) || (dots && !memcmp(l.s, "...", 3)));
}

/* What some programs put at the very beginning: --- title: ... ---
 * Returns the lines it takes. */
static int front_matter(FlowInput *in, const Line *l, int n) {
    const struct { const char *key; const char **to; } all[] = {{"title:", &in->title}, {"author:", &in->author}, {"date:", &in->date}, {"lang:", &in->language}};
    int end = 1;
    if (n < 2 || !dashes(l[0], 0)) return 0;
    while (end < n && !dashes(l[end], 1)) end++;
    if (end == n || !memchr(l[1].s, ':', (size_t)l[1].n)) return 0;
    for (int i = 1; i < end; i++)
        for (int k = 0; k < K_COUNT(all); k++) {
            size_t w = strlen(all[k].key);
            if ((size_t)l[i].n <= w || k_strnicmp(l[i].s, all[k].key, w)) continue;
            Line v = trim(cut(l[i], (int)w));
            if (v.n > 1 && (v.s[0] == '"' || v.s[0] == '\'') && v.s[v.n - 1] == v.s[0]) v.s++, v.n -= 2;
            if (v.n) *all[k].to = k_arena_strndup(in->arena, v.s, (size_t)v.n);
        }
    return end + 1;
}

void md_convert(FlowInput *in, KBuf *out) {
    Md *m = k_arena_alloc(in->arena, sizeof(*m));
    Lines all = {0}, body = {0};
    m->a = in->arena;
    m->budget = 200000;
    const char *s = in->text, *end = s + in->size;
    while (s < end) {
        const char *e = s;
        while (e < end && *e != '\n' && *e != '\r') e++;
        Line l = {s, (int)(e - s)};
        K_PUSH(all.v, all.n, all.cap, untab(m, l, 0));
        s = e + 1 + (e + 1 < end && e[0] == '\r' && e[1] == '\n');
    }
    /* definitions leave the text, but not from inside code */
    int code = 0, ch = 0, c2 = 0, text = 0;
    for (int i = front_matter(in, all.v, all.n); i < all.n;) {
        const Line *l = all.v + i;
        int f = indent(*l) < 4 ? fence(*l, &c2) : 0, k = 0;
        if (f && !code) code = f, ch = c2;
        else if (f && f >= code && c2 == ch) code = 0;
        else if (!code && ((!text && (k = definition(m, l, all.n - i)) != 0) || (k = footnote(m, l, all.n - i)) != 0)) {
            K_PUSH(body.v, body.n, body.cap, none);
            i += k;
            text = 0;
            continue;
        }
        text = !code && !f && !blank(*l) && !heading(*l) && !rule(*l);
        K_PUSH(body.v, body.n, body.cap, *l);
        i++;
    }
    blocks(m, out, body.v, body.n, 0, 0);
    if (m->norder) {
        k_buf_str(out, "<hr><ol class=\"notes\">\n");
        for (int i = 0; i < m->norder; i++) { /* a note may mention others: the list grows */
            k_buf_fmt(out, "<li id=\"note-%d\">", i + 1);
            blocks(m, out, m->order[i]->lines, m->order[i]->n, 0, 1);
            k_buf_fmt(out, "<a href=\"#mention-%d\">\xE2\x86\xA9</a></li>\n", i + 1);
        }
        k_buf_str(out, "</ol>\n");
    }
    md_doubts(m, out);
    k_free(all.v);
    k_free(body.v);
}
