/* Files, archives, compression, hashing and structured text. */
#ifndef KIT_IO_H
#define KIT_IO_H

#include "kit/base.h"

/* ---- files (src/io/file.c) ---- */

/* Read-only file with positional, thread-safe reads. It is opened so that other
 * programs can still write, rename or delete it while it is being read. */
typedef struct KFile KFile;
KFile *k_file_open(const wchar_t *path);
void k_file_close(KFile *f);
u64 k_file_size(const KFile *f);
/* Returns bytes read, which is short only at end of file or on error. */
size_t k_file_read(KFile *f, u64 offset, void *dst, size_t n);

u8 *k_file_load(const wchar_t *path, size_t *size); /* NUL terminated; NULL on error */
/* Writes to a temporary name and renames, so readers never see half a file. */
int k_file_save(const wchar_t *path, const void *data, size_t n);
/* Read-only mapping kept for the life of the process (used for system fonts). */
const u8 *k_file_map(const wchar_t *path, size_t *size);

/* ---- inflate (src/io/inflate.c) ---- */

/* Appends the decompressed data. Returns 0 on damaged input, in which case
 * whatever could be recovered is still in `out`. `limit` 0 = no limit. */
int k_inflate(const u8 *src, size_t n, KBuf *out, size_t limit); /* raw deflate */
int k_zlib_inflate(const u8 *src, size_t n, KBuf *out, size_t limit);

/* ---- brotli (src/io/brotli.c) ---- */

/* As k_inflate. A program that uses it grows by some 70 KB, most of it dictionary. */
int k_brotli(const u8 *src, size_t n, KBuf *out, size_t limit);

/* ---- zip (src/io/zip.c) ---- */

typedef struct KZip KZip;
KZip *k_zip_open(const wchar_t *path);
void k_zip_close(KZip *z);
int k_zip_count(const KZip *z);
const char *k_zip_name(const KZip *z, int i);
size_t k_zip_size(const KZip *z, int i);                /* uncompressed */
int k_zip_find(const KZip *z, const char *name);        /* -1; falls back to ignoring case */
/* Thread safe. Buffer is NUL terminated past its size. NULL on error. */
u8 *k_zip_read(KZip *z, int i, size_t *size);

/* ---- sha-256 (src/io/sha256.c) ---- */

void k_sha256(const void *data, size_t n, u8 out[32]);
void k_sha256_hex(const void *data, size_t n, char out[65]);

/* ---- json (src/io/json.c) ---- */

typedef enum { K_JSON_NULL, K_JSON_BOOL, K_JSON_NUMBER, K_JSON_STRING, K_JSON_ARRAY, K_JSON_OBJECT } KJsonType;
typedef struct KJson KJson;
struct KJson {
    KJsonType type;
    const char *key; /* inside an object */
    const char *str;
    double num;      /* also 0/1 for booleans */
    KJson *child, *next;
    int count;
};
/* Everything lives in the arena. NULL on a syntax error. */
KJson *k_json_parse(KArena *a, const char *text, size_t n);
const KJson *k_json_get(const KJson *obj, const char *key); /* NULL-safe */
const char *k_json_str(const KJson *obj, const char *key, const char *fallback);
double k_json_num(const KJson *obj, const char *key, double fallback);
void k_json_quote(KBuf *b, const char *s); /* appends "escaped" */

/* ---- xml (src/io/xml.c) ---- */

/* Pull parser for well-formed-ish XML. Strings are valid until the next call.
 * Names keep their prefix ("w:p"); use k_xml_local to drop it. */
typedef enum { K_XML_EOF, K_XML_OPEN, K_XML_CLOSE, K_XML_TEXT } KXmlEvent;
typedef struct KXml {
    const char *p, *end;
    KArena arena;
    const char *name;           /* OPEN, CLOSE */
    const char *text;           /* TEXT, entities decoded */
    size_t text_len;
    int attr_count;
    struct { const char *name, *value; } attrs[64];
    int depth;                  /* open elements after this event; <a/> does not count */
    int pending_close;          /* self-closing tag: CLOSE comes next */
} KXml;
void k_xml_init(KXml *x, const char *text, size_t n);
KXmlEvent k_xml_next(KXml *x);
const char *k_xml_attr(const KXml *x, const char *name); /* exact, then by local name */
const char *k_xml_local(const char *name);
void k_xml_free(KXml *x);
/* Decodes &amp; &#x..; and the XML entities, appending to b. */
void k_xml_decode(KBuf *b, const char *s, size_t n);

#endif
