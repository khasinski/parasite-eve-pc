#ifndef PE_TEX_TYPES_H
#define PE_TEX_TYPES_H

/* Public mod-facing types for the shared texture memory manager (docs/CROSS_GAME_HOSTING.md,
 * layer 1 / layer 8). Mods include this (via pe_shared_services.h) and never see VRAM addresses,
 * host backend tables, or internal manager structs. */

#include <stddef.h>
#include <stdint.h>

#define PE_TEX_INVALID ((PeTexHandle)0u)
#define PE_TEX_VRAM_W 1024
#define PE_TEX_VRAM_H 512
#define PE_TEX_OWNER_MAX 48
#define PE_TEX_TAG_MAX 48
#define PE_TEX_TPAGE_BANK_MASK 0x0E00u
#define PE_TEX_TPAGE_BANK(bank) ((uint16_t)(((unsigned)(bank) & 7u) << 9))

typedef uint32_t PeTexHandle;

typedef enum PeTexBpp {
    PE_TEX_4BPP = 0,  /* 4-bit CLUT: 4 texels per halfword, 16 halfwords per CLUT row */
    PE_TEX_8BPP = 1,  /* 8-bit CLUT: 2 texels per halfword, 256 halfwords per CLUT row */
    PE_TEX_15BPP = 2  /* 15-bit direct: 1 texel per halfword, no CLUT */
} PeTexBpp;

typedef enum PeTexKind {
    PE_TEX_KIND_MODEL = 0,  /* 3D polygon model: extra banks first, bank-0 VRAM fallback */
    PE_TEX_KIND_SPRITE = 1  /* 2D sprite/tile: bank-0 VRAM only (cannot sample extra banks) */
} PeTexKind;

typedef enum PeTexScope {
    PE_TEX_SCOPE_BATTLE = 0,  /* released automatically on battle end, room change, load, reset */
    PE_TEX_SCOPE_ROOM = 1,    /* released automatically when the room ends, on load, reset; one
                               * made while the next room loads is that room's */
    PE_TEX_SCOPE_SESSION = 2  /* survives room/battle changes; released on load, reset, or caller */
} PeTexScope;

typedef enum PeTexPriority {
    PE_TEX_PRI_LOW = 0,
    PE_TEX_PRI_NORMAL = 1,
    PE_TEX_PRI_HIGH = 2
} PeTexPriority;

typedef enum PeTexEvictReason {
    PE_TEX_EVICT_SCOPE = 0,    /* released by a host lifecycle event (battle/room/load/reset) */
    PE_TEX_EVICT_PRESSURE = 1, /* reclaimed under memory pressure (opt-in EVICTABLE only) */
    PE_TEX_EVICT_SHUTDOWN = 2  /* manager shutting down */
} PeTexEvictReason;

enum {
    /* Caller will add out.u_offset and out.v_offset to its polygon UVs. Without this flag,
     * placement is page-aligned (x % 64 == 0, y in {0, 256}) so u_offset == 0 and v_offset == 0. */
    PE_TEX_FLAG_ALLOW_SUBPAGE = 1u << 0,
    /* Refuse bank-0 VRAM fallback; fail cleanly if no extra bank has room. */
    PE_TEX_FLAG_EXTRA_ONLY = 1u << 1,
    /* Allow the manager to reclaim this allocation (oldest first, lower-or-equal priority) when
     * another request needs space; on_evict is invoked before the slot is reused. */
    PE_TEX_FLAG_EVICTABLE = 1u << 2
};

typedef void (*PeTexEvictFn)(PeTexHandle handle, PeTexEvictReason reason, void *user);

typedef struct PeTexRequest {
    uint32_t struct_size;    /* 0 or sizeof(PeTexRequest); enables forward-compatible extension */
    const char *owner;       /* mod or subsystem id, e.g. "pe_wardrobe" (required, non-empty) */
    const char *tag;         /* optional short label for diagnostics (may be NULL) */
    uint32_t kind;           /* PeTexKind */
    uint32_t scope;          /* PeTexScope */
    uint32_t flags;          /* bitmask of PE_TEX_FLAG_* */
    uint32_t bpp;            /* PeTexBpp (0=4bpp, 1=8bpp, 2=15bpp) */
    uint32_t abr;            /* PS1 semi-transparency rate 0..3 encoded into tpage bits 5..6 */
    int tex_w;               /* texture width in 16-bit VRAM halfwords (1..1024) */
    int tex_h;               /* texture height in rows (1..256) */
    const uint16_t *pixels;  /* tex_w * tex_h RGB5551/indexed halfwords (required) */
    int clut_count;          /* palette rows (0 for 15bpp; 0..64 for 4bpp/8bpp) */
    const uint16_t *cluts;   /* clut_count * (16 or 256) halfwords (required when clut_count > 0) */
    uint32_t priority;       /* PeTexPriority (defaults to PE_TEX_PRI_NORMAL when omitted) */
    PeTexEvictFn on_evict;   /* optional callback invoked when released by scope/pressure/shutdown */
    void *evict_user;
} PeTexRequest;

typedef struct PeTexPlacement {
    uint32_t struct_size;
    PeTexHandle handle;
    uint16_t tpage;          /* PS1 tpage word with bank bits (9..11) set when in_extra_bank != 0 */
    uint16_t clut_base;      /* PS1 CLUT word for palette row 0 (0 when clut_count == 0) */
    uint16_t u_offset;       /* texel U offset inside the texture page (0 unless ALLOW_SUBPAGE) */
    uint16_t v_offset;       /* texel V offset inside the texture page (0 unless ALLOW_SUBPAGE) */
    uint8_t in_extra_bank;   /* 1 if placed in an extra bank, 0 if placed in bank-0 VRAM fallback */
    uint8_t clut_count;
} PeTexPlacement;

typedef struct PeTexStats {
    uint32_t struct_size;
    int extra_bank_count;
    int active_count;
    int extra_allocs;
    int fallback_allocs;
    uint64_t active_banks_mask; /* bit b set when extra bank b has >= 1 active allocation */
    unsigned alloc_failures;
    unsigned evictions;
    int fallback_suspended;
    int reserved_count;
    int slot_capacity;
} PeTexStats;

/* Read-only diagnostic summary of one active allocation (no raw VRAM addresses). */
typedef struct PeTexEntryInfo {
    uint32_t struct_size;
    PeTexHandle handle;
    char owner[PE_TEX_OWNER_MAX];
    char tag[PE_TEX_TAG_MAX];
    uint32_t kind, scope, flags, bpp, priority;
    int tex_w, tex_h, clut_count;
    uint8_t in_extra_bank;
} PeTexEntryInfo;

typedef int (*PeTexVisitFn)(const PeTexEntryInfo *info, void *user);

/* Shift a placement's tpage horizontally by `page_cols` 64-halfword PS1 texture page columns
 * (for wide multi-page textures such as 512px 8-bit atlases), preserving depth, abr, and bank. */
static inline uint16_t pe_tex_tpage_col(uint16_t tpage, int page_cols) {
    const unsigned x = ((unsigned)(tpage & 0x0Fu) + (unsigned)page_cols) & 0x0Fu;
    return (uint16_t)((tpage & (uint16_t)~0x0Fu) | x);
}

/* Compute the PS1 CLUT word for palette row `row_index` (0..clut_count-1) below `clut_base`. */
static inline uint16_t pe_tex_clut_row(uint16_t clut_base, int row_index) {
    const unsigned cx = (unsigned)(clut_base & 0x3Fu);
    const unsigned cy = (((unsigned)clut_base >> 6) + (unsigned)row_index) & 0x1FFu;
    return (uint16_t)((cy << 6) | cx);
}

#endif
