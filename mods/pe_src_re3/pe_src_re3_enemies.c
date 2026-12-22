/* Resident Evil 3's enemies as Parasite Eve fights them: profiles for the enemies builder
 * (pe_enemy_import). Reach (an attack's 3rd number) is 0: the builder measures how far in front the
 * model gets at the blow frame. */
#include "pe_src_re3.h"

/* Nemesis = EM34 (coat, normal form): m0 idle, m1 walk, m7-m10 the attacks (the only moves with hit
 * frames), m19 hurt, m21 death; footsteps on the walk, swings on the attacks. */
const PeImpEnemyProfile g_re3_nemesis = {
    .name = "Nemesis",
    .moves = "enemy/nemesis/moves",
    .sounds = "sound/e_34/tone", .sound_count = 16,
    .hp = 240, .exp = 60, .defense = 10,
    .height = 680,                            /* Aya is about 500 */
    .yaw = 3072,                              /* RE3 models face +x (Cerberus's head) */
    .anim = {{"idle", 0}, {"walk", 1}, {"hurt", 19}, {"die", 21}, {"punch", 7}, {"swing", 10}},
    .attack = {{"punch", 32, 0}, {"swing", 40, 0}},
    .speed = 9, .charge = 40, .radius = 300, .stagger = 1,
};

