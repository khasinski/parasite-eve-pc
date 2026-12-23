/* The Record type: see pe_imp.h. Only the schema's name and the size are checked; the bytes are the
 * writer's and its reader's. */
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"

int pe_imp_record_schema_ok(const char *schema) {
    if (!schema || !(*schema >= 'a' && *schema <= 'z')) return 0;
    size_t n = 0;
    for (const char *c = schema; *c; c++, n++)
        if (n == PE_IMP_RECORD_SCHEMA_MAX - 1 ||
            !((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_' || *c == '-'))
            return 0;
    return 1;
}

PeImpRecord *pe_imp_record_new(const char *schema, uint32_t version, const void *bytes, uint32_t size) {
    if (!pe_imp_record_schema_ok(schema) || size > PE_IMP_RECORD_MAX || (size && !bytes)) return NULL;
    PeImpRecord *r = calloc(1, sizeof *r + (size ? size : 1));
    if (!r) return NULL;
    memcpy(r->schema, schema, strlen(schema) + 1);
    r->version = version, r->size = size;
    if (size) memcpy(r->bytes, bytes, size);
    return r;
}

int pe_imp_record_check(const PeImpRecord *r) {
    if (!r || r->size > PE_IMP_RECORD_MAX || !memchr(r->schema, 0, sizeof r->schema)) return -1;
    return pe_imp_record_schema_ok(r->schema) ? 0 : -1;
}
