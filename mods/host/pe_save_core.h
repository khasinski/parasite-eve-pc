#ifndef PE_SAVE_CORE_H
#define PE_SAVE_CORE_H

/* Host-neutral mod save container ("PEMC" format 1) and record lifecycle
 * (docs/CROSS_GAME_HOSTING.md, layer 1).
 *
 * Any host game can embed a PeSaveCore inside its own save file or companion blob without
 * coupling to PE1's memory-card tail offset or legacy compatibility window:
 *   - Named records keyed by FNV-1a 32 with per-record and whole-container IEEE CRC-32.
 *   - Active mods' records serialize from memory; inactive, unknown, newer-version, and
 *     rejected valid-CRC records carry forward unchanged so saving never destroys them.
 *   - Format-newer containers pass through verbatim; partly overwritten containers recover
 *     every record whose own CRC still matches.
 *   - Allocation-free and instance-based (no engine headers or host globals). */

#include <stddef.h>
#include <stdint.h>

#define PE_SAVE_CORE_MAGIC "PEMC"
#define PE_SAVE_CORE_FORMAT 1u
#define PE_SAVE_CORE_WRITER 1u
#define PE_SAVE_CORE_HEADER_SIZE 20u
#define PE_SAVE_CORE_RECORD_HEADER_SIZE 12u
#define PE_SAVE_CORE_MAX_RECORDS 32u
#define PE_SAVE_CORE_MAX_ENTRIES 64u
#define PE_SAVE_CORE_MAX_BYTES 4096u

typedef enum PeSaveCoreSource {
    PE_SAVE_CORE_SOURCE_NOT_READ = 0,
    PE_SAVE_CORE_SOURCE_NEW_GAME,
    PE_SAVE_CORE_SOURCE_EMPTY,
    PE_SAVE_CORE_SOURCE_SUPPORTED,
    PE_SAVE_CORE_SOURCE_RECOVERED,
    PE_SAVE_CORE_SOURCE_CORRUPT,
    PE_SAVE_CORE_SOURCE_NEWER,
    PE_SAVE_CORE_SOURCE_OPAQUE
} PeSaveCoreSource;

typedef enum PeSaveCoreRecordLoad {
    PE_SAVE_CORE_RECORD_NOT_READ = 0,
    PE_SAVE_CORE_RECORD_MISSING,
    PE_SAVE_CORE_RECORD_LOADED,
    PE_SAVE_CORE_RECORD_UPGRADED,
    PE_SAVE_CORE_RECORD_NEWER,
    PE_SAVE_CORE_RECORD_REJECTED,
    PE_SAVE_CORE_RECORD_UNAVAILABLE
} PeSaveCoreRecordLoad;

typedef struct PeSaveCoreRecord {
    const char *name;     /* stable "mod.thing" key; never rename once shipped */
    unsigned version;     /* layout version, >= 1 and <= 65535 */
    void *data;           /* live state buffer */
    unsigned size;        /* byte length of data */
    int (*check)(void *data);
    int (*upgrade)(void *data, const uint8_t *old_bytes, unsigned old_size, unsigned old_version);
    void (*reset)(void *data);
    int (*wants_alone)(const void *data);
} PeSaveCoreRecord;

typedef struct PeSaveCoreEntry {
    uint32_t id;
    uint16_t version;
    uint16_t size;
    const uint8_t *bytes;
} PeSaveCoreEntry;

typedef struct PeSaveCoreStatus {
    PeSaveCoreSource loaded_source;
    PeSaveCoreSource carried_source;
    unsigned api;
    unsigned writer;
    unsigned carried_count;
    unsigned lost_count;
    unsigned capacity;
} PeSaveCoreStatus;

typedef struct PeSaveCore {
    unsigned capacity;
    unsigned reg_count;
    unsigned reg_bytes;
    struct {
        const PeSaveCoreRecord *record;
        const char *mod_id;
        uint32_t id;
        int kept;
        PeSaveCoreRecordLoad load;
    } reg[PE_SAVE_CORE_MAX_RECORDS];
    uint8_t carried_buf[PE_SAVE_CORE_MAX_BYTES];
    unsigned carried_buf_len;
    PeSaveCoreEntry carried[PE_SAVE_CORE_MAX_ENTRIES];
    unsigned carried_count;
    int foreign;
    unsigned info_api;
    unsigned info_writer;
    int info_damaged;
    unsigned info_lost;
    PeSaveCoreSource loaded_source;
    PeSaveCoreSource carried_source;
} PeSaveCore;

uint32_t pe_save_core_fnv(const char *name);
uint32_t pe_save_core_crc32(const uint8_t *bytes, unsigned size);

/* Initialize a container instance with a byte budget in [PE_SAVE_CORE_HEADER_SIZE, PE_SAVE_CORE_MAX_BYTES]. */
int pe_save_core_init(PeSaveCore *core, unsigned capacity);

/* Register a mod's record (mod_id NULL for host-owned records). 0 on success, -1 on refusal. */
int pe_save_core_register(PeSaveCore *core, const PeSaveCoreRecord *record, const char *mod_id);

/* Reset all carried state and active registered records for a fresh game. */
void pe_save_core_new_game(PeSaveCore *core);

/* Inspect a buffer before load: returns the mod_id of the first active record whose wants_alone()
 * returns non-zero, or NULL. */
const char *pe_save_core_wants_alone(PeSaveCore *core, const uint8_t *buf, unsigned size);

/* Parse a save buffer and populate every active registered record (upgrade/check/reset). */
void pe_save_core_read(PeSaveCore *core, const uint8_t *buf, unsigned size);

/* Serialize active non-kept records plus carried records into out[0..size).
 * Returns 0 on success (setting *written if non-NULL), -1 on bad arguments, -2 if records do not fit. */
int pe_save_core_write(PeSaveCore *core, uint8_t *out, unsigned size, unsigned *written);

/* Read-only extraction without touching any PeSaveCore instance or running callbacks.
 * Returns 1 found, 0 absent, -1 unreadable (or absent from a damaged container). */
int pe_save_core_peek(const uint8_t *buf, unsigned size, const char *name,
                      unsigned *version, void *out, unsigned out_capacity, unsigned *out_size);

/* 0 when any record owned by mod_id was kept untouched (newer/rejected layout), else 1. */
int pe_save_core_owner_available(const PeSaveCore *core, const char *mod_id);

int pe_save_core_status(const PeSaveCore *core, PeSaveCoreStatus *out);
PeSaveCoreRecordLoad pe_save_core_record_load(const PeSaveCore *core, const char *name);

#endif
