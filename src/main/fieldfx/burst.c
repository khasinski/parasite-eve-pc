#include "common.h"
#include "pe1/akao/commands.h"
#include "pe1/battle.h"
#include "pe1/battle_runtime.h"
#include "pe1/field_actor.h"
#include "pe1/field_billboard.h"
#include "pe1/field_effect_modules.h"
#include "pe1/field_glow_sprite.h"
#include "pe1/field_sprite_draw.h"
#include "pe1/field_sprite_state.h"
#include "pe1/fieldfx_particle.h"
#include "pe1/fieldfx_slot.h"
#include "pe1/fieldfx_state.h"
#include "pe1/fieldfx_task.h"
#include "pe1/fixed_point.h"
#include "pe1/game_state.h"
#include "pe1/gte_types.h"
#include "pe1/psyq_libc.h"
#include "pe1/random.h"

void PointSprite_PlantScript(PmSlotHeader *object) {
    FieldActor *actor;
    void **slot;

    slot = FieldFx_GetSlot((FieldFxObject *)object);
    *slot = g_PointSpriteScript;
    actor = ((FieldFxObjectPrefix *)object)->actor;

    g_PointSpriteActorPosition.x = actor->pos_x >> 16;
    g_PointSpriteActorPosition.y = actor->pos_y >> 16;
    g_PointSpriteActorPosition.z = actor->pos_z >> 16;
    g_PointSpriteOwner = actor;

    g_PointSpriteStreakSprite.oriented.rotation.x = 0;
    g_PointSpriteStreakSprite.oriented.rotation.y = 0;
    g_PointSpriteStreakSprite.oriented.rotation.z = 0;
    g_PointSpriteStreakSprite.oriented.cell = 0x68;
    g_PointSpriteStreakSprite.oriented.clut = 0;
    g_PointSpriteStreakSprite.oriented.depth = -100;

    g_PointSpriteState0.oriented.rotation.x = 0x400;
    g_PointSpriteState0.oriented.rotation.y = 0;
    g_PointSpriteState0.oriented.rotation.z = 0;
    g_PointSpriteState0.oriented.cell = 0x68;
    g_PointSpriteState0.oriented.clut = 0;
    g_PointSpriteState0.oriented.depth = 0;

    g_PointSpriteGroundRingSprite.oriented.rotation.x = 0x400;
    g_PointSpriteGroundRingSprite.oriented.rotation.y = 0;
    g_PointSpriteGroundRingSprite.oriented.rotation.z = 0;
    g_PointSpriteGroundRingSprite.oriented.cell = 0x68;
    g_PointSpriteGroundRingSprite.oriented.clut = 0;
    g_PointSpriteGroundRingSprite.oriented.depth = -100;
    g_PointSpriteGroundRingSprite.oriented.rgb[0] = 0xA0;
    g_PointSpriteGroundRingSprite.oriented.rgb[1] = 0xA0;
    g_PointSpriteGroundRingSprite.oriented.rgb[2] = 0xA0;

    g_PointSpriteState4.oriented.rotation.x = 0x400;
    g_PointSpriteState4.oriented.rotation.y = 0;
    g_PointSpriteState4.oriented.rotation.z = 0;
    g_PointSpriteState4.oriented.cell = 0x46;
    g_PointSpriteState4.oriented.clut = 0x30;
    g_PointSpriteState4.oriented.depth = -0x50;
    g_PointSpriteState4.oriented.rgb[0] = 0x80;
    g_PointSpriteState4.oriented.rgb[1] = 0x80;
    g_PointSpriteState4.oriented.rgb[2] = 0x80;

    g_PointSpriteState1.oriented.scale.x = 0x1A8;
    g_PointSpriteState1.oriented.scale.y = 0x1A8;
    g_PointSpriteState1.oriented.scale.z = 0x1A8;
    g_PointSpriteState1.oriented.rotation.x = 0;
    g_PointSpriteState1.oriented.rotation.y = 0;
    g_PointSpriteState1.oriented.rotation.z = 0;
    g_PointSpriteState1.oriented.cell = 0xBC;
    g_PointSpriteState1.oriented.clut = 8;
    g_PointSpriteState1.oriented.depth = 0;
    g_PointSpriteState1.oriented.rgb[0] = 0x80;
    g_PointSpriteState1.oriented.rgb[1] = 0x80;
    g_PointSpriteState1.oriented.rgb[2] = 0x80;

    g_PointSpriteState3.oriented.rotation.x = 0x400;
    g_PointSpriteState3.oriented.rotation.y = 0;
    g_PointSpriteState3.oriented.rotation.z = 0;
    g_PointSpriteState3.oriented.cell = 0x42;
    g_PointSpriteState3.oriented.clut = 0x20;
    g_PointSpriteState3.oriented.depth = 0x32;
    g_PointSpriteState3.oriented.rgb[0] = 0x80;
    g_PointSpriteState3.oriented.rgb[1] = 0x80;
    g_PointSpriteState3.oriented.rgb[2] = 0x80;


}

int PointSprite_Spawn6(PmSlotHeader *a, int b, int c, intptr_t d, intptr_t e, intptr_t f) {
    FieldFx_Spawn6((intptr_t)a, b, c, d, (int)e, (int)f);
    return 0;
}

int PointSprite_RegisterDrawList(PmSlotHeader *o) {
    FieldFx_Register((FieldFxObject *)o, g_PointSpriteDrawList);
    return 0;
}

int PointSprite_RegisterPairedTables(PmSlotHeader *obj) {
    int first;
    int second;
    int status;

    first = FieldFx_UpdateSlots((FieldFxObject *)obj, g_PointSpriteUpdateList);
    second = FieldFx_RunScript((FieldFxObject *)obj, g_PointSpriteInitList, g_PointSpriteSlotSizes);
    status = first | second;
    if (status == -1) {
        PointSprite_CloseTarget(obj);
    }
    return 0;
}

int PointSprite_CloseTarget(PmSlotHeader *arg0) {
    arg0->state = 4;
    return 0;
}

void PointSprite_ClassNop6(void) {}

void PointSprite_ClassNop0(void) {}

int PointSprite_InitRisingStreak(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxPointSprite * anim=argument2;
    int x_base_a1;
    int z_base_a1;
    int x_rand;
    int z_rand;

    g_PointSpriteStreakSprite.oriented.rgb[0] = *FieldFx_RegPtr(0);
    g_PointSpriteStreakSprite.oriented.rgb[1] = *FieldFx_RegPtr(1);
    g_PointSpriteStreakSprite.oriented.rgb[2] = *FieldFx_RegPtr(2);

    x_rand = rand();
    x_base_a1 = g_PointSpriteActorPosition.x - 0x64;
    anim->point.x = x_base_a1 + (x_rand % 201);
    anim->point.y = g_PointSpriteActorPosition.y;

    z_rand = rand();
    z_base_a1 = g_PointSpriteActorPosition.z - 0x64;
    anim->extent = 0x20C;
    anim->scale = 0x7F;
    anim->point.z = z_base_a1 + (z_rand % 201);

    return 0;
}

int FieldFx_InitRadialEntries(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxRadialParticles * anim=argument2;
    int i;
    int angle;
    int lift;

    g_PointSpriteState0.oriented.rgb[0] = *FieldFx_RegPtr(3);
    g_PointSpriteState0.oriented.rgb[1] = *FieldFx_RegPtr(4);
    g_PointSpriteState0.oriented.rgb[2] = *FieldFx_RegPtr(5);

    anim->scale = 0x7F;
    if (((Combatant *)D_8009D254->core)->action->actionCode.actionId == 3) {
        anim->count = 8;
    } else {
        anim->count = 0x10;
    }

    for (i = 0; i < anim->count; i++) {
        anim->points[i].position.x = g_PointSpriteActorPosition.x;
        anim->points[i].position.y = g_PointSpriteActorPosition.y;
        anim->points[i].position.z = g_PointSpriteActorPosition.z;

        if (anim->count == 0x10) {
            angle = i << 8;
        } else {
            angle = i << 9;
        }

        lift = -0x1400;
        anim->velocity[i].x = rsin(angle);
        anim->velocity[i].y = lift;
        anim->velocity[i].z = rcos(angle);
        anim->extent[i] = 0x258;
    }

    return 0;
}

int PointSprite_InitGroundRing(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxPointSprite * anim=argument2;
    u16 z;

    anim->point.x = g_PointSpriteActorPosition.x;
    anim->point.y = g_PointSpriteActorPosition.y;
    z = g_PointSpriteActorPosition.z;
    anim->extent = 0xBE8;
    anim->scale = 0x7F;
    anim->point.z = z;

    return 0;
}

int PointSprite_InitBillboard(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxPointSprite * anim=argument2;
    u16 z;

    anim->point.x = g_PointSpriteActorPosition.x;
    anim->point.y = g_PointSpriteActorPosition.y - 0x64;
    z = g_PointSpriteActorPosition.z;
    anim->extent = 0;
    anim->scale = 0x7F;
    anim->point.z = z;

    return 0;
}

int FieldFx_InitScatteredParticles(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxScatteredParticles * state=argument2;
    int i;

    state->points.scale = 127;
    if (((Combatant *)D_8009D254->core)->action->actionCode.actionId == 3)
        state->points.count = 4;
    else
        state->points.count = 16;

    for (i = 0; i < state->points.count; i++) {
        state->points.x[i] = g_PointSpriteActorPosition.x;
        state->points.y[i] = g_PointSpriteActorPosition.y;
        state->points.z[i] = g_PointSpriteActorPosition.z;
        state->velocity_x[i] = (rand() % 11 - 5) * 256;
        state->velocity_y[i] = -(rand() % 16 + 20) * 256;
        state->velocity_z[i] = (rand() % 11 - 5) * 256;
    }

    return 0;
}

/* Point sprite setup, draw and update callbacks, including radial and
 * scattered particle arrays. Shared payloads are declared in fieldfx_task.h. */

int PointSprite_InitOrientedFlash(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxPointSprite * anim=argument2;
    u16 z;

    anim->point.x = g_PointSpriteActorPosition.x;
    anim->point.y = g_PointSpriteActorPosition.y;
    z = g_PointSpriteActorPosition.z;
    anim->extent = 0x224;
    anim->scale = 0x7F;
    anim->point.z = z;

    return 0;
}

int PointSprite_DrawRisingStreak(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    FieldFxSlot * params=argument1;
    FieldFxPointSprite * anim=argument2;
    short *base_a0;
    FieldBillboard *output;
    FieldFxPointSprite *pointData = anim;
    u32 value_v0;
    int value_v1;

    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x10);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(2);

    value_v1 = params->counter;
    value_v0 = 0x80;
    value_v1 <<= 1;
    value_v0 -= value_v1;
    value_v1 = value_v0;
    value_v0 <<= 16;
    if (value_v0 > 0x7FFFFFFFU) {
        value_v1 = 0;
    }

    base_a0 = &g_PointSpriteStreakSprite.oriented.brightness;
    base_a0[0] = value_v1;
    value_v0 = pointData->point.x;
    output = (FieldBillboard *)((u8 *)base_a0 -
        PE1_OFFSETOF(FieldBillboard, brightness));
    output->position.x = value_v0;
    g_PointSpriteStreakSprite.oriented.position.y = pointData->point.y;
    g_PointSpriteStreakSprite.oriented.position.z = pointData->point.z;
    g_PointSpriteStreakSprite.oriented.scale.x = pointData->extent;
    g_PointSpriteStreakSprite.oriented.scale.y = pointData->extent * 2;
    g_PointSpriteStreakSprite.oriented.scale.z = pointData->extent;
    FieldFx_DrawBillboard(output);

    return 0;
}

int FieldFx_ProcessInterleavedPoints(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxRadialParticles * anim=argument2;
    const int count = anim->count;
    int i;

    if (count <= 0 || count > (int)(sizeof(anim->points) / sizeof(anim->points[0]))) {
        return 0;
    }

    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x10);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(2);

    g_PointSpriteState0.oriented.scale.x = (s16)anim->extent[0];
    g_PointSpriteState0.oriented.scale.y = (s16)anim->extent[0];
    g_PointSpriteState0.oriented.scale.z = (s16)anim->extent[0];
    g_PointSpriteState0.billboard.brightness = anim->scale;

    for (i = 0; i < count; i++) {
        g_PointSpriteState0.billboard.position.x = anim->points[i].position.x;
        g_PointSpriteState0.billboard.position.y = anim->points[i].position.y;
        g_PointSpriteState0.billboard.position.z = anim->points[i].position.z;
        FieldFx_DrawBillboard(&g_PointSpriteState0.billboard);
    }

    return 0;
}

int PointSprite_DrawGroundRing(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxPointSprite * anim=argument2;
    u16 value_v0;
    FieldOrientedSprite *output;
    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x10);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(3);

    value_v0 = anim->point.x;
    output = &g_PointSpriteGroundRingSprite.oriented;
    output->position.x = value_v0;
    g_PointSpriteGroundRingSprite.oriented.position.y = anim->point.y;
    g_PointSpriteGroundRingSprite.oriented.position.z = anim->point.z;
    g_PointSpriteGroundRingSprite.oriented.scale.x = anim->extent;
    g_PointSpriteGroundRingSprite.oriented.scale.y = anim->extent;
    g_PointSpriteGroundRingSprite.oriented.scale.z = anim->extent;
    g_PointSpriteGroundRingSprite.oriented.brightness = (signed char)anim->scale;
    FieldFx_DrawOrientedSprite(output);

    return 0;
}

int PointSprite_DrawBillboardFlash(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxPointSprite * anim=argument2;
    u16 value_v0;
    FieldBillboard *output;
    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x100);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(2);

    value_v0 = anim->point.x;
    output = &g_PointSpriteState4.billboard;
    output->position.x = value_v0;
    g_PointSpriteState4.oriented.position.y = anim->point.y;
    g_PointSpriteState4.oriented.position.z = anim->point.z;
    g_PointSpriteState4.oriented.scale.x = anim->extent;
    g_PointSpriteState4.oriented.scale.y = anim->extent;
    g_PointSpriteState4.oriented.scale.z = anim->extent;
    g_PointSpriteState4.oriented.brightness = (signed char)anim->scale;
    FieldFx_DrawBillboard(output);

    return 0;
}

int FieldFx_ProcessPointTriples(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxPointData * points=argument2;
    unsigned int i;

    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x10);
    FieldFx_SetSpriteCellSize(0x10, 0x10);
    FieldFx_SetSpriteBlendMode(0);

    g_PointSpriteState1.billboard.brightness = (points->scale << 24) >> 23;

    for (i = 0; i < points->count; i++) {
        g_PointSpriteState1.billboard.position.x = points->x[i];
        g_PointSpriteState1.billboard.position.y = points->y[i];
        g_PointSpriteState1.billboard.position.z = points->z[i];
        FieldFx_DrawBillboard(&g_PointSpriteState1.billboard);
    }

    return 0;
}

int PointSprite_DrawOrientedFlash(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    void * arg1=argument1;
    FieldFxPointSprite * anim=argument2;
    u16 value_v0;
    FieldOrientedSprite *output;
    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x100);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(2);

    value_v0 = anim->point.x;
    output = &g_PointSpriteState3.oriented;
    output->position.x = value_v0;
    g_PointSpriteState3.oriented.position.y = anim->point.y;
    g_PointSpriteState3.oriented.position.z = anim->point.z;
    g_PointSpriteState3.oriented.scale.x = anim->extent;
    g_PointSpriteState3.oriented.scale.y = anim->extent;
    g_PointSpriteState3.oriented.scale.z = anim->extent;
    g_PointSpriteState3.oriented.brightness = (signed char)anim->scale;
    FieldFx_DrawOrientedSprite(output);

    return 0;
}

int PointSprite_UpdateRisingStreak(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    FieldFxSlot * state=argument1;
    FieldFxPointSprite * anim=argument2;
    anim->point.x += 0; /* no horizontal drift, but the record is rewritten */
    anim->point.y -= 10;
    anim->scale -= 2;
    anim->extent += 0x1E;
    if ((s8)anim->scale < 0x1E) {
        state->flag = 2;
    }

    return 0;
}

int PointSprite_UpdateRadialParticles(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    FieldFxSlot * state=argument1;
    FieldFxRadialParticles * anim=argument2;
    const int count = anim->count;
    int i;

    if (count <= 0 || count > (int)(sizeof(anim->points) / sizeof(anim->points[0]))) {
        state->flag = 2;
        return 0;
    }

    for (i = 0; i < count; i++) {
        anim->points[i].position.x += anim->velocity[i].x >> 9;
        anim->points[i].position.y += anim->velocity[i].y >> 9;
        anim->points[i].position.z += anim->velocity[i].z >> 9;
        anim->velocity[i].y += 0xB4;
        anim->extent[i] += 0x18;
    }

    anim->scale -= 2;
    if (anim->scale < 2) {
        state->flag = 2;
    }

    return 0;
}

int PointSprite_UpdateGroundRing(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    FieldFxSlot * state=argument1;
    FieldFxPointSprite * anim=argument2;
    anim->scale -= 2;
    anim->extent = (u16)anim->extent + 0x28;
    if ((s8)anim->scale < 0x1E) {
        state->flag = 2;
    }

    return 0;
}

int PointSprite_UpdateBillboardFlash(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    FieldFxSlot * state=argument1;
    FieldFxPointSprite * anim=argument2;
    anim->scale -= 6;
    anim->extent = (u16)anim->extent + 0xB4;
    if ((s8)anim->scale < 0x1E) {
        state->flag = 2;
    }

    return 0;
}

int PointSprite_UpdateScatteredParticles(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    FieldFxSlot * state=argument1;
    FieldFxScatteredParticles * anim=argument2;
    int i;

    for (i = 0; i < anim->points.count; i++) {
        anim->points.x[i] += anim->velocity_x[i] >> 8;
        anim->points.y[i] += anim->velocity_y[i] >> 8;
        anim->points.z[i] += anim->velocity_z[i] >> 8;
        anim->velocity_y[i] += 0xB4;
    }

    anim->points.scale -= 2;
    if ((s8)anim->points.scale < 2) {
        state->flag = 2;
    }

    return 0;
}

int PointSprite_UpdateOrientedFlash(void *argument0, void *argument1, void *argument2) {
    void * arg0=argument0;
    FieldFxSlot * state=argument1;
    FieldFxPointSprite * anim=argument2;
    anim->scale -= 8;
    anim->extent = (u16)anim->extent + 0x1A4;
    if ((s8)anim->scale < 0x14) {
        anim->scale = 0;
        state->flag = 2;
    }

    return 0;
}

static __inline__ void identity_matrix(GteMatrix *matrix)
{
    matrix->m[0][0] = matrix->m[1][1] = matrix->m[2][2] = 4096;
    matrix->m[0][1] = matrix->m[0][2] = matrix->m[1][0] =
        matrix->m[1][2] = matrix->m[2][0] = matrix->m[2][1] =
        matrix->t[0] = matrix->t[1] = matrix->t[2] = 0;
}

void BurstEffect_PlantScript(PmSlotHeader *object) {
    GteVector first, second, third;

    *FieldFx_GetSlot((FieldFxObject *)object) = g_BurstEffectScript;
    first = g_BurstEffectScaleA;
    identity_matrix(&g_BurstEffectScaleMatrix0);
    ScaleMatrix(&g_BurstEffectScaleMatrix0, &first);
    second = g_BurstEffectScaleB;
    identity_matrix(&g_BurstEffectScaleMatrix1);
    ScaleMatrix(&g_BurstEffectScaleMatrix1, &second);
    third = g_BurstEffectScaleC;
    identity_matrix(&g_BurstEffectScaleMatrix2);
    ScaleMatrix(&g_BurstEffectScaleMatrix2, &third);

    g_BurstEffectSprite1.cell = 0x42;
    g_BurstEffectSprite1.clut = 0x20;
    g_BurstEffectSprite1.offset = 50;
    g_BurstEffectSprite1.depth = 127;
    g_BurstEffectSprite1.r = 128;
    g_BurstEffectSprite1.g = 128;
    g_BurstEffectSprite1.b = 128;

    g_BurstEffectSprite0.cell = 128;
    g_BurstEffectSprite0.clut = 4;
    g_BurstEffectSprite0.offset = -50;
    g_BurstEffectSprite0.depth = 127;
    g_BurstEffectSprite0.r = 128;
    g_BurstEffectSprite0.g = 128;
    g_BurstEffectSprite0.b = 128;

    g_BurstEffectSprite2.cell = 0x68;
    g_BurstEffectSprite2.clut = 0;
    g_BurstEffectSprite2.offset = -99;
    g_BurstEffectSprite2.depth = 127;
    g_BurstEffectSprite2.r = 64;
    g_BurstEffectSprite2.b = 64;
    g_BurstEffectSprite2.g = 128;

    g_BurstEffectSprite3.cell = 0x6E;
    g_BurstEffectSprite3.clut = 3;
    g_BurstEffectSprite3.offset = -100;
    g_BurstEffectSprite3.depth = 127;
    g_BurstEffectSprite3.r = 128;
    g_BurstEffectSprite3.g = 128;
    g_BurstEffectSprite3.b = 128;
}

int BurstEffect_Spawn6(PmSlotHeader *a, int b, int c, intptr_t d, intptr_t e, intptr_t f) {
    FieldFx_Spawn6((intptr_t)a, b, c, d, (int)e, (int)f);
    return 0;
}

int BurstEffect_RegisterDrawList(PmSlotHeader *o) {
    FieldFx_Register((FieldFxObject *)o, g_BurstEffectDrawList);
    return 0;
}

int BurstEffect_RegisterPairedTables(PmSlotHeader *obj) {
    int first;
    int second;
    int status;

    first = FieldFx_UpdateSlots((FieldFxObject *)obj, g_BurstEffectUpdateList);
    second = FieldFx_RunScript((FieldFxObject *)obj, g_BurstEffectInitList, g_BurstEffectSlotSizes);
    status = first | second;
    if (status == -1) {
        BurstEffect_CloseTarget(obj);
    }
    return 0;
}

int BurstEffect_CloseTarget(PmSlotHeader *state) {
    state->state = 4;
    return 0;
}

void BurstEffect_ClassNop6(void) {
}

void BurstEffect_ClassNop0(void) {
}

int BurstEffect_InitTarget(void *argument0, void *argument1, void *argument2) {
    void *object = argument0;
    void *slot = argument1;
    void *data_unused = argument2;
    int index;
    FieldActor **targets;
    FieldActor *target;
    FieldActor *next;
    FieldActor *data;

    index = *FieldFx_RegPtr(0xD);
    targets = (FieldActor **)*FieldFx_VarPtr(1);
    target = targets[index];
    index++;
    next = targets[index];
    g_BurstEffectTarget = target;

    if (next == 0) {
        *FieldFx_RegPtr(0xE) = 1;
    }

    *FieldFx_RegPtr(0xD) = index;

    data = g_BurstEffectTarget;
    g_BurstEffectTargetPosition.x = data->render_object.target_x;
    g_BurstEffectTargetPosition.y = data->render_object.target_y;
    g_BurstEffectTargetPosition.z = data->render_object.target_z;

    if (g_GameState.cd_range_read_mode != 0) {
        Akao_Cmd_24(g_FieldEffectSoundHeader, 0, 0x80, 0x7F);
    }

    FieldFx_EnsureEffectTexturePage(0);
    return 0;
}

int BurstEffect_InitGroundGlow(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxBurstData *anim = argument2;
    u16 x = g_BurstEffectTargetPosition.x;
    BattleEntity *entity = D_8009D254;
    int y;
    u16 z;

    anim->header.origin_x = x;
    y = entity->posY.parts.integer;
    anim->header.origin_y = y;
    z = g_BurstEffectTargetPosition.z;
    anim->header.scale = 0x7F;
    anim->header.duration = 0x60C;
    anim->header.origin_z = z;

    return 0;
}

int FieldFx_InitRandomOffsetPairs(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxBurstData *anim = argument2;
    FieldFxPointTriple *base;
    u16 *base_values;
    FieldFxBurstWindow *window;
    u8 *entry;
    u16 z;
    int i;

    base = &g_BurstEffectTargetPosition;
    i = 0;

    anim->header.origin_x = base->x;
    anim->header.origin_y = base->y;
    z = base->z;
    anim->header.scale = 0x7F;
    anim->header.duration = 0x3B4;
    anim->header.shade = 0;
    anim->header.origin_z = z;
    base_values = &base->x;

    do {
        entry = &anim->bytes[(i & 0xFFFF) * 8];
        window = (FieldFxBurstWindow *)entry;
        window->point.x = base_values[0];
        window->point.y = base_values[1];
        window->point.z = base_values[2];
        window->offset.x = (rand() % 50) - 0x19;
        window->offset.y = (rand() % 50) - 0x19;
        i++;
        window->offset.z = 0;
    } while (((unsigned int)i & 0xFFFF) < 2);

    return 0;
}

int BurstEffect_InitSparkPoint(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxBurstData *anim = argument2;
    u16 z;

    anim->header.origin_x = (g_BurstEffectTargetPosition.x + (rand() % 201)) - 0x64;
    anim->header.origin_y = (g_BurstEffectTargetPosition.y + (rand() % 101)) - 0x32;
    z = g_BurstEffectTargetPosition.z;
    anim->header.scale = 0x7F;
    anim->header.duration = 0x544;
    anim->header.origin_z = z;

    return 0;
}

/* Two empty field effect callbacks. */
int BurstEffect_InitNop4(void *argument0, void *argument1, void *argument2) {


    return 0;
}

int BurstEffect_DrawNop0(void *argument0, void *argument1, void *argument2) {


    return 0;
}

int BurstEffect_DrawGroundGlow(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxGlowPoint *anim = argument2;
    u16 *field = &g_BurstEffectSprite1.depth;
    GteMatrix matrix;
    GteShortVector rot;
    GteVector scaleCopy;
    GteVector scale;

    rot = g_BurstEffectSpriteRotation;

    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x100);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(2);

    *field = anim->brightness;
    RotMatrix(&rot, &matrix);

    matrix.t[0] = (s16)anim->position.x;
    matrix.t[1] = (s16)anim->position.y;
    matrix.t[2] = (s16)anim->position.z;

    memset(&scale, 0, sizeof(scale));
    scale.x = anim->scale;
    scale.y = anim->scale;
    scale.z = anim->scale;
    scaleCopy = scale;

    ScaleMatrix(&matrix, &scaleCopy);
    FieldFx_DrawGlowSprite(&g_BurstEffectSprite1, &matrix, 0);

    return 0;
}

int BurstEffect_DrawSparkPairs(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxBurstData *anim = argument2;
    FieldFxBurstWindow *window;
    u16 i;

    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x10);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(2);

    g_BurstEffectScaleMatrix1.t[0] = anim->header.origin_x;
    g_BurstEffectScaleMatrix1.t[1] = anim->header.origin_y;
    g_BurstEffectScaleMatrix1.t[2] = anim->header.origin_z;
    g_BurstEffectSprite0.cell = (anim->header.shade * 2) - 0x80;
    FieldFx_DrawGlowSprite(&g_BurstEffectSprite0, &g_BurstEffectScaleMatrix1, 1);

    FieldFx_SetSpriteBlendMode(3);

    for (i = 0; i < 2; i++) {
        window = (FieldFxBurstWindow *)&anim->bytes[i * 8];
        g_BurstEffectScaleMatrix2.t[0] = (s16)window->point.x;
        g_BurstEffectScaleMatrix2.t[1] = (s16)window->point.y;
        g_BurstEffectScaleMatrix2.t[2] = (s16)window->point.z;
        FieldFx_DrawGlowSprite(&g_BurstEffectSprite3, &g_BurstEffectScaleMatrix2, 1);
    }

    return 0;
}

/* Burst and spark effect setup, draw and lifecycle callbacks. */

int BurstEffect_DrawSparkPoint(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxGlowPoint *anim = argument2;
    int *base_a1;
    u16 *field_v1;

    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x10);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(3);

    base_a1 = &g_BurstEffectScaleMatrix0.t[0];
    field_v1 = &g_BurstEffectSprite2.depth;
    base_a1[0] = (s16)anim->position.x;
    g_BurstEffectScaleMatrix0.t[1] = (s16)anim->position.y;
    g_BurstEffectScaleMatrix0.t[2] = (s16)anim->position.z;
    *field_v1 = anim->brightness;
    FieldFx_DrawGlowSprite(&g_BurstEffectSprite2, &g_BurstEffectScaleMatrix0, 1);

    return 0;
}

int BurstEffect_DrawNop4(void *argument0, void *argument1, void *argument2) {


    return 0;
}

int BurstEffect_UpdateEnd(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    FieldFxSlot *state = argument1;
    int ret = 2;
    state->flag = ret;
    return ret;
}

int BurstEffect_UpdateGroundGlow(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    FieldFxSlot *state = argument1;
    FieldFxGlowPoint *anim = argument2;
    anim->brightness = anim->brightness - 0xA;
    anim->scale += 0x3C;
    if ((s16)anim->brightness < 0x14) {
        anim->brightness = 0;
        state->flag = 2;
    }

    return 0;
}

int BurstEffect_UpdateSparkPairs(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    FieldFxSlot *state = argument1;
    FieldFxTwoPointMotion *anim = argument2;
    unsigned int i = 0;

    do {
        unsigned slot = i & 0xFFFF;

        i++;
        anim->position[slot].x = anim->position[slot].x + anim->velocity[slot].x;
        anim->position[slot].y = anim->position[slot].y + anim->velocity[slot].y;
        anim->position[slot].z = anim->position[slot].z + anim->velocity[slot].z;
    } while ((i & 0xFFFF) < 2);

    anim->age++;
    if ((signed char)anim->age >= 8) {
        state->flag = 2;
    }

    return 0;
}

int BurstEffect_UpdateSparkPoint(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    FieldFxSlot *state = argument1;
    FieldFxGlowPoint *anim = argument2;
    int value = rand() % 11;
    int jitter;
    FieldFxGlowPoint *output;
    u16 positionY = anim->position.y;
    int brightness = anim->brightness;
    int positionX = anim->position.x;
    positionY -= 8;
    brightness -= 8;
    output = anim;
    positionX -= 5;
    output->position.y = positionY;
    output->brightness = brightness;
    jitter = value;
    value = 8;
    positionX += jitter;
    anim->position.x = positionX;
    if (value > (short)brightness) {
        state->flag = 2;
    }

    return 0;
}

int BurstEffect_UpdateEnd4(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    FieldFxSlot *state = argument1;
    int ret = 2;
    state->flag = ret;
    return ret;
}

void BurstEffectB_PlantScript(PmSlotHeader *object) {
    void **slot = FieldFx_GetSlot((FieldFxObject *)object);

    *slot = &g_BurstEffectBScript;

    g_BurstEffectBState2.oriented.scale.x = 0x5F4;
    g_BurstEffectBState2.oriented.scale.y = 0x5F4;
    g_BurstEffectBState2.oriented.scale.z = 0x5F4;
    g_BurstEffectBState2.oriented.rotation.x = 0;
    g_BurstEffectBState2.oriented.rotation.y = 0;
    g_BurstEffectBState2.oriented.rotation.z = 0;
    g_BurstEffectBState2.oriented.cell = 0x40;
    g_BurstEffectBState2.oriented.clut = 0x20;
    g_BurstEffectBState2.oriented.depth = -0x64;
    g_BurstEffectBState2.oriented.rgb[0] = 0x15;
    g_BurstEffectBState2.oriented.rgb[1] = 0x20;
    g_BurstEffectBState2.oriented.rgb[2] = 0x20;

    g_BurstEffectBState1.oriented.rotation.x = 0;
    g_BurstEffectBState1.oriented.rotation.y = 0;
    g_BurstEffectBState1.oriented.rotation.z = 0;
    g_BurstEffectBState1.oriented.cell = 0x46;
    g_BurstEffectBState1.oriented.clut = 0x30;
    g_BurstEffectBState1.oriented.depth = -0x6E;
    g_BurstEffectBState1.oriented.rgb[0] = 0xFF;
    g_BurstEffectBState1.oriented.rgb[1] = 0xB0;
    g_BurstEffectBState1.oriented.rgb[2] = 0xB0;

    g_BurstEffectBState0.oriented.scale.x = 0xA4;
    g_BurstEffectBState0.oriented.scale.y = 0xA4;
    g_BurstEffectBState0.oriented.scale.z = 0x108;
    g_BurstEffectBState0.oriented.rotation.x = 0;
    g_BurstEffectBState0.oriented.rotation.y = 0;
    g_BurstEffectBState0.oriented.rotation.z = 0;
    g_BurstEffectBState0.oriented.cell = 0x6E;
    g_BurstEffectBState0.oriented.clut = 3;
    g_BurstEffectBState0.oriented.depth = -0x96;
    g_BurstEffectBState0.oriented.rgb[0] = 0x80;
    g_BurstEffectBState0.oriented.rgb[1] = 0x80;
    g_BurstEffectBState0.oriented.rgb[2] = 0x80;

}

int BurstEffectB_Spawn6(PmSlotHeader *a, int b, int c, intptr_t d, intptr_t e, intptr_t f) {
    FieldFx_Spawn6((intptr_t)a, b, c, d, (int)e, (int)f);
    return 0;
}

int BurstEffectB_RegisterDrawList(PmSlotHeader *o) {
    FieldFx_Register((FieldFxObject *)o, g_BurstEffectBDrawList);
    return 0;
}

int BurstEffectB_RegisterPairedTables(PmSlotHeader *obj) {
    int first;
    int second;
    int status;

    first = FieldFx_UpdateSlots((FieldFxObject *)obj, g_BurstEffectBUpdateList);
    second = FieldFx_RunScript((FieldFxObject *)obj, g_BurstEffectBInitList, g_BurstEffectBSlotSizes);
    status = first | second;
    if (status == -1) {
        BurstEffectB_CloseTarget(obj);
    }
    return 0;
}

int BurstEffectB_CloseTarget(PmSlotHeader *state) {
    state->state = 4;
    return 0;
}

void BurstEffectB_ClassNop6(void) {
}

void BurstEffectB_ClassNop0(void) {
}

int BurstEffectB_InitTarget(void *argument0, void *argument1, void *argument2) {
    void *object = argument0;
    void *slot = argument1;
    void *data_unused = argument2;
    int index;
    FieldActor **targets;
    FieldActor *target;
    FieldActor *next;
    FieldActor *data;

    index = *FieldFx_RegPtr(0xD);
    targets = (FieldActor **)*FieldFx_VarPtr(1);
    target = targets[index];
    index++;
    next = targets[index];
    g_BurstEffectBTarget = target;

    if (next == 0) {
        *FieldFx_RegPtr(0xE) = 1;
    }

    *FieldFx_RegPtr(0xD) = index;

    data = g_BurstEffectBTarget;
    g_BurstEffectBTargetPosition.x = data->render_object.target_x;
    g_BurstEffectBTargetPosition.y = data->render_object.target_y;
    g_BurstEffectBTargetPosition.z = data->render_object.target_z;

    if (g_GameState.cd_range_read_mode != 0) {
        Akao_Cmd_24(g_FieldEffectSoundHeader, 0, 0x80, 0x7F);
    }

    FieldFx_EnsureEffectTexturePage(0);
    return 0;
}

int BurstEffectB_InitSparkCloud(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxSparkCloud *anim = argument2;
    u16 *base = &g_BurstEffectBTargetPosition.x;
    u16 *base_s4;
    int i = 0;
    int value;

    anim->center.position.x = base[0];
    anim->center.position.y = g_BurstEffectBTargetPosition.y;
    anim->center.position.z = g_BurstEffectBTargetPosition.z;
    anim->center.displacement.x = (rand() % 201) - 0x64;
    anim->center.displacement.y = (rand() % 101) - 0x32;

    base_s4 = base;
    anim->center.brightness = 0x7F;
    anim->center.displacement.z = 0;
    anim->center.scaleStep = 0;

    do {
        unsigned int slot = i & 0xFFFF;
        anim->position[0][slot] = base_s4[0];
        anim->position[1][slot] = base_s4[1];
        anim->position[2][slot] = base_s4[2];
        anim->velocity[0][slot] = (rand() % 50) - 0x19;
        value = (rand() % 50) - 0x19;
        i++;
        anim->velocity[2][slot] = 0;
        anim->velocity[1][slot] = value;
    } while ((unsigned int)(i & 0xFFFF) < 8U);

    return 0;
}

int BurstEffectB_InitSparkPoint(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxSparkPoint *anim = argument2;
    int value;

    anim->position.x = g_BurstEffectBTargetPosition.x;
    anim->position.y = g_BurstEffectBTargetPosition.y;
    anim->position.z = g_BurstEffectBTargetPosition.z;
    anim->brightness = 0x7F;
    anim->displacement.x = (rand() % 201) - 0x64;
    value = rand();
    anim->displacement.z = 0;
    anim->displacement.y = (value % 101) - 0x32;

    return 0;
}

int BurstEffectB_DrawNop(void *argument0, void *argument1, void *argument2) {


    return 0;
}

int BurstEffectB_DrawSparkCloud(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxSparkCloud *anim = argument2;
    u16 lhs_v0;
    FieldBillboard *output;
    u16 rhs_v1;
    unsigned int i;

    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x100);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(2);

    lhs_v0 = anim->center.position.x;
    rhs_v1 = anim->center.displacement.x;
    output = &g_BurstEffectBState1.billboard;
    lhs_v0 += rhs_v1;
    output->position.x = lhs_v0;
    g_BurstEffectBState1.oriented.position.y = anim->center.position.y + anim->center.displacement.y;
    g_BurstEffectBState1.oriented.position.z = anim->center.position.z + anim->center.displacement.z;
    g_BurstEffectBState1.oriented.scale.x = ((s8)anim->center.scaleStep * 8) + 0x20C;
    g_BurstEffectBState1.oriented.scale.y = ((s8)anim->center.scaleStep * 8) + 0x20C;
    g_BurstEffectBState1.oriented.scale.z = ((s8)anim->center.scaleStep * 8) + 0x20C;
    g_BurstEffectBState1.oriented.brightness = (s8)anim->center.brightness;

    FieldFx_DrawBillboard(output);
    FieldFx_SetSpriteColorMode(0x10);

    i = 0;
    do {
        unsigned int slot = i & 0xFFFF;
        g_BurstEffectBState0.billboard.position.x = anim->position[0][slot] + anim->center.displacement.x;
        g_BurstEffectBState0.billboard.position.y = anim->position[1][slot] + anim->center.displacement.y;
        g_BurstEffectBState0.billboard.position.z = anim->position[2][slot] + anim->center.displacement.z;
        i++;
        g_BurstEffectBState0.billboard.brightness = (s8)anim->center.brightness;
        FieldFx_DrawBillboard(&g_BurstEffectBState0.billboard);
    } while ((i & 0xFFFF) < 8);

    return 0;
}

int BurstEffectB_DrawSparkPoint(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxSparkPoint *anim = argument2;
    u16 lhs_v0;
    FieldBillboard *output;
    u16 rhs_v1;

    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x100);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(3);

    lhs_v0 = anim->position.x;
    rhs_v1 = anim->displacement.x;
    output = &g_BurstEffectBState2.billboard;
    lhs_v0 += rhs_v1;
    output->position.x = lhs_v0;
    g_BurstEffectBState2.oriented.position.y = anim->position.y + anim->displacement.y;
    g_BurstEffectBState2.oriented.position.z = anim->position.z + anim->displacement.z;
    g_BurstEffectBState2.oriented.brightness = (s8)anim->brightness;
    FieldFx_DrawBillboard(output);

    return 0;
}

int BurstEffectB_UpdateEnd(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    FieldFxSlot *state = argument1;
    int ret = 2;
    state->flag = ret;
    return ret;
}

int BurstEffectB_UpdateSparkCloud(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    FieldFxSlot *state = argument1;
    FieldFxSparkCloud *anim = argument2;
    unsigned int i = 0;

    anim->center.brightness -= 0x10;
    anim->center.scaleStep += 0xC;

    do {
        unsigned int slot = i & 0xFFFF;

        i++;
        anim->position[0][slot] = anim->position[0][slot] + anim->velocity[0][slot];
        anim->position[1][slot] = anim->position[1][slot] + anim->velocity[1][slot];
        anim->position[2][slot] = anim->position[2][slot] + anim->velocity[2][slot];
    } while ((i & 0xFFFF) < 8);

    if ((signed char)anim->center.brightness < 0x10) {
        state->flag = 2;
    }

    return 0;
}

int BurstEffectB_UpdateSparkPoint(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    FieldFxSlot *state = argument1;
    FieldFxSparkPoint *anim = argument2;
    int value = rand() % 11;
    int jitter;
    FieldFxSparkPoint *output;
    u16 positionY = anim->position.y;
    int brightness = anim->brightness;
    int positionX = anim->position.x;
    positionY -= 4;
    brightness -= 3;
    output = anim;
    positionX -= 5;
    output->position.y = positionY;
    output->brightness = brightness;
    jitter = value;
    value = 3;
    positionX += jitter;
    anim->position.x = positionX;
    if (value > (signed char)brightness) {
        state->flag = 2;
    }

    return 0;
}

void BurstEffectC_PlantScript(PmSlotHeader *object) {
    void **slot = FieldFx_GetSlot((FieldFxObject *)object);

    *slot = &g_BurstEffectCScript;
    g_BurstEffectCState.oriented.scale.x = 0x300;
    g_BurstEffectCState.oriented.scale.y = 0x300;
    g_BurstEffectCState.oriented.scale.z = 0x300;
    g_BurstEffectCState.oriented.clut = 5;
    g_BurstEffectCState.oriented.depth = -100;
    g_BurstEffectCState.oriented.rotation.x = 0;
    g_BurstEffectCState.oriented.rotation.y = 0;
    g_BurstEffectCState.oriented.rotation.z = 0;
    g_BurstEffectCState.oriented.rgb[0] = 0x80;
    g_BurstEffectCState.oriented.rgb[1] = 0x80;
    g_BurstEffectCState.oriented.rgb[2] = 0x80;
}

int BurstEffectC_Spawn6(PmSlotHeader *a, int b, int c, intptr_t d, intptr_t e, intptr_t f) {
    FieldFx_Spawn6((intptr_t)a, b, c, d, (int)e, (int)f);
    return 0;
}

int BurstEffectC_RegisterDrawList(PmSlotHeader *o) {
    FieldFx_Register((FieldFxObject *)o, g_BurstEffectCDrawList);
    return 0;
}

int BurstEffectC_RegisterPairedTables(PmSlotHeader *obj) {
    int first;
    int second;
    int status;

    first = FieldFx_UpdateSlots((FieldFxObject *)obj, g_BurstEffectCUpdateList);
    second = FieldFx_RunScript((FieldFxObject *)obj, g_BurstEffectCInitList, g_BurstEffectCSlotSizes);
    status = first | second;
    if (status == -1) {
        BurstEffectC_CloseTarget(obj);
    }
    return 0;
}

int BurstEffectC_CloseTarget(PmSlotHeader *arg0) {
    arg0->state = 4;
    return 0;
}

void BurstEffectC_ClassNop6(void) {
}

void BurstEffectC_ClassNop0(void) {
}

int BurstEffectC_InitTarget(void *argument0, void *argument1, void *argument2) {
    void *object = argument0;
    void *slot = argument1;
    void *data_unused = argument2;
    int index;
    FieldActor **targets;
    FieldActor *target;
    FieldActor *next;
    FieldActor *data;

    index = *FieldFx_RegPtr(0xD);
    targets = (FieldActor **)*FieldFx_VarPtr(1);
    target = targets[index];
    index++;
    next = targets[index];
    g_BurstEffectCTarget = target;

    if (next == 0) {
        *FieldFx_RegPtr(0xE) = 1;
    }

    *FieldFx_RegPtr(0xD) = index;

    data = g_BurstEffectCTarget;
    g_BurstEffectCTargetPosition.x = data->render_object.target_x;
    g_BurstEffectCTargetPosition.y = data->render_object.target_y;
    g_BurstEffectCTargetPosition.z = data->render_object.target_z;

    FieldFx_EnsureEffectTexturePage(0);
    return 0;
}

int BurstEffectC_InitTimedSpark(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxTimedSpark *anim = argument2;
    int randomX;
    int randomY;
    u16 base;
    int randomZ;

    randomX = rand();
    base = g_BurstEffectCTargetPosition.x - 0x28;
    anim->position.x = base + (randomX % 80);

    randomY = rand();
    base = g_BurstEffectCTargetPosition.y - 0x28;
    anim->position.y = base + (randomY % 80);

    randomZ = rand();
    base = g_BurstEffectCTargetPosition.z;

    anim->brightness = 0x7F;
    anim->reserved04 = 0;
    anim->age = 0;
    base -= 0x28;
    anim->position.z = base + (randomZ % 80);

    return 0;
}

int BurstEffectC_DrawNop(void *argument0, void *argument1, void *argument2) {


    return 0;
}

int BurstEffectC_DrawTimedSpark(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    void *arg1 = argument1;
    FieldFxTimedSpark *anim = argument2;
    u16 x;
    FieldBillboard *output;
    FieldFx_SetSpriteTexturePreset(3);
    FieldFx_SetSpriteColorMode(0x10);
    FieldFx_SetSpriteCellSize(0x20, 0x20);
    FieldFx_SetSpriteBlendMode(2);

    x = anim->position.x;
    output = &g_BurstEffectCState.billboard;
    output->position.x = x;
    g_BurstEffectCState.billboard.position.y = anim->position.y;
    g_BurstEffectCState.billboard.position.z = anim->position.z;
    g_BurstEffectCState.billboard.brightness = (s8)anim->brightness;
    g_BurstEffectCState.billboard.cell = (anim->age * 2) - 0x60;

    FieldFx_DrawBillboard(output);
    FieldFx_SetSpriteColorMode(0x10);

    return 0;
}

int BurstEffectC_UpdateEnd(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    char *arg1 = argument1;
    int value;

    value = 2;
    arg1[1] = value;
    return value;
}

int BurstEffectC_UpdateTimedSpark(void *argument0, void *argument1, void *argument2) {
    void *arg0 = argument0;
    char *arg1 = argument1;
    FieldFxTimedSpark *anim = argument2;
    anim->age++;
    if ((signed char)anim->age == 6) {
        arg1[1] = 2;
    }

    return 0;
}

FieldActor *g_PointSpriteOwner;
FieldFxPointTriple g_PointSpriteActorPosition;
FieldFxSpriteState g_PointSpriteGroundRingSprite, g_PointSpriteState3, g_PointSpriteState4, g_PointSpriteStreakSprite, g_PointSpriteState0, g_PointSpriteState1;
/* Three variants chosen by vars[0]; the branches at 1-3 jump to 4, 22 and 38.
 * The retail table holds all 54 words; a 22-word copy runs variants 1 and 2 off its end. */
int g_PointSpriteScript[54] = {
    0x00400000, 0x10020000, 0x10130001, 0x10220002,
    /* 4: vars[0] == 0 */
    0x00010005, 0x00020004, 0x00010002, 0x00130020, 0x00140020, 0x00150020, 0x00010001,
    0x00020004, 0x00100080, 0x00110080, 0x00120080, 0x00010000, 0x00020002, 0x00010003,
    0x00010004, 0x00020008, 0x00010000, -1,
    /* 22: vars[0] == 1 */
    0x00010005, 0x00010002, 0x00020004, 0x00100040, 0x00110040, 0x00120000, 0x00010000,
    0x00010000, 0x00020003, 0x00010000, 0x00020002, 0x00010003, 0x00010004, 0x00020008,
    0x00010000, -1,
    /* 38: vars[0] == 2 */
    0x00010005, 0x00010002, 0x00020004, 0x00100040, 0x00110000, 0x00120040, 0x00010000,
    0x00010000, 0x00020003, 0x00010000, 0x00020002, 0x00010003, 0x00010004, 0x00020008,
    0x00010000, -1,
};
FieldFxHandler g_PointSpriteInitList[7] = {PointSprite_InitRisingStreak,FieldFx_InitRadialEntries,PointSprite_InitGroundRing,PointSprite_InitBillboard,FieldFx_InitScatteredParticles,PointSprite_InitOrientedFlash,(FieldFxHandler)(intptr_t)-1};
FieldFxHandler g_PointSpriteDrawList[7] = {PointSprite_DrawRisingStreak,FieldFx_ProcessInterleavedPoints,PointSprite_DrawGroundRing,PointSprite_DrawBillboardFlash,FieldFx_ProcessPointTriples,PointSprite_DrawOrientedFlash,(FieldFxHandler)(intptr_t)-1};
FieldFxHandler g_PointSpriteUpdateList[7] = {PointSprite_UpdateRisingStreak,PointSprite_UpdateRadialParticles,PointSprite_UpdateGroundRing,PointSprite_UpdateBillboardFlash,PointSprite_UpdateScatteredParticles,PointSprite_UpdateOrientedFlash,(FieldFxHandler)(intptr_t)-1};
u16 g_PointSpriteSlotSizes[7] = {12,294,12,12,200,12,65535};
PmCommand g_PointSpriteClass = {.init=PointSprite_ClassNop0,.initialize=PointSprite_PlantScript,.send=PointSprite_Spawn6,.start=PointSprite_RegisterDrawList,.execute=PointSprite_RegisterPairedTables,.stop=PointSprite_CloseTarget,.unload=PointSprite_ClassNop6};

FieldActor *g_BurstEffectTarget, *g_BurstEffectBTarget, *g_BurstEffectCTarget;
FieldFxPointTriple g_BurstEffectTargetPosition;
FieldFxParticlePosition g_BurstEffectBTargetPosition, g_BurstEffectCTargetPosition;

FieldFxHandler g_BurstEffectInitList[] = {BurstEffect_InitTarget,BurstEffect_InitGroundGlow,FieldFx_InitRandomOffsetPairs,BurstEffect_InitSparkPoint,BurstEffect_InitNop4,(FieldFxHandler)(intptr_t)-1};
FieldFxHandler g_BurstEffectDrawList[] = {BurstEffect_DrawNop0,BurstEffect_DrawGroundGlow,BurstEffect_DrawSparkPairs,BurstEffect_DrawSparkPoint,BurstEffect_DrawNop4,(FieldFxHandler)(intptr_t)-1};
FieldFxHandler g_BurstEffectUpdateList[] = {BurstEffect_UpdateEnd,BurstEffect_UpdateGroundGlow,BurstEffect_UpdateSparkPairs,BurstEffect_UpdateSparkPoint,BurstEffect_UpdateEnd4,(FieldFxHandler)(intptr_t)-1};
u16 g_BurstEffectSlotSizes[] = {0,16,48,16,65535};
int g_BurstEffectScript[] = {1835008,5177344,521273347,521338882,520224769,131072,821690368,2031616,6225920,1966080,1900544,65536,738328576,65537,65539,65538,2883585,738263044,1835008,519503872,820772864,-3,820641792,-1};
PmCommand g_BurstEffectClass = {.init=BurstEffect_ClassNop0,.initialize=BurstEffect_PlantScript,.send=BurstEffect_Spawn6,.start=BurstEffect_RegisterDrawList,.execute=BurstEffect_RegisterPairedTables,.stop=BurstEffect_CloseTarget,.unload=BurstEffect_ClassNop6};

FieldFxHandler g_BurstEffectBInitList[] = {BurstEffectB_InitTarget,BurstEffectB_InitSparkCloud,BurstEffectB_InitSparkPoint,(FieldFxHandler)(intptr_t)-1};
FieldFxHandler g_BurstEffectBDrawList[] = {BurstEffectB_DrawNop,BurstEffectB_DrawSparkCloud,BurstEffectB_DrawSparkPoint,(FieldFxHandler)(intptr_t)-1};
FieldFxHandler g_BurstEffectBUpdateList[] = {BurstEffectB_UpdateEnd,BurstEffectB_UpdateSparkCloud,BurstEffectB_UpdateSparkPoint,(FieldFxHandler)(intptr_t)-1};
u16 g_BurstEffectBSlotSizes[] = {0,112,16,65535};
int g_BurstEffectBScript[] = {5177344,520945667,521011202,520224769,131072,821690368,2031616,6225920,1966080,1900544,65536,65537,65538,519831552,821100544,-3,820969472,-1};
PmCommand g_BurstEffectBClass = {.init=BurstEffectB_ClassNop0,.initialize=BurstEffectB_PlantScript,.send=BurstEffectB_Spawn6,.start=BurstEffectB_RegisterDrawList,.execute=BurstEffectB_RegisterPairedTables,.stop=BurstEffectB_CloseTarget,.unload=BurstEffectB_ClassNop6};

FieldFxHandler g_BurstEffectCInitList[] = {BurstEffectC_InitTarget,BurstEffectC_InitTimedSpark,(FieldFxHandler)(intptr_t)-1};
FieldFxHandler g_BurstEffectCDrawList[] = {BurstEffectC_DrawNop,BurstEffectC_DrawTimedSpark,(FieldFxHandler)(intptr_t)-1};
FieldFxHandler g_BurstEffectCUpdateList[] = {BurstEffectC_UpdateEnd,BurstEffectC_UpdateTimedSpark,(FieldFxHandler)(intptr_t)-1};
u16 g_BurstEffectCSlotSizes[] = {0,12,65535};
int g_BurstEffectCScript[] = {5177344,521076738,520224769,131072,821755904,2031616,6225920,1966080,1900544,65536,65537,131074,65537,131074,65537,519634944,820969472,-1};
PmCommand g_BurstEffectCClass = {.init=BurstEffectC_ClassNop0,.initialize=BurstEffectC_PlantScript,.send=BurstEffectC_Spawn6,.start=BurstEffectC_RegisterDrawList,.execute=BurstEffectC_RegisterPairedTables,.stop=BurstEffectC_CloseTarget,.unload=BurstEffectC_ClassNop6};

GteVector g_BurstEffectScaleA = {1348,1348,1348,0};
GteVector g_BurstEffectScaleB = {948,948,948,0};
GteVector g_BurstEffectScaleC = {100,100,100,0};
GteShortVector g_BurstEffectSpriteRotation = {3072,0,0,0};
GteMatrix g_BurstEffectScaleMatrix0, g_BurstEffectScaleMatrix1, g_BurstEffectScaleMatrix2;
FieldGlowSprite g_BurstEffectSprite0, g_BurstEffectSprite1, g_BurstEffectSprite2, g_BurstEffectSprite3;
FieldFxSpriteState g_BurstEffectBState0, g_BurstEffectBState1, g_BurstEffectBState2, g_BurstEffectCState;
