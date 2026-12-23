/* What a model reads on connecting. */
#ifndef APP_AI_MCP_TOOLS_H
#define APP_AI_MCP_TOOLS_H

extern const char mcp_instructions[];
extern const char welcome_look[], welcome_part[]; /* of GET /, with %ld for the port */
extern const char *const tools[]; /* those that act go last */
extern const int tool_count, tool_first_part;

#endif
