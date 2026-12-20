#include "common.h"
#include "pe1/render_object.h"

/* Shared work vectors replace the PS1 scratchpad. The original routines
 * execute serially and address slots by the unsigned-byte bone index. */
static GteShortVector g_AnimBoneAngles[256];

/* Bank 11 (Carnegie Hall opening long dress) has 23 bones (no grip or skirt joints),
 * whereas combat weapon banks hold 31-bone (bank 10 evening dress) or 29-bone (banks 12/13)
 * clips. Remap those clips onto the 23-bone skeleton so combat poses stay upright and never
 * write past the 23-bone matrix buffer. */
static const u8 k_AnimGripToLongBone[23] = {
    0, 1, 2, 3, 4, 5, 6,
    10, 11, 12, 13, 14, 15, 16,
    20, 21, 22, 23, 24, 25, 26, 27, 28
};

/* Apply the two per-object rotation overrides on top of the decoded keyframe
 * angles, then rebuild the affected bone matrices. */
void Anim_BuildRotationMatrices(RenderObjectEntity *object, RenderAnimationDataHeader *data, int frame) {
    GteShortVector *angles = g_AnimBoneAngles;
    int i;

    if (data == 0) {
        return;
    }

    object->hit_body.radius = data->object_value7c;
    object->hit_body.value0 = data->object_value74;
    object->hit_body.value1 = data->object_value76;
    object->hit_body.value2 = data->object_value78;

    if (object->header != 0 && object->header->part_count == 23 &&
        (data->last_bone_index == 30 || data->last_bone_index == 28)) {
        RenderMatrix scratch[31];
        RenderObjectEntity sample = {0};
        sample.matrices = scratch;
        if ((data->encoding_flags & 3) == 2) {
            Anim_DecodeBoneRotationsShort(&sample, data, (s16)frame);
        } else {
            Anim_DecodeBoneRotationsByte(&sample, data, (s16)frame);
        }
        object->active_matrix = object->matrices;
        for (i = 0; i < 23; i++) {
            const int src = k_AnimGripToLongBone[i];
            object->matrices[i] = scratch[src];
            angles[i] = angles[src];
            Pgxp_StoreBoneRotYXZ(&object->matrices[i], angles[i].x, angles[i].y, angles[i].z);
        }
    } else if ((data->encoding_flags & 3) == 2) {
        Anim_DecodeBoneRotationsShort(object, data, (s16)frame);
    } else {
        Anim_DecodeBoneRotationsByte(object, data, (s16)frame);
    }

    for (i = 0; i < 2; i++) {
        int index = object->rotation_overrides[i].matrix_index;

        if (index > 0) {
            if (object->rotation_overrides[i].flags & 0x08) {
                ((GteShortVector *)angles)[index].x = object->rotation_overrides[i].x;
            } else if (object->rotation_overrides[i].flags & 0x01) {
                ((GteShortVector *)angles)[index].x += object->rotation_overrides[i].x;
            }
            if (object->rotation_overrides[i].flags & 0x10) {
                ((GteShortVector *)angles)[index].y = object->rotation_overrides[i].y;
            } else if (object->rotation_overrides[i].flags & 0x02) {
                ((GteShortVector *)angles)[index].y += object->rotation_overrides[i].y;
            }
            if (object->rotation_overrides[i].flags & 0x20) {
                ((GteShortVector *)angles)[index].z = object->rotation_overrides[i].z;
            } else if (object->rotation_overrides[i].flags & 0x04) {
                ((GteShortVector *)angles)[index].z += object->rotation_overrides[i].z;
            }
            /* The original slot offset selects the same work vector. */
            RotMatrixYXZ(&angles[index],
                         (GteMatrix *)&object->active_matrix[index]);
            Pgxp_StoreBoneRotYXZ(&object->active_matrix[index],
                                 angles[index].x, angles[index].y, angles[index].z);
        }
    }
}

/* Sample a weapon clip in scratch matrices so the playing clip keeps its
 * native root translation, legs and hit body. */
static void Anim_ApplyAyaPose(RenderObjectEntity *object, RenderAnimationDataHeader *data, int frame, int arms_only) {
    RenderMatrix matrices[31];
    RenderObjectEntity sample = {0};
    sample.matrices = matrices;
    Anim_BuildRotationMatrices(&sample, data, frame);
    if (object->header != 0 && object->header->part_count == 23 &&
        (data->last_bone_index == 30 || data->last_bone_index == 28)) {
        for (int i = arms_only ? 2 : 1; i <= 13; i++) {
            if (arms_only && (i == 7 || i == 8)) continue;
            const GteShortVector *angle = &g_AnimBoneAngles[k_AnimGripToLongBone[i]];
            RenderMatrix *matrix = &object->active_matrix[i];
            RotMatrixYXZ((GteShortVector *)angle, (GteMatrix *)matrix);
            Pgxp_StoreBoneRotYXZ(matrix, angle->x, angle->y, angle->z);
        }
        return;
    }
    for (int i = arms_only ? 2 : 1; i <= 19; i++) {
        if (arms_only && (i == 10 || i == 11)) continue;
        const GteShortVector *angle = &g_AnimBoneAngles[i];
        RenderMatrix *matrix = &object->active_matrix[i];
        RotMatrixYXZ((GteShortVector *)angle, (GteMatrix *)matrix);
        Pgxp_StoreBoneRotYXZ(matrix, angle->x, angle->y, angle->z);
    }
}

void Anim_ApplyAyaArmPose(RenderObjectEntity *object, RenderAnimationDataHeader *data, int frame) {
    Anim_ApplyAyaPose(object, data, frame, 1);
}

/* With the chest, neck and head: for an aim, which turns them too. */
void Anim_ApplyAyaUpperBodyPose(RenderObjectEntity *object, RenderAnimationDataHeader *data, int frame) {
    Anim_ApplyAyaPose(object, data, frame, 0);
}

/* Bone rotation keyframe decoders for the byte- and halfword-packed
 * animation formats. */

void Anim_DecodeBoneRotationsByte(RenderObjectEntity *object, RenderAnimationDataHeader *data, s16 frame) {
    GteShortVector *angle;
    s32 bone;
    s32 value;
    s32 *translation;
    s32 stride;
    s32 byteStride;
    s32 frameIndex;
    RenderMatrix *matrix;
    u8 sampleX;
    u8 sampleY;
    u8 sampleZ;
    u8 *cursor;
    s16 *angleZ;
    u8 *byteSamples;
    s16 *shortSamples;

    angle = g_AnimBoneAngles;
    cursor = (u8 *)(data + 1);
    bone = 0;
    matrix = object->matrices;
    object->active_matrix = matrix;
    translation = matrix->translation;
    stride = (data->frame_count >> 1) + 1;
    stride = stride * 4;
    do {
        shortSamples = ((RenderAnimShortChannel *)cursor)->samples.signed_values;
        if (((RenderAnimShortChannel *)cursor)->constant_marker != 0) {
            value = shortSamples[0];
            cursor += 4;
        } else {
            value = shortSamples[frame];
            cursor += stride;
        }
        *translation = value;
        bone += 1;
        translation += 1;
    } while (bone < 3);
    bone = 0;
    stride = (data->frame_count >> 2) + 1;
    if (data->last_bone_index >= bone) {
        frameIndex = frame;
        byteStride = stride * 4;
        angleZ = &angle->z;
        do {
            byteSamples = ((RenderAnimByteChannel *)cursor)->value_or_samples;
            if (((RenderAnimByteChannel *)cursor)->constant_marker != 0) {
                sampleX = byteSamples[0];
                cursor += 4;
            } else {
                sampleX = byteSamples[frameIndex];
                cursor += byteStride;
            }
            angle->x = sampleX * 0x10;
            byteSamples = ((RenderAnimByteChannel *)cursor)->value_or_samples;
            if (((RenderAnimByteChannel *)cursor)->constant_marker != 0) {
                sampleY = byteSamples[0];
                cursor += 4;
            } else {
                sampleY = byteSamples[frameIndex];
                cursor += byteStride;
            }
            angleZ[-1] = sampleY * 0x10;
            byteSamples = ((RenderAnimByteChannel *)cursor)->value_or_samples;
            /* Both branches store z, so their shared tail is cross-jumped and
             * the store stays ahead of the RotMatrixYXZ argument setup. */
            if (((RenderAnimByteChannel *)cursor)->constant_marker != 0) {
                sampleZ = byteSamples[0];
                cursor += 4;
                angleZ[0] = sampleZ * 0x10;
            } else {
                sampleZ = byteSamples[frameIndex];
                cursor += byteStride;
                angleZ[0] = sampleZ * 0x10;
            }
            RotMatrixYXZ(angle, (GteMatrix *)matrix);
            Pgxp_StoreBoneRotYXZ(matrix, angle->x, angle->y, angle->z);
            matrix++;
            angleZ += 4;
            angle++;
        } while (data->last_bone_index >= ++bone);
    }
}

void Anim_DecodeBoneRotationsShort(RenderObjectEntity *object, RenderAnimationDataHeader *data, s16 frame) {
    GteShortVector *angle;
    s16 bone;
    s32 value;
    s32 *translation;
    s32 stride;
    s32 frameOffset;
    s32 channelStride;
    RenderMatrix *matrix;
    u16 sampleX;
    u16 sampleY;
    u16 sampleZ;
    u8 *cursor;
    s16 *angleZ;
    s16 *samples;
    u16 *sampleBase;

    angle = g_AnimBoneAngles;
    cursor = (u8 *)(data + 1);
    bone = 0;
    matrix = object->matrices;
    object->active_matrix = matrix;
    translation = matrix->translation;
    stride = (data->frame_count >> 1) + 1;
    do {
        samples = ((RenderAnimShortChannel *)cursor)->samples.signed_values;
        if (((RenderAnimShortChannel *)cursor)->constant_marker != 0) {
            value = samples[0];
            cursor += 4;
        } else {
            value = samples[frame];
            cursor += stride * 4;
        }
        *translation = value;
        translation += 1;
    } while (++bone < 3);
    bone = 0;
    if (data->last_bone_index >= bone) {
        frameOffset = frame * 2;
        channelStride = stride * 4;
        angleZ = &angle->z;
        do {
            sampleBase = ((RenderAnimShortChannel *)cursor)->samples.unsigned_values;
            if (((RenderAnimShortChannel *)cursor)->constant_marker != 0) {
                sampleX = ((RenderAnimShortChannel *)cursor)->samples.unsigned_values[0];
                cursor = cursor + 4;
            } else {
                sampleX = *(u16 *)((u8 *)sampleBase + frameOffset);
                cursor = cursor + channelStride;
            }
            angle->x = sampleX;
            sampleBase = ((RenderAnimShortChannel *)cursor)->samples.unsigned_values;
            if (((RenderAnimShortChannel *)cursor)->constant_marker != 0) {
                sampleY = ((RenderAnimShortChannel *)cursor)->samples.unsigned_values[0];
                cursor = cursor + 4;
            } else {
                sampleY = *(u16 *)((u8 *)sampleBase + frameOffset);
                cursor = cursor + channelStride;
            }
            /* Keep the vector pointer live through the Y-channel store. */
            angleZ[-1] = sampleY;
            sampleBase = ((RenderAnimShortChannel *)cursor)->samples.unsigned_values;
            if (((RenderAnimShortChannel *)cursor)->constant_marker != 0) {
                sampleZ = ((RenderAnimShortChannel *)cursor)->samples.unsigned_values[0];
                cursor = cursor + 4;
                angleZ[0] = sampleZ;
            } else {
                sampleZ = *(u16 *)((u8 *)sampleBase + frameOffset);
                cursor = cursor + channelStride;
                angleZ[0] = sampleZ;
            }
            RotMatrixYXZ(angle, (GteMatrix *)matrix);
            Pgxp_StoreBoneRotYXZ(matrix, angle->x, angle->y, angle->z);
            matrix++;
            angleZ += 4;
            angle++;
        } while (++bone <= data->last_bone_index);
    }
}
