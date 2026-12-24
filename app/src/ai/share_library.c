/* The library, as it is on the screen and as a list. */
#include "ai/share.h"

#include "addons/formats.h"
#include "core/paths.h"
#include "library/collections.h"
#include "views/library_parts.h"

#include <stdio.h>

static void quoted(KBuf *b, const char *key, const char *value) {
    k_buf_fmt(b, "%s\"%s\": ", b->data[b->len - 1] == '{' ? "" : ", ", key);
    if (value && *value) share_quote(b, value);
    else k_buf_str(b, "null");
}

static void item(KBuf *b, const LibItem *it) {
    char title[300], label[64], day[40] = "";
    const Book *k = it->book;
    char *file = k_wide_to_utf8(path_file_name(k->path));
    book_title(k, title, sizeof(title));
    format_label(it->ext, label, sizeof(label));
    if (k->opened) {
        int d = date_of(k->opened);
        snprintf(day, sizeof(day), "%04d-%02d-%02d", d / 10000, d / 100 % 100, d % 100);
    }
    k_buf_byte(b, '{');
    quoted(b, "title", title);
    quoted(b, "author", book_author(k));
    quoted(b, "file", file);
    quoted(b, "format", label);
    quoted(b, "status", k->finished ? "finished" : k->opened ? "started" : "unread");
    k_buf_fmt(b, ", \"read_percent\": %.0f, \"favorite\": %s", (double)K_CLAMP(k->progress, 0, 1) * 100, k->favorite ? "true" : "false");
    quoted(b, "last_opened", day);
    k_buf_str(b, ", \"collections\": [");
    for (int i = 0, some = 0; i < k->nin; i++) {
        const Collection *c = collection_find(k->in[i]);
        if (!c) continue;
        if (some++) k_buf_str(b, ", ");
        share_quote(b, c->name);
    }
    k_buf_str(b, "]}");
    k_free(file);
}

/* Changes when there is something else to look at. */
int share_library_state(void) {
    struct { int section, count, first, sort, reversed; u32 picked; ShelfFilter filter; } s;
    memset(&s, 0, sizeof(s));
    s.section = lib.section, s.count = lib.count, s.first = lib.first;
    for (int i = 0; lib.section != SHELVES && i < lib.count; i++)
        if (lib.v[i]->book->picked) s.picked = s.picked * 31 + (u32)i + 1;
    s.filter = library_filter();
    s.sort = library_sort(&s.reversed);
    return (int)k_hash(&s, sizeof(s), 0);
}

void share_library_look(KBuf *b) {
    /* the section in words that do not depend on the language, as Shelf */
    static const char *const names[] = {"all", "reading", "favorites", "most_read", "new", "unread", "forgotten", "finished", "statistics"};
    int listed = lib.section >= 0 && lib.section != SHELVES, picked = 0;
    const LibItem *pointed = NULL;
    if (listed) library_relist(); /* it may have changed since it was drawn */
    k_buf_byte(b, '{');
    quoted(b, "section", lib.section >= SHELF_COLLECTION ? "collection" : lib.section == SHELF_TRASH ? "trash" : names[K_CLAMP(lib.section, 0, SHELVES)]);
    quoted(b, "section_name", library_section_name(K_MAX(lib.section, 0)));
    static const char *const states[] = {"", "unread", "started", "finished"};
    ShelfFilter f = library_filter();
    const Collection *in = f.in > 0 ? collection_find(f.in) : NULL;
    quoted(b, "format_filter", f.type);
    quoted(b, "status_filter", states[f.state]);
    quoted(b, "collection_filter", in ? in->name : "");
    quoted(b, "tag_filter", f.tag);
    k_buf_fmt(b, ", \"only_favorites\": %s, \"only_in_no_collection\": %s", f.favorite ? "true" : "false", f.in == IN_NONE ? "true" : "false");
    quoted(b, "search", f.query);
    float most = lib.scroll.content - lib.shown_h;
    k_buf_fmt(b, ", \"document_count\": %d, \"scroll_percent\": %.1f", listed ? lib.count : 0, listed && most > 1 ? (double)K_CLAMP(lib.scroll.y / most, 0, 1) * 100 : 0.0);
    for (int i = 0; listed && i < lib.count; i++) {
        picked += lib.v[i]->book->picked != 0;
        if (lib.v[i]->book == lib.pointed) pointed = lib.v[i];
    }
    k_buf_str(b, ", \"pointer_on\": ");
    if (pointed) item(b, pointed);
    else k_buf_str(b, "null");
    k_buf_fmt(b, ", \"selected_count\": %d, \"selected_documents\": [", picked);
    for (int i = 0, n = 0; picked && i < lib.count && n < 50; i++) {
        if (!lib.v[i]->book->picked) continue;
        k_buf_str(b, n++ ? ",\n" : "\n");
        item(b, lib.v[i]);
    }
    k_buf_str(b, "], \"visible_documents\": [");
    for (int i = lib.first; listed && i < lib.last && i < lib.count; i++) {
        k_buf_str(b, i > lib.first ? ",\n" : "\n");
        item(b, lib.v[i]);
    }
    k_buf_str(b, "]}");
}

void share_library_list(Share *s) {
    const LibItem *const *v;
    KBuf *b = &s->text;
    int skip = (int)k_json_num(s->args, "offset", 0), most = (int)k_json_num(s->args, "limit", 50);
    ShelfFilter f;
    memset(&f, 0, sizeof(f));
    k_strlcpy(f.query, k_json_str(s->args, "query", ""), sizeof(f.query));
    int n = shelf_list(SHELF_ALL, SORT_TITLE, 0, &f, &v);
    k_buf_fmt(b, "{\"found\": %d, \"documents\": [", n);
    for (int i = skip; i < n && i < skip + most; i++) {
        k_buf_str(b, i > skip ? ",\n" : "\n");
        item(b, v[i]);
    }
    if (skip + most < n) k_buf_fmt(b, "], \"next_offset\": %d}", skip + most);
    else k_buf_str(b, "], \"next_offset\": null}");
    if (lib.section >= 0 && lib.section != SHELVES) library_relist(); /* the list is shared with the view */
}
