/* What layout needs to know about characters. */
#ifndef WEB_UNICODE_H
#define WEB_UNICODE_H

#include "kit/base.h"

typedef enum {
    LB_AL, LB_SP, LB_ZW, LB_GL, LB_OP, LB_CL, LB_EX, LB_NS, LB_IN, LB_QU, LB_HY, LB_BA, LB_B2, LB_SY, LB_NU, LB_ID, LB_PR, LB_PO,
    LB_CM, LB_IS
} LineClass;
LineClass web_line_class(u32 cp, int loose); /* loose: small kana may start a line */
/* Whether a line may break between two adjacent characters. */
int web_line_break(LineClass a, LineClass b, u32 ca, u32 cb);

int web_is_cjk(u32 cp);      /* ideographs, kana and full-width forms */
int web_is_upright(u32 cp);  /* stands upright in vertical text */
int web_is_combining(u32 cp);
int web_is_punct(u32 cp);    /* goes with ::first-letter */

u32 web_upper(u32 cp);
u32 web_lower(u32 cp);

typedef enum { BD_L, BD_R, BD_EN, BD_AN, BD_WS, BD_ON, BD_NSM } BidiClass;
BidiClass web_bidi_class(u32 cp);
u32 web_mirror(u32 cp);

/* Arabic letters to their joined presentation form. 0 = no such form. */
u32 web_arabic_form(u32 cp, int joins_before, int joins_after);
int web_arabic_joins(u32 cp, int after); /* can connect to the next / previous letter */

#endif
