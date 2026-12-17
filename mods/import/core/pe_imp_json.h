#ifndef PE_IMP_JSON_H
#define PE_IMP_JSON_H
/* A small JSON reader and writer for the importer's own files (store metadata, catalogs, naming
 * tables, bindings, recipes). Self-contained: the PS5 build has no cJSON. The reader is bounded
 * (size, depth, node count) because shared recipes are outside input. Numbers are integers, and
 * anything else is an error, except for pj_parse_real (formats of others that hold fractions: glTF). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum { PJ_NULL, PJ_BOOL, PJ_INT, PJ_STRING, PJ_ARRAY, PJ_OBJECT, PJ_REAL };

typedef struct PjNode {
    int kind;
    union {
        long long i;             /* PJ_INT, PJ_BOOL */
        double d;                /* PJ_REAL */
    };
    char *s;                     /* PJ_STRING; for object members, `key` too */
    char *key;
    struct PjNode *child, *next; /* PJ_ARRAY / PJ_OBJECT: first child, then siblings */
    int count;
} PjNode;

#define PJ_TEXT_MAX (32u << 20)   /* a game's catalog.json: RE2's three discs with room sounds pass 4.5 MB */
#define PJ_DEPTH_MAX 32
#define PJ_NODES_MAX 4000000

PjNode *pj_parse(const char *text, size_t len, char *why, size_t n);   /* NULL on error */
/* The same, with numbers such as 0.5 and 1e-3 as PJ_REAL (always finite). */
PjNode *pj_parse_real(const char *text, size_t len, char *why, size_t n);
void pj_free(PjNode *root);
const PjNode *pj_get(const PjNode *obj, const char *key);             /* NULL if absent */
const PjNode *pj_at(const PjNode *arr, int i);
long long pj_int(const PjNode *n, long long fallback);
const char *pj_str(const PjNode *n, const char *fallback);
double pj_real(const PjNode *n, double fallback);                     /* PJ_REAL or PJ_INT */

/* Writing: plain fprintf with escaped strings. */
void pj_write_string(FILE *f, const char *s);

/* Whole files. pj_load returns NULL (and a reason) if missing, too large or malformed. */
PjNode *pj_load(const char *path, char *why, size_t n);

#endif
