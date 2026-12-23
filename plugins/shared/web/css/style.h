/*
 * Computed style. Adding a property takes a field here and a row in props.c.
 * Fields in the first part (up to `inherited_end`) are inherited: the cascade
 * copies that part from the parent and the rest from the initial style.
 */
#ifndef WEB_STYLE_H
#define WEB_STYLE_H

#include "kit/base.h"

/* v pixels + pct * basis, or a keyword, or an expression with min()/max(). */
typedef struct CssLen {
    float v, pct;
    const struct CssCalc *calc;
    u8 kind;
} CssLen;
enum { L_LEN, L_AUTO, L_NONE, L_NORMAL, L_MIN_CONTENT, L_MAX_CONTENT, L_FIT_CONTENT, L_CALC, L_FR };

typedef struct CssCalc {
    char op; /* '=' leaf, '+', 'm' min, 'M' max, '*' by a.v */
    CssLen leaf;
    float k;
    const struct CssCalc *a, *b;
} CssCalc;

float css_len_eval(const CssCalc *c, float basis);
static inline float css_px(CssLen l, float basis) {
    return l.kind == L_LEN ? l.v + l.pct * basis : l.kind == L_CALC ? css_len_eval(l.calc, basis) : 0;
}
static inline int css_is_len(CssLen l) { return l.kind == L_LEN || l.kind == L_CALC; }
static inline int css_has_pct(CssLen l) { return l.pct != 0 || l.kind == L_CALC; }

typedef struct CssPair { CssLen v[2]; } CssPair; /* position or size of a background, corner */

typedef struct CssColor {
    u32 v;       /* 0xAARRGGBB, not premultiplied */
    u32 current; /* currentColor */
} CssColor;

typedef struct CssList {
    const void *v;
    int n;
} CssList;

typedef struct CssStop {
    CssColor color;
    CssLen at; /* L_AUTO = evenly spread */
} CssStop;

typedef struct CssImage {
    u8 kind, repeating, corner, circle;
    u8 extent;        /* radial: closest-side.. farthest-corner, or explicit size */
    float angle;      /* degrees; `corner` bits override: 1 top 2 right 4 bottom 8 left */
    CssLen size[2], pos[2];
    const CssStop *stops;
    int nstops;
    const char *url;
    float focus[3];   /* radial, in SVG: centre and radius of the first circle, from the centre and in radii of the last */
} CssImage;
enum { IMG_NONE, IMG_URL, IMG_LINEAR, IMG_RADIAL, IMG_CONIC };
enum { EXTENT_FARTHEST_CORNER, EXTENT_CLOSEST_SIDE, EXTENT_FARTHEST_SIDE, EXTENT_CLOSEST_CORNER, EXTENT_SIZE };

/* clip-path, shape-outside. The numbers depend on the kind: sides or edges of a
 * rectangle; radii and centre of an ellipse; points of a polygon. */
typedef struct CssShape {
    u8 kind, box, evenodd, round;
    CssLen v[4];
    CssPair radius[4];
    const CssLen *pts;
    int n;
    const char *url;           /* path data, or address of a <clipPath> */
    const CssImage *image;
} CssShape;
enum { SHAPE_NONE, SHAPE_BOX, SHAPE_INSET, SHAPE_RECT, SHAPE_XYWH, SHAPE_CIRCLE, SHAPE_ELLIPSE, SHAPE_POLYGON, SHAPE_PATH, SHAPE_URL,
       SHAPE_IMAGE };
enum { REF_MARGIN, REF_BORDER, REF_PADDING, REF_CONTENT, REF_FILL, REF_STROKE, REF_VIEW };

typedef struct CssFilter {
    u8 op;                     /* FILTER_* */
    float v, x, y;
    CssColor color;
    const char *url;
} CssFilter;
enum { FILTER_URL, FILTER_BLUR, FILTER_BRIGHTNESS, FILTER_CONTRAST, FILTER_SHADOW, FILTER_GRAY, FILTER_HUE, FILTER_INVERT,
       FILTER_OPACITY, FILTER_SATURATE, FILTER_SEPIA };

typedef struct CssSides { CssLen v[4]; u8 fill; } CssSides; /* L_FR = a bare number */

typedef struct CssShadow {
    float x, y, blur, spread;
    CssColor color;
    int inset;
} CssShadow;

typedef struct CssTransform {
    u8 op; /* 't' translate, 'm' matrix */
    CssLen x, y;
    float m[4];
} CssTransform;

typedef struct CssListType {
    int type;
    const char *string;                     /* LS_STRING, LS_NAMED */
    const struct CssCounterStyle *symbols;  /* LS_SYMBOLS */
} CssListType;

typedef struct CssContent {
    u8 kind; /* CONTENT_* */
    const char *s, *sep;
    CssListType list;
} CssContent;
enum { CONTENT_STRING, CONTENT_ATTR, CONTENT_COUNTER, CONTENT_COUNTERS, CONTENT_OPEN_QUOTE, CONTENT_CLOSE_QUOTE,
       CONTENT_NO_QUOTE, CONTENT_IMAGE };

typedef struct CssCounter { const char *name; int value; } CssCounter;
typedef struct CssRepeat { u8 x, y; } CssRepeat;
enum { REPEAT, NO_REPEAT, REPEAT_SPACE, REPEAT_ROUND };

typedef struct CssTrack {
    CssLen min, max;
    const char *names; /* line names before this track, separated by spaces; may be NULL */
    u8 autos;          /* 1 auto-fill, 2 auto-fit: this track repeats; SUBGRID: only the names count */
} CssTrack;
enum { SUBGRID = 3 };

typedef struct CssGridLine { const char *name; int n; u8 span, set; } CssGridLine;

typedef struct CssPaint {
    CssColor color;
    const char *url; /* "#id" of a paint server, or NULL */
    u8 none;
} CssPaint;
typedef struct CssIndent { CssLen len; u8 hanging, each; } CssIndent;
typedef struct CssVAlign { CssLen len; u8 kw; } CssVAlign; /* len when kw is VA_LEN */
typedef struct CssZ { int z, is_auto; } CssZ;
typedef struct CssEmphasis { const char *string; u8 kind, open; } CssEmphasis;

typedef struct CssTab { float at; u8 align; char leader; u8 pad[2]; } CssTab; /* -rida-tab-stops */
typedef struct CssFeature { u32 tag; int value; } CssFeature; /* font-feature-settings */

/* ---- keyword values, in the order of the tables in props.c ---- */

enum { DISP_NONE, DISP_INLINE, DISP_BLOCK, DISP_INLINE_BLOCK, DISP_LIST_ITEM, DISP_TABLE, DISP_INLINE_TABLE, DISP_ROW_GROUP,
       DISP_HEADER_GROUP, DISP_FOOTER_GROUP, DISP_ROW, DISP_CELL, DISP_COLUMN, DISP_COLUMN_GROUP, DISP_CAPTION, DISP_FLEX,
       DISP_INLINE_FLEX, DISP_GRID, DISP_INLINE_GRID, DISP_FLOW_ROOT, DISP_CONTENTS, DISP_RUBY, DISP_RUBY_BASE, DISP_RUBY_TEXT,
       DISP_RUBY_TEXT_CONTAINER, DISP_TAB };
enum { POS_STATIC, POS_RELATIVE, POS_ABSOLUTE, POS_FIXED, POS_STICKY, POS_FOOTNOTE };
enum { FLOAT_NONE, FLOAT_LEFT, FLOAT_RIGHT };
enum { CLEAR_NONE, CLEAR_LEFT, CLEAR_RIGHT, CLEAR_BOTH };
enum { BOX_CONTENT, BOX_BORDER };
enum { OVER_VISIBLE, OVER_HIDDEN, OVER_SCROLL, OVER_AUTO, OVER_CLIP };
enum { VIS_VISIBLE, VIS_HIDDEN, VIS_COLLAPSE };
enum { BS_NONE, BS_HIDDEN, BS_SOLID, BS_DOUBLE, BS_DOTTED, BS_DASHED, BS_GROOVE, BS_RIDGE, BS_INSET, BS_OUTSET };
enum { TA_START, TA_END, TA_LEFT, TA_RIGHT, TA_CENTER, TA_JUSTIFY, TA_AUTO, TA_MATCH_PARENT,
       TA_CENTER_BLOCKS /* -webkit-center: blocks too */ };
enum { TT_NONE, TT_UPPER, TT_LOWER, TT_CAPITALIZE, TT_FULL_WIDTH };
enum { WS_NORMAL, WS_NOWRAP, WS_PRE, WS_PRE_WRAP, WS_PRE_LINE, WS_BREAK_SPACES };
enum { OW_NORMAL, OW_BREAK_WORD, OW_ANYWHERE };
enum { WB_NORMAL, WB_BREAK_ALL, WB_KEEP_ALL, WB_BREAK_WORD };
enum { HY_MANUAL, HY_NONE, HY_AUTO };
enum { DIR_LTR, DIR_RTL };
enum { WM_HORIZONTAL, WM_VERTICAL_RL, WM_VERTICAL_LR, WM_SIDEWAYS_RL, WM_SIDEWAYS_LR };
enum { OR_NONE, OR_RL, OR_LR, OR_CCW }; /* how a box is laid out: see layout/turn.c */
enum { TO_MIXED, TO_UPRIGHT, TO_SIDEWAYS };
enum { CAPS_NORMAL, CAPS_SMALL, CAPS_ALL_SMALL, CAPS_PETITE, CAPS_ALL_PETITE, CAPS_UNICASE, CAPS_TITLING };
enum { COLLAPSE_SEPARATE, COLLAPSE_COLLAPSE };
enum { VA_BASELINE, VA_SUB, VA_SUPER, VA_TOP, VA_TEXT_TOP, VA_MIDDLE, VA_BOTTOM, VA_TEXT_BOTTOM, VA_LEN };
enum { BRK_AUTO, BRK_AVOID, BRK_ALWAYS, BRK_LEFT, BRK_RIGHT, BRK_COLUMN };
enum { FIT_FILL, FIT_CONTAIN, FIT_COVER, FIT_NONE, FIT_SCALE_DOWN };
enum { FD_ROW, FD_ROW_REVERSE, FD_COLUMN, FD_COLUMN_REVERSE };
enum { FW_NOWRAP, FW_WRAP, FW_WRAP_REVERSE };
enum { AL_NORMAL, AL_AUTO, AL_STRETCH, AL_START, AL_END, AL_CENTER, AL_BASELINE, AL_BETWEEN, AL_AROUND, AL_EVENLY, AL_LEFT,
       AL_RIGHT };
enum { DECO_UNDERLINE = 1, DECO_OVERLINE = 2, DECO_THROUGH = 4 };
enum { DS_SOLID, DS_DOUBLE, DS_DOTTED, DS_DASHED, DS_WAVY };
enum { UB_NORMAL, UB_EMBED, UB_ISOLATE, UB_OVERRIDE, UB_ISOLATE_OVERRIDE, UB_PLAINTEXT };
enum { LS_NONE, LS_DISC, LS_CIRCLE, LS_SQUARE, LS_DECIMAL, LS_DECIMAL_ZERO, LS_LOWER_ROMAN, LS_UPPER_ROMAN, LS_LOWER_ALPHA,
       LS_UPPER_ALPHA, LS_LOWER_GREEK, LS_HIRAGANA, LS_KATAKANA, LS_HIRAGANA_IROHA, LS_KATAKANA_IROHA, LS_CJK, LS_CJK_EARTHLY,
       LS_CJK_HEAVENLY, LS_KOREAN_HANGUL, LS_SIMP_CHINESE, LS_ARMENIAN, LS_GEORGIAN, LS_HEBREW, LS_ARABIC_INDIC,
       LS_DISCLOSURE_CLOSED, LS_DISCLOSURE_OPEN, LS_STRING, LS_NAMED /* @counter-style */, LS_SYMBOLS };
enum { BX_BORDER, BX_PADDING, BX_CONTENT, BX_TEXT };
enum { EM_NONE, EM_DOT, EM_CIRCLE, EM_DOUBLE_CIRCLE, EM_TRIANGLE, EM_SESAME, EM_STRING };
enum { CT_NORMAL, CT_INLINE, CT_SIZE };

typedef struct CssVar CssVar;
struct CssVar {
    const char *name;
    const struct CssTok *v;
    int n;
    const CssVar *next;
};

typedef struct Style {
    /* ---- inherited ---- */
    const CssVar *vars;
    CssList font_family;      /* const char * */
    float font_size;
    int font_weight;
    u8 font_italic, font_caps, font_kerning, no_liga; /* no_liga: bits of k_ligatures */
    u8 var_numeric, var_position;
    u16 var_east_asian;       /* bits, in the order of their keywords */
    CssList font_features;    /* CssFeature */
    CssColor color, text_fill;
    CssLen line_height;       /* L_NORMAL, L_FR = factor of the font size, or pixels */
    float line_factor;        /* -rida-line-factor: multiplies a normal line height */
    float line_min;           /* -rida-line-min */
    CssLen letter_spacing, word_spacing;
    CssIndent text_indent;
    u8 text_align, text_align_last, text_transform, white_space, overflow_wrap, word_break, line_strict, hyphens;
    u8 direction, writing_mode, text_orientation, combine_upright;
    u8 visibility, list_inside, border_collapse, caption_bottom, empty_cells_hide, ruby_under;
    u8 emphasis_under, math_variant; /* math_variant: no property, see layout/mathtree.c */
    CssEmphasis text_emphasis;
    CssColor emphasis_color;
    CssListType list_type;
    CssImage list_image;
    CssList quotes;           /* const char *, pairs; n = -1: automatic */
    CssLen border_spacing[2];
    int orphans, widows;
    CssLen tab_size;          /* L_FR = number of spaces */
    CssList tab_stops;        /* CssTab */
    CssList text_shadow;      /* CssShadow */
    CssPaint fill, stroke;
    u8 fill_evenodd, clip_evenodd, line_cap, line_join, text_anchor;
    float fill_opacity, stroke_opacity, miter;
    CssLen stroke_width, dash_offset;
    CssList dash;             /* CssLen */
    const char *marker[3];    /* start, mid, end */
    u8 stroke_first, dominant_baseline, filter_srgb;
    char inherited_end;

    /* ---- not inherited ---- */
    u8 display, position, flt, clear, box_sizing, overflow_x, overflow_y, table_fixed;
    CssLen inset[4], width, height, min_width, min_height, max_width, max_height;
    CssLen margin[4], padding[4], border_width[4];
    u8 border_style[4];
    CssColor border_color[4];
    CssPair radius[4];
    CssColor background;
    CssList bg_image, bg_pos, bg_size, bg_repeat, bg_origin, bg_clip; /* CssImage, CssPair, CssPair, CssRepeat, u8, u8 */
    CssList box_shadow;
    CssLen outline_width, outline_offset;
    u8 outline_style;
    CssColor outline_color;
    float opacity;
    CssList transform;        /* CssTransform */
    CssLen transform_origin[2];
    CssZ z_index;
    CssVAlign vertical_align;
    u8 unicode_bidi;
    u8 deco_line, deco_style, blend;
    CssColor deco_color;
    CssLen deco_thickness, underline_offset;
    CssList content;          /* CssContent; n = -1: normal, 0 = none */
    CssList counter_reset, counter_increment, counter_set;
    u8 object_fit;
    CssLen object_pos[2];
    float aspect;             /* 0 = auto */
    u8 break_before, break_after, break_inside;
    int column_count;         /* 0 = auto */
    CssLen column_width, gap[2]; /* gap: row, column */
    CssLen rule_width;
    u8 rule_style, column_span_all, column_fill_auto;
    CssColor rule_color;
    u8 flex_direction, flex_wrap, align_items, align_self, align_content, justify_content, justify_items, justify_self;
    float flex_grow, flex_shrink;
    CssLen flex_basis;
    int order;
    CssList grid_columns, grid_rows, grid_auto_columns, grid_auto_rows; /* CssTrack */
    CssList grid_areas;       /* const char *, one string per row */
    u8 grid_flow_column, grid_dense;
    CssGridLine grid_line[4]; /* row-start, column-start, row-end, column-end */
    float initial_letter;
    /* SVG */
    CssList container_name;   /* const char * */
    u8 container_type;
    CssColor stop_color, flood_color, lighting_color;
    float stop_opacity, flood_opacity;
    CssVAlign baseline_shift;
    u8 fixed_stroke, mask_alpha, transform_fill_box;
    const CssShape *clip_path, *shape_outside;
    CssLen shape_margin;
    float shape_threshold;
    CssList filter;           /* CssFilter */
    CssList mask_image, mask_pos, mask_size, mask_repeat, mask_origin, mask_clip; /* as those of the background */
    u8 mask_mode, mask_composite;
    CssList border_image;     /* CssImage */
    const CssSides *bi_slice, *bi_width, *bi_outset;
    CssRepeat bi_repeat;
    u8 turned, orient;        /* OR_*: the sides above were renamed for vertical text (layout/turn.c) */
    const struct Style *upright; /* as it was before, for painting; NULL = this one */
} Style;

typedef struct Pseudos {
    Style *v[6]; /* indexed by CssPseudo */
} Pseudos;

#endif
