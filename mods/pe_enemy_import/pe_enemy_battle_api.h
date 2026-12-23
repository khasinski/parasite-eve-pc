#ifndef PE_ENEMY_BATTLE_API_H
#define PE_ENEMY_BATTLE_API_H

/* "enemy_battle" v1 (pe_enemy_import): a mod decides who fights in a battle of imported enemies.
 *
 * The Fights page picks one pack for the next battle. A mod that brings its own fights (the enemies
 * of a room it shows, a summons mid-fight) sets them here instead:
 *
 *   - Before the battle: begin_roster, then add each enemy: its pack, a number of the mod's own for it
 *     (`slot`: its room's enemy slot, 0..31, or -1), and where it starts beside Aya. The room's own
 *     battle then has these enemies in it (the room's own enemies sent away, unless kept). add_clip
 *     gives one a clip of the mod's choosing (a move it was busy at in its room). Or with no room
 *     battle at all: start_here, then here_step each field frame until the battle is on.
 *   - During it: join brings one more in; foes lists them with their slots, places, and whether they
 *     stand or are beaten; set_stats sets one's HP and EXP; order_targets puts the game's target list
 *     in the mod's order; chosen_target is where the player's pick is. After it, defeated says which
 *     of the roster were beaten.
 *
 * How each enemy fights is still PE's, or a controller's (pe_enemy_control.h): its `foe` numbers are
 * the same, and its view has the enemy's `slot`. Positions are field units. Main thread only;
 * list "pe_enemy_import" in the mod's requires. */

#include <stdint.h>

#define PE_ENEMY_BATTLE "enemy_battle"
#define PE_ENEMY_BATTLE_VERSION 1
#define PE_ENEMY_BATTLE_FOES 7        /* imported enemies in one battle at once (the game's 7 enemy places) */
#define PE_ENEMY_BATTLE_SLOTS 32      /* slot numbers 0..31 */

typedef struct PeEnemyBattleFoe {
    int foe;                      /* its number (enemy_control's) */
    int slot;                     /* the mod's slot for it, -1: none */
    double x, z;
    int alive;                    /* 1 standing; -2 beaten, its death under way; 0 beaten and gone (its foe
                                   * number may go to a joiner); -1 gone unbeaten (enemy_control's leave) */
    int winding_up;               /* PE's own rules: an attack started that hasn't landed yet */
} PeEnemyBattleFoe;

typedef struct PeEnemyBattleApi {
    uint32_t struct_size;
    /* ---- before a battle ---- */
    /* An empty roster for the next battle, in place of the Fights page's pick. `send_away`: the room's
     * own enemies leave the battle as it opens. 0, or -1 during a battle. */
    int (*begin_roster)(int send_away);
    /* Roster enemy n (0 first): `pack` a folder under the enemy packs; `slot` as above; with `placed`
     * it starts dx, dz from Aya, else PE lines them up ahead of her; `forms`: its later forms come
     * with it (its pack's next_form). n, or -1 (no such pack, a full roster, a battle on). */
    int (*add)(const char *pack, int slot, int placed, double dx, double dz, int forms);
    /* The enemy with this slot walks `speed` a frame in battle (0: its pack's speed). Kept until set
     * again. 0, or -1 for a bad slot. */
    int (*set_pace)(int slot, double speed);
    /* A battle right where Aya stands, without a room battle: the steps of the game's battle-entry
     * opcode. `mode` is that opcode's argument (2: the field's random battles). Add a roster first.
     * While the battle lasts the room's own actors aren't drawn. 0, or -1 (a battle on or starting,
     * or no texture memory for the first enemy). */
    int (*start_here)(int mode);
    /* Each field frame after start_here: 1 once the battle is on, 0 meanwhile, -1 if it failed. */
    int (*here_step)(void);
    /* ---- during it ---- */
    /* 1 while a battle with imported enemies is on and they have come in, else 0. */
    int (*active)(void);
    /* One more enemy comes in at x, z: its foe number, or -1 (no battle, no room, no such pack, no
     * texture memory). */
    int (*join)(const char *pack, int slot, double x, double z);
    /* The battle's imported enemies, at most `max`: how many. */
    int (*foes)(PeEnemyBattleFoe *out, int max);
    /* A standing enemy's HP (its full HP too) and the EXP it gives. 0, or -1. */
    int (*set_stats)(int foe, int hp, int exp);
    /* The game's target list: the enemies with these slots first, in this order, then the rest as the
     * game sorted them. A list the game has just built starts on the first; one already showing keeps
     * the player's pick. */
    void (*order_targets)(const int *slots, int n);
    /* While the player picks a target: 0 and where it stands, else -1. */
    int (*chosen_target)(double *x, double *z);
    /* ---- after it ---- */
    /* Bit n set: roster enemy n was beaten in the last battle. */
    unsigned (*defeated)(void);
    /* ---- before a battle, again ---- */
    /* Roster enemy n's pack gets one more clip, `name`: move `move` of the animation asset `asset` in the
     * import store (as "re2:enemy/em10/moves"), played where the enemy stands (no travel, no sounds),
     * for its controller to play (pe_enemy_pack_anim). A pack two of the roster share gets it once.
     * The clip goes with the pack after the battle. Its anim index, or -1 (no such roster enemy or
     * asset, another skeleton, a full pack, a battle on). */
    int (*add_clip)(int n, const char *asset, unsigned move, const char *name);
} PeEnemyBattleApi;

#endif
