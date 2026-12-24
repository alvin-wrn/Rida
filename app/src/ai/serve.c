#include "ai/serve.h"

#include "ai/ai.h"
#include "ai/mcp_tools.h"
#include "ai/talk.h"
#include "core/jobs.h"
#include "core/log.h"
#include "ui/ui.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>

#define TRIES 40
#define BUSY 2500       /* ms that the mark glows */
#define THINKS 30000    /* ms since it last asked for something that it is taken to be at work */
#define ANSWERS 300000  /* the same, when it has a question to answer */
#define BETWEEN 15000   /* from one listening to the next, when nothing came */

static char guest[80];
static volatile LONG listening, following;
static volatile LONG64 guest_at, heard_at; /* heard_at: it listened until the time went by; 0 = it has done something since */

const char *ai_guest(int *busy) {
    *busy = *guest && GetTickCount64() - (ULONGLONG)guest_at < BUSY;
    return *guest ? guest : NULL;
}

Agent ai_agent(void) {
    if (!ai_on() || !*guest) return AGENT_NONE;
    ULONGLONG now = GetTickCount64(), heard = (ULONGLONG)heard_at;
    if (listening > 0 || (heard && now - heard < BETWEEN)) return AGENT_LISTENING;
    if (following > 0) return AGENT_FOLLOWING;
    return !heard && now - (ULONGLONG)guest_at < (talk_taken() ? ANSWERS : THINKS) ? AGENT_THINKING : AGENT_AWAY;
}

/* ---- in the UI thread ---- */

typedef struct Question { Share *s; void (*fn)(Share *); HANDLE done; } Question;

static void on_ui(void *arg) {
    Question *q = arg;
    if (strcmp(guest, q->s->client)) app_log("AI Mode: %s is asking", q->s->client);
    k_strlcpy(guest, q->s->client, sizeof(guest));
    guest_at = (LONG64)GetTickCount64();
    heard_at = 0;
    q->fn(q->s);
    ui_redraw();
    SetEvent(q->done); /* q is gone from here on */
}

static void ask_ui(Share *s, void (*fn)(Share *)) {
    Question q = {s, fn, CreateEventW(NULL, TRUE, FALSE, NULL)};
    ui_post(on_ui, &q);
    WaitForSingleObject(q.done, INFINITE); /* it points to the stack of this thread */
    CloseHandle(q.done);
}

static void redraw(void *none) { (void)none, ui_redraw(); }
static void greet(Share *s) { (void)s; }

/* ---- waiting ---- */

/* 2 = something is new, 1 = the time went by */
static int wait_for(Share *s, int listen) {
    long since = (long)k_json_num(s->args, "since", (double)share_moment());
    int changes = !listen || share_yes(s->args, "changes", 0), found = 0;
    ULONGLONG end = GetTickCount64() + (ULONGLONG)(k_json_num(s->args, "seconds", listen ? 50 : 20) * 1000);
    ask_ui(s, greet);
    InterlockedIncrement(listen ? &listening : &following);
    ui_post(redraw, NULL);
    while (!found && ai_on() && (!s->alive || s->alive(s->user)) && GetTickCount64() < end) {
        if ((listen && talk_news) || (changes && share_moment() != since)) found = 1;
        else Sleep(80);
    }
    InterlockedDecrement(listen ? &listening : &following);
    guest_at = (LONG64)GetTickCount64();
    ui_post(redraw, NULL);
    return found ? 2 : 1;
}

/* Until it has been read aloud, or the person asks something. */
static void hear(Share *s) {
    ULONGLONG end = GetTickCount64() + 600000;
    do {
        Sleep(150);
        ask_ui(s, share_talking);
    } while (s->waited && !talk_news && ai_on() && (!s->alive || s->alive(s->user)) && GetTickCount64() < end);
    KBuf b = {0};
    char *t = k_buf_cstr(&s->text), *at = strstr(t, "null"); /* finished, which goes before any other */
    if (!at) return;
    *at = 0;
    k_buf_fmt(&b, "%s%s%s", t, s->waited ? "false" : "true", at + 4);
    k_buf_free(&s->text);
    s->text = b;
}

/* ---- */

static void clear(Share *s) {
    if (s->doc) document_release_later(s->doc);
    k_buf_free(&s->text);
    k_free(s->image);
    s->doc = NULL, s->image = NULL;
    s->nimage = 0;
    s->error = s->part_of = s->again = s->jpeg = 0;
    s->later = LATER_NOTHING;
    s->x = s->y = 0;
}

void serve_free(Share *s) {
    clear(s);
    if (s->found.doc) document_release_later(s->found.doc);
    k_free(s->found.text);
    memset(&s->found, 0, sizeof(s->found));
}

/* `why` is for when it is not that the app closes. */
static void gone(Share *s, const char *why) {
    clear(s);
    share_refuse(s, "unavailable", ai_ending() ? "The person has closed R\xC4\xAB" "d\xC4\x81, so the reading ends here. Stop listening, and close what you opened for it, such as commands in the background or a server of your own." : why);
}

static int takes_part(const char *tool) {
    char start[80];
    snprintf(start, sizeof(start), "{\"name\":\"%.60s\",", tool);
    for (int i = 0; i < tool_count; i++)
        if (!strncmp(tools[i], start, strlen(start))) return i >= tool_first_part;
    return 0;
}

static void serve_it(Share *s, const char *client, const char *tool, const KJson *args, int (*alive)(void *), void *user) {
    memset(s, 0, sizeof(*s));
    s->tool = tool, s->args = args, s->alive = alive, s->user = user;
    k_strlcpy(s->client, *client ? client : "Agent", sizeof(s->client));
    if (!mcp_has_tool(tool)) {
        share_refuse(s, "not_found", "There is no such tool.");
        return;
    }
    if (!share_check(s)) return;
    if (takes_part(tool) && ai_level() == AI_LOOK) {
        share_refuse(s, "look_only", "The person lets you look, but not take part. Say it in your own chat instead, or ask them to choose \"Take part\" in Settings > AI Mode.");
        return;
    }
    if (!strcmp(tool, "listen")) s->waited = wait_for(s, 1);
    else if (!strcmp(tool, "wait_for_change")) s->waited = wait_for(s, 0);
    if (ai_on() && share_given(args, "quote")) {
        ask_ui(s, share_seek);
        if (!s->error) share_find_quote(s);
        if (s->error) return;
    }
    for (int i = 0; i < TRIES && ai_on() && (ai_level() == AI_PART || !takes_part(tool)); i++) { /* the text of a page may take a moment to be read */
        clear(s);
        s->last = i == TRIES - 1;
        ask_ui(s, share_answer);
        if (!s->again || s->last) {
            share_finish(s);
            if (!s->error && !strcmp(tool, "speak") && share_yes(args, "wait", 0)) hear(s);
            return;
        }
        Sleep(70);
    }
    gone(s, "The person has just turned AI Mode off. Do not insist: tell them that you can no longer see what they read.");
}

/* What was found out while it was allowed is not given once it is not. */
void serve(Share *s, const char *client, const char *tool, const KJson *args, int (*alive)(void *), void *user) {
    long pass = ai_pass();
    serve_it(s, client, tool, args, alive, user);
    if (s->waited == 1 && !strcmp(tool, "listen") && (!alive || alive(user))) { /* it will surely come back at once */
        heard_at = (LONG64)GetTickCount64();
        ui_post(redraw, NULL);
    }
    if (pass == ai_pass() && ai_on()) return;
    gone(s, "The person has just turned AI Mode off or renewed the password. Do not insist: tell them that you can no longer see what they read.");
}
