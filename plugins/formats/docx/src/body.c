/* Paragraphs and runs. */
#include "docx.h"

/* ---- output ----------------------------------------------------------------- */

void write_text(KBuf *b, const char *s) {
    for (; s && *s; s++) {
        if (*s == '&') k_buf_str(b, "&amp;");
        else if (*s == '<') k_buf_str(b, "&lt;");
        else if (*s == '>') k_buf_str(b, "&gt;");
        else if (*s == '"') k_buf_str(b, "&quot;");
        else if (*s == '\t' || *s == '\n' || *s == '\r') k_buf_byte(b, ' ');
        else if ((u8)*s >= ' ') k_buf_byte(b, (u8)*s);
    }
}

/* The path of a part, as an address. */
void write_url(KBuf *b, const char *s) {
    for (; *s; s++) {
        if ((u8)*s <= ' ' || strchr("\"%#?&<>\\", *s)) k_buf_fmt(b, "%%%02X", (u8)*s);
        else k_buf_byte(b, (u8)*s);
    }
}

void ctx_init(Ctx *c, RidaDoc *d, const Part *part, KBuf *out, Flow *flow, float width) {
    memset(c, 0, sizeof(*c));
    c->d = d;
    c->part = part;
    c->out = out;
    c->flow = flow;
    c->width = width;
    c->ground = 0xFFFFFF;
}

void ctx_free(Ctx *c) {
    for (int i = 0; i < c->nfields; i++) k_buf_free(&c->fields[i].code);
    c->nfields = 0;
}

/* ---- looks of a run -------------------------------------------------------------- */

static void add_family(KBuf *b, const char *name) {
    char q[80];
    if (!name || !*name) return;
    k_strlcpy(q, name, sizeof(q));
    for (char *s = q; *s; s++)
        if (strchr("\"\\;{}<>", *s) || (u8)*s < ' ') *s = ' ';
    if (b->len && strstr(k_buf_cstr(b), q)) return;
    k_buf_fmt(b, "%s'", b->len ? "," : "");
    for (const char *s = q; *s; s++)
        if (*s != '\'') k_buf_byte(b, (u8)*s);
    k_buf_byte(b, '\'');
}

static const char *run_font(const RidaDoc *d, const Layers *l, const char *slot) {
    char themed[24];
    int a, t;
    snprintf(themed, sizeof(themed), "%sTheme", slot);
    if (!strcmp(slot, "cs")) k_strlcpy(themed, "cstheme", sizeof(themed));
    const char *v = prop_attr(l, "rFonts", slot, &a), *th = prop_attr(l, "rFonts", themed, &t);
    if (th && t >= a) {
        const char *f = theme_font(d, th);
        if (f) return f;
    }
    return v;
}

static int is_dark(u32 c) { return (c >> 16 & 255) * 299 + (c >> 8 & 255) * 587 + (c & 255) * 114 < 110000; }

static const struct { const char *name; u32 rgb; } highlights[] = {
    {"yellow", 0xFFFF00}, {"green", 0x00FF00}, {"cyan", 0x00FFFF}, {"magenta", 0xFF00FF}, {"blue", 0x0000FF}, {"red", 0xFF0000},
    {"darkBlue", 0x000080}, {"darkCyan", 0x008080}, {"darkGreen", 0x008000}, {"darkMagenta", 0x800080}, {"darkRed", 0x800000},
    {"darkYellow", 0x808000}, {"darkGray", 0x808080}, {"lightGray", 0xC0C0C0}, {"black", 0x000000}, {"white", 0xFFFFFF}};

/* `own`: what a paragraph can hand down to its runs. `extra`: what it cannot.
 * Every inherited property is always written, so that nothing leaks in. */
static void run_looks(const Ctx *c, const Layers *l, KBuf *own, KBuf *extra) {
    const RidaDoc *d = c->d;
    KBuf fam = {0};
    char line[80];
    u32 rgb, ground = c->ground;
    add_family(&fam, run_font(d, l, "ascii"));
    add_family(&fam, run_font(d, l, "hAnsi"));
    add_family(&fam, run_font(d, l, "eastAsia"));
    add_family(&fam, run_font(d, l, "cs"));
    if (!fam.len) add_family(&fam, "Times New Roman");
    float size = K_CLAMP(num(prop_attr(l, "sz", "val", NULL), 20), 2, 3276) / 2, full = size, raise = num(prop_attr(l, "position", "val", NULL), 0) / 2;
    const char *va = prop_attr(l, "vertAlign", "val", NULL);
    int super = va && !strcmp(va, "superscript"), sub = va && !strcmp(va, "subscript");
    if (super) raise += size * 0.35f;
    if (sub) raise -= size * 0.14f;
    if (super || sub) size *= 0.65f;

    const Node *hl = prop(l, "highlight"), *shd = prop(l, "shd");
    const char *name = attr(hl, "val");
    int painted = 0;
    if (shading(d, shd, &rgb)) ground = rgb, painted = 1;
    for (int i = 0; name && i < K_COUNT(highlights); i++)
        if (!strcmp(name, highlights[i].name)) ground = highlights[i].rgb, painted = 1;
    if (painted) k_buf_fmt(extra, "background:#%06X;", ground);

    if (!word_color(d, prop(l, "color"), "val", &rgb)) rgb = is_dark(ground) ? 0xFFFFFF : 0;
    float kern = num(prop_attr(l, "kern", "val", NULL), 0), space = num(prop_attr(l, "spacing", "val", NULL), 0) / 20;
    k_buf_str(own, "font-family:");
    k_buf_str(own, k_buf_cstr(&fam));
    k_buf_fmt(own, ";font-size:%.2fpt;font-weight:%d;font-style:%s;color:#%06X;letter-spacing:%.2fpt;text-transform:%s;font-variant-caps:%s;font-kerning:%s;",
              size, prop_toggle(l, "b") ? 700 : 400, prop_toggle(l, "i") ? "italic" : "normal", rgb, space,
              prop_toggle(l, "caps") ? "uppercase" : "none", prop_toggle(l, "smallCaps") ? "small-caps" : "normal",
              kern > 0 && kern <= full * 2 ? "auto" : "none");
    k_buf_free(&fam);

    const Node *u = prop(l, "u");
    const char *uv = attr(u, "val");
    int under = u && uv && strcmp(uv, "none"), strike = prop_toggle(l, "strike") || prop_toggle(l, "dstrike");
    if (under || strike) {
        k_buf_fmt(extra, "text-decoration:%s%s", under ? "underline" : "", strike ? " line-through" : "");
        if (under) {
            const char *style = strstr(uv, "ouble") ? " double" : strstr(uv, "ott") ? " dotted" : strstr(uv, "ash") ? " dashed" : strstr(uv, "av") ? " wavy" : "";
            k_buf_str(extra, style);
            if (word_color(d, u, "color", &rgb) || hex_color(attr(u, "color"), &rgb)) k_buf_fmt(extra, " #%06X", rgb);
        }
        k_buf_byte(extra, ';');
    }
    if (raise != 0) k_buf_fmt(extra, "vertical-align:%.2fpt;line-height:0;-rida-line-min:0;", raise);
    const char *box = border_css(d, prop(l, "bdr"), line, sizeof(line));
    if (box) k_buf_fmt(extra, "border:%s;", box);
}

/* ---- inside a paragraph ------------------------------------------------------------- */

static void close_span(Ctx *c) {
    if (!c->span) return;
    k_buf_str(c->out, c->run_href ? "</a>" : "");
    k_buf_str(c->out, c->span == 2 ? "</span>" : "");
    c->span = 0;
}

static void close_tag(Ctx *c) { k_buf_fmt(c->out, "</%.*s>", (int)strcspn(c->open_tag, " "), c->open_tag); }

/* A page break in the middle: the rest goes on in a second block. */
static void split(Ctx *c) {
    c->pending_break = 0;
    if (!c->in_para) return;
    if (!c->content) k_buf_str(c->out, "<br>");
    close_tag(c);
    k_buf_fmt(c->out, "<%s style=\"break-before:page;margin-top:0;text-indent:0\">", c->open_tag);
}

void run_open(Ctx *c) {
    if (c->span) return;
    if (c->pending_break) split(c);
    c->content = 1;
    c->span = 1;
    if (c->run_css && *c->run_css) {
        k_buf_fmt(c->out, "<span class=c%d>", css_class(c->d, c->run_css));
        c->span = 2;
    }
    if (c->run_href) {
        k_buf_str(c->out, "<a href=\"");
        write_text(c->out, c->run_href);
        k_buf_str(c->out, "\">");
    }
}

/* Characters of the old symbol fonts that every font has under their real code. */
static u32 symbol(const char *font, u32 cp) {
    static const u16 wing[][2] = {{0xA7, 0x25AA}, {0xD8, 0x27A2}, {0xFC, 0x2713}, {0xFB, 0x2717}, {0x76, 0x2756}, {0x6C, 0x25CF}, {0x6E, 0x25A0},
                                  {0x6F, 0x25A1}, {0xA8, 0x25FB}, {0x71, 0x2751}, {0xE0, 0x2192}, {0xDF, 0x2190}, {0xE8, 0x2794}, {0xFE, 0x2611},
                                  {0x9F, 0x2022}, {0x4A, 0x263A}, {0x4C, 0x2639}, {0xF0, 0x21E8}, {0x73, 0x2B27}, {0x75, 0x25C6}, {0xAB, 0x2605}};
    static const u16 sym[][2] = {{0xB7, 0x2022}, {0xD7, 0x22C5}, {0xB0, 0xB0}, {0xB1, 0xB1}, {0xB4, 0xD7}, {0xB8, 0xF7}, {0xA3, 0x2264}, {0xB3, 0x2265},
                                 {0xB9, 0x2260}, {0xBB, 0x2248}, {0xA5, 0x221E}, {0xAE, 0x2192}, {0xAC, 0x2190}, {0xDE, 0x21D2}, {0xD6, 0x221A},
                                 {0xE5, 0x2211}, {0xF2, 0x222B}, {0xB6, 0x2202}, {0xD1, 0x2207}, {0xCE, 0x2208}, {0xA8, 0x2666}, {0x2D, 0x2212},
                                 {0x61, 0x3B1}, {0x62, 0x3B2}, {0x63, 0x3C7}, {0x64, 0x3B4}, {0x65, 0x3B5}, {0x66, 0x3C6}, {0x67, 0x3B3}, {0x68, 0x3B7},
                                 {0x69, 0x3B9}, {0x6B, 0x3BA}, {0x6C, 0x3BB}, {0x6D, 0x3BC}, {0x6E, 0x3BD}, {0x70, 0x3C0}, {0x71, 0x3B8}, {0x72, 0x3C1},
                                 {0x73, 0x3C3}, {0x74, 0x3C4}, {0x75, 0x3C5}, {0x77, 0x3C9}, {0x78, 0x3BE}, {0x79, 0x3C8}, {0x7A, 0x3B6}, {0x44, 0x394},
                                 {0x46, 0x3A6}, {0x47, 0x393}, {0x4C, 0x39B}, {0x50, 0x3A0}, {0x51, 0x398}, {0x53, 0x3A3}, {0x57, 0x3A9}, {0x59, 0x3A8}};
    u32 low = cp >= 0xF000 && cp < 0xF100 ? cp - 0xF000 : cp;
    if (!font) return cp;
    if (!k_stricmp(font, "Wingdings"))
        for (int i = 0; i < K_COUNT(wing); i++)
            if (wing[i][0] == low) return wing[i][1];
    if (!k_stricmp(font, "Symbol"))
        for (int i = 0; i < K_COUNT(sym); i++)
            if (sym[i][0] == low) return sym[i][1];
    if (!k_stricmp(font, "Wingdings") || !k_stricmp(font, "Symbol") || !k_strnicmp(font, "Wingdings ", 10) || !k_stricmp(font, "Webdings"))
        return low < 0x100 && low > ' ' ? 0xF000 + low : cp;
    return cp;
}

static int is_symbol_font(const char *f) { return f && (!k_stricmp(f, "Symbol") || !k_strnicmp(f, "Wingdings", 9) || !k_stricmp(f, "Webdings")); }

static void put_symbol(KBuf *b, const char *font, const char *s) {
    const char *e = s + strlen(s);
    while (s < e) {
        char one[8] = {0};
        KBuf t = {0};
        k_buf_utf8(&t, symbol(font, k_utf8_next(&s, e)));
        k_strlcpy(one, k_buf_cstr(&t), sizeof(one));
        k_buf_free(&t);
        write_text(b, one);
    }
}

static void put_text(Ctx *c, const char *s, const char *font) {
    if (!s || !*s) return;
    run_open(c);
    if (is_symbol_font(font)) put_symbol(c->out, font, s);
    else write_text(c->out, s);
}

static void put_tab(Ctx *c) {
    run_open(c);
    k_buf_str(c->out, "<span class=t></span>");
}

/* ---- fields ------------------------------------------------------------------------------ */

static int in_code(const Ctx *c) { return c->nfields && !c->fields[c->nfields - 1].result; }
static int in_skipped(const Ctx *c) {
    for (int i = 0; i < c->nfields; i++)
        if (c->fields[i].skip) return 1;
    return 0;
}

static const char *word_of(const char *s, char *buf, size_t n) {
    while (*s == ' ') s++;
    size_t k = 0;
    int quoted = *s == '"';
    if (quoted) s++;
    for (; *s && (quoted ? *s != '"' : *s != ' '); s++) {
        if (*s == '\\' && s[1] == '\\') s++;
        if (k + 1 < n) buf[k++] = *s;
    }
    buf[k] = 0;
    return *s ? s + 1 : s;
}

/* What a field code asks for. Only page numbers are worked out here: for the
 * rest, the result saved in the file is right. */
static void field_code(Ctx *c, Field *f) {
    char name[24], v[1500];
    const char *s = word_of(k_buf_cstr(&f->code), name, sizeof(name));
    if (!k_stricmp(name, "HYPERLINK")) {
        KBuf u = {0};
        while (*s) {
            s = word_of(s, v, sizeof(v));
            if (!strcmp(v, "\\l")) {
                s = word_of(s, v, sizeof(v));
                k_buf_byte(&u, '#');
                k_buf_str(&u, v);
            } else if (v[0] == '\\') {
                if (strchr("ot", v[1])) s = word_of(s, v, sizeof(v));
            } else if (!u.len) {
                k_buf_str(&u, v);
            }
        }
        if (u.len) f->href = k_arena_strdup(&c->d->work, k_buf_cstr(&u));
        k_buf_free(&u);
    } else if (c->furniture && (!k_stricmp(name, "PAGE") || !k_stricmp(name, "NUMPAGES") || !k_stricmp(name, "SECTIONPAGES"))) {
        put_text(c, !k_stricmp(name, "PAGE") ? "\xEF\xA3\xB0" : "\xEF\xA3\xB1", NULL); /* filled in page by page */
        f->skip = 1;
    }
}

static void field_char(Ctx *c, const char *type) {
    if (!type) return;
    if (!strcmp(type, "begin")) {
        if (c->nfields == K_COUNT(c->fields)) return;
        memset(&c->fields[c->nfields++], 0, sizeof(Field));
    } else if (c->nfields) {
        Field *f = &c->fields[c->nfields - 1];
        if (!f->result) field_code(c, f);
        f->result = 1;
        if (!strcmp(type, "end")) {
            close_span(c);
            k_buf_free(&f->code);
            c->nfields--;
        }
    }
}

/* ---- notes -------------------------------------------------------------------------------------- */

static void note(Ctx *c, const Node *ref, int end) {
    RidaDoc *d = c->d;
    const Part *part = end ? &d->endnotes : &d->footnotes;
    const char *id = attr(ref, "id");
    const Node *n = NULL;
    for (const Node *k = part->root && part->root->first ? part->root->first->first : NULL; k && id; k = k->next)
        if (attr(k, "id") && !strcmp(attr(k, "id"), id)) n = k;
    int number = end ? ++d->enotes : ++d->notes;
    if (!attr(ref, "customMarkFollows")) {
        KBuf t = {0};
        number_text(&t, number, number_format(end ? "lowerRoman" : "decimal"));
        put_text(c, k_buf_cstr(&t), NULL);
        k_buf_free(&t);
    }
    if (!n || c->furniture || c->note || c->depth > MAX_DEPTH) return;
    close_span(c);
    Ctx *in = k_alloc(sizeof(*in));
    ctx_init(in, d, part, end ? &d->enote_html : c->out, c->flow, c->flow ? c->flow->w - c->flow->left - c->flow->right : c->width);
    in->note = end ? -number : number;
    in->depth = c->depth + 1;
    if (!end) k_buf_str(c->out, "<div class=fn>");
    write_blocks(in, n, n->first, NULL);
    if (!end) k_buf_str(c->out, "</div>");
    ctx_free(in);
    k_free(in);
}

/* ---- runs --------------------------------------------------------------------------------------------- */

/* Does anything after this node, up to the end of the paragraph, show? */
static int shows(const Node *n) {
    static const char *const visible[] = {"t", "tab", "drawing", "pict", "object", "sym", "footnoteReference", "br", "oMath", "fldSimple", "ptab"};
    for (; n; n = n->next) {
        for (int i = 0; i < K_COUNT(visible); i++)
            if (is(n, visible[i])) return 1;
        if (n->name && n->first && !is(n, "pPr") && !is(n, "rPr") && !is(n, "del") && !is(n, "moveFrom") && shows(n->first)) return 1;
    }
    return 0;
}

static void write_run(Ctx *c, const Node *r, const Layers *base) {
    const Node *rpr = kid(r, "rPr");
    Layers l = *base;
    int style = style_find(c->d, kid_val(rpr, "rStyle"));
    if (style >= 0) layer_style(c->d, &l, style, "rPr", LV_CHAR);
    layer_add(&l, rpr, LV_DIRECT);
    if (prop_toggle(&l, "vanish")) {
        for (const Node *k = r->first; k; k = k->next) { /* fields go on being fields */
            if (is(k, "fldChar")) field_char(c, attr(k, "fldCharType"));
            if (is(k, "instrText") && k->first && in_code(c)) k_buf_str(&c->fields[c->nfields - 1].code, k->first->text);
        }
        return;
    }
    KBuf own = {0}, extra = {0};
    run_looks(c, &l, &own, &extra);
    int same = c->base_css && !strcmp(k_buf_cstr(&own), c->base_css);
    if (same) own.len = 0;
    k_buf_str(&own, k_buf_cstr(&extra));
    c->run_css = k_buf_cstr(&own);
    const char *font = run_font(c->d, &l, "ascii"), *outer = c->run_href;
    for (int i = 0; i < c->nfields; i++)
        if (c->fields[i].href && c->fields[i].result) c->run_href = c->fields[i].href;

    for (const Node *k = r->first; k; k = k->next) {
        const Node *n = k;
        if (is(k, "fldChar")) {
            field_char(c, attr(k, "fldCharType"));
            continue;
        }
        if (is(k, "instrText")) {
            if (k->first && in_code(c)) k_buf_str(&c->fields[c->nfields - 1].code, k->first->text);
            continue;
        }
        if (in_code(c) || in_skipped(c)) continue;
        if (is(k, "AlternateContent")) {
            const Node *branch = alternate(k);
            n = branch ? branch->first : NULL;
            if (!n) continue;
        }
        if (is(n, "t")) {
            for (const Node *t = n->first; t; t = t->next) put_text(c, t->text, font);
        } else if (is(n, "tab") || is(n, "ptab")) {
            put_tab(c);
        } else if (is(n, "br")) {
            const char *type = attr(n, "type");
            if (type && (!strcmp(type, "page") || !strcmp(type, "column"))) {
                close_span(c);
                if (c->furniture || c->depth) continue;
                /* with nothing behind it, what breaks is the next paragraph */
                int more = shows(n->next);
                for (const Node *up = r; !more && up && !is(up, "p"); up = up->parent) more = shows(up->next);
                if (more) c->pending_break = 1;
                else c->break_page = 1;
            } else {
                run_open(c);
                k_buf_str(c->out, "<br>");
            }
        } else if (is(n, "cr")) {
            run_open(c);
            k_buf_str(c->out, "<br>");
        } else if (is(n, "noBreakHyphen")) {
            put_text(c, "\xE2\x80\x91", NULL);
        } else if (is(n, "softHyphen")) {
            put_text(c, "\xC2\xAD", NULL);
        } else if (is(n, "sym")) {
            KBuf t = {0};
            const char *f = attr(n, "font");
            u32 cp = 0;
            for (const char *s = attr(n, "char"); s && *s; s++) {
                int h = *s | 32;
                cp = cp << 4 | (u32)(h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= '0' && h <= '9' ? h - '0' : 0);
            }
            u32 to = symbol(f, cp & 0xFFFF);
            k_buf_utf8(&t, to);
            run_open(c);
            if (f && to >= 0xF000 && to < 0xF100) {
                KBuf fam = {0};
                add_family(&fam, f);
                k_buf_fmt(c->out, "<span style=\"font-family:%s\">", k_buf_cstr(&fam));
                k_buf_free(&fam);
            }
            write_text(c->out, k_buf_cstr(&t));
            if (f && to >= 0xF000 && to < 0xF100) k_buf_str(c->out, "</span>");
            k_buf_free(&t);
        } else if (is(n, "drawing")) {
            write_drawing(c, n);
        } else if (is(n, "pict") || is(n, "object")) {
            write_vml(c, n);
        } else if (is(n, "footnoteReference") || is(n, "endnoteReference")) {
            note(c, n, n->name[0] == 'e');
        } else if ((is(n, "footnoteRef") || is(n, "endnoteRef")) && c->note) {
            KBuf t = {0};
            number_text(&t, abs(c->note), number_format(c->note < 0 ? "lowerRoman" : "decimal"));
            put_text(c, k_buf_cstr(&t), NULL);
            k_buf_free(&t);
        } else if (is(n, "pgNum")) {
            put_text(c, "\xEF\xA3\xB0", NULL);
        }
    }
    close_span(c);
    c->run_css = NULL;
    c->run_href = outer;
    k_buf_free(&own);
    k_buf_free(&extra);
}

static void write_inline(Ctx *c, const Node *n, const Layers *base) {
    for (; n; n = n->next) {
        if (is(n, "r")) {
            write_run(c, n, base);
        } else if (is(n, "hyperlink")) {
            const Rel *rel = part_rel(c->part, attr(n, "r:id"));
            const char *mark = attr(n, "anchor"), *old = c->run_href;
            if (rel || mark) {
                KBuf u = {0};
                if (rel && rel->external) k_buf_str(&u, rel->target);
                if (mark) k_buf_byte(&u, '#'), k_buf_str(&u, mark);
                c->run_href = k_arena_strdup(&c->d->work, k_buf_cstr(&u));
                k_buf_free(&u);
            }
            write_inline(c, n->first, base);
            c->run_href = old;
        } else if (is(n, "ins") || is(n, "moveTo") || is(n, "smartTag") || is(n, "customXml") || is(n, "dir") || is(n, "bdo")) {
            write_inline(c, n->first, base);
        } else if (is(n, "sdt")) {
            const Node *in = kid(n, "sdtContent");
            if (in) write_inline(c, in->first, base);
        } else if (is(n, "AlternateContent")) {
            const Node *in = alternate(n);
            if (in) write_inline(c, in->first, base);
        } else if (is(n, "fldSimple")) {
            if (c->nfields == K_COUNT(c->fields)) continue;
            field_char(c, "begin");
            if (attr(n, "instr")) k_buf_str(&c->fields[c->nfields - 1].code, attr(n, "instr"));
            field_char(c, "separate");
            write_inline(c, n->first, base);
            field_char(c, "end");
        } else if (is(n, "bookmarkStart")) {
            const char *name = attr(n, "name");
            if (!name || !strcmp(name, "_GoBack")) continue;
            k_buf_str(c->out, "<a id=\"");
            write_text(c->out, name);
            k_buf_str(c->out, "\"></a>");
        } else if (is(n, "oMath") || is(n, "oMathPara")) {
            KBuf own = {0}, extra = {0};
            run_looks(c, base, &own, &extra);
            c->run_css = c->base_css && !strcmp(k_buf_cstr(&own), c->base_css) ? "" : k_buf_cstr(&own);
            run_open(c);
            write_math(c, n);
            close_span(c);
            c->run_css = NULL;
            k_buf_free(&own);
            k_buf_free(&extra);
        }
    }
}

/* ---- paragraphs --------------------------------------------------------------------------------------- */

static const Node *first_run(const Node *n) {
    for (; n; n = n->next) {
        if (is(n, "r") && (kid(n, "t") || kid(n, "tab"))) return n;
        if (is(n, "hyperlink") || is(n, "ins") || is(n, "sdt") || is(n, "sdtContent") || is(n, "smartTag") || is(n, "fldSimple")) {
            const Node *r = first_run(n->first);
            if (r) return r;
        }
    }
    return NULL;
}

static void plain_text(const Node *n, KBuf *b) {
    for (; n; n = n->next) {
        if (n->text && is(n->parent, "t")) k_buf_str(b, n->text);
        else if (is(n, "tab") && !is(n->parent, "tabs")) k_buf_byte(b, ' ');
        else if (n->name && !is(n, "pPr") && !is(n, "del") && !is(n, "drawing") && !is(n, "pict")) plain_text(n->first, b);
    }
}

typedef struct Stop { float at; char align; char leader; } Stop;

static int stops_of(const Ctx *c, const Layers *l, const Node *p, float left, float hanging, KBuf *out) {
    Stop v[64];
    int n = 0;
    float last = 0;
    if (deep(p, "ptab")) { /* placed by the margins, not by the stops */
        v[n++] = (Stop){c->width / 2 - left, 'c', 0};
        v[n++] = (Stop){c->width - left, 'r', 0};
        last = c->width;
    } else {
        for (int i = 0; i < l->n; i++) {
            const Node *tabs = kid(l->v[i], "tabs");
            for (const Node *t = tabs ? tabs->first : NULL; t; t = t->next) {
                if (!is(t, "tab")) continue;
                const char *val = attr(t, "val"), *lead = attr(t, "leader");
                float pos = PX(num(attr(t, "pos"), 0)) - left;
                int k = 0;
                while (k < n && !(v[k].at > pos - 0.3f && v[k].at < pos + 0.3f)) k++;
                if (val && !strcmp(val, "clear")) {
                    if (k < n) v[k] = v[--n];
                    continue;
                }
                if (val && !strcmp(val, "bar")) continue;
                if (k == n && n < 40) n++;
                if (k == 40) continue;
                v[k].at = pos;
                v[k].align = !val ? 'l' : !strcmp(val, "center") ? 'c' : !strcmp(val, "right") || !strcmp(val, "end") ? 'r' : !strcmp(val, "decimal") ? 'd' : 'l';
                v[k].leader = (char)(!lead || !strcmp(lead, "none") ? 0 : !strcmp(lead, "hyphen") ? '-' : !strcmp(lead, "underscore") || !strcmp(lead, "heavy") ? '_' : '.');
            }
        }
        last = -left;
        for (int k = 0; k < n; k++) last = K_MAX(last, v[k].at);
        if (hanging > 0) v[n++] = (Stop){0, 'l', 0}; /* the indent of the other lines works as a stop */
        float every = K_MAX(PX(c->d->tab_stop), 4);
        for (float x = every; x < c->width + every && n < 62; x += every)
            if (x - left > last + 0.3f) v[n++] = (Stop){x - left, 'l', 0};
    }
    for (int i = 1; i < n; i++)
        for (int k = i; k && v[k].at < v[k - 1].at; k--) {
            Stop t = v[k];
            v[k] = v[k - 1];
            v[k - 1] = t;
        }
    k_buf_str(out, "-rida-tab-stops:");
    for (int i = 0; i < n; i++) {
        k_buf_fmt(out, "%.2fpx %s ", v[i].at, v[i].align == 'c' ? "center" : v[i].align == 'r' ? "right" : v[i].align == 'd' ? "decimal" : "left");
        if (v[i].leader) k_buf_fmt(out, "\"%c\" ", v[i].leader);
    }
    k_buf_str(out, n ? ";" : "none;");
    return n;
}

static const Node *neighbour(const Node *p, int after) {
    const Node *best = NULL;
    for (const Node *n = after ? p->next : p->parent->first; n && n != p; n = n->next) {
        if (!n->name || !strncmp(n->name, "bookmark", 8) || is(n, "proofErr")) continue;
        best = n;
        if (after) break;
    }
    return is(best, "p") ? best : NULL;
}

static int paragraph_style(const RidaDoc *d, const Node *p) {
    int s = style_find(d, kid_val(kid(p, "pPr"), "pStyle"));
    return s >= 0 ? s : d->default_p;
}

/* Properties of a paragraph, with those of its list in their place. */
static void paragraph_layers(const Ctx *c, const Node *p, Layers *l, const char **num_id, int *ilvl) {
    RidaDoc *d = c->d;
    const Node *ppr = kid(p, "pPr"), *np = kid(ppr, "numPr");
    int style = paragraph_style(d, p), from_style = 0;
    *num_id = kid_val(np, "numId");
    *ilvl = (int)num(kid_val(np, "ilvl"), 0);
    int guard = 0;
    for (int s = style; !*num_id && s >= 0 && guard < 24; s = d->styles[s].base, guard++) {
        const Node *sp = at(d->styles[s].node, "pPr/numPr");
        if (!kid_val(sp, "numId")) continue;
        *num_id = kid_val(sp, "numId");
        *ilvl = kid_val(np, "ilvl") ? *ilvl : kid_val(sp, "ilvl") ? (int)num(kid_val(sp, "ilvl"), 0) : numbering_level_of_style(d, *num_id, d->styles[s].id);
        from_style = 1;
    }
    const Level *lv = *num_id ? numbering_level(d, *num_id, *ilvl) : NULL;
    if (!lv) *num_id = NULL;
    l->n = 0;
    layer_add(l, d->def_ppr, LV_DEFAULTS);
    for (int i = 0; i < c->tppr.n; i++) layer_add(l, c->tppr.v[i], LV_TABLE);
    if (lv && from_style) layer_add(l, kid(lv->node, "pPr"), LV_TABLE);
    layer_style(d, l, style, "pPr", LV_PARA);
    if (lv && !from_style) layer_add(l, kid(lv->node, "pPr"), LV_PARA);
    layer_add(l, ppr, LV_DIRECT);
}

typedef struct Looks {
    float before, after, left, right, first; /* px; first < 0 hangs */
    int keep_next, border;
    KBuf frame;                              /* css of the box around paragraphs with the same borders */
} Looks;

static float spacing(const Layers *l, const char *name, const char *automatic, int listed) {
    const char *a = prop_attr(l, "spacing", automatic, NULL);
    if (a && is_on(a)) return listed ? 0 : PX(280);
    return K_CLAMP(PX(num(prop_attr(l, "spacing", name, NULL), 0)), 0, 4000);
}

static void measure(const Ctx *c, const Node *p, const Layers *l, int listed, Looks *k) {
    memset(k, 0, sizeof(*k));
    int a, b, h, f;
    const char *left = prop_attr(l, "ind", "left", &a), *start = prop_attr(l, "ind", "start", &b);
    k->left = PX(num(b > a ? start : left, 0));
    left = prop_attr(l, "ind", "right", &a), start = prop_attr(l, "ind", "end", &b);
    k->right = PX(num(b > a ? start : left, 0));
    const char *hang = prop_attr(l, "ind", "hanging", &h), *first = prop_attr(l, "ind", "firstLine", &f);
    k->first = h >= f && hang ? -PX(num(hang, 0)) : PX(num(first, 0));
    k->before = spacing(l, "before", "beforeAutospacing", listed);
    k->after = spacing(l, "after", "afterAutospacing", listed);
    if (prop_on(l, "contextualSpacing")) {
        const Node *up = neighbour(p, 0), *down = neighbour(p, 1);
        int own = paragraph_style(c->d, p);
        if (up && paragraph_style(c->d, up) == own) k->before = 0;
        if (down && paragraph_style(c->d, down) == own) k->after = 0;
    }
    static const char *const sides[] = {"top", "right", "bottom", "left"};
    float pad[4] = {0, 0, 0, 0};
    char line[80];
    const Node *bdr = prop(l, "pBdr");
    for (int i = 0; bdr && i < 4; i++) {
        const Node *s = kid(bdr, sides[i]);
        const char *css = border_css(c->d, s, line, sizeof(line));
        if (!css) continue;
        k->border = 1;
        pad[i] = num(attr(s, "space"), 0) * 4 / 3;
        k_buf_fmt(&k->frame, "border-%s:%s;padding-%s:%.2fpx;", sides[i], css, sides[i], pad[i]);
        if (i & 1) pad[i] += num(attr(s, "sz"), 4) / 6;
    }
    if (k->border) k_buf_fmt(&k->frame, "margin-left:%.2fpx;margin-right:%.2fpx;", k->left + K_MIN(k->first, 0) - pad[3], k->right - pad[1]);
}

static void write_paragraph(Ctx *c, const Node *p, const Layers *l, const Looks *k, const char *num_id, int ilvl) {
    RidaDoc *d = c->d;
    const Node *ppr = kid(p, "pPr"), *mark = kid(ppr, "rPr"), *run = first_run(p->first);
    int style = paragraph_style(d, p);
    Layers rl, ml;
    rl.n = 0;
    layer_add(&rl, d->def_rpr, LV_DEFAULTS);
    for (int i = 0; i < c->trpr.n; i++) layer_add(&rl, c->trpr.v[i], LV_TABLE);
    layer_style(d, &rl, style, "rPr", LV_PARA);
    ml = rl;
    int ms = style_find(d, kid_val(mark, "rStyle"));
    if (ms >= 0) layer_style(d, &ml, ms, "rPr", LV_CHAR);
    layer_add(&ml, mark, LV_DIRECT);

    u32 old_ground = c->ground, rgb;
    KBuf css = {0}, own = {0}, extra = {0}, tag = {0};
    float left = k->border ? -K_MIN(k->first, 0) : k->left, right = k->border ? 0 : k->right;
    if (shading(d, prop(l, "shd"), &rgb)) {
        k_buf_fmt(&css, "background:#%06X;", rgb);
        c->ground = rgb;
    }
    if (run) { /* most of the text takes its looks from the paragraph */
        Layers fl = rl;
        const Node *rpr = kid(run, "rPr");
        int rs = style_find(d, kid_val(rpr, "rStyle"));
        if (rs >= 0) layer_style(d, &fl, rs, "rPr", LV_CHAR);
        layer_add(&fl, rpr, LV_DIRECT);
        run_looks(c, &fl, &own, &extra);
        extra.len = 0;
    } else {
        run_looks(c, &ml, &own, &extra);
        extra.len = 0;
    }
    k_buf_str(&css, k_buf_cstr(&own));
    k_buf_fmt(&css, "margin:%.2fpx %.2fpx %.2fpx %.2fpx;text-indent:%.2fpx;", k->before, right, k->after, left, k->first);

    const char *jc = prop_attr(l, "jc", "val", NULL), *rule = prop_attr(l, "spacing", "lineRule", NULL);
    const char *align = !jc ? "start" : !strcmp(jc, "both") || !strcmp(jc, "distribute") ? "justify" : !strcmp(jc, "center") ? "center"
                      : !strcmp(jc, "right") || !strcmp(jc, "end") ? "end" : "start";
    if (prop_on(l, "bidi")) k_buf_str(&css, "direction:rtl;");
    float line = num(prop_attr(l, "spacing", "line", NULL), 240);
    k_buf_fmt(&css, "text-align:%s;", align);
    if (line <= 0) line = 240;
    if (rule && !strcmp(rule, "exact")) k_buf_fmt(&css, "line-height:%.2fpt;", line / 20);
    else if (rule && !strcmp(rule, "atLeast")) k_buf_fmt(&css, "line-height:normal;-rida-line-factor:1;-rida-line-min:%.2f;", PX(line));
    else k_buf_fmt(&css, "line-height:normal;-rida-line-min:0;-rida-line-factor:%.4f;", line / 240);

    const Node *widow = prop(l, "widowControl"), *frame = prop(l, "framePr");
    if (widow && !is_on(attr(widow, "val"))) k_buf_str(&css, "orphans:1;widows:1;");
    if (k->keep_next) k_buf_str(&css, "break-after:avoid;");
    if (prop_on(l, "keepLines")) k_buf_str(&css, "break-inside:avoid;");
    if (!c->furniture && !c->depth && (c->break_page || prop_on(l, "pageBreakBefore"))) k_buf_str(&css, "break-before:page;");
    c->break_page = 0;
    if (attr(frame, "dropCap") && strcmp(attr(frame, "dropCap"), "none")) k_buf_fmt(&css, "float:left;margin-right:%.2fpx;", PX(num(attr(frame, "hSpace"), 60)));

    /* the number of a list */
    KBuf label = {0};
    const Level *lv = num_id ? numbering_level(d, num_id, ilvl) : NULL;
    const char *suffix = kid_val(lv ? lv->node : NULL, "suff");
    if (lv) numbering_label(d, num_id, ilvl, &label);
    int label_tab = label.len && (!suffix || !strcmp(suffix, "tab"));
    if (label_tab || deep(p, "tab") || deep(p, "ptab")) stops_of(c, l, p, k->left, -k->first, &css);

    /* headings make the outline */
    const char *lvl = prop_attr(l, "outlineLvl", "val", NULL);
    int level = lvl ? (int)num(lvl, 9) : 9;
    char id[32] = "";
    if (level >= 0 && level < 9 && !c->furniture && !c->note && run) {
        KBuf t = {0};
        if (label.len && lv->format != -1) k_buf_str(&t, k_buf_cstr(&label)), k_buf_byte(&t, ' ');
        plain_text(p->first, &t);
        if (t.len) {
            snprintf(id, sizeof(id), "rida-h%d", d->nheads);
            Heading h = {k_arena_strdup(&d->work, k_buf_cstr(&t)), k_arena_strdup(&d->work, id), level, 0, 0};
            K_PUSH(d->heads, d->nheads, d->cheads, h);
        }
        k_buf_free(&t);
    }
    if (deep(p, "anchor") || deep(p, "pict")) { /* objects are placed from here */
        if (!id[0]) snprintf(id, sizeof(id), "rida-p%d", d->ids++);
        k_buf_str(&css, "position:relative;");
    }
    const char *outer_anchor = c->anchor;
    c->anchor = id[0] ? k_arena_strdup(&d->work, id) : NULL;

    char name[8] = "div";
    if (level >= 0 && level < 6 && !c->furniture) snprintf(name, sizeof(name), "h%d", level + 1);
    k_buf_fmt(&tag, "%s class=c%d", name, css_class(d, k_buf_cstr(&css)));
    k_buf_fmt(c->out, "<%s", k_buf_cstr(&tag));
    if (id[0]) k_buf_fmt(c->out, " id=%s", id);
    k_buf_byte(c->out, '>');
    c->open_tag = k_buf_cstr(&tag);
    c->base_css = k_buf_cstr(&own);
    c->in_para = 1;
    c->content = c->pending_break = c->span = 0;
    c->indent = left;

    if (label.len) {
        KBuf lo = {0}, le = {0};
        Layers ll = ml;
        layer_add(&ll, kid(lv->node, "rPr"), LV_DIRECT);
        run_looks(c, &ll, &lo, &le);
        /* the underline of the text does not reach its number */
        c->run_css = strcmp(k_buf_cstr(&lo), c->base_css) ? k_buf_cstr(&lo) : "";
        put_text(c, k_buf_cstr(&label), run_font(d, &ll, "ascii"));
        close_span(c);
        c->run_css = NULL;
        if (label_tab) put_tab(c);
        else if (suffix && !strcmp(suffix, "space")) put_text(c, " ", NULL);
        close_span(c);
        k_buf_free(&lo);
        k_buf_free(&le);
    }
    write_inline(c, p->first, &rl);
    close_span(c);
    if (!c->content) k_buf_str(c->out, "<br>");
    close_tag(c);
    if (c->pending_break) c->break_page = 1;
    c->pending_break = c->in_para = 0;
    c->base_css = c->open_tag = NULL;
    c->ground = old_ground;
    c->anchor = outer_anchor;
    k_buf_free(&label);
    k_buf_free(&css);
    k_buf_free(&own);
    k_buf_free(&extra);
    k_buf_free(&tag);
}

/* ---- blocks ------------------------------------------------------------------------------------------- */

void write_blocks(Ctx *c, const Node *parent, const Node *from, const Node *to) {
    KBuf open = {0}; /* the frame around the last paragraphs */
    float prev_after = 0;
    (void)parent;
    for (const Node *n = from; n && n != to; n = n->next) {
        if (is(n, "p")) {
            Layers l;
            Looks k;
            const char *num_id;
            int ilvl;
            paragraph_layers(c, n, &l, &num_id, &ilvl);
            measure(c, n, &l, num_id != NULL, &k);
            k.keep_next = prop_on(&l, "keepNext");
            if (c->d->sum_spacing) {
                float after = k.after;
                k.before += prev_after;
                prev_after = after;
            }
            if (open.len && (!k.border || strcmp(k_buf_cstr(&open), k_buf_cstr(&k.frame)))) {
                k_buf_str(c->out, "</div>");
                open.len = 0;
            }
            if (k.border && !open.len) {
                float before = k.before;
                k.before = 0; /* outside the frame */
                k_buf_fmt(c->out, "<div style=\"%s;margin-top:%.2fpx;margin-bottom:%.2fpx\">", k_buf_cstr(&k.frame), before, k.after);
                k_buf_str(&open, k_buf_cstr(&k.frame));
            }
            if (k.border) {
                const Node *next = neighbour(n, 1);
                if (!next || !at(next, "pPr/pBdr")) k.after = 0;
            }
            write_paragraph(c, n, &l, &k, num_id, ilvl);
            k_buf_free(&k.frame);
            continue;
        }
        if (open.len) {
            k_buf_str(c->out, "</div>");
            open.len = 0;
        }
        prev_after = 0;
        if (is(n, "tbl")) {
            write_table(c, n);
        } else if (is(n, "sdt")) {
            const Node *in = kid(n, "sdtContent");
            if (in) write_blocks(c, in, in->first, NULL);
        } else if (is(n, "ins") || is(n, "moveTo") || is(n, "customXml")) {
            write_blocks(c, n, n->first, NULL);
        } else if (is(n, "AlternateContent")) {
            const Node *in = alternate(n);
            if (in) write_blocks(c, in, in->first, NULL);
        } else if (is(n, "bookmarkStart") && attr(n, "name")) {
            k_buf_str(c->out, "<div id=\"");
            write_text(c->out, attr(n, "name"));
            k_buf_str(c->out, "\"></div>");
        }
    }
    if (open.len) k_buf_str(c->out, "</div>");
    k_buf_free(&open);
}
