#ifndef PE_ENEMY_BUILD_H
#define PE_ENEMY_BUILD_H
/* The enemies builder (pe_enemy_build.c) and its importer target (pe_enemy_target.c). */
#include <stddef.h>

#include "pe_enemy_pack.h"
#include "pe_imp.h"
#include "pe_imp_enemy.h"

/* PE1's side of an imported enemy's size (pe_imp_enemy_defaults): a grown man stands about 551 field
 * units tall here (Aya about 500). With RE's 2900 that is 190 per mille, as RE3's zombie stands. */
#define PE1_PERSON 551

typedef struct {
    double scale;                             /* source units -> PE field units */
    int skipped;                              /* triangles left out (texture pages) */
    int sounds, sound_events;
} PeEnemyBuildInfo;

/* The pack in memory: the model (rest pose, floor at y 0), the profile's moves with their events,
 * hit frames, sounds (sounds[k] = sound number k; NULL entries stay silent). `source` is written
 * as where it came from. 0, or -1 with a reason (p freed). */
int pe_enemy_build(const PeImpModel *m, const PeImpAnimation *a, const PeImpEnemyProfile *prof,
                   PeImpSound *const *sounds, int sound_count, const char *source, PeEnemyPack *p,
                   PeEnemyBuildInfo *info, char *why, size_t n);
/* Only the model (rest pose, source units, no anims): for posing moves while looking at them
 * (pe_imp_guess.c). 0, or -1 with a reason (p freed). */
int pe_enemy_build_model(PeEnemyPack *p, const PeImpModel *m, int *skipped, char *why, size_t n);
/* Move `move` of `moves` (the same skeleton) as one more clip of the pack, `name`, played where the
 * enemy stands: its root keeps its height but not its place (the idle pose's), and it has no travel
 * and no sounds (a room's own sound numbers aren't the pack's). Its anim index, or -1 with a reason. */
int pe_enemy_add_clip(PeEnemyPack *p, const PeImpAnimation *moves, unsigned move, const char *name, char *why,
                      size_t n);
/* Its files into `folder` (created): what pe_enemy_pack_load reads back. */
int pe_enemy_write(const PeEnemyPack *p, const char *folder, char *why, size_t n);

/* The pack folder (under pe_enemies) an asset builds into: "re2:enemy/em31" -> "re2-em31". 0 or -1. */
int pe_enemy_pack_name(const char *asset_id, char *out, size_t n);
/* The "enemies" target for F1 > Import ("Build as an enemy"). */
int pe_enemy_target_register(void);
/* Install during host initialization. The callback can run on an import worker. */
void pe_enemy_target_on_changed(void (*callback)(void));
extern const PeImpTarget g_pe_enemy_target;

#endif
