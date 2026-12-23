/* What an agent is told. The questions come from a thread of the server. */
#ifndef APP_AI_SHARE_H
#define APP_AI_SHARE_H

#include "doc/document.h"
#include "kit/io.h"

#define PART_NO_PAGE -1

typedef enum { LATER_NOTHING, LATER_TEXT, LATER_PAGE, LATER_SCREEN } Later;

typedef struct Share {
    const char *tool;
    const KJson *args;
    char client[80];

    int waited;   /* 0, or for wait_for_change: 1 = nothing new, 2 = there is */
    int last;     /* there will be no other try: answer with what there is */

    KBuf text;
    int error;
    int part_of;  /* text is plain, and a part of it is given: 1 + the page, or
                     PART_NO_PAGE */
    int again;    /* the text of the page is being read: ask in a moment */
    Later later;  /* the rest is slow and goes on in the thread that asked */
    Document *doc;
    LONG epoch;
    int page;
    u32 paper;
    float x, y, w, h;       /* part of the page to be drawn, in its units */
    float mark_x, mark_y;   /* where the pointer is, in the same units; or, for the
                               screen, in pixels of the window. < 0 = nowhere */
    const char *view;       /* what the picture is of, as it was asked for */
    int pw, ph;             /* its size, and where the ring is in it; -1 = nowhere */
    int ring_x, ring_y;
    float full_w, full_h;   /* the whole page */
    u8 *image;
    size_t nimage;
    int jpeg;
} Share;

/* UI thread */
void share_answer(Share *s);
void share_track(void); /* where the pointer is and what has changed */
void share_library_look(KBuf *b);
int share_library_state(void); /* another number, another thing to look at */
void share_library_list(Share *s);

/* any thread */
void share_quote(KBuf *b, const char *s);
int share_check(Share *s);      /* 0 and an error if the arguments are not right */
void share_refuse(Share *s, const char *code, const char *message);
long share_moment(void);        /* grows whenever there is something new */
void share_finish(Share *s);    /* what was left for later */
int share_picture(Share *s);    /* picture.c: fills image */

#endif
