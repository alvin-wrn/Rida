/*
 * Regular expressions over UTF-8. Every alternative advances at the same time,
 * so the time grows with the text and never explodes, whatever the expression.
 *
 * . [a-z] [^a-z] \d \w \s \b (and \D \W \S \B)   ( ) (?: ) (?<name> ) |
 * ^ $ * + ? {2} {2,} {2,5}, and each of them followed by ? to take the least
 *
 * No references to a group inside the expression, and no looking around.
 */
#ifndef KIT_REGEX_H
#define KIT_REGEX_H

#define K_REGEX_GROUPS 10

typedef struct KRegex KRegex;

/* NULL if it is not valid. */
KRegex *k_regex_new(const char *pattern, int ignore_case);
void k_regex_free(KRegex *r);
/* First match, starting as early as possible. at[2 * g] and at[2 * g + 1] are the
 * bytes where group g starts and ends, -1 if it took no part; 0 is all of it. */
int k_regex_find(const KRegex *r, const char *s, int at[2 * K_REGEX_GROUPS]);

#endif
