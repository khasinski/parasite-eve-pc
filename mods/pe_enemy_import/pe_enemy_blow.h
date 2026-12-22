/* An enemy's blow, for any host's battle: the RE2 move it plays, what it takes, where it starts and how
 * it lands. The numbers are each game's own (pe_enemy_blows_re2.c and the PE1 battle's habits); the rules
 * here are shared. Distances are the source game's units, frames its 30 a second, life its player's 200. */
#ifndef PE_ENEMY_BLOW_H
#define PE_ENEMY_BLOW_H

#include "pe_enemy_pack.h"

/* One of its attacks, by the RE2 move the importer made the attack clip from (pe_src_re2_enemies.c names
 * them): what it takes, whether it poisons her, and the distances it is used between (0: the habit's
 * reach, no least distance). A clip whose move isn't listed is the importer's guess and isn't used. */
typedef struct PeBlow {
    int move;                        /* -1 ends the list */
    int damage;                      /* RE2 life points of her 200 (0 with poison: no life, only the poison) */
    int poison;                      /* RE2's poison (ESP_R.C) */
    int reach, least;
    /* RE2's own test for it landing (PE_TEST_CLIP: the clip's hit frame within reach), once, on RE2
     * frames from..to of its clip (the PE1 battle's pe_blow_test). `part` (and `part2`, both hands) are RE2 body parts,
     * the pack's bones. */
    int test, part, part2, from, to, near, width;
    int cone;                        /* PE_TEST_TOUCH: Aya within this turn of its facing either way */
    int turn;                        /* it turns toward Aya by up to this a frame while it plays (Goto00) */
    const char *clip;                /* the importer's named clip for it, where it isn't one of the attacks */
    int hold;                        /* landing, it takes hold of her (the habit's hold numbers) */
    /* its landing frames are the ones its clip marks as hitting (RE2's own frame flags, kept by the
     * importer as PE_ENEMY_EVENT_HIT), in place of from..to */
    int marked;
    int when;                        /* PE_WHEN_*: it starts only while Aya reels, or only while she doesn't */
    int face;                        /* it starts with Aya within this turn of its facing (0: the habit's cone) */
    /* it starts only once `every` (plus up to `every_spread` at random) of its other attacks have started
     * since it last did, unless her life (of 200) is below `low` */
    int every, every_spread, low;
    int kill_below;                  /* landing on her with less life than this (of 200), it kills her */
    int down_to;                     /* landing on her with more than down_to + damage, it leaves her at down_to */
} PeBlow;
enum { PE_WHEN_ANY, PE_WHEN_REELING, PE_WHEN_STEADY };
#define PE_BLOW_KILLS 500            /* RE2's Pl_life_down(500): more than her whole life */

/* PE_TEST_TOUCH: its body within `near` of Aya and her within `cone` of its facing, on any frame of
 * from..to: a blow that lands by flying or running into her (EM3A.C Bodyatck_ck), so no pose is the
 * contact one. PE_TEST_NEAR: the part within `near` of Aya (Em2a_Att_ck). PE_TEST_ARC: Aya inside the arc the part
 * swept since the frame before, `near` wider each side, and nearer than half the part's distance from
 * the body now and a frame before plus 500 and `width` times her width (Att_ck2, Em2b_att_ck2). */
enum { PE_TEST_CLIP, PE_TEST_NEAR, PE_TEST_ARC, PE_TEST_TOUCH };
#define PE_BLOWS_END {-1, 0, 0, 0, 0}

/* What blow `b` takes from a player with `life` (of 200): its damage, PE_BLOW_KILLS below its kill_below,
 * or what leaves her at its down_to */
int pe_blow_damage(const PeBlow *b, int life);

/* Whether blow `b` may land on pack frame `frame` (RE2 frame `count`) of clip `an`: count within from..to,
 * or for a marked blow a frame the clip marks as hitting. A clip with no marks (a pack built before the
 * importer kept them) lands on `hit`, the attack's hit frame, and the two after it; with no hit frame
 * (-1, a named clip) it doesn't land. */
int pe_blow_window(const PeBlow *b, const PeEnemyAnim *an, int frame, int count, int hit);

/* Whether clip `an` marks any frame as hitting */
int pe_anim_marked(const PeEnemyAnim *an);

#endif
