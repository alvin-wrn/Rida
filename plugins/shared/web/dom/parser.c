/*
 * Tolerant parser for both HTML and XHTML. Books are supposed to be well-formed
 * XML, and often are not; the same code reads both, and only two things depend
 * on which one the file claims to be: whether <x/> closes the element, and
 * whether missing end tags are implied.
 */
#include "web/dom/dom.h"

typedef struct Parser {
    KArena *a;
    const char *p, *end;
    int xml;
    WebNode *html, *head, *body, *cur;
    int depth, over; /* `over`: open elements beyond the depth limit */
} Parser;

static int is_space(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static int is_alpha(int c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static int is_alnum(int c) { return is_alpha(c) || (c >= '0' && c <= '9'); }

/* ---- tree -------------------------------------------------------------- */

static void append(WebNode *parent, WebNode *n) {
    n->parent = parent;
    n->prev = parent->last;
    if (parent->last) parent->last->next = n;
    else parent->first = n;
    parent->last = n;
}

static WebNode *element(Parser *ps, const char *name) {
    WebNode *n = k_arena_alloc(ps->a, sizeof(*n));
    n->name = name;
    n->hash = web_name_hash(name, strlen(name));
    n->tag = (u8)web_tag_id(name);
    return n;
}

static void push(Parser *ps, WebNode *n) {
    if (ps->cur->ns && ps->cur->hash != web_name_hash("foreignobject", 13)) n->ns = ps->cur->ns;
    if (n->tag == TAG_svg) n->ns = WEB_NS_SVG;
    if (n->tag == TAG_math) n->ns = WEB_NS_MATH;
    /* <title>, <a>, <style>... inside SVG keep their id; <image> is <img> in HTML */
    if (n->tag == TAG_image && n->ns == WEB_NS_HTML) n->tag = TAG_img;
    append(ps->cur, n);
    if (ps->depth >= WEB_MAX_DEPTH) {
        ps->over++;
        return;
    }
    ps->cur = n;
    ps->depth++;
}

static void pop(Parser *ps) {
    if (ps->cur != ps->html && ps->cur->parent) {
        ps->cur = ps->cur->parent;
        ps->depth--;
    }
}

static void pop_through(Parser *ps, const WebNode *n) {
    while (ps->cur != n && ps->cur != ps->html) pop(ps);
    pop(ps);
}

static void merge_attrs(Parser *ps, WebNode *dst, WebAttr *attrs, int n) {
    if (dst->nattrs + n > 0xFFFF) return;
    WebAttr *all = k_arena_alloc(ps->a, (size_t)(dst->nattrs + n) * sizeof(*all));
    int k = dst->nattrs;
    if (k) memcpy(all, dst->attrs, (size_t)k * sizeof(*all));
    for (int i = 0; i < n; i++) {
        if (web_attr(dst, attrs[i].name)) continue;
        all[k++] = attrs[i];
        const char *v = attrs[i].value;
        if (!strcmp(attrs[i].name, "id") || (!strcmp(attrs[i].name, "xml:id") && !dst->id)) {
            dst->id = v;
            dst->id_hash = web_name_hash(v, strlen(v));
        } else if (!strcmp(attrs[i].name, "class")) {
            int count = 0;
            for (const char *s = v; *s;) {
                while (is_space(*s)) s++;
                if (!*s) break;
                count++;
                while (*s && !is_space(*s)) s++;
            }
            if (count > 0xFFFF) count = 0xFFFF;
            dst->classes = k_arena_alloc(ps->a, (size_t)count * sizeof(char *) + 1);
            dst->class_hash = k_arena_alloc(ps->a, (size_t)count * sizeof(u32) + 1);
            for (const char *s = v; dst->nclasses < count;) {
                while (is_space(*s)) s++;
                const char *e = s;
                while (*e && !is_space(*e)) e++;
                dst->classes[dst->nclasses] = k_arena_strndup(ps->a, s, (size_t)(e - s));
                dst->class_hash[dst->nclasses++] = web_name_hash(s, (size_t)(e - s));
                s = e;
            }
        }
    }
    dst->attrs = all;
    dst->nattrs = (u16)k;
}

/* ---- text -------------------------------------------------------------- */

static void decode(KBuf *b, const char *s, const char *end, int attr) {
    while (s < end) {
        const char *amp = memchr(s, '&', (size_t)(end - s));
        if (!amp) amp = end;
        k_buf_append(b, s, (size_t)(amp - s));
        if (amp == end) return;
        s = amp + 1;
        if (s < end && *s == '#') {
            const char *q = s + 1;
            int hex = q < end && (*q | 32) == 'x';
            if (hex) q++;
            const char *digits = q;
            u32 cp = 0;
            for (; q < end; q++) {
                int c = *q | 32, d;
                if (*q >= '0' && *q <= '9') d = *q - '0';
                else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                else break;
                if (cp < 0x110000) cp = cp * (hex ? 16 : 10) + (u32)d;
            }
            if (q > digits) {
                static const u16 cp1252[32] = {0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160,
                                               0x2039, 0x152, 0x8D, 0x17D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                               0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178};
                if (cp >= 0x80 && cp < 0xA0) cp = cp1252[cp - 0x80];
                k_buf_utf8(b, cp ? cp : 0xFFFD);
                s = q < end && *q == ';' ? q + 1 : q;
                continue;
            }
        } else {
            const char *q = s;
            while (q < end && q - s < 12 && is_alnum(*q)) q++;
            u32 cp = q > s ? web_entity(s, (size_t)(q - s)) : 0;
            /* without ';' only accept it where a URL such as ?a=1&lt=2 cannot break */
            if (cp && (*q == ';' || (!attr && q < end))) {
                k_buf_utf8(b, cp);
                s = q < end && *q == ';' ? q + 1 : q;
                continue;
            }
        }
        k_buf_byte(b, '&');
    }
}

static const char *decoded(Parser *ps, const char *s, const char *end, int attr, u32 *len) {
    if (!memchr(s, '&', (size_t)(end - s))) {
        if (len) *len = (u32)(end - s);
        return k_arena_strndup(ps->a, s, (size_t)(end - s));
    }
    KBuf b = {0};
    decode(&b, s, end, attr);
    const char *r = k_arena_strndup(ps->a, (char *)b.data, b.len);
    if (len) *len = (u32)b.len;
    k_buf_free(&b);
    return r;
}

static void need_body(Parser *ps) {
    if (ps->body) return;
    ps->cur = ps->html;
    ps->depth = 1;
    WebNode *b = element(ps, "body");
    push(ps, b);
    ps->body = b;
}

static int inside_head(const Parser *ps) {
    for (const WebNode *n = ps->cur; n; n = n->parent)
        if (n == ps->head) return 1;
    return 0;
}

static void add_text(Parser *ps, const char *s, const char *end, int raw) {
    if (s >= end) return;
    if (!ps->body && !(inside_head(ps) && ps->cur != ps->head)) {
        const char *q = s;
        while (q < end && is_space(*q)) q++;
        if (q == end) return;
        need_body(ps);
    }
    WebNode *t = k_arena_alloc(ps->a, sizeof(*t));
    if (raw) {
        t->text = k_arena_strndup(ps->a, s, (size_t)(end - s));
        t->text_len = (u32)(end - s);
    } else {
        t->text = decoded(ps, s, end, 0, &t->text_len);
    }
    append(ps->cur, t);
}

/* ---- implied end tags (HTML only) --------------------------------------- */

static int closes_p(int tag) {
    switch (tag) {
    case TAG_address: case TAG_article: case TAG_aside: case TAG_blockquote: case TAG_center: case TAG_details:
    case TAG_dir: case TAG_div: case TAG_dl: case TAG_fieldset: case TAG_figcaption: case TAG_figure: case TAG_footer:
    case TAG_form: case TAG_h1: case TAG_h2: case TAG_h3: case TAG_h4: case TAG_h5: case TAG_h6: case TAG_header:
    case TAG_hr: case TAG_main: case TAG_menu: case TAG_nav: case TAG_ol: case TAG_p: case TAG_pre: case TAG_section:
    case TAG_table: case TAG_ul: return 1;
    }
    return 0;
}

/* Closes the nearest open element among `tags`, not looking beyond `stops`. */
static void imply(Parser *ps, const u8 *tags, const u8 *stops) {
    for (WebNode *n = ps->cur; n && n != ps->html; n = n->parent) {
        for (int i = 0; tags[i]; i++) {
            if (n->tag == tags[i]) {
                pop_through(ps, n);
                return;
            }
        }
        for (int i = 0; stops[i]; i++)
            if (n->tag == stops[i]) return;
    }
}

static void implied_ends(Parser *ps, int tag) {
    static const u8 p[] = {TAG_p, 0}, p_stop[] = {TAG_button, TAG_table, TAG_td, TAG_th, TAG_caption, TAG_object, 0};
    static const u8 li[] = {TAG_li, 0}, li_stop[] = {TAG_ul, TAG_ol, TAG_menu, TAG_dir, TAG_table, 0};
    static const u8 dd[] = {TAG_dd, TAG_dt, 0}, dd_stop[] = {TAG_dl, TAG_table, 0};
    static const u8 cell[] = {TAG_td, TAG_th, 0}, cell_stop[] = {TAG_tr, TAG_table, 0};
    static const u8 row[] = {TAG_tr, TAG_caption, TAG_colgroup, 0}, row_stop[] = {TAG_table, 0};
    static const u8 group[] = {TAG_thead, TAG_tbody, TAG_tfoot, TAG_caption, TAG_colgroup, 0};
    static const u8 opt[] = {TAG_option, 0}, opt_stop[] = {TAG_select, 0};
    static const u8 rt[] = {TAG_rt, TAG_rp, TAG_rb, TAG_rtc, 0}, rt_stop[] = {TAG_ruby, 0};
    if (closes_p(tag)) imply(ps, p, p_stop);
    switch (tag) {
    case TAG_li: imply(ps, li, li_stop); break;
    case TAG_dd: case TAG_dt: imply(ps, dd, dd_stop); break;
    case TAG_td: case TAG_th: imply(ps, cell, cell_stop); break;
    case TAG_tr: imply(ps, row, row_stop); break;
    case TAG_thead: case TAG_tbody: case TAG_tfoot: imply(ps, group, row_stop); break;
    case TAG_option: imply(ps, opt, opt_stop); break;
    case TAG_rt: case TAG_rp: case TAG_rb: imply(ps, rt, rt_stop); break;
    }
}

static int is_void(int tag) {
    switch (tag) {
    case TAG_br: case TAG_col: case TAG_embed: case TAG_hr: case TAG_img: case TAG_input: case TAG_link: case TAG_meta:
    case TAG_param: case TAG_source: case TAG_track: case TAG_wbr: return 1;
    }
    return 0;
}

static int belongs_in_head(int tag) {
    return tag == TAG_title || tag == TAG_meta || tag == TAG_link || tag == TAG_style || tag == TAG_script || tag == TAG_noscript ||
           tag == TAG_template;
}

/* ---- tags --------------------------------------------------------------- */

static char *lower_name(Parser *ps, const char *s, const char *e, int drop_prefix) {
    if (drop_prefix) {
        const char *c = memchr(s, ':', (size_t)(e - s));
        if (c && c + 1 < e) s = c + 1;
    }
    char *n = k_arena_strndup(ps->a, s, (size_t)(e - s));
    for (char *q = n; *q; q++)
        if (*q >= 'A' && *q <= 'Z') *q += 32;
    return n;
}

static int parse_attrs(Parser *ps, WebAttr *out, int max, int *self) {
    const char *p = ps->p, *end = ps->end;
    int n = 0;
    *self = 0;
    for (;;) {
        while (p < end && is_space(*p)) p++;
        if (p >= end) break;
        if (*p == '>') {
            p++;
            break;
        }
        if (*p == '/') {
            *self = p + 1 < end && p[1] == '>';
            p++;
            continue;
        }
        const char *s = p++; /* always advances, even over a stray '=' */
        while (p < end && !is_space(*p) && *p != '=' && *p != '>' && *p != '/') p++;
        const char *name_end = p, *v = p, *ve = p;
        while (p < end && is_space(*p)) p++;
        if (p < end && *p == '=') {
            p++;
            while (p < end && is_space(*p)) p++;
            if (p < end && (*p == '"' || *p == '\'')) {
                char q = *p++;
                v = p;
                p = memchr(p, q, (size_t)(end - p));
                if (!p) p = end;
                ve = p;
                if (p < end) p++;
            } else {
                v = p;
                while (p < end && !is_space(*p) && *p != '>') p++;
                ve = p;
            }
        }
        if (n < max) {
            out[n].name = lower_name(ps, s, name_end, 0);
            out[n++].value = decoded(ps, v, ve, 1, NULL);
        }
    }
    ps->p = p;
    return n;
}

/* Finds "</name" ignoring case. */
static const char *find_end_tag(const char *p, const char *end, const char *name) {
    size_t n = strlen(name);
    while (p < end && (p = memchr(p, '<', (size_t)(end - p))) != NULL) {
        if ((size_t)(end - p) > n + 2 && p[1] == '/' && !k_strnicmp(p + 2, name, n) && !is_alnum(p[2 + n])) return p;
        p++;
    }
    return end;
}

static void open_tag(Parser *ps) {
    const char *s = ++ps->p;
    while (ps->p < ps->end && !is_space(*ps->p) && *ps->p != '>' && *ps->p != '/') ps->p++;
    WebNode *n = element(ps, lower_name(ps, s, ps->p, 1));
    WebAttr attrs[64];
    int self, count = parse_attrs(ps, attrs, K_COUNT(attrs), &self), tag = n->tag;
    if (tag == TAG_html) {
        merge_attrs(ps, ps->html, attrs, count);
        return;
    }
    merge_attrs(ps, n, attrs, count);
    if (tag == TAG_body) {
        if (ps->body) return;
        ps->cur = ps->html;
        ps->depth = 1;
        push(ps, n);
        ps->body = n;
        return;
    }
    if (tag == TAG_head) {
        if (ps->head || ps->body) return;
        push(ps, n);
        ps->head = n;
        return;
    }
    if (!ps->body) {
        if (!belongs_in_head(tag)) {
            if (!(inside_head(ps) && ps->cur != ps->head)) need_body(ps);
        } else if (!ps->head) {
            WebNode *h = element(ps, "head");
            push(ps, h);
            ps->head = h;
        }
    }
    if (!ps->xml && !ps->over && ps->cur->ns == WEB_NS_HTML) implied_ends(ps, tag);
    int depth = ps->depth, over = ps->over;
    push(ps, n);
    int closed = (n->ns == WEB_NS_HTML && is_void(tag)) || (self && (ps->xml || n->ns != WEB_NS_HTML));
    if (!closed && (tag == TAG_script || tag == TAG_style || (!ps->xml && (tag == TAG_title || tag == TAG_textarea)))) {
        const char *e = find_end_tag(ps->p, ps->end, n->name), *b = ps->p;
        if (tag != TAG_script && ps->depth > depth) {
            if (tag == TAG_style) {
                while (b < e && is_space(*b)) b++;
                if (e - b > 9 && !memcmp(b, "<![CDATA[", 9)) b += 9;
            }
            add_text(ps, b, e, tag == TAG_style);
        }
        ps->p = e;
        const char *gt = memchr(e, '>', (size_t)(ps->end - e));
        ps->p = gt ? gt + 1 : ps->end;
        closed = 1;
    }
    if (closed) {
        if (ps->over > over) ps->over--;
        else if (ps->depth > depth) pop(ps);
    }
}

static void close_tag(Parser *ps) {
    const char *s = ps->p + 2, *e = s;
    while (e < ps->end && !is_space(*e) && *e != '>') e++;
    const char *gt = memchr(e, '>', (size_t)(ps->end - e));
    ps->p = gt ? gt + 1 : ps->end;
    const char *name = lower_name(ps, s, e, 1);
    if (!strcmp(name, "body") || !strcmp(name, "html") || is_void(web_tag_id(name))) return;
    if (ps->over) {
        ps->over--;
        return;
    }
    for (WebNode *n = ps->cur; n && n != ps->html && n != ps->body; n = n->parent) {
        if (strcmp(n->name, name)) {
            /* a stray inline end tag must not close the cell it is in */
            if ((n->tag == TAG_td || n->tag == TAG_th) && !strchr("t", name[0])) return;
            continue;
        }
        pop_through(ps, n);
        return;
    }
}

WebNode *web_parse_html(KArena *a, const char *text, size_t n) {
    Parser ps = {a, text, text + n, 0, NULL, NULL, NULL, NULL, 1, 0};
    if (n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) ps.p += 3;
    while (ps.p < ps.end && is_space(*ps.p)) ps.p++;
    if (ps.end - ps.p > 5 && !memcmp(ps.p, "<?xml", 5)) ps.xml = 1;
    for (const char *q = ps.p, *lim = ps.p + K_MIN(ps.end - ps.p, 2048); !ps.xml && q + 5 < lim; q++)
        if (!memcmp(q, "xmlns", 5)) ps.xml = 1;
    ps.html = ps.cur = element(&ps, "html");
    while (ps.p < ps.end) {
        const char *lt = memchr(ps.p, '<', (size_t)(ps.end - ps.p));
        if (!lt) lt = ps.end;
        if (lt > ps.p) {
            add_text(&ps, ps.p, lt, 0);
            ps.p = lt;
            continue;
        }
        size_t left = (size_t)(ps.end - lt);
        const char *e;
        if (left >= 4 && !memcmp(lt, "<!--", 4)) {
            for (e = lt + 4; e + 3 <= ps.end && memcmp(e, "-->", 3); e++) {}
            ps.p = e + 3 <= ps.end ? e + 3 : ps.end;
        } else if (left >= 9 && !memcmp(lt, "<![CDATA[", 9)) {
            for (e = lt + 9; e + 3 <= ps.end && memcmp(e, "]]>", 3); e++) {}
            if (e + 3 > ps.end) e = ps.end;
            add_text(&ps, lt + 9, e, 1);
            ps.p = e < ps.end ? e + 3 : ps.end;
        } else if (left >= 2 && (lt[1] == '!' || lt[1] == '?')) {
            int bracket = 0; /* a DOCTYPE may carry an internal subset */
            for (e = lt + 2; e < ps.end && (bracket > 0 || *e != '>'); e++) bracket += *e == '[' ? 1 : *e == ']' ? -1 : 0;
            ps.p = e < ps.end ? e + 1 : ps.end;
        } else if (left >= 3 && lt[1] == '/') {
            close_tag(&ps);
        } else if (left >= 2 && is_alpha(lt[1])) {
            open_tag(&ps);
        } else {
            add_text(&ps, lt, lt + 1, 1);
            ps.p = lt + 1;
        }
    }
    need_body(&ps);
    return ps.html;
}
