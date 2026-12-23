/* Tables: grid, merges, borders and the conditional parts of their styles. */
#include "docx.h"

#define MAX_COLS 128

typedef struct Cell {
    const Node *node;
    int col, span, rows;      /* rows = 0: covered by the cell above */
    int merge;                /* 1 starts, 2 continues */
} Cell;

typedef struct Row { const Node *node; Cell *cells; int n, cap; } Row;

typedef struct Table {
    const Node *node, *pr;
    int style, look;
    Row *rows;
    int nrows, crows, cols;
    float w[MAX_COLS];        /* px */
    int row_band, col_band;
} Table;

enum { FIRST_ROW = 0x20, LAST_ROW = 0x40, FIRST_COL = 0x80, LAST_COL = 0x100, NO_HBAND = 0x200, NO_VBAND = 0x400 };

/* ---- structure ------------------------------------------------------------------ */

static void collect_cells(Row *r, const Node *n, int depth) {
    for (; n && depth < 8; n = n->next) {
        if (is(n, "tc")) {
            Cell c = {n, 0, 1, 1, 0};
            const Node *pr = kid(n, "tcPr"), *m = kid(pr, "vMerge");
            c.span = (int)K_CLAMP(num(kid_val(pr, "gridSpan"), 1), 1, MAX_COLS);
            if (m) c.merge = attr(m, "val") && !strcmp(attr(m, "val"), "restart") ? 1 : 2;
            K_PUSH(r->cells, r->n, r->cap, c);
        } else if (is(n, "sdt") || is(n, "sdtContent") || is(n, "customXml") || is(n, "ins")) {
            collect_cells(r, n->first, depth + 1);
        }
    }
}

static void collect_rows(Table *t, const Node *n, int depth) {
    for (; n && depth < 8; n = n->next) {
        if (is(n, "tr")) {
            if (at(n, "trPr/del")) continue;
            Row r = {n, NULL, 0, 0};
            collect_cells(&r, n->first, 0);
            int col = (int)K_CLAMP(num(kid_val(kid(n, "trPr"), "gridBefore"), 0), 0, MAX_COLS);
            for (int i = 0; i < r.n; i++) {
                r.cells[i].col = K_MIN(col, MAX_COLS - 1);
                r.cells[i].span = K_CLAMP(r.cells[i].span, 1, MAX_COLS - r.cells[i].col);
                col += r.cells[i].span;
            }
            t->cols = K_MAX(t->cols, K_MIN(col, MAX_COLS));
            K_PUSH(t->rows, t->nrows, t->crows, r);
        } else if (is(n, "sdt") || is(n, "sdtContent") || is(n, "customXml") || is(n, "ins")) {
            collect_rows(t, n->first, depth + 1);
        }
    }
}

static Cell *cell_at(Row *r, int col) {
    for (int i = 0; i < r->n; i++)
        if (r->cells[i].col == col) return &r->cells[i];
    return NULL;
}

static void merge_rows(Table *t) {
    for (int y = 0; y < t->nrows; y++)
        for (int i = 0; i < t->rows[y].n; i++) {
            Cell *c = &t->rows[y].cells[i];
            if (!c->rows) continue; /* already covered */
            if (!c->merge) continue;
            for (int k = y + 1; k < t->nrows; k++) {
                Cell *below = cell_at(&t->rows[k], c->col);
                if (!below || below->merge != 2) break;
                below->rows = 0;
                c->rows++;
            }
        }
}

/* ---- properties --------------------------------------------------------------------- */

/* Nodes that may say something about a cell, from the weakest to the strongest:
 * the style as a whole, then its conditional parts. */
static void conditions(const Ctx *c, const Table *t, int row, const Cell *cell, Layers *out) {
    int first_row = t->look & FIRST_ROW && row == 0, last_row = t->look & LAST_ROW && row == t->nrows - 1;
    int first_col = t->look & FIRST_COL && cell->col == 0, last_col = t->look & LAST_COL && cell->col + cell->span >= t->cols;
    const char *want[9];
    int n = 0;
    if (!(t->look & NO_VBAND) && !first_col && !last_col)
        want[n++] = (cell->col - !!(t->look & FIRST_COL)) / t->col_band % 2 ? "band2Vert" : "band1Vert";
    if (!(t->look & NO_HBAND) && !first_row && !last_row)
        want[n++] = (row - !!(t->look & FIRST_ROW)) / t->row_band % 2 ? "band2Horz" : "band1Horz";
    if (first_col) want[n++] = "firstCol";
    if (last_col) want[n++] = "lastCol";
    if (first_row) want[n++] = "firstRow";
    if (last_row) want[n++] = "lastRow";
    if (first_row && first_col) want[n++] = "nwCell";
    if (first_row && last_col) want[n++] = "neCell";
    if (last_row && first_col) want[n++] = "swCell";
    int chain[16], k = 0;
    out->n = 0;
    for (int s = t->style; s >= 0 && k < K_COUNT(chain); s = c->d->styles[s].base) chain[k++] = s;
    for (int i = k; i-- > 0;) layer_add(out, c->d->styles[chain[i]].node, LV_TABLE);
    for (int w = 0; w < n; w++)
        for (int i = k; i-- > 0;)
            for (const Node *p = c->d->styles[chain[i]].node->first; p; p = p->next)
                if (is(p, "tblStylePr") && attr(p, "type") && !strcmp(attr(p, "type"), want[w])) layer_add(out, p, LV_CHAR);
}

/* side: 0 top, 1 right, 2 bottom, 3 left */
static const Node *border(const Node *set, int side, int inner) {
    static const char *const names[] = {"top", "right", "bottom", "left"}, *const strict[] = {"top", "end", "bottom", "start"};
    if (inner) return kid(set, side & 1 ? "insideV" : "insideH");
    const Node *b = kid(set, names[side]);
    return b ? b : kid(set, strict[side]);
}

static const Node *cell_border(const Table *t, const Layers *cond, const Cell *c, int row, int side) {
    int inner = side == 0 ? row > 0 : side == 1 ? c->col + c->span < t->cols : side == 2 ? row + c->rows < t->nrows : c->col > 0;
    const Node *b = border(at(c->node, "tcPr/tcBorders"), side, 0);
    for (int i = cond->n; !b && i-- > 0;) {
        if (cond->lv[i] != LV_CHAR) break;
        const Node *set = at(cond->v[i], "tcPr/tcBorders");
        const char *type = attr(cond->v[i], "type");
        /* the outer sides of a band or a heading row are the sides of the region */
        int row_like = type && (strstr(type, "Row") || strstr(type, "Horz")), col_like = type && (strstr(type, "Col") || strstr(type, "Vert"));
        int within = (row_like && side & 1 && inner) || (col_like && !(side & 1) && inner);
        b = border(set, side, within);
    }
    if (!b) b = border(kid(t->pr, "tblBorders"), side, inner);
    for (int i = cond->n; !b && i-- > 0;)
        if (cond->lv[i] == LV_TABLE) b = border(at(cond->v[i], "tblPr/tblBorders"), side, inner);
    return b;
}

static float cell_margin(const Table *t, const Layers *cond, const Node *tc, int side) {
    const Node *m = tc ? border(at(tc, "tcPr/tcMar"), side, 0) : NULL;
    if (!m) m = border(kid(t->pr, "tblCellMar"), side, 0);
    for (int i = cond->n; !m && i-- > 0;) m = border(at(cond->v[i], "tblPr/tblCellMar"), side, 0);
    return K_CLAMP(PX(num(attr(m, "w"), side & 1 ? 108 : 0)), 0, 500);
}

/* ---- output ------------------------------------------------------------------------------ */

static void write_cell(Ctx *c, const Table *t, int row, const Cell *cell) {
    static const char *const sides[] = {"top", "right", "bottom", "left"};
    RidaDoc *d = c->d;
    const Node *pr = kid(cell->node, "tcPr");
    Layers cond;
    KBuf css = {0};
    char line[80];
    u32 rgb, ground = c->ground;
    conditions(c, t, row, cell, &cond);
    for (int i = 0; i < 4; i++) {
        const char *b = border_css(d, cell_border(t, &cond, cell, row, i), line, sizeof(line));
        if (b) k_buf_fmt(&css, "border-%s:%s;", sides[i], b);
    }
    float pad[4];
    for (int i = 0; i < 4; i++) pad[i] = cell_margin(t, &cond, cell->node, i);
    k_buf_fmt(&css, "padding:%.2fpx %.2fpx %.2fpx %.2fpx;", pad[0], pad[1], pad[2], pad[3]);
    int filled = shading(d, kid(pr, "shd"), &rgb);
    for (int i = cond.n; !filled && i-- > 0;) filled = shading(d, at(cond.v[i], "tcPr/shd"), &rgb);
    if (!filled) filled = shading(d, kid(t->pr, "shd"), &rgb);
    if (filled) k_buf_fmt(&css, "background:#%06X;", c->ground = rgb);
    const char *va = kid_val(pr, "vAlign");
    for (int i = cond.n; !va && i-- > 0;) va = kid_val(kid(cond.v[i], "tcPr"), "vAlign");
    if (va && !strcmp(va, "center")) k_buf_str(&css, "vertical-align:middle;");
    if (va && !strcmp(va, "bottom")) k_buf_str(&css, "vertical-align:bottom;");
    if (kid(pr, "noWrap") && is_on(kid_val(pr, "noWrap"))) k_buf_str(&css, "white-space:pre;");

    k_buf_fmt(c->out, "<td class=c%d", css_class(d, css.len ? k_buf_cstr(&css) : " "));
    if (cell->span > 1) k_buf_fmt(c->out, " colspan=%d", cell->span);
    if (cell->rows > 1) k_buf_fmt(c->out, " rowspan=%d", cell->rows);
    k_buf_byte(c->out, '>');
    k_buf_free(&css);

    /* what the style says about the text inside */
    Ctx *in = k_alloc(sizeof(*in));
    ctx_init(in, d, c->part, c->out, c->flow, 0);
    for (int i = 0; i < cell->span; i++) in->width += t->w[cell->col + i];
    in->width = K_MAX(in->width - pad[1] - pad[3], 10);
    in->ground = c->ground;
    in->furniture = c->furniture;
    in->note = c->note;
    in->depth = c->depth + 1;
    for (int i = 0; i < cond.n; i++) {
        layer_add(&in->trpr, kid(cond.v[i], "rPr"), LV_TABLE);
        layer_add(&in->tppr, kid(cond.v[i], "pPr"), LV_TABLE);
    }
    if (in->depth <= MAX_DEPTH) write_blocks(in, cell->node, cell->node->first, NULL);
    ctx_free(in);
    k_free(in);
    k_buf_str(c->out, "</td>");
    c->ground = ground;
}

static void read_widths(const Ctx *c, Table *t) {
    const Node *grid = kid(t->node, "tblGrid"), *tw = kid(t->pr, "tblW");
    const char *type = attr(tw, "type");
    int n = 0;
    float sum = 0, want = 0;
    for (const Node *g = grid ? grid->first : NULL; g && n < MAX_COLS; g = g->next)
        if (is(g, "gridCol")) t->w[n++] = PX(K_CLAMP(num(attr(g, "w"), 0), 0, 40000));
    /* a grid that says nothing: ask the cells */
    for (int y = 0; y < t->nrows; y++)
        for (int i = 0; i < t->rows[y].n; i++) {
            const Cell *cell = &t->rows[y].cells[i];
            const Node *w = at(cell->node, "tcPr/tcW");
            if (cell->span == 1 && t->w[cell->col] <= 0.5f && (!attr(w, "type") || !strcmp(attr(w, "type"), "dxa"))) t->w[cell->col] = PX(K_CLAMP(num(attr(w, "w"), 0), 0, 40000));
        }
    for (int i = 0; i < t->cols; i++) sum += t->w[i];
    const char *w = attr(tw, "w");
    if (type && !strcmp(type, "pct")) want = c->width * (w && strchr(w, '%') ? num(w, 100) / 100 : num(w, 5000) / 5000);
    else if (type && !strcmp(type, "dxa")) want = PX(num(w, 0));
    if (sum <= 0) {
        if (want <= 0) want = c->width;
        for (int i = 0; i < t->cols; i++) t->w[i] = want / (float)t->cols;
    } else if (want > 0 && type && !strcmp(type, "pct")) {
        for (int i = 0; i < t->cols; i++) t->w[i] *= want / sum;
    }
}

static int look_bit(const Node *look, const char *name, int bit, int hex) {
    const char *v = attr(look, name);
    return v ? (is_on(v) ? bit : 0) : hex & bit;
}

void write_table(Ctx *c, const Node *node) {
    RidaDoc *d = c->d;
    Table *t = k_alloc(sizeof(*t));
    t->node = node;
    t->pr = kid(node, "tblPr");
    t->style = style_find(d, kid_val(t->pr, "tblStyle"));
    if (t->style < 0) t->style = d->default_t;
    const Node *look = kid(t->pr, "tblLook");
    int hex = 0;
    for (const char *s = attr(look, "val"); s && *s; s++) hex = (hex << 4 | (*s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10)) & 0xFFFF;
    t->look = look_bit(look, "firstRow", FIRST_ROW, hex) | look_bit(look, "lastRow", LAST_ROW, hex) | look_bit(look, "firstColumn", FIRST_COL, hex) |
              look_bit(look, "lastColumn", LAST_COL, hex) | look_bit(look, "noHBand", NO_HBAND, hex) | look_bit(look, "noVBand", NO_VBAND, hex);
    const Node *style_pr = t->style >= 0 ? kid(d->styles[t->style].node, "tblPr") : NULL;
    t->row_band = (int)K_CLAMP(num(kid_val(style_pr, "tblStyleRowBandSize"), 1), 1, 100);
    t->col_band = (int)K_CLAMP(num(kid_val(style_pr, "tblStyleColBandSize"), 1), 1, 100);
    collect_rows(t, node->first, 0);
    merge_rows(t);
    if (!t->nrows || !t->cols || c->depth >= MAX_DEPTH) goto done;
    read_widths(c, t);

    Layers style_only;
    style_only.n = 0;
    int guard = 0;
    for (int s = t->style; s >= 0 && guard < 16; s = d->styles[s].base, guard++) layer_add(&style_only, d->styles[s].node, LV_TABLE);
    float sum = 0, left = 0;
    for (int i = 0; i < t->cols; i++) sum += t->w[i];
    const char *jc = kid_val(t->pr, "jc"), *itype = attr(kid(t->pr, "tblInd"), "type");
    if (!jc) jc = kid_val(style_pr, "jc");
    const Node *ind = kid(t->pr, "tblInd") ? kid(t->pr, "tblInd") : kid(style_pr, "tblInd"), *pos = kid(t->pr, "tblpPr");
    if (!itype || !strcmp(itype, "dxa")) left = PX(num(attr(ind, "w"), 0));
    if (d->compat < 15) left -= cell_margin(t, &style_only, NULL, 3); /* the text, not the border, sits on the margin */
    k_buf_fmt(c->out, "<table style=\"table-layout:fixed;width:%.2fpx;", sum);
    if (pos && !jc) { /* placed freely: at least on the right side of the page */
        const char *side = attr(pos, "tblpXSpec");
        if (side) jc = side;
        else if (attr(pos, "tblpX")) {
            const char *from = attr(pos, "horzAnchor");
            left = PX(num(attr(pos, "tblpX"), 0)) - (from && !strcmp(from, "page") && c->flow ? c->flow->left : 0);
        }
    }
    if (jc && !strcmp(jc, "center")) k_buf_fmt(c->out, "margin-left:%.2fpx;", (c->width - sum) / 2);
    else if (jc && (!strcmp(jc, "right") || !strcmp(jc, "end"))) k_buf_fmt(c->out, "margin-left:%.2fpx;", c->width - sum);
    else k_buf_fmt(c->out, "margin-left:%.2fpx;", left);
    const Node *gap = kid(t->pr, "tblCellSpacing");
    if (gap) k_buf_fmt(c->out, "border-collapse:separate;border-spacing:%.2fpx;", PX(num(attr(gap, "w"), 0)) * 2);
    if (c->break_page) k_buf_str(c->out, "break-before:page;");
    c->break_page = 0;
    k_buf_str(c->out, "\">");
    for (int i = 0; i < t->cols; i++) k_buf_fmt(c->out, "<col style=\"width:%.2fpx\">", t->w[i]);

    int head = 0; /* rows repeated on every page */
    while (head < t->nrows && at(t->rows[head].node, "trPr/tblHeader") && is_on(kid_val(kid(t->rows[head].node, "trPr"), "tblHeader"))) head++;
    if (head == t->nrows) head = 0;
    if (head) k_buf_str(c->out, "<thead>");
    for (int y = 0; y < t->nrows; y++) {
        const Row *r = &t->rows[y];
        const Node *pr = kid(r->node, "trPr"), *h = kid(pr, "trHeight");
        if (y == head) k_buf_str(c->out, head ? "</thead><tbody>" : "<tbody>");
        k_buf_str(c->out, "<tr style=\"");
        if (h) k_buf_fmt(c->out, "height:%.2fpx;", PX(K_CLAMP(num(attr(h, "val"), 0), 0, 31680)));
        if (kid(pr, "cantSplit") && is_on(kid_val(pr, "cantSplit"))) k_buf_str(c->out, "break-inside:avoid;");
        k_buf_str(c->out, "\">");
        int col = 0;
        for (int i = 0; i < r->n; i++) {
            if (r->cells[i].col > col) k_buf_fmt(c->out, "<td colspan=%d></td>", r->cells[i].col - col);
            col = r->cells[i].col + r->cells[i].span;
            if (r->cells[i].rows) write_cell(c, t, y, &r->cells[i]);
        }
        k_buf_str(c->out, "</tr>");
    }
    k_buf_str(c->out, "</tbody></table>");
done:
    for (int i = 0; i < t->nrows; i++) k_free(t->rows[i].cells);
    k_free(t->rows);
    k_free(t);
}
