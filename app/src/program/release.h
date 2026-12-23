/*
 * A published version of the program, and how its file takes the place of the one
 * in use. Nothing of the interface here: tests/program_test.c checks it.
 */
#ifndef APP_RELEASE_H
#define APP_RELEASE_H

#include "kit/base.h"

/* app.json, which .github/workflows/release.yml writes beside each Rida.exe. */
typedef struct Release {
    char version[32]; /* digits and dots only: it becomes part of a file name */
    char url[512], sha256[65];
} Release;

int release_parse(Release *r, const char *text, size_t n); /* 0 = it is not right */

/* The file is that one: right size apart, only its hash counts. */
int release_is(const char *sha256, const void *data, size_t n);
int release_is_file(const char *sha256, const wchar_t *path);

/* Windows does not let a program in use be written or deleted, but it does let it
 * be renamed: it becomes "<exe>.<version>.old", and the new one gets its name.
 * version: that of the file that is there now. If anything fails, everything is
 * left as it was and 0 is returned. */
int release_place(const wchar_t *exe, const char *version, const void *data, size_t n);

/* Deletes what release_place left, once nobody uses it. */
void release_clean(const wchar_t *exe);

#endif
