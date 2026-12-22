#ifndef PE_RE_SAVE_H
#define PE_RE_SAVE_H
/* The imported game's progress, kept with the Parasite Eve save (the host's companion store,
 * pe_extension_store.h: 8 KB for every mod, 2 KB a section). One fixed byte layout, version 4,
 * little-endian, 1,958 bytes (older layouts are prefixes):
 *     0  u8 game (1 re1, 2 re2, 3 re3; 0 none), u8 playing, u8 player, u8 stage, u8 room, u8 camera,
 *        u16 facing (bits 0-11) | floor << 12
 *     8  s32 x, s32 z                                  where the player stands, room units
 *    16  u8 unlocked[32]                               lock flags opened (PeReProgress.unlocked)
 *    48  64 x (u16 item, u16 count)                    the pocket (item 0: empty)
 *   304  flag groups 0-9, 256 bits each                (RE2's scripts use all of them)
 *   624  flag groups 10-35, their first 128 bits each  (RE2's scripts set none higher)
 *        groups 36-39 (ExData0-3) aren't kept: only the Dual Shock disc's Extreme Battle rooms use them
 *  1040  64 x (u16 item, u16 count)                    the item box (item 0: empty)        v2
 *  1296  256 x s16                                     the scripts' work variables          v2
 *  1808  u16 equipped source item, 24 x (u16 item, u16 loaded, u16 ammo_item | stored<<15)   v3/v6
 *  1954  u16 saves made (RE2 Save_cnt), u8 the typewriter's area (Save_area), u8 bit 0 scenario B v4
 *  1958  u8 bgm_count (0..29), 29 x (u8 room_index, u16 cue)  Sce_bgmtbl_set overrides           v5
 *  v6: bit 15 (PE_RE_SAVE_WEP_STORED) of each weapon record's ammo_item stores PeReOwnedWeapon.stored
 *      (0 = carried/mounted, 1 = stored in Item Box); ammo_item occupies bits 0-14 (all v1-v5 saves
 *      have bit 15 clear, so they decode unambiguously as carried). Same 2,046-byte layout.
 *  v7: RE2's visited rooms (group 9) are in the game's own numbering, which its scripts and map use
 *      (pe_re2_map_bit), and `playing` has bit 1 (PE_RE_SAVE_OWN_MAP) to say so: a checkpoint file has no
 *      version. Without it they're (stage << 5) | room, and are renumbered as they're read. Same layout.
 * Pickups taken aren't listed: taking one sets its FG_ITEM flag, which keeps it from being placed. */
#include <stdint.h>

#include "pe_re_session.h"

#define PE_RE_SAVE_VERSION 7
#define PE_RE_SAVE_OWN_MAP 2
#define PE_RE_SAVE_WEP_STORED 0x8000u
#define PE_RE_SAVE_BGM_MAX 29
#define PE_RE_SAVE_SIZE 2046
#define PE_RE_SAVE_SIZE_V6 2046
#define PE_RE_SAVE_SIZE_V5 2046
#define PE_RE_SAVE_SIZE_V4 1958
#define PE_RE_SAVE_SIZE_V3 1954
#define PE_RE_SAVE_SIZE_V1 1040
#define PE_RE_SAVE_SIZE_V2 1808

typedef struct {
    const PeReGame *game;                 /* NULL: no imported game in this save */
    int playing;                          /* was in it when saved: resume there */
    uint32_t player, stage, room;
    int camera, facing, floor;
    double x, z;
    PeReProgress progress;
    uint16_t bgm_override[PE_RE_BGM_ROOMS_MAX];
    uint8_t bgm_overridden[PE_RE_BGM_ROOMS_MAX];
} PeReSaved;

/* `s` (its game NULL: nothing) into `out`; `playing`: the session is on. */
void pe_re_save_encode(const PeReSession *s, int playing, uint8_t out[PE_RE_SAVE_SIZE]);
/* The same, with the progress she came into the room with (PeReSession.entry), for a checkpoint made on
 * the way in: resumed, the room's scripts run as they did then, its first-visit events too. */
void pe_re_save_encode_entry(const PeReSession *s, int playing, uint8_t out[PE_RE_SAVE_SIZE]);
/* 0, or -1 if the bytes don't make sense (an unknown game, a pocket count past its end). */
int pe_re_save_decode(const uint8_t in[PE_RE_SAVE_SIZE], PeReSaved *out);
/* Raw checkpoint files carry no version header. Accept only complete known layouts. */
int pe_re_save_decode_checkpoint(uint8_t bytes[PE_RE_SAVE_SIZE], size_t size, PeReSaved *out);
/* Old save sections gain zero-initialized fields. Return 0 or -1. */
int pe_re_save_upgrade(void *candidate, const void *old, unsigned size, unsigned version);
/* Start a session where `saved` left off: its room, camera, place and progress (scripts run with
 * its flags). 0, or -1 with why. */
int pe_re_session_resume(PeReSession *s, const char *store, const PeReSaved *saved, char *why, size_t n);

#endif
