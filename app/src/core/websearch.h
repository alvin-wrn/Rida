/*
 * Searching the web for the selected text: where, and with which words. A rule
 * writes the question ("what does $1 mean?") and may have a regular expression
 * that says for which texts it is and which part of them it takes.
 */
#ifndef APP_WEBSEARCH_H
#define APP_WEBSEARCH_H

#define WEB_RULES 24

typedef struct WebRule {
    char name[64];
    char pattern[256]; /* "" = any text */
    char query[256];   /* $0 the whole text, $1..$9 the groups; without a pattern $1 is the text too */
    char site[256];    /* "" = the usual engine; otherwise an address like those of the engines */
    int automatic;     /* used by itself when it fits, instead of searching as is */
} WebRule;

typedef struct WebEngine { const char *name, *url; } WebEngine; /* %s in the address is the text */
int web_engines(const WebEngine **v);
const char *web_engine(void); /* its address, one of those or the reader's own */
void web_engine_set(const char *url);
int web_address_valid(const char *url);
/* "DuckDuckGo", or the site of an address that is not one of ours. */
void web_site_name(const char *url, char *out, int size);

/* The rules may be written to directly; web_rules_changed keeps them. */
WebRule *web_rules(int *n);
WebRule *web_rule_add(void); /* NULL if there are too many */
void web_rule_remove(int i);
void web_rules_changed(void);
int web_rule_valid(const WebRule *r); /* whether its expression can be understood */

/* What would be searched, NULL if the rule is not for this text. r NULL = as is. */
char *web_question(const WebRule *r, const char *text);
/* The rule that is used by itself for this text, or NULL. */
const WebRule *web_rule_for(const char *text);
int web_open(const WebRule *r, const char *text);

#endif
