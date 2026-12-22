/* Shared host 3D cross-room NPC loader & renderer (available to all mods).
 *
 * Streams any donor NPC's 3D model, idle animation, and TIM textures directly from the
 * mounted PE1 disc (CUE/BIN or CHD), uploads only safe NPC VRAM pages (512 <= x < 960),
 * and renders up to PE_NPC_MAX_SLOTS concurrent actors in full 3D on PE_HOOK_FIELD_FOREGROUND. */
#ifndef PE_NPC_LOADER_H
#define PE_NPC_LOADER_H

#include <stdint.h>

enum { PE_NPC_MAX_SLOTS = 8 };

typedef struct PeNpcSpec {
    const char *owner;      /* owning mod/module tag for scoped despawn, e.g. "precinct" */
    const char *name;       /* display/log name, e.g. "Torres", "Wayne" */
    int donor_map;          /* 1-based PE1 map containing the donor NPC (e.g. 52=Torres, 48=Wayne) */
    uint8_t donor_slot;     /* model slot in donor room (e.g. 3=Torres, 2=Wayne) */
    uint8_t disc;           /* 1 or 2 */
    int x, y, z;            /* world position in PE1 integer units */
    int yaw;                /* PS1 angle 0..4095 */
    int talk_radius;        /* horizontal interaction radius */
    int view_group;         /* camera group to draw on (-1 = all views, 0 = View 0 only) */
    const char *dialogue;   /* optional dialogue string for mods using simple talk prompts */
    void *user;             /* optional caller-defined context */
} PeNpcSpec;

/* Spawn a cross-room 3D NPC. Returns handle 0..PE_NPC_MAX_SLOTS-1, or -1 on failure. */
int pe_npc_spawn(const PeNpcSpec *spec);

/* Despawn by handle, by owner tag, or all active NPCs. */
void pe_npc_despawn(int handle);
void pe_npc_despawn_owner(const char *owner);
void pe_npc_despawn_all(void);

/* Update an active NPC's world position and yaw dynamically. */
void pe_npc_set_pose(int handle, int x, int y, int z, int yaw);

/* Render all active NPCs matching the current camera group (call on PE_HOOK_FIELD_FOREGROUND). */
void pe_npc_draw_all(void);

/* Find the nearest active NPC within its talk_radius of (x, z).
 * Pass owner=NULL to search across all mods. Returns handle >= 0, or -1 if none in range. */
int pe_npc_find_near(int x, int z, const char *owner, PeNpcSpec *out);

/* Return the active NPC's display name for `handle`, or "" if inactive. */
const char *pe_npc_name(int handle);

#endif
