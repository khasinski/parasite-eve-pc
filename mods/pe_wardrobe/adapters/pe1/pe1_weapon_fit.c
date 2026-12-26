/* How Aya holds a weapon from another game. See pe1_weapon_fit.h; tested by pe_mod_weapon_hold_test.c. */
#include "pe1_weapon_fit.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define AYA_HEIGHT 555.0                     /* her joint height in her own units, as owner_height is measured */
#define REACH 265                            /* leaves rifles nearly life size and a gunblade about 300 long */
#define PI 3.14159265358979323846

/* Lengths measured on the disc's own models. With the handgun and the special ones her hands meet at the
 * grip; with the rest her left one is 34 to 95 further along. */
static const Pe1WeaponKind k_kinds[PE1_WEAPON_KINDS] = {
    [PE1_WEAPON_HANDGUN] = {"Handgun", PE_IMP_WEAPON_GUN, 64, REACH, 0},
    [PE1_WEAPON_SHOTGUN] = {"Shotgun", PE_IMP_WEAPON_GUN, 265, REACH, 1},
    [PE1_WEAPON_SMG] = {"Submachine gun", PE_IMP_WEAPON_GUN, 117, REACH, 1},
    [PE1_WEAPON_RIFLE] = {"Rifle", PE_IMP_WEAPON_GUN, 281, REACH, 1},
    [PE1_WEAPON_GRENADE] = {"Grenade launcher", PE_IMP_WEAPON_GUN, 254, REACH, 1},
    [PE1_WEAPON_ROCKET] = {"Rocket launcher", PE_IMP_WEAPON_GUN, 292, REACH, 1},
    [PE1_WEAPON_SPECIAL] = {"Special", PE_IMP_WEAPON_GUN, 64, REACH, 0},
    [PE1_WEAPON_CLUB] = {"Club", PE_IMP_WEAPON_MELEE, 145, REACH, 0},
};
/* Her fist, in the frame her weapons are stored in: where a weapon's forward, up and left go. It
 * closes round Z, thumb at -Z, the side the top is on. A gun points along +Y. With the club her wrist
 * is turned the other way: the long end, the one that strikes, is at -Y, and a blade takes its place. */
static const double k_gun[3][3] = {{0, 1, 0}, {0, 0, -1}, {1, 0, 0}};
static const double k_blade[3][3] = {{0, -1, 0}, {0, 0, -1}, {-1, 0, 0}};

const Pe1WeaponKind *pe1_weapon_kind(int kind) {
    return kind > 0 && kind < PE1_WEAPON_KINDS ? &k_kinds[kind] : NULL;
}

int pe1_weapon_suits(const PeImpWeaponInfo *info, int kind, char *why, size_t n) {
    const Pe1WeaponKind *k = pe1_weapon_kind(kind);
    const char *no = !k ? "no such kind of weapon"
                   : !(info->uses & k->use) ? (k->use == PE_IMP_WEAPON_GUN ? "It isn't a gun" : "It isn't a melee weapon")
                   : info->traits & PE_IMP_WEAPON_WORN ? "It is worn, not held"
                   : info->traits & PE_IMP_WEAPON_JOINTED ? "It bends, hers are stiff"
                   : info->hands != 1 ? "It comes in a pair"
                   : !(info->traits & PE_IMP_WEAPON_GRIPPED) ? "Its grip isn't known"
                   : info->owner_height <= 0 ? "Its size isn't known"
                   : (info->traits & PE_IMP_WEAPON_TWO_HANDED) && !k->two_hands ? "It takes two hands" : NULL;
    if (no) snprintf(why, n, "%s", no);
    return !no;
}

uint32_t pe1_weapon_uses(const PeImpWeaponInfo *info, char *why, size_t n) {
    uint32_t uses = 0;
    for (int kind = PE1_WEAPON_HANDGUN; kind < PE1_WEAPON_KINDS; kind++)
        if ((info->uses & k_kinds[kind].use) && pe1_weapon_suits(info, kind, why, n)) uses |= k_kinds[kind].use;
    if (!info->uses) snprintf(why, n, "It has no use");
    return uses;
}

/* how far it goes ahead of the grip and behind it, along the barrel or blade, in the Model's units */
static void ends_of(const PeImpModel *m, const PeImpWeaponInfo *info, const double along[3], double *ahead, double *behind) {
    *ahead = *behind = 0;
    for (uint32_t p = 0; p < m->parts; p++) {
        if (info->part >= 0 && (uint32_t)info->part != p) continue;
        const PeImpPart *pt = &m->part[p];
        for (uint32_t i = 0; i < pt->tris + pt->quads; i++) {
            const PeImpFace *f = i < pt->tris ? &pt->tri[i] : &pt->quad[i - pt->tris];
            for (int c = 0; c < (i < pt->tris ? 3 : 4); c++) {
                double d = 0;
                for (int a = 0; a < 3; a++) d += along[a] * (f->v[c][a] + (p < m->bones ? m->pos[p][a] : 0) - info->grip[a]);
                if (d > *ahead) *ahead = d;
                if (-d > *behind) *behind = -d;
            }
        }
    }
}

int pe1_weapon_hold(const PeImpModel *m, const PeImpWeaponInfo *info, int kind, Pe1WeaponHold *out, char *why, size_t n) {
    memset(out, 0, sizeof *out);
    if (!pe1_weapon_suits(info, kind, why, n)) return -1;
    const Pe1WeaponKind *k = pe1_weapon_kind(kind);
    /* The weapon's own axes, straightened: forward (droops below -Z), up, left. */
    const double d = info->droop * PI / 1800;
    const double axis[3][3] = {{0, sin(d), -cos(d)}, {0, -cos(d), -sin(d)}, {1, 0, 0}};
    double ahead, behind;
    ends_of(m, info, axis[0], &ahead, &behind);
    if (ahead <= 0) { snprintf(why, n, "nothing of it is ahead of the hand"); return -1; }
    out->scale = AYA_HEIGHT / info->owner_height;
    if (ahead * out->scale > k->reach) out->scale = k->reach / ahead;
    out->length = (ahead + behind) * out->scale;
    const double (*to)[3] = k->use == PE_IMP_WEAPON_MELEE ? k_blade : k_gun;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) {
            for (int i = 0; i < 3; i++) out->turn[r][c] += to[i][r] * axis[i][c];
            out->turn[r][c] *= out->scale;
        }
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) out->at[r] -= out->turn[r][c] * info->grip[c];
    return 0;
}

void pe1_weapon_place(const Pe1WeaponHold *hold, int16_t (*vert)[3], int count) {
    for (int i = 0; i < count; i++) {
        double v[3];
        for (int r = 0; r < 3; r++) {
            v[r] = hold->at[r];
            for (int c = 0; c < 3; c++) v[r] += hold->turn[r][c] * vert[i][c];
        }
        for (int r = 0; r < 3; r++) vert[i][r] = (int16_t)lrint(v[r] < -32768 ? -32768 : v[r] > 32767 ? 32767 : v[r]);
    }
}
