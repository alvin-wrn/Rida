/* From a question to its answer, whichever way it came. Threads of the servers. */
#ifndef APP_AI_SERVE_H
#define APP_AI_SERVE_H

#include "ai/share.h"

/* Fills s->text and, perhaps, s->image. `alive` tells if whoever asked is still
 * there, to stop waiting for them. serve_free afterwards. */
void serve(Share *s, const char *client, const char *tool, const KJson *args, int (*alive)(void *), void *user);
void serve_free(Share *s);

/* mcp.c: one message of the protocol; nothing is added to out if it needs no
 * answer. `call` gives the result of tools/call, or NULL if the app is not there. */
typedef char *(*McpCall)(void *user, const char *line, const KJson *params);
void mcp_message(const char *line, size_t n, char client[80], McpCall call, void *user, KBuf *out);
void mcp_result(KBuf *b, const Share *s);
int mcp_guide(KBuf *out); /* docs/ai-mode-reference.md */
int mcp_has_tool(const char *name);

/* http.c */
void http_start(void);
void http_stop(void);
int http_busy(void); /* it is open, or still closing */
int http_port(void); /* 0 = it is not open */

#endif
