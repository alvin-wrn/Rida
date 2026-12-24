/* What an agent does besides looking, and what the reader has written. UI thread. */
#include "ai/ai.h"
#include "ai/talk.h"
#include "ai/tell.h"
#include "core/settings.h"
#include "kit/tex.h"
#include "platform/speech.h"
#include "views/reader_layers.h"
#include "views/reader_state.h"
#include "views/reader_talk.h"
#include "views/views.h"

#include <stdio.h>

#define QUOTED 1500 /* bytes of a quote */
#define LAST 12     /* messages of a conversation */
#define ENTRIES 40
#define MOST 500    /* conversations in a document */

static void cut(KBuf *b, const char *name, const char *value, size_t most) {
    char *c = k_strdup(value ? value : "");
    size_t n = strlen(c);
    if (n > most) {
        while (most && ((u8)c[most] & 0xC0) == 0x80) most--;
        c[most] = 0;
    }
    text(b, name, c);
    k_free(c);
}

static void day(KBuf *b, const char *name, u64 time) {
    char s[16];
    int d = date_of(time);
    snprintf(s, sizeof(s), "%04d-%02d-%02d", d / 10000, d / 100 % 100, d % 100);
    text(b, name, s);
}

/* ---- conversations ---- */

/* With `most` messages, starting at `from`. */
static void conversation(Share *s, KBuf *b, Talk *t, int from, int most) {
    static const char *const about[] = {"page", "text", "region"};
    int page = t->page_a, to = K_MIN(from + most, t->n);
    R q;
    k_buf_byte(b, '{');
    whole(b, "conversation", t->id);
    yes(b, "waiting_for_you", talk_waiting(t) != NULL);
    text(b, "about", about[t->kind]);
    int found = t->kind == TALK_REGION && reader_talk_region(t, &page, &q);
    whole(b, "page", page + 1);
    cut(b, "quote", t->quote, QUOTED);
    if (found) key(b, "region"), share_region(s, b, page, q.x, q.y, q.w, q.h);
    else nothing(b, "region");
    text(b, "opened_by", t->who ? t->who : "person");
    text(b, "color", talk_color_names[t->color]);
    yes(b, "seen_by_person", !t->unread);
    whole(b, "earlier_messages", from);
    key(b, "messages");
    k_buf_byte(b, '[');
    for (int i = from; i < to; i++) {
        k_buf_str(b, i > from ? ", {" : "{");
        text(b, "by", t->v[i].who ? t->v[i].who : "person");
        text(b, "text", t->v[i].text);
        cut(b, "source", t->v[i].source, QUOTED);
        k_buf_byte(b, '}');
    }
    k_buf_str(b, "]}");
}

static void conversation_end(Share *s, KBuf *b, Talk *t) { conversation(s, b, t, K_MAX(t->n - LAST, 0), LAST); }

static void listen(Share *s) {
    KBuf *b = &s->text;
    int news = s->waited == 2 && share_yes(s->args, "changes", 0) && share_moment() != (long)k_json_num(s->args, "since", -1), some = 0, others = 0;
    k_buf_byte(b, '{');
    whole(b, "moment", share_moment());
    key(b, "questions");
    k_buf_byte(b, '[');
    for (int i = 0; i < talk_count(); i++) {
        TalkMessage *m = talk_waiting(talk_at(i));
        if (!m || m->given > 1) {
            others += talk_at(i)->n > 0;
            continue;
        }
        k_buf_str(b, some++ ? ",\n" : "\n");
        conversation_end(s, b, talk_at(i));
    }
    k_buf_byte(b, ']');
    whole(b, "other_conversations", others);
    text(b, "document", rd.doc ? rd.title : NULL);
    key(b, "look");
    if (news && !some) share_look(s, b);
    else k_buf_str(b, "null");
    k_buf_byte(b, '}');
    if (s->again && !s->last) return;
    for (int i = 0; i < talk_count(); i++) {
        TalkMessage *m = talk_waiting(talk_at(i));
        if (m) m->given++;
    }
    if (some) talk_news_again();
}

static void conversations(Share *s) {
    KBuf *b = &s->text;
    int from = (int)k_json_num(s->args, "offset", 0), to = K_MIN(from + ENTRIES, talk_count());
    if (share_given(s->args, "conversation")) { /* only that one, from its first message */
        Talk *t = talk_find((int)k_json_num(s->args, "conversation", 0));
        if (!t) {
            share_refuse(s, "no_such_conversation", "The open document has no conversation with that number. Without it, `conversations` lists those there are.");
            return;
        }
        from = K_MIN(from, t->n);
        k_buf_byte(b, '{');
        whole(b, "conversation_count", talk_count());
        key(b, "conversations");
        k_buf_byte(b, '[');
        conversation(s, b, t, from, ENTRIES);
        k_buf_byte(b, ']');
        if (from + ENTRIES < t->n) whole(b, "next_offset", from + ENTRIES);
        else nothing(b, "next_offset");
        k_buf_byte(b, '}');
        return;
    }
    k_buf_byte(b, '{');
    whole(b, "conversation_count", talk_count());
    key(b, "conversations");
    k_buf_byte(b, '[');
    for (int i = from; i < to; i++) {
        k_buf_str(b, i > from ? ",\n" : "\n");
        conversation_end(s, b, talk_at(i));
    }
    k_buf_byte(b, ']');
    if (to < talk_count()) whole(b, "next_offset", to);
    else nothing(b, "next_offset");
    k_buf_byte(b, '}');
}

/* ---- what the reader left on the pages ---- */

static void notes(Share *s) {
    static const char *const colors[] = {"yellow", "green", "blue", "pink"};
    KBuf *b = &s->text;
    const Book *k = rd.book;
    int from = (int)k_json_num(s->args, "offset", 0), to = K_MIN(from + 100, k->nhighlights);
    k_buf_byte(b, '{');
    whole(b, "highlight_count", k->nhighlights);
    key(b, "highlights");
    k_buf_byte(b, '[');
    for (int i = from; i < to; i++) {
        const Highlight *h = &k->highlights[i];
        k_buf_str(b, i > from ? ",\n{" : "\n{");
        whole(b, "page", h->page_a + 1);
        cut(b, "text", h->text, QUOTED);
        text(b, "note", h->note);
        text(b, "color", colors[h->color & 3]);
        day(b, "date", h->time);
        k_buf_byte(b, '}');
    }
    k_buf_byte(b, ']');
    if (to < k->nhighlights) whole(b, "next_offset", to);
    else nothing(b, "next_offset");
    key(b, "bookmarks");
    k_buf_byte(b, '[');
    for (int i = 0; i < k->nmarks && !from && i < 200; i++) {
        k_buf_str(b, i ? ",\n{" : "\n{");
        whole(b, "page", k->marks[i].page + 1);
        text(b, "text", k->marks[i].label);
        k_buf_byte(b, '}');
    }
    k_buf_byte(b, ']');
    text(b, "comment", k->comment);
    k_buf_byte(b, '}');
}

/* ---- acting ---- */

/* The document may have been closed, or laid out again, while the quote was
 * being looked for. */
static int stale(Share *s) {
    if (!s->found.text || (s->found.doc == rd.doc && s->found.epoch == rd.doc->epoch)) return 0;
    share_refuse(s, "document_changed", "The document was closed or laid out again meanwhile. Nothing was done. Call `look`, and try again if it still makes sense.");
    return 1;
}

static const char *words(Share *s, int needed) {
    const char *t = k_json_str(s->args, "text", "");
    if (needed && !t[strspn(t, " \r\n\t")]) share_refuse(s, "bad_argument", "`text` is needed: what you want to tell the person. Nothing was done.");
    else if (strlen(t) > 4000) share_refuse(s, "bad_argument", "`text` can have at most 4000 bytes: it is shown in a small box. Say the essential, and offer to go on. Nothing was done.");
    return t;
}

static char *options(const Share *s) {
    const KJson *l = k_json_get(s->args, "options");
    KBuf b = {0};
    for (const KJson *o = l ? l->child : NULL; o; o = o->next) k_buf_str(&b, b.len ? "|" : ""), k_buf_str(&b, o->str);
    return k_buf_cstr(&b);
}

static int aloud(Share *s, const char *what) {
    if (!share_yes(s->args, "aloud", 0) || !setting_num("ai.voice", 1) || !speech_available()) return 0;
    char *flat = markdown_flat(what);
    reader_say(flat, k_json_str(s->args, "language", ""), NULL, 0);
    k_free(flat);
    return 1;
}

static void doubtful(void *user, const char *tex, size_t n, const TexDoubt *t) {
    KBuf *b = user;
    char problem[200], *f = k_strndup(tex, n);
    if (t->broken) snprintf(problem, sizeof(problem), "It is not complete, or not valid LaTeX%s%s. The person sees its source instead of the formula.", t->what[0] ? ", near " : "", t->what);
    else snprintf(problem, sizeof(problem), "%s is not known here. The person sees it as you wrote it, with a warning.", t->what);
    k_buf_str(b, b->data[b->len - 1] == '[' ? "{" : ", {");
    cut(b, "formula", f, QUOTED);
    text(b, "problem", problem);
    k_buf_byte(b, '}');
    k_free(f);
}

static void done(Share *s, const Talk *t, int spoken) {
    KBuf *b = &s->text;
    int page = t->page_a;
    R q;
    if (t->kind == TALK_REGION) reader_talk_region((Talk *)t, &page, &q);
    k_buf_byte(b, '{');
    yes(b, "done", 1);
    whole(b, "conversation", t->id);
    text(b, "document", rd.title);
    whole(b, "page", page + 1);
    cut(b, "quote", t->quote, QUOTED);
    if (s->found.text) whole(b, "times_in_page", s->found.times);
    else nothing(b, "times_in_page");
    if (!strcmp(s->tool, "reply")) cut(b, "source", s->found.text, QUOTED);
    yes(b, "read_aloud", spoken);
    if (strcmp(s->tool, "remove")) { /* so that it can be put right before anybody studies with it */
        key(b, "formulas_to_correct");
        k_buf_byte(b, '[');
        markdown_doubts(k_json_str(s->args, "text", ""), doubtful, b);
        k_buf_byte(b, ']');
    }
    k_buf_byte(b, '}');
}

static void mark(Share *s) {
    const KJson *area = k_json_get(s->args, "area");
    const char *color = k_json_str(s->args, "color", "violet"), *said = words(s, 0);
    int quoted = s->found.text != NULL, boxed = area && area->type == K_JSON_ARRAY;
    Talk t;
    if (s->error || stale(s)) return;
    memset(&t, 0, sizeof(t));
    if (quoted && boxed) {
        share_refuse(s, "bad_argument", "Give `quote` or `area`, not both. Nothing was done.");
        return;
    }
    if (talk_count() >= MOST) {
        share_refuse(s, "too_many", "There are already 500 marks and conversations in this document. Remove some of yours first.");
        return;
    }
    for (int i = 0; i < TALK_COLORS; i++)
        if (!strcmp(color, talk_color_names[i])) t.color = i;
    if (quoted) {
        t.kind = TALK_TEXT;
        t.page_a = t.page_b = s->found.page;
        t.a = s->found.a, t.b = s->found.b;
        t.quote = s->found.text;
    } else {
        int page = share_page(s);
        if (page < 0) return;
        t.page_a = t.page_b = page;
        t.b = 1;
        if (boxed) {
            const KJson *l = area->child, *up = l->next, *w = up->next, *h = w->next;
            const Page *g = &rd.pages[page];
            t.kind = TALK_REGION;
            t.w = (float)w->num / 100 * g->w, t.h = (float)h->num / 100 * g->h;
            if (!reader_anchor_make(page, (float)l->num / 100 * g->w, (float)up->num / 100 * g->h, &t.at)) {
                reader_prepare(page);
                s->again = 1;
                share_loading(s);
                return;
            }
        } else {
            words(s, 1); /* a whole page is not marked in silence */
            if (s->error) return;
        }
    }
    Talk *made = talk_new(&t, s->client);
    int spoken = 0;
    if (*said) {
        char *o = options(s);
        talk_say(made, s->client, said, o);
        k_free(o);
        spoken = aloud(s, said);
    }
    reader_talk_came(made);
    done(s, made, spoken);
}

static Talk *which(Share *s) {
    int id = (int)k_json_num(s->args, "conversation", 0);
    Talk *t = id ? talk_find(id) : NULL;
    if (!id) share_refuse(s, "bad_argument", "`conversation` is needed: the number of one. Nothing was done.");
    else if (!t) share_refuse(s, "no_such_conversation", "The open document has no conversation with that number: the person removed it, or has opened another document. Nothing was done. `conversations` lists those there are.");
    return t;
}

static void reply(Share *s) {
    Talk *t = which(s);
    if (!t) return;
    const char *said = words(s, 1);
    int again = share_yes(s->args, "replace", 0);
    TalkMessage *m = t->n ? &t->v[t->n - 1] : NULL;
    if (s->error || stale(s)) return;
    if (again && (!m || !m->who)) {
        share_refuse(s, "nothing_to_replace", "The last message of that conversation is not yours: the person has written after it, or there is none. Nothing was done. Answer without `replace`.");
        return;
    }
    char *o = options(s);
    if (again) talk_say_again(m, said, o);
    else m = talk_say(t, s->client, said, o);
    k_free(o);
    if (s->found.text) m->source = k_strdup(s->found.text), m->page = s->found.page, m->a = s->found.a, m->b = s->found.b;
    int spoken = aloud(s, said);
    if (!again) reader_talk_came(t);
    done(s, t, spoken);
}

static void removal(Share *s) {
    Talk *t = which(s);
    if (!t) return;
    int theirs = !t->who;
    for (int i = 0; i < t->n; i++) theirs |= !t->v[i].who;
    if (theirs) {
        share_refuse(s, "not_yours", "The person opened that conversation or has written in it, so only they can remove it. Nothing was done.");
        return;
    }
    done(s, t, 0);
    talk_remove(t->id);
}

static void go_to(Share *s) {
    if (stale(s)) return;
    if (!setting_num("ai.turn", 1)) {
        share_refuse(s, "not_allowed", "The person does not let you move their page. Tell them where it is instead: the page and the first words.");
        return;
    }
    if (!share_reading()) {
        share_refuse(s, "not_reading", "The person is in another view of the app: do not bring them back by force. Tell them where it is.");
        return;
    }
    int page = s->found.page;
    if (s->found.text) {
        reader_show_text(page, s->found.a, s->found.b);
    } else if (k_json_num(s->args, "conversation", 0) != 0) {
        Talk *t = which(s);
        if (!t) return;
        page = t->page_a;
        reader_talk_go(t->id);
    } else {
        page = share_page(s);
        if (page < 0) return;
        reader_jump(page, 0);
    }
    k_buf_byte(&s->text, '{');
    yes(&s->text, "done", 1);
    whole(&s->text, "page", page + 1);
    text(&s->text, "document", rd.title);
    k_buf_byte(&s->text, '}');
}

static void speak(Share *s) {
    char voice[90] = "";
    const char *t = s->found.text ? s->found.text : words(s, !share_yes(s->args, "stop", 0));
    if (s->error || stale(s)) return;
    if (share_yes(s->args, "stop", 0)) {
        reader_read_aloud(0);
    } else if (!setting_num("ai.voice", 1)) {
        share_refuse(s, "not_allowed", "The person does not let you speak. Write it instead.");
        return;
    } else if (!speech_available()) {
        share_refuse(s, "no_voice", "This computer has no voice installed. Write it instead.");
        return;
    } else {
        reader_say(t, k_json_str(s->args, "language", ""), voice, sizeof(voice));
    }
    k_buf_byte(&s->text, '{');
    yes(&s->text, "done", 1);
    nothing(&s->text, "finished");
    text(&s->text, "voice_language", voice);
    k_buf_byte(&s->text, '}');
}

void share_talking(Share *s) { s->waited = speech_talking(); }

/* ---- */

void share_seek(Share *s) {
    if (!rd.doc || !rd.n) {
        share_refuse(s, "no_document", "No document is open. Nothing was done.");
        return;
    }
    int page = share_page(s);
    if (page < 0) return;
    s->found.doc = rd.doc;
    s->found.epoch = rd.doc->epoch;
    s->found.page = page;
    document_ref(rd.doc);
}

int share_part(Share *s) {
    static const struct { const char *name; void (*fn)(Share *); } all[] = {
        {"listen", listen}, {"conversations", conversations}, {"notes", notes}, {"mark", mark}, {"reply", reply}, {"remove", removal}, {"go_to", go_to}, {"speak", speak},
    };
    for (int i = 0; i < K_COUNT(all); i++) {
        if (strcmp(all[i].name, s->tool)) continue;
        if (!i || (rd.doc && rd.n)) all[i].fn(s);
        else if (!strcmp(s->tool, "speak") && share_yes(s->args, "stop", 0)) speak(s);
        else share_refuse(s, "no_document", "No document is open. `look` tells what the person is doing instead.");
        return 1;
    }
    return 0;
}
