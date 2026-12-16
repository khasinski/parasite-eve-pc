#ifndef PE1_ENTITY_ALLOCATION_H
#define PE1_ENTITY_ALLOCATION_H

#include "common.h"
#include "pe1/field_actor.h"
#include "pe1/render_shadow.h"

/* Allocation slots: a run length followed by its block's address. A zero address marks a free slot.
 * The first sixteen are the original ones, in the render scratch buffer. Native builds add more after them
 * in a buffer of their own (entity_overflow), used only once the sixteen are taken: a room the original
 * game fills keeps every model at its original address, and a room holding more (randomized enemies with
 * bigger models) gets them instead of Entity_AllocBlock returning NULL. */
typedef struct EntityAllocationBlock {
    u32 blockCount;
    uintptr_t address;
} EntityAllocationBlock;

#define ENTITY_ALLOCATION_ORIGINAL_SLOTS 16
#define ENTITY_ALLOCATION_SLOTS 64

extern EntityAllocationBlock g_EntityAllocationTable[ENTITY_ALLOCATION_SLOTS];
/* Bytes per allocation block in the render scratch buffer. */
/* Native packet links are wider than PS1 DMA words. Keep the original
 * sixteen-slot/1-2-4-8-block allocation policy with room for native packets. */
#define ENTITY_ALLOCATION_BLOCK_SIZE (0x47E0u * (sizeof(uintptr_t) / sizeof(u32)))
/* The original's runs are 1, 2, 4 or 8 blocks. Native adds one of 16, for a costume bigger than any model of the
 * game's, and only in the overflow. Nothing bigger can be allocated: whoever brings a model in checks it first. */
#define ENTITY_ALLOCATION_LARGEST (16 * ENTITY_ALLOCATION_BLOCK_SIZE)

/* Fourteen original actor slots, stored at the native actor stride. */
extern FieldActor g_EntityPool[14];
extern int g_FieldMoveLock;

/* Per-actor writable storage for a model. Packets and shadows are double
 * buffered; animation entries and pose matrices are shared between frames. */
static inline u32 Entity_ModelAllocationSize(const RenderObjectHeader *model, int withPackets) {
    size_t bytes = 2 * sizeof(RenderShadowQuad) +
                   model->animation_entry_count * sizeof(RenderAnimationLookupEntry) +
                   model->part_count * sizeof(RenderMatrix);
    if (withPackets) {
        bytes += 2 * (model->packet34_count * sizeof(RenderPacket34) +
                      model->packet28_count * sizeof(RenderPacket28) +
                      model->packet24_count * sizeof(RenderPacket24) +
                      model->packet1c_count * sizeof(RenderPacket1C));
    }
    return (u32)bytes;
}

/* Claims scratch-buffer slots for a model allocation of `size` bytes and
 * returns its address. */
void *Entity_AllocBlock(u32 size);
void Entity_FreeAllocationBlock(uintptr_t address);
/* Native: makes the actor's block big enough for `model` with its packets, before the model is set up in it. The
 * block is sized for the model the actor was made with, and a bigger one written into it runs over the next block.
 * A block that is too small is exchanged: its shadow quads are kept, and the caller must then set the model up
 * again, since the render object still points into the old block. 0: no space, and nothing changed. */
int Entity_FitModelAllocation(FieldActor *actor, const RenderObjectHeader *model);
void Entity_ResetAllPools(void);
void Entity_InitFreePool(void);

/* Field entity pool (entity/pool.c): the free-record list, the number
 * of live records and the serial number of the next allocated entity. */
struct FieldActor;
extern struct FieldActor *g_EntityFreeListHead;
extern u16 g_EntityFreePoolCount;
extern u32 g_EntitySerialCounter;

#endif
