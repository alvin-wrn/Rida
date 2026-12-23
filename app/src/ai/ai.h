/*
 * AI Mode: an agent can follow what is being read. Off until the reader turns it on.
 *
 * The agent starts `Rida.exe --mcp`, which speaks MCP by its standard input and
 * output (mcp.c). That process asks the app through a named pipe (server.c) that
 * only this user can open and only exists while the mode is on: no port is
 * opened. Nothing can be changed from there, only seen.
 */
#ifndef APP_AI_H
#define APP_AI_H

#include "kit/base.h"

int ai_on(void);
void ai_set(int on);
void ai_start(void); /* with the app, if it was left on */
void ai_step(void);  /* every frame, when everything is drawn */
/* The last agent that asked, NULL = none yet. *busy: it has just done so. */
const char *ai_guest(int *busy);
/* How to connect one: a command for the terminal, or the JSON other programs want. */
void ai_connection(KBuf *out, int json);

int ai_bridge(void); /* the whole of `--mcp`: returns the exit code */

#endif
