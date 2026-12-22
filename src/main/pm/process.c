/* Process manager: allocates the 22 process slots, dispatches the per-command
 * handler callbacks, and loads the task programs of commands 108..114. */

#include "pe1/cdrom.h"
#include "pe1/game_state.h"
#include "pe1/fieldfx_task_api.h"
#include "pe1/player_entity.h"
#include "pe1/pm.h"
#include "pe1/psyq_libc.h"
#include "pe1/scene_assets.h"
#include "pe1/scene_room_load.h"

static PmSlotHeader *SlotHeader(int slot)
{
    if ((unsigned)slot >= PM_SLOT_COUNT) return NULL;
    if (slot < PM_SECONDARY_FIRST)
        return g_PmSlotTable ? &g_PmSlotTable[slot].header : NULL;
    return g_PmSlotTable2 ? &g_PmSlotTable2[slot - PM_SECONDARY_FIRST].header : NULL;
}

int Pm_AllocSlot(unsigned command)
{
    if (command >= 192) return -1;
    /* Room handler IDs 70 through 84 run in the secondary scheduling pass. */
    int secondary = command >= 70 && command <= 84;
    int first = secondary ? PM_SECONDARY_FIRST : 0;
    int end = secondary ? PM_SLOT_COUNT : PM_PRIMARY_COUNT;
    for (int slot = first; slot < end; ++slot) {
        PmSlotHeader *entry = SlotHeader(slot);
        if (entry && !entry->state) return slot;
    }
    return -1;
}

int Pm_FreeSlot(int slot) {
    PmSlotHeader *entry;

    entry = SlotHeader(slot);
    if (!entry) return -1;
    MenuCard_ReleaseEffectBank(entry->command);
    entry->state = 0;
    entry->command = -1;
    entry->field02 = -1;
    entry->field03 = -1;
    entry->ticks = 0;
    entry->owner = 0;
    return 0;
}

int Scene_LoadRoomAssets(u32 command, void *owner)
{
    u32 original;
    int subcommand = 0;
    int slot, ready;
    PmSlotHeader *entry;
    if (command >= 192)
        return -7;
    MenuCard_PrepareEffectBank(command);
    while ((ready = Asset_LoadTimTextures(0)) > 0) {}
    if (ready < 0) return -14;
    original = command;
    if (command >= 85) {
        subcommand = command - 85;
        command = 85;
    }
    if (command == 85 && ((unsigned)subcommand >= sizeof(g_FieldFxTaskPrograms)/sizeof(g_FieldFxTaskPrograms[0]) ||
        !g_FieldFxTaskPrograms[subcommand])) return -8;
    if (!g_PmCmdHandlerTable[command])
        return -8;
    if (!g_PmCmdHandlerTable[command]->initialize)
        return -1;
    slot = Pm_AllocSlot(command);
    if (slot == -1)
        return -3;
    entry = SlotHeader(slot);
    entry->state = 1;
    entry->command = original;
    entry->field02 = 0;
    entry->field03 = 0;
    entry->ticks = 0;
    entry->owner = owner;
    if (command == 85)
        FieldFx_BindTaskProgram((struct FieldFxTaskOwner *)entry, subcommand);
    g_PmCmdHandlerTable[command]->initialize(entry);
    return slot;
}

int Pm_SendCmd(int slot, int arg1, int arg2, intptr_t arg3, intptr_t arg4, intptr_t arg5) {
    PmSlotHeader *entry;
    int cmd;
    PmCommand *handler;

    entry = SlotHeader(slot);
    if (!entry) return -10;
    cmd = entry->command;
    if ((unsigned int)cmd >= 0xC0) {
        return -11;
    }
    if ((unsigned int)cmd >= 0x55) {
        cmd = 0x55;
    }
    handler = g_PmCmdHandlerTable[cmd];
    if (handler == 0) {
        return -12;
    }
    if (handler->send == 0) {
        return -1;
    }
    if (arg1 == 1 && arg2 == 0) {
        *(int *)arg3 = entry->field02;
        *(int *)arg4 = entry->field03;
        *(int *)arg5 = entry->ticks;
    }
    return g_PmCmdHandlerTable[cmd]->send(entry, arg1, arg2, arg3, arg4, arg5);
}

int Pm_SetGetState(int slot, int set, intptr_t value) {
    PmSlotHeader *entry;
    int cmd;

    entry = SlotHeader(slot);
    if (!entry) return -13;
    cmd = entry->command;
    if ((unsigned int)cmd >= 0x55) {
        cmd = 0x55;
    }
    if (g_PmCmdHandlerTable[cmd] == 0) {
        return -15;
    }
    if (set == 0) {
        if ((unsigned int)value < 6) {
            entry->state = value;
        }
    } else {
        *(int *)value = entry->state;
    }
    return entry->state;
}

int Pm_Start(int slot) {
    PmSlotHeader *entry;
    int cmd;
    PmCommand *handler;

    entry = SlotHeader(slot);
    if (!entry) return -16;
    if (entry->state - 1U >= 2U) {
        return 0;
    }
    cmd = entry->command;
    if ((unsigned int)cmd >= 0xC0) {
        return -17;
    }
    if ((unsigned int)cmd >= 0x55) {
        cmd = 0x55;
    }
    handler = g_PmCmdHandlerTable[cmd];
    if (handler == 0) {
        return -18;
    }
    if (handler->start != 0) {
        return handler->start(entry);
    }
    return -1;
}

int Pm_Exec(int slot) {
    PmSlotHeader *entry;
    s16 state;
    int cmd;
    PmCommand *handler;
    int ret;

    entry = SlotHeader(slot);
    if (!entry) return -19;
    state = entry->state;
    if (state - 1U >= 2U && entry->state - 4U >= 2U) {
        return 0;
    }
    if (entry->state == 4) {
        entry->state = 5;
        return 0;
    }
    if (entry->state == 5) {
        Pm_FreeSlot(slot);
        return 0;
    }
    if (entry->state == 1) {
        entry->state = 2;
    }
    cmd = entry->command;
    if ((unsigned int)cmd >= 0xC0) {
        return -20;
    }
    if ((unsigned int)cmd >= 0x55) {
        cmd = 0x55;
    }
    handler = g_PmCmdHandlerTable[cmd];
    if (handler == 0) {
        return -21;
    }
    if (handler->execute != 0) {
        ret = handler->execute(entry);
        entry->ticks++;
        return ret;
    }
    return -1;
}

int Pm_Stop(int slot, void *owner, int force) {
    PmSlotHeader *entry;
    int state;
    int cmd;
    PmCommand *handler;
    int result;

    entry = SlotHeader(slot);
    if (!entry) return -22;
    state = entry->state;
    if (state == 0 || state == 6) {
        return 0;
    }
    if (force == 0 && entry->owner != owner) {
        return 0;
    }
    cmd = entry->command;
    if ((unsigned int)cmd >= 0xC0) {
        return -23;
    }
    if ((unsigned int)cmd >= 0x55) {
        cmd = 0x55;
    }
    handler = g_PmCmdHandlerTable[cmd];
    if (handler == 0) {
        return -24;
    }
    if (handler->stop == 0) {
        return -1;
    }
    result = handler->stop(entry);
    Pm_FreeSlot(slot);
    return result;
}

int Scene_FreeEntityTable(void *owner)
{
    int result;
    int i;
    if (!owner)
        return -25;
    /* Before the first effect, an absent native bank has no owned tasks. */
    result = 0;
    for (i = 0; i < PM_SLOT_COUNT; ++i) {
        PmSlotHeader *entry = SlotHeader(i);
        if (entry && entry->owner == owner) {
            result = Pm_Stop(i, owner, 1);
            if (result) return result;
            Pm_FreeSlot(i);
        }
    }
    return result;
}

s32 Pm_StopAll(void) {
    int i;
    int result;
    u32 command;

    result = 0;
    for (i = 0; i < PM_PRIMARY_COUNT; i++) {
        PmSlotHeader *entry = &g_PmSlotTable[i].header;
        command = entry->command;
        if (command < 8 || command - 0x55 < 0x1E) {
            result = Pm_Stop(i, g_PlayerEntity, 1);
            if (result != 0) {
                return result;
            }
            Pm_FreeSlot(i);
        }
    }
    return result;
}

s32 Pm_StopUpperHalf(void) {
    int i;
    int result;

    for (i = 0; i < PM_SECONDARY_COUNT; i++) {
        result = Pm_Stop(i + PM_SECONDARY_FIRST, 0, 1);
        if (result != 0) {
            return result;
        }
        Pm_FreeSlot(i + PM_SECONDARY_FIRST);
    }
    return result;
}

s32 Pm_StopLowerHalf(void) {
    int i;
    int result;

    for (i = 0; i < PM_PRIMARY_COUNT; i++) {
        result = Pm_Stop(i, 0, 1);
        if (result != 0) {
            return result;
        }
        Pm_FreeSlot(i);
    }
    return result;
}

void Pm_StopAllBoth(void) {
    Pm_StopLowerHalf();
    Pm_StopUpperHalf();
}
