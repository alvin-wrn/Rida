/* Conversations with an agent, over the pages: their marks, the box where they
 * are read and answered, and framing a part of a page. UI thread. */
#ifndef APP_READER_TALK_H
#define APP_READER_TALK_H

#include "ai/talk.h"
#include "views/reader_state.h"

/* where they are */
int reader_talk_region(Talk *t, int *page, R *q); /* in units of the page; 0 = not known yet */
void reader_talk_go(int id);                      /* there, and opens it */
int reader_talk_is_open(int id);
void reader_talk_came(Talk *t);                   /* an agent has made it or written in it */
void reader_show_text(int page, int a, int b);    /* as in Highlight; it shines for a moment */

/* asking */
int reader_can_ask(void);
void reader_ask(void);          /* about the selection or, without one, a region */
void reader_ask_page(void);
void reader_region_start(void); /* or stops, if it had started */
int reader_region_on(void);
int reader_region(int *page, R *q); /* what is framed, while an agent can only look */
u32 reader_region_no(void);         /* another number, another region */

/* every frame, in this order */
void reader_talk_begin(R r);
int reader_talk_mouse(const Leaf *l, int inside); /* 1: it was for them */
int reader_talk_click(TextPos p, int exact, int page, float x, float y);
void reader_talk_draw(void);
void reader_talk_end(void);

/* reader_talks.c: the list, in the side panel */
void reader_talks_draw(R r);
void reader_talk_copy(const Talk *t); /* NULL = all of them */
const char *reader_talk_flat(const char *s, char *out, size_t size); /* the start of it, in one line */

#endif
