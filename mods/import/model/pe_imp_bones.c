/* A person's joints by name: see pe_imp_bones.h. */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "pe_imp_bones.h"

typedef struct { const char *name; int bone; } Name;
static const Name k_names[] = {
    {"hips", PE_BONE_HIPS}, {"hip", PE_BONE_HIPS}, {"pelvis", PE_BONE_HIPS},
    {"neck", PE_BONE_NECK}, {"head", PE_BONE_HEAD},
    {"upperarm", PE_BONE_UPPER_ARM}, {"uparm", PE_BONE_UPPER_ARM}, {"arm", PE_BONE_UPPER_ARM},
    {"forearm", PE_BONE_FOREARM}, {"lowerarm", PE_BONE_FOREARM}, {"lowarm", PE_BONE_FOREARM}, {"elbow", PE_BONE_FOREARM},
    {"hand", PE_BONE_HAND}, {"wrist", PE_BONE_HAND},
    {"upleg", PE_BONE_THIGH}, {"upperleg", PE_BONE_THIGH}, {"thigh", PE_BONE_THIGH},
    {"leg", PE_BONE_SHIN}, {"lowerleg", PE_BONE_SHIN}, {"lowleg", PE_BONE_SHIN}, {"calf", PE_BONE_SHIN}, {"shin", PE_BONE_SHIN}, {"knee", PE_BONE_SHIN},
    {"foot", PE_BONE_FOOT}, {"ankle", PE_BONE_FOOT},
};
/* words that name the rig, not the bone */
static const char *const k_rig_words[] = {"mixamorig", "bip", "biped", "valvebiped", "def", "org", "cc", "base", "j", "c", "jnt", "joint", "bone", "armature", "rig"};

#define ADDED_MAX 64
static struct { char name[32]; int bone; } s_added[ADDED_MAX];
static int s_adds;

int pe_imp_bones_add_name(const char *name, int bone) {
    if (!name || !*name || strlen(name) >= sizeof s_added[0].name || bone < 0 || bone >= PE_BONES || s_adds == ADDED_MAX) return -1;
    snprintf(s_added[s_adds].name, sizeof s_added[0].name, "%s", name);
    s_added[s_adds++].bone = bone;
    return 0;
}

static int look_up(const char *s) {
    for (int i = s_adds - 1; i >= 0; i--) if (!strcmp(s_added[i].name, s)) return s_added[i].bone;
    for (unsigned i = 0; i < sizeof k_names / sizeof *k_names; i++) if (!strcmp(k_names[i].name, s)) return k_names[i].bone;
    return -1;
}

/* The bone a name means, or -1; side: 1 left, -1 right, 0 none said. */
static int meaning(const char *name, int *side) {
    char rest[PE_IMP_MESH_NAME] = "", word[PE_IMP_MESH_NAME];
    size_t used = 0;
    *side = 0;
    for (const char *c = name; *c;) {
        size_t k = 0;
        if (!isalpha((unsigned char)*c)) { c++; continue; }       /* numbers and marks part words */
        /* a word: "LeftUpLeg" is three; "DEF" is one */
        const int caps = isupper((unsigned char)c[0]) && isupper((unsigned char)c[1]);
        do word[k++] = (char)tolower((unsigned char)*c++);
        while (isalpha((unsigned char)*c) && (caps ? isupper((unsigned char)*c) && !islower((unsigned char)c[1]) : !isupper((unsigned char)*c)));
        word[k] = 0;
        int skip = 0;
        if (!strcmp(word, "l") || !strcmp(word, "left")) { *side = 1; continue; }
        if (!strcmp(word, "r") || !strcmp(word, "right")) { *side = -1; continue; }
        for (unsigned i = 0; i < sizeof k_rig_words / sizeof *k_rig_words; i++) skip |= !strcmp(word, k_rig_words[i]);
        if (skip) continue;
        memcpy(rest + used, word, k + 1), used += k;              /* no longer than the name */
    }
    int b = look_up(rest);
    if (b < 0 && !*side) {                                         /* "leftarm", "armright": one word */
        static const struct { const char *s; int side; } k_side[] = {{"left", 1}, {"right", -1}};
        for (int i = 0; i < 2 && b < 0; i++) {
            const size_t l = strlen(k_side[i].s);
            if (used <= l) continue;
            if (!strncmp(rest, k_side[i].s, l)) b = look_up(rest + l);
            else if (!strcmp(rest + used - l, k_side[i].s)) rest[used - l] = 0, b = look_up(rest);
            if (b >= 0) *side = k_side[i].side;
        }
    }
    if (b == PE_BONE_HIPS && *side) b = strcmp(rest, "hip") ? -1 : PE_BONE_THIGH;      /* "hip.L" is where the leg starts */
    return b;
}

static int depth(const PeImpMesh *m, int j) {
    int d = 0;
    while ((j = m->joint[j].parent) >= 0) d++;
    return d;
}

static int above(const PeImpMesh *m, int a, int j) {
    for (; j >= 0; j = m->joint[j].parent) if (j == a) return 1;
    return 0;
}

int pe_imp_bones_by_name(const PeImpMesh *m, int joint[PE_JOINTS], char *why, size_t n) {
    static const struct { int bone, side, joint; const char *say; } k_need[] = {
        {PE_BONE_HIPS, 0, PE_JOINT_HIPS, "hips"}, {PE_BONE_HEAD, 0, PE_JOINT_HEAD, "head"},
        {PE_BONE_UPPER_ARM, 1, PE_JOINT_UPPER_ARM_L, "left upper arm"}, {PE_BONE_FOREARM, 1, PE_JOINT_FOREARM_L, "left forearm"},
        {PE_BONE_HAND, 1, PE_JOINT_HAND_L, "left hand"}, {PE_BONE_UPPER_ARM, -1, PE_JOINT_UPPER_ARM_R, "right upper arm"},
        {PE_BONE_FOREARM, -1, PE_JOINT_FOREARM_R, "right forearm"}, {PE_BONE_HAND, -1, PE_JOINT_HAND_R, "right hand"},
        {PE_BONE_THIGH, 1, PE_JOINT_THIGH_L, "left thigh"}, {PE_BONE_SHIN, 1, PE_JOINT_SHIN_L, "left shin"},
        {PE_BONE_FOOT, 1, PE_JOINT_FOOT_L, "left foot"}, {PE_BONE_THIGH, -1, PE_JOINT_THIGH_R, "right thigh"},
        {PE_BONE_SHIN, -1, PE_JOINT_SHIN_R, "right shin"}, {PE_BONE_FOOT, -1, PE_JOINT_FOOT_R, "right foot"},
        {PE_BONE_NECK, 0, PE_JOINT_NECK, NULL},
    };
    int at[PE_BONES][3], deep[PE_BONES][3];
    if (why && n) why[0] = 0;
    memset(at, -1, sizeof at);
    for (int j = 0; j < PE_JOINTS; j++) joint[j] = -1;
    for (uint32_t j = 0; j < m->joints; j++) {
        int side, b = meaning(m->joint[j].name, &side);
        if (b < 0) continue;
        const int d = depth(m, (int)j);          /* of several (a limb in pieces), the one the rest hang from */
        if (at[b][side + 1] < 0 || d < deep[b][side + 1]) at[b][side + 1] = (int)j, deep[b][side + 1] = d;
    }
    size_t used = 0;
    for (unsigned i = 0; i < sizeof k_need / sizeof *k_need; i++) {
        joint[k_need[i].joint] = at[k_need[i].bone][k_need[i].side + 1];
        if (joint[k_need[i].joint] >= 0 || !k_need[i].say || !why || used + 1 >= n) continue;
        const int u = snprintf(why + used, n - used, "%s%s", used ? ", " : "no joint named as the ", k_need[i].say);
        used += u > 0 ? (size_t)u : 0;
    }
    for (unsigned i = 0; i < sizeof k_need / sizeof *k_need; i++) if (k_need[i].say && joint[k_need[i].joint] < 0) return -1;
    if (joint[PE_JOINT_NECK] < 0 || !above(m, joint[PE_JOINT_NECK], joint[PE_JOINT_HEAD])) joint[PE_JOINT_NECK] = joint[PE_JOINT_HEAD];
    /* each limb in one chain, or the names mean something else */
    for (int j = PE_JOINT_UPPER_ARM_L; j < PE_JOINTS; j += 3)
        for (int k = 1; k < 3; k++)
            if (!above(m, joint[j + k - 1], joint[j + k]) || joint[j + k - 1] == joint[j + k]) {
                if (why && n) snprintf(why, n, "joint %.40s does not hang from %.40s", m->joint[joint[j + k]].name, m->joint[joint[j + k - 1]].name);
                return -1;
            }
    int chest = joint[PE_JOINT_UPPER_ARM_L];
    while (chest >= 0 && !above(m, chest, joint[PE_JOINT_UPPER_ARM_R])) chest = m->joint[chest].parent;
    if (chest < 0) { if (why && n) snprintf(why, n, "the arms are not on one skeleton"); return -1; }
    joint[PE_JOINT_CHEST] = chest;
    return 0;
}
