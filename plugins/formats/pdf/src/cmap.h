/* CMaps: how the bytes of a string become codes, CIDs and Unicode. */
#ifndef PDF_CMAP_H
#define PDF_CMAP_H

#include "doc.h"

typedef enum {
    CM_TABLES,   /* read from a stream */
    CM_IDENTITY, /* two bytes, code = CID */
    CM_UTF16,    /* codes are Unicode */
    CM_UTF32,
    CM_CODEPAGE  /* codes are characters of a Windows code page */
} CMapKind;

typedef struct CMap CMap;

/* From a predefined name or a stream. NULL if it cannot be used. */
CMap *cmap_load(Doc *d, const Obj *o);
void cmap_free(CMap *m);
size_t cmap_bytes(const CMap *m); /* memory it takes */
CMapKind cmap_kind(const CMap *m);
int cmap_vertical(const CMap *m);
/* Reads one code; returns how many bytes it took (at least 1). */
int cmap_next(const CMap *m, const u8 *s, const u8 *end, u32 *code);
/* -1 when the map says nothing about the code. */
int cmap_cid(const CMap *m, u32 code, int bytes);
/* The Unicode text of a code as UTF-8. Returns its length; 0 = unknown. */
int cmap_text(const CMap *m, u32 code, int bytes, char *out, int size);

#endif
