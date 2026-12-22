/* SPDX-License-Identifier: MIT. No file/network access, allocation or source-data writes. */
#include "pe_state_bank_sources.h"
#include <stdint.h>
#include <limits.h>
#include "pe1/game_state.h"
#include "pe1/boot_services.h"

typedef struct BankSource {
    const void *base;
    size_t bytes;
    uint64_t epoch;
} BankSource;

static BankSource sources[PE_STATE_BANK_ENTITY + 1];

static const void *current_base(unsigned id)
{
    switch (id) {
    case PE_STATE_BANK_ROOM: return g_GameState.loaded_scene_assets;
    case PE_STATE_BANK_PLAYER: return g_GameState.voice_bank_base_1400;
    case PE_STATE_BANK_ENTITY: return g_GameState.entity_texture_blob;
    default: return NULL;
    }
}

void PeStateBankSource_Invalidate(unsigned id)
{
    if (id < PE_STATE_BANK_ROOM || id > PE_STATE_BANK_ENTITY) return;
    BankSource *source = &sources[id];
    source->base = NULL;
    source->bytes = 0;
    if (source->epoch < UINT64_MAX) ++source->epoch;
}

int PeStateBankSource_Commit(unsigned id, const void *base, size_t bytes)
{
    if (id < PE_STATE_BANK_ROOM || id > PE_STATE_BANK_ENTITY) return 0;
    PeStateBankSource_Invalidate(id);
    BankSource *source = &sources[id];
    if (!base || base != current_base(id) || !bytes || bytes > UINT32_MAX ||
        source->epoch == UINT64_MAX || (uintptr_t)base > UINTPTR_MAX - bytes)
        return 0;
    if (id == PE_STATE_BANK_PLAYER && bytes > BOOT_PLAYER_BANK_BYTES) return 0;
    if (id == PE_STATE_BANK_ENTITY && bytes > BOOT_ENTITY_BANK_BYTES) return 0;
    source->base = base;
    source->bytes = bytes;
    return 1;
}

int PeStateBankSource_Locate(const void *pointer, size_t needed, unsigned *id,
                             uint32_t *offset, size_t *available, uint64_t *epoch)
{
    if (!pointer || !id || !offset || !available || !epoch) return 0;
    uintptr_t address = (uintptr_t)pointer;
    unsigned match = 0;
    for (unsigned bank = PE_STATE_BANK_ROOM; bank <= PE_STATE_BANK_ENTITY; ++bank) {
        const BankSource *source = &sources[bank];
        uintptr_t base = (uintptr_t)source->base;
        if (!base || source->base != current_base(bank) || address < base) continue;
        uintptr_t relative = address - base;
        if (relative >= source->bytes || needed > source->bytes - relative) continue;
        if (match) return 0;
        match = bank;
    }
    if (!match) return 0;
    const BankSource *source = &sources[match];
    *id = match;
    *offset = (uint32_t)(address - (uintptr_t)source->base);
    *available = source->bytes - *offset;
    *epoch = source->epoch;
    return 1;
}
