#include "pe_re_item_rules.h"
#include "pe_re_session.h"
#include "pe_re_game_pack.h"

#include <string.h>

/* ---- Provider registry ---- */

enum { MAX_CUSTOM_PROVIDERS = 8 };
static const PeReItemRules *s_custom[MAX_CUSTOM_PROVIDERS];

const PeReItemRules *pe_re_item_rules(const char *game) {
    if (!game || !game[0]) return NULL;
    const PeReGamePack *pack = pe_re_game_pack(game);
    if (pack && pack->items) return pack->items;
    for (int i = 0; i < MAX_CUSTOM_PROVIDERS; i++)
        if (s_custom[i] && s_custom[i]->game && !strcmp(s_custom[i]->game, game))
            return s_custom[i];
    return NULL;
}

int pe_re_item_rules_register(const PeReItemRules *rules) {
    if (!rules || !rules->game || !rules->game[0]) return -1;
    if (pe_re_item_rules(rules->game)) return -1;
    for (int i = 0; i < MAX_CUSTOM_PROVIDERS; i++) {
        if (!s_custom[i]) {
            s_custom[i] = rules;
            return 0;
        }
    }
    return -1;
}

void pe_re_item_rules_unregister(const char *game) {
    if (!game || !game[0]) return;
    for (int i = 0; i < MAX_CUSTOM_PROVIDERS; i++)
        if (s_custom[i] && s_custom[i]->game && !strcmp(s_custom[i]->game, game))
            s_custom[i] = NULL;
}
