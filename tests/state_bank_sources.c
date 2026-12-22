#include "pe_state_bank_sources.h"
#include "pe1/boot_services.h"
#include "pe1/game_state.h"

Pe1GameState g_GameState;

int main(void)
{
    static unsigned char storage[BOOT_PLAYER_BANK_BYTES + 32];
    /* Put the entity bank before the player bank to exercise independent storage. */
    g_GameState.entity_texture_blob = (void *)storage;
    g_GameState.voice_bank_base_1400 = storage + 32;
    unsigned id;
    uint32_t offset;
    size_t available;
    uint64_t epoch;
    const unsigned char *player = g_GameState.voice_bank_base_1400;
    if (!PeStateBankSource_Commit(PE_STATE_BANK_PLAYER, player, BOOT_PLAYER_BANK_BYTES))
        return 1;
    if (!PeStateBankSource_Locate(player + 3, 8, &id, &offset, &available, &epoch) ||
        id != PE_STATE_BANK_PLAYER || offset != 3 || available != BOOT_PLAYER_BANK_BYTES - 3)
        return 2;
    if (PeStateBankSource_Locate(player + BOOT_PLAYER_BANK_BYTES - 1, 2, &id, &offset, &available, &epoch))
        return 3;
    g_GameState.voice_bank_base_1400 = NULL;
    if (PeStateBankSource_Locate(player, 1, &id, &offset, &available, &epoch)) return 4;
    g_GameState.voice_bank_base_1400 = storage + 32;
    if (PeStateBankSource_Commit(PE_STATE_BANK_PLAYER, player, BOOT_PLAYER_BANK_BYTES + 1))
        return 5;
    if (PeStateBankSource_Locate(player, 1, &id, &offset, &available, &epoch)) return 6;
    return 0;
}
