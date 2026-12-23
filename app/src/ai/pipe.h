/* The pipe between the app and `--mcp`. A message is its length and its bytes. */
#ifndef APP_AI_PIPE_H
#define APP_AI_PIPE_H

#include "kit/base.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define PIPE_MOST (64u << 20)

void pipe_name(wchar_t *out, size_t n); /* one for each data folder */
int pipe_write(HANDLE h, const void *data, size_t n);
char *pipe_read(HANDLE h, size_t *n); /* ends in 0; NULL if it could not; k_free */

#endif
