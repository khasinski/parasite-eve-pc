#ifndef PE_IMP_BONES_H
#define PE_IMP_BONES_H
/* Which of a custom model's joints is each of a person's (PE_JOINT_*, pe_imp_rig.h), by the names the
 * common tools give: Mixamo, Blender (and Rigify), Unreal, 3ds Max Biped, VRM, Character Creator, Meshy.
 * A joint's name is taken apart into words, the side and the words that only name the rig are put
 * aside, and what is left is looked up. Another tool's words are added with pe_imp_bones_add_name. */
#include "pe_imp_mesh.h"
#include "pe_imp_rig.h"

/* The words for a joint, for either side: an upper arm, a thigh... (bones that only share a name with
 * one, a twist bone or an IK target, don't match, since every word counts). */
enum { PE_BONE_HIPS, PE_BONE_NECK, PE_BONE_HEAD, PE_BONE_UPPER_ARM, PE_BONE_FOREARM, PE_BONE_HAND,
       PE_BONE_THIGH, PE_BONE_SHIN, PE_BONE_FOOT, PE_BONES };

/* `name`: the words run together in lower case, without the side ("upperarm"). 0, or -1 (full, bad). */
int pe_imp_bones_add_name(const char *name, int bone);

/* joint[PE_JOINT_*] = the mesh's joint. The chest is where the arms meet, whatever it is called; a
 * model without a neck joint has its head's. 0, or -1 with what is missing in `why`. */
int pe_imp_bones_by_name(const PeImpMesh *m, int joint[PE_JOINTS], char *why, size_t n);

#endif
