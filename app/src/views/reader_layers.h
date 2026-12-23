/*
 * What extensions put over the document: layers on the pages, floating panels,
 * and places that follow the text. UI thread only.
 */
#ifndef APP_READER_LAYERS_H
#define APP_READER_LAYERS_H

#include "rida/extension.h"
#include "ui/ui.h"

#include <wchar.h>

/* reader_layers.c. Layers are known by their key, "extension/id". */
void reader_layer_removed(const char *key);
void reader_layer_capture(const char *key, int on);
/* "title", "author", "series" or "format" of what is open; "" if not known. */
void reader_info(const char *key, char *out, size_t size);

/* reader_anchor.c. See RidaApp for what they do. */
int reader_anchor_make(int page, float x, float y, RidaAnchor *out);
int reader_anchor_page(const RidaAnchor *a);
int reader_anchor_find(RidaAnchor *a, RidaPlace *out);
int reader_anchor_selection(RidaAnchor *start, RidaAnchor *end);
int reader_anchor_view(RidaAnchor *out);
void reader_anchor_label(const RidaAnchor *a, char *out, size_t size);
/* Goes there once the document with that path is open and laid out. */
void reader_anchor_visit(const wchar_t *path, const RidaAnchor *a);

#endif
