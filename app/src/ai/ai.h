/*
 * AI Mode: an agent follows what is being read and, if the reader wants, takes
 * part. Off until it is turned on.
 *
 * There are two ways in, with the same tools:
 * - http.c: a server in 127.0.0.1, with a password that the reader gives to the
 *   agent.
 * - `Rida.exe --mcp` (mcp.c), for programs with MCP servers, which asks the app
 *   through a named pipe that only this user can open (server.c).
 */
#ifndef APP_AI_H
#define APP_AI_H

#include "kit/base.h"

typedef enum { AI_OFF, AI_LOOK, AI_PART } AiLevel; /* AI_PART: look, and take part */

int ai_on(void);
AiLevel ai_level(void);
void ai_set(AiLevel level);
void ai_start(void); /* with the app, if it was left on */
void ai_stop(void);  /* with the app: whoever waits is told, and nothing is left open */
int ai_ending(void);
void ai_step(void);  /* every frame, when everything is drawn */
/* The last agent that asked, NULL = none yet. *busy: it has just done so. */
const char *ai_guest(int *busy);

/* FOLLOWING: it waits to see where the reader goes, and questions do not reach it. */
typedef enum { AGENT_NONE, AGENT_AWAY, AGENT_THINKING, AGENT_FOLLOWING, AGENT_LISTENING } Agent;
Agent ai_agent(void); /* what the last one is doing. UI thread */

const char *ai_password(void);
void ai_new_password(void); /* those who had the old one are out */
long ai_pass(void); /* another number: what was allowed before no longer is */
void ai_address(char *out, size_t n); /* http://127.0.0.1:PORT; "" if it could not be opened */
void ai_prompt(KBuf *out); /* what to paste to an agent for it to know what to do */
/* How to connect by MCP: a command for the terminal of Claude Code, the JSON that
 * most programs want, or the TOML of Codex and the app of ChatGPT. */
typedef enum { CONNECT_COMMAND, CONNECT_JSON, CONNECT_TOML } AiConnection;
void ai_connection(KBuf *out, AiConnection how);

int ai_bridge(void); /* the whole of `--mcp`: returns the exit code */

#endif
