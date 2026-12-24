/* The arguments of the tools, and the answers that say no. Any thread. */
#include "ai/tell.h"

#include <math.h>
#include <stdio.h>

/* As k_json_quote, but the ends of line take two letters and not six: whoever
 * reads this pays for each one. */
void share_quote(KBuf *b, const char *s) {
    k_buf_byte(b, '"');
    for (; *s; s++) {
        u8 c = (u8)*s;
        if (c == '"' || c == '\\') k_buf_byte(b, '\\'), k_buf_byte(b, c);
        else if (c == '\n') k_buf_str(b, "\\n");
        else if (c == '\t') k_buf_str(b, "\\t");
        else if (c < 32) k_buf_fmt(b, "\\u%04x", c);
        else k_buf_byte(b, c);
    }
    k_buf_byte(b, '"');
}

void share_refuse(Share *s, const char *code, const char *message) {
    KBuf *b = &s->text;
    b->len = 0;
    k_buf_byte(b, '{');
    text(b, "error", code);
    text(b, "message", message);
    k_buf_byte(b, '}');
    s->error = 1;
    s->part_of = 0;
}

int share_yes(const KJson *args, const char *name, int otherwise) {
    const KJson *j = k_json_get(args, name);
    return j && j->type == K_JSON_BOOL ? j->num != 0 : otherwise;
}

static int list_of(const KJson *a, KJsonType type, int least, int most) {
    int n = 0;
    if (a->type != K_JSON_ARRAY) return 0;
    for (const KJson *e = a->child; e; e = e->next, n++)
        if (e->type != type || (type == K_JSON_STRING && (!*e->str || strlen(e->str) > 120 || strchr(e->str, '|')))) return 0;
    return n >= least && n <= most;
}

/* [left, top, width, height] inside the page */
static int area_of(const KJson *a) {
    double v[4];
    int n = 0;
    if (!list_of(a, K_JSON_NUMBER, 4, 4)) return 0;
    for (const KJson *e = a->child; e; e = e->next) v[n++] = e->num;
    return v[0] >= 0 && v[1] >= 0 && v[2] > 0 && v[3] > 0 && v[0] + v[2] <= 100.5 && v[1] + v[3] <= 100.5;
}

/* All that can be passed. In a choice, `words` are separated by spaces; "" is any
 * text, "?" yes or no, "#" an area and "[" the answers to choose from. */
static const struct { const char *tool, *name, *words; double least, most; } known[] = {
    {"read_text", "what", " page document visible paragraph selection region ", 0, 0},
    {"read_text", "page", NULL, 1, 1e9},
    {"read_text", "offset", NULL, 0, 1e9},
    {"see", "what", " pointer region screen page ", 0, 0},
    {"see", "page", NULL, 1, 1e9},
    {"see", "conversation", NULL, 1, 2e9},
    {"find", "query", "", 0, 0},
    {"find", "page", NULL, 1, 1e9},
    {"notes", "offset", NULL, 0, 1e9},
    {"conversations", "offset", NULL, 0, 1e9},
    {"conversations", "conversation", NULL, 1, 2e9},
    {"listen", "seconds", NULL, 1, 600},
    {"listen", "changes", "?", 0, 0},
    {"listen", "since", NULL, 0, 2e9},
    {"reply", "conversation", NULL, 1, 2e9},
    {"reply", "text", "", 0, 0},
    {"reply", "options", "[", 0, 0},
    {"reply", "aloud", "?", 0, 0},
    {"reply", "language", "", 0, 0},
    {"mark", "language", "", 0, 0},
    {"reply", "replace", "?", 0, 0},
    {"reply", "quote", "", 0, 0},
    {"reply", "until", "", 0, 0},
    {"reply", "which", NULL, 1, 1e6},
    {"reply", "page", NULL, 1, 1e9},
    {"mark", "quote", "", 0, 0},
    {"mark", "until", "", 0, 0},
    {"mark", "which", NULL, 1, 1e6},
    {"mark", "page", NULL, 1, 1e9},
    {"mark", "area", "#", 0, 0},
    {"mark", "text", "", 0, 0},
    {"mark", "color", " violet yellow green blue pink ", 0, 0},
    {"mark", "options", "[", 0, 0},
    {"mark", "aloud", "?", 0, 0},
    {"remove", "conversation", NULL, 1, 2e9},
    {"go_to", "quote", "", 0, 0},
    {"go_to", "until", "", 0, 0},
    {"go_to", "which", NULL, 1, 1e6},
    {"go_to", "page", NULL, 1, 1e9},
    {"go_to", "conversation", NULL, 1, 2e9},
    {"speak", "text", "", 0, 0},
    {"speak", "quote", "", 0, 0},
    {"speak", "until", "", 0, 0},
    {"speak", "which", NULL, 1, 1e6},
    {"speak", "page", NULL, 1, 1e9},
    {"speak", "language", "", 0, 0},
    {"speak", "stop", "?", 0, 0},
    {"speak", "wait", "?", 0, 0},
    {"contents", "offset", NULL, 0, 1e9},
    {"library", "query", "", 0, 0},
    {"library", "offset", NULL, 0, 1e9},
    {"library", "limit", NULL, 1, 200},
    {"wait_for_change", "since", NULL, 0, 2e9},
    {"wait_for_change", "seconds", NULL, 1, 600},
};

int share_given(const KJson *args, const char *name) {
    const KJson *j = k_json_get(args, name);
    return j && j->type != K_JSON_NULL;
}

int share_check(Share *s) {
    char t[300];
    for (const KJson *a = s->args ? s->args->child : NULL; a; a = a->next) {
        int k = 0;
        while (k < K_COUNT(known) && (strcmp(known[k].tool, s->tool) || strcmp(known[k].name, a->key))) k++;
        if (k == K_COUNT(known)) {
            snprintf(t, sizeof(t), "`%.40s` has no argument called `%.60s`. Nothing was done.", s->tool, a->key);
        } else if (a->type == K_JSON_NULL) {
            continue;
        } else if (!known[k].words) {
            if (a->type == K_JSON_NUMBER && a->num >= known[k].least && a->num <= known[k].most && a->num == floor(a->num)) continue;
            snprintf(t, sizeof(t), "`%s` has to be a whole number from %.0f to %.0f, without quotes.", a->key, known[k].least, known[k].most);
        } else if (strchr("?#[", *known[k].words) && *known[k].words) {
            char c = *known[k].words;
            if (c == '?' ? a->type == K_JSON_BOOL : c == '#' ? area_of(a) : list_of(a, K_JSON_STRING, 1, 4)) continue;
            snprintf(t, sizeof(t), c == '?' ? "`%s` has to be true or false, without quotes."
                     : c == '#' ? "`%s` has to be [left, top, width, height] in percent of the page, inside it: such as [10, 25.5, 80, 30]."
                                : "`%s` has to be a list of 1 to 4 short texts, without the character |.", a->key);
        } else {
            char w[80];
            snprintf(w, sizeof(w), " %.70s ", a->type == K_JSON_STRING ? a->str : "?");
            if (a->type == K_JSON_STRING && (!*known[k].words || (*a->str && !strchr(a->str, ' ') && strstr(known[k].words, w)))) continue;
            snprintf(t, sizeof(t), *known[k].words ? "`%s` has to be one of these words:%s" : "`%s` has to be a text.%s", a->key, known[k].words);
        }
        share_refuse(s, "bad_argument", t);
        return 0;
    }
    int reads = !strcmp(s->tool, "read_text"), sees = !strcmp(s->tool, "see");
    const char *what = k_json_str(s->args, "what", reads ? "page" : "pointer");
    if (reads && !strcmp(what, "document")) {
        if (k_json_num(s->args, "offset", 0) == 0) return 1;
        share_refuse(s, "bad_argument", "what=document goes on with `page`, not with `offset`.");
        return 0;
    }
    if (sees && share_given(s->args, "conversation") && strcmp(what, "region")) {
        share_refuse(s, "bad_argument", "`conversation` only goes with what=region.");
        return 0;
    }
    if ((share_given(s->args, "until") || share_given(s->args, "which")) && !*k_json_str(s->args, "quote", "")) {
        share_refuse(s, "bad_argument", "`until` and `which` go with `quote`. Nothing was done.");
        return 0;
    }
    if ((reads || sees) && k_json_num(s->args, "page", 0) != 0 && strcmp(what, "page")) {
        share_refuse(s, "bad_argument", "`page` only goes with what=page or, in `read_text`, what=document.");
        return 0;
    }
    return 1;
}
