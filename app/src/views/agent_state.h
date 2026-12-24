/* What the agent is doing, told in the same way wherever it is told. */
#ifndef APP_AGENT_STATE_H
#define APP_AGENT_STATE_H

#include "ai/talk.h"
#include "ui/ui.h"

/* Three dots that bounce, one after another: somebody is thinking. */
void agent_dots(R r, float size, u32 color);
int agent_thinks(const Talk *t); /* it has got the question of this conversation, and is at it */
int agent_here(void);           /* connected: it gets, or has got, what is asked */
const char *agent_says(void);    /* what it is doing, in a few words */
void agent_presence(R r);        /* the same with a sign before it */

/* What comes after the last message, while there is no answer: the dots, or why
 * they are not there. Returns the height, 0 = nothing; draw 0: only that. */
float agent_tail(const Talk *t, const char *who, R r, int draw);

#endif
