/* What an agent is told, and what it does. The questions come from a thread of
 * a server. */
#ifndef APP_AI_SHARE_H
#define APP_AI_SHARE_H

#include "doc/document.h"
#include "doc/pagetext.h"
#include "kit/io.h"

#define PART_NO_PAGE -1

typedef enum { LATER_NOTHING, LATER_TEXT, LATER_DOCUMENT, LATER_FIND, LATER_PAGE, LATER_SCREEN } Later;

/* A text of the document that was quoted, found before acting on it. */
typedef struct Found {
    Document *doc;
    LONG epoch;
    int page, a, b; /* as in Highlight */
    int times;      /* that it is in that page */
    char *text;
} Found;

typedef struct Share {
    const char *tool;
    const KJson *args;
    char client[80];

    int waited;   /* 0, or for those that wait: 1 = nothing new, 2 = there is */
    int last;     /* there will be no other try: answer with what there is */
    Found found;
    int (*alive)(void *); /* whoever asked is still there */
    void *user;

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
void share_look(Share *s, KBuf *b);
int share_reading(void);        /* the document is in front */
int share_page(Share *s);       /* argument `page`, from 0; -1 and an error */
void share_hold(Share *s, Later what, int page);
const PageText *share_text_of(Share *s, int page); /* NULL: try again */
void share_loading(Share *s);
void share_area(KBuf *b, float x, float y, float w, float h, float page_w, float page_h); /* [left, top, width, height] in percent */
void share_region(Share *s, KBuf *b, int page, float x, float y, float w, float h);

/* share_part.c: UI thread */
int share_part(Share *s);       /* 0 if the tool is not one of these */
void share_seek(Share *s);      /* gets ready what share_find_quote needs */
void share_talking(Share *s);   /* in waited: something is being read aloud */

/* any thread */
long share_moment(void);        /* grows whenever there is something new */
void share_finish(Share *s);    /* what was left for later */
int share_picture(Share *s);    /* picture.c: fills image */

/* share_args.c: any thread */
void share_quote(KBuf *b, const char *s);
int share_check(Share *s);      /* 0 and an error if the arguments are not right */
void share_refuse(Share *s, const char *code, const char *message);
int share_given(const KJson *args, const char *name); /* null is as nothing */
int share_yes(const KJson *args, const char *name, int otherwise);

/* share_text.c: in the thread that asked */
void share_find_quote(Share *s);
void share_find(Share *s);
void share_document(Share *s);

#endif
