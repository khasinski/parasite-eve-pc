/* A stand-in for pe_mod_state.c in menu tests: a provider's output as flat "key=value" text, and the
 * providers a screen registered. pe_test_state(name) runs one and returns its text. */
#ifndef PE_TEST_STATE_WRITER_H
#define PE_TEST_STATE_WRITER_H
#include <stdio.h>
#include <string.h>
#include "../mods/host/pe_mod_state.h"

struct PeStateWriter { char text[2048]; size_t n; int depth; };
static struct { const char *name; PeModStateFn fn; void *user; } s_test_providers[4];

int pe_mod_state_provider(const char *name, PeModStateFn fn, void *user) {
    for (int i = 0; i < 4; ++i)
        if (!s_test_providers[i].name) { s_test_providers[i].name = name; s_test_providers[i].fn = fn; s_test_providers[i].user = user; return 0; }
    return -1;
}
static void pe_test_put(PeStateWriter *w, const char *key, const char *value) {
    int k = snprintf(w->text + w->n, sizeof w->text - w->n, "%s=%s;", key ? key : "-", value);
    if (k > 0 && (size_t)k < sizeof w->text - w->n) w->n += (size_t)k;
}
void pe_state_int(PeStateWriter *w, const char *key, long long value) { char v[32]; snprintf(v, sizeof v, "%lld", value); pe_test_put(w, key, v); }
void pe_state_bool(PeStateWriter *w, const char *key, int value) { pe_test_put(w, key, value ? "true" : "false"); }
void pe_state_text(PeStateWriter *w, const char *key, const char *value) { pe_test_put(w, key, value ? value : "null"); }
void pe_state_begin_object(PeStateWriter *w, const char *key) { ++w->depth; pe_test_put(w, key, "{"); }
void pe_state_begin_list(PeStateWriter *w, const char *key) { ++w->depth; pe_test_put(w, key, "["); }
void pe_state_end(PeStateWriter *w) { --w->depth; pe_test_put(w, NULL, "}"); }

static const char *pe_test_state(const char *name) {
    static PeStateWriter w;
    for (int i = 0; i < 4; ++i)
        if (s_test_providers[i].name && !strcmp(s_test_providers[i].name, name)) {
            memset(&w, 0, sizeof w);
            s_test_providers[i].fn(&w, s_test_providers[i].user);
            return w.depth == 0 ? w.text : NULL;   /* every object closed */
        }
    return NULL;
}
#endif
