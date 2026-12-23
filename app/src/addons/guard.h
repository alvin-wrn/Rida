/*
 * Extensions run on the thread of the interface, so one that takes long there
 * holds the window. This measures every call, says who is slow, and if one never
 * returns offers to close and to start without it.
 */
#ifndef APP_GUARD_H
#define APP_GUARD_H

#include "kit/base.h"

typedef struct GuardCall { const char *id; u64 since; } GuardCall;

/* Around everything an extension is asked to do. `id` must live forever. */
GuardCall guard_enter(const char *id);
void guard_leave(GuardCall before);

/* Before starting them: turns off the one that did not let the app go on last
 * time, and begins to watch. */
void guard_start(void);
/* The longest it has held the window, in ms; 0 = nothing worth mentioning. */
int guard_worst(const char *id);

#endif
