/* PDF objects and the syntax they are written in. */
#ifndef PDF_OBJ_H
#define PDF_OBJ_H

#include "kit/base.h"

typedef enum {
    O_NULL, O_BOOL, O_INT, O_REAL, O_STRING, O_NAME, O_ARRAY, O_DICT, O_STREAM, O_REF,
    O_KEYWORD, /* an operator, or "obj", "endobj"... */
    O_EOF
} ObjType;

typedef struct Obj Obj;
typedef struct Entry Entry;
typedef struct Stream Stream;

/* Objects are immutable once parsed and live in an arena, so a pointer to one
 * may be shared between threads and serves as its identity in caches. */
struct Obj {
    u8 type;
    u32 n; /* length of a string, name, array or dictionary; generation of a reference */
    union {
        i64 i; /* O_BOOL, O_INT, and the object number of O_REF */
        double r;
        const char *s; /* always NUL terminated too */
        const Obj *a;
        const Entry *d;
        const Stream *st;
    } u;
};

struct Entry {
    const char *key;
    Obj val;
};

struct Stream {
    Obj dict;
    u64 offset;     /* of the data in the file */
    const u8 *data; /* or the data itself (inline images) */
    size_t size;
    int num, gen;   /* object it belongs to, for decryption */
};

/* Decrypts a string in place and returns its new length. */
typedef size_t (*StringFilter)(void *ctx, u8 *s, size_t n);

typedef struct Lexer {
    const u8 *start, *p, *end;
    KArena *arena;
    int refs;      /* "1 0 R" is a reference; not so in content streams */
    int truncated; /* a token touched the end of the window */
    int budget;    /* tokens left inside composite objects */
    StringFilter filter;
    void *filter_ctx;
    char word[64]; /* the last keyword: operators are not worth an allocation */
} Lexer;

void lex_init(Lexer *l, KArena *a, const void *data, size_t n, int refs);
/* Reads one object or keyword. A stray closing bracket is returned as a keyword. */
void lex_next(Lexer *l, Obj *out);
void lex_skip_space(Lexer *l);
int lex_is_space(int c);
int lex_is_delim(int c);

extern const Obj obj_null;

/* These do not follow references. */
double obj_num(const Obj *o, double fallback);
i64 obj_int(const Obj *o, i64 fallback);
int obj_is_num(const Obj *o);
int obj_is_name(const Obj *o, const char *name);
int obj_is_keyword(const Obj *o, const char *word);
const char *obj_name(const Obj *o); /* "" when it is not a name */
/* The value of a key of a dictionary or of a stream's dictionary, or null. */
const Obj *obj_raw(const Obj *dict, const char *key);

#endif
