/* Import metadata/catalog parser: bounded arbitrary bytes, no filesystem side effects. */
#include <stddef.h>
#include <stdint.h>
#include "pe_imp_json.h"
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    char why[256];
    if (size > PJ_TEXT_MAX) return 0;
    PjNode *root = pj_parse((const char *)data, size, why, sizeof why);
    if (root) {
        (void)pj_get(root, "sources");
        (void)pj_at(root, 0);
        pj_free(root);
    }
    return 0;
}
