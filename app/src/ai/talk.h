/*
 * Conversations between the reader and an agent about places of a document. One
 * can be opened by either of them, and one without messages is only a mark.
 *
 * They are kept in companion/, a file for each document, apart from the
 * reader's own highlights and notes. UI thread only, but for talk_news.
 */
#ifndef APP_AI_TALK_H
#define APP_AI_TALK_H

#include "kit/base.h"
#include "library/books.h"
#include "rida/extension.h"

#include <wchar.h>

typedef enum { TALK_PAGE, TALK_TEXT, TALK_REGION } TalkKind;

typedef struct TalkMessage {
    int id;        /* grows with each one, in any document */
    char *who;     /* the agent; NULL = the reader */
    char *text;
    char *options; /* answers to choose from, separated by '|'; NULL = none */
    char *source;  /* a passage it leads to, with a click; NULL = none */
    int page, a, b; /* where that is, as in Highlight */
    u64 time;
    int given;     /* of the reader: an agent has got it. Not saved */
} TalkMessage;

typedef struct Talk {
    int id;
    TalkKind kind;
    char *who;     /* who opened it; NULL = the reader */
    char *quote;   /* the text it is about, if there is */
    int color;     /* of talk_colors */
    int page_a, a, page_b, b; /* as in Highlight; for the other kinds only page_a */
    RidaAnchor at; /* of a region: its corner */
    float w, h;    /* and its size, in units of the page when it was made */
    int unread;
    Highlight spot; /* where the text is in the present layout; kept by the reading view */
    TalkMessage *v;
    int n, cap;
} Talk;

#define TALK_COLORS 5
extern const u32 talk_colors[TALK_COLORS];
extern const char *const talk_color_names[TALK_COLORS];

void talk_moved(const wchar_t *from, const wchar_t *to); /* the document was renamed */
void talk_follow(const wchar_t *path); /* those of this document from now on; NULL = none */
void talk_step(void);                  /* every frame: saves a while after a change */
void talk_save_now(void);              /* when closing */
int talk_count(void);
Talk *talk_at(int i); /* by page */
Talk *talk_find(int id);
/* A copy of `place` (its place, quote and colour) without messages. */
Talk *talk_new(const Talk *place, const char *who);
TalkMessage *talk_say(Talk *t, const char *who, const char *text, const char *options);
void talk_say_again(TalkMessage *m, const char *text, const char *options); /* instead of what it said */
void talk_remove(int id);
int talk_bring_back(void); /* the last one removed */
int talk_remove_marks_of_agents(void); /* those where the reader has not written; how many */
void talk_changed(void);
/* The question that waits for an answer, NULL if there is none. */
TalkMessage *talk_waiting(const Talk *t);

int talk_taken(void); /* an agent has got a question that it has not answered */

void talk_news_again(void);

/* The newest question that an agent has not got twice, 0 = none. Got once and not
 * answered, it is given again to whoever listens: it may have been lost. */
extern volatile long talk_news;

#endif
