# Multi-Game Saves

Status: design, not built.

History (all 2026-12-07):
- First draft (per-game folders sketch). Reviewed: understated the limits, left out the hard parts.
- Rewrite: save service, scopes, host snapshot, guest parts.
- Risk review: game saves build on the existing `PECP` checkpoint; Stage 2 is mostly verification.
- Chosen direction: no fixed format limits, each game has its own save, upgrade from the old saves.
- Adversarial review (F1-F8, B1-B7, G1-G10, S1-S2): one consistent snapshot per save, native-state
  ownership, rollback, migration markers, disc compatibility, memory policy, security.
- Gap review (H1-H18): record kinds, game enter/leave, ledger as ownership tags, the engine's slot
  history and card store, flows inside imported games, per-run checkpoints, mod churn, format spec.
- **File-native second pass (P1-P14), this version:** the foundation (one self-contained file per
  save) is kept, but the design is restructured around it: one container codec with a readable text
  manifest, nothing but saves in synced folders, an explicit state for every record, the engine's
  history as the only backup, `MoveFileEx` with retries instead of `ReplaceFileW`, and cuts of what
  added fragility (index, lock files, thumbnails beside saves, `.prev`, upgrade-backup folders,
  profile scopes). Section 12 maps every finding to where it is handled.
- **Implementation-readiness audit (I1-I9, W1-W10, RA-RC):** the companion store's carry-forward
  buffer and the crash snapshots are rebound on every restore, host-owned records fail with HOST
  (`HOST_STATE`), one fixed load order with stripping before mods run, UTF-16 file APIs, sharing
  flags, Files On-Demand, history kept locally and required before publish, Stage 0b split into
  0b/0c, a compatibility matrix across builds, decisions for every open question, and the list of
  what `docs/SAVE_FORMATS.md` must fix before Stage 0a.
- **PS1 export (X1-X8):** an export for the original game (a real PS1 or an emulator) that gives
  back what mods hold, strips what the original can't read, and refuses a save that could soft-lock
  (5.9, Stage P).
- **Partner audit (2026-12-08, `SAVE_SYSTEM_AUDIT.md`), checked against the code (12.1):**
  - **Limits:** the companion limits are lifted inside `PEEX` 1, with no new companion format.
  - **Stage 3-min:** RE-Play gets its own game saves without waiting for upstream.
  - **Profile data:** declared outside the per-save rollback.
  - **History:** a failed copy gets an informed override, and a corrupt current save is quarantined,
    not kept.
  - **Save I/O:** moves off the game thread.
  - **Moving RE-Play progress:** offered to the player, and the original is never renamed or
    re-keyed.
  - **Quick saves:** stay `PECP` 1.

The goal: one save system for every host game (PE1 today, PE2 or an RE host later), every imported
game (RE1, RE2, RE3, later Dino Crisis, FF7) and every mod, as games and mods come and go and saves
pile up, without losing or mixing anyone's data.

**Hard constraint:** saves are plain files. No database of any kind. A player must be able to back
up, copy to another machine, cloud-sync, share with a friend, and inspect a save without our tools.

---

## 1. Where we are

```text
 PE1 memory card file (8 KB, PE's own format and CRC)
 ├─ game data (story, Aya, inventory, room)
 └─ tail 0x1C90..0x1FFF ── "PEMC" container (pe_save.c / pe_save_core.c)
     ├─ legacy window 0x200..0x287 (PKEY, SORT: official builds still write these)
     ├─ writer marker: mod API version + PE_SAVE_WRITER only (no mod list)
     └─ records (PeSaveRecord): 744 bytes, 680 used by default; ids only (FNV-1a 32), no names
         └─ pe_host.extlink v1 (20 B) ──► size, CRC, generation, section count (1 byte)

 .pe-ext/<card>.<gen>.pex ── "PEEX" v1 companion (pe_extension_store.c)
     └─ sections (PeExtensionSection): 16 max, 2 KB each, 8 KB a file
         ├─ pe_host/content ("PEC1"): 12 content types, 32 item instances, exactly 2,048 B
         └─ pe_re_play progress (PeReSaved v3, 1,954 B, ONE imported game)

 quicksave_<n>.pec ── "PECP" v1 checkpoint: 32 B header + card block + companion, one file
 quicksave_<n>.mcd ── older quick saves: a plain card file, still loaded
 re_play_checkpoint.bin  ── raw PeReSaved bytes, no header, written in place
 slot history      ── CardHistory copies of card files (card only, no companion)
 crash recovery    ── "PECR" v1, two room snapshots in the engine; companion[8192] fixed
```

| Store | API | Where | Limits | Ids |
|---|---|---|---|---|
| Card tail | `PeSaveRecord`, `pe_save_register(_conditional)` (`mods/host/pe_save.h`) | PE1 card block 0x1C90..0x1FFF | 744 bytes (`PE_SAVE_ROOM`), 20-byte header, 12 bytes per record | FNV-1a 32 of `"mod.thing"`; **the name is not stored** |
| Companion | `PeExtensionSection`, `pe_extension_register/enable` (`mods/host/pe_extension_store.h`) | `.pe-ext/<card name>.<generation>.pex`, linked by `pe_host.extlink` | see 1.2 | `"mod/thing"` stored; must start with the owner's id |
| Checkpoint | `pe_checkpoint_build_card / write / read / commit_portable / commit_from_title` | `quicksave_<n>.pec` | 32 + 8,192 + companion | `"PECP"` format 1 |

### 1.1 Card tail: 680 of 744 bytes used by default

| Record | Payload | With header |
|---|---:|---:|
| container header | | 20 |
| `pe_economy.catalog` | 312 | 324 |
| `pe_ammo_types.state` | 84 | 96 |
| `pe_qol.keys` | 68 | 80 |
| `pe_phone.heard` | 48 | 60 |
| `pe_economy.loot` | 36 | 48 |
| `pe_qol.sort` | 24 | 36 |
| `pe_economy.shop` | 4 | 16 |
| **Total** | | **680** |

The conditional records compete for the last 64 bytes: `pe_host.extlink` (32), the two Chinatown
minimap records (35), `pe_stacks.counts` (216), `pe_randomizer.run` and `.foes`. The tail's 744
bytes are fixed by PE's card format.

### 1.2 Every fixed limit on the companion path

| Limit | Where | Kind |
|---|---|---|
| 8,192 bytes a file | `PE_EXT_FILE_LIMIT` | constant |
| 16 sections | `PE_EXT_SECTION_LIMIT` | constant |
| 2,048 bytes a section | `pe_extension_register` (line 122), `s_candidates[...][2048]` | constant |
| 65,535 bytes a section | `PeExtensionSection.size`, `Entry.size` are `uint16_t` | **mod API** |
| 255 sections | `pe_host.extlink` byte 16 (`s_link[16] = n`; checked at line 326) | **format** |
| 8,192 bytes of companion in crash recovery | `PE_RECOVERY_COMPANION_MAX`, `PeModRecoverySnapshot.companion[8192]` (`include/pe_hooks.h:542-545`), twice in the engine's `HostRoomSnapshot` (`src/main/boot/main.c`) | **public API** |
| 3 static 8 KB buffers | `s_disk`, `s_pending`, `s_build` | constant |
| 5 stack arrays sized by the file limit | `read_companion` (333), `pe_checkpoint_unpack` (538), `pe_checkpoint_write` (545), 555, 573 | constant; overflow if the limit grows |
| **12 content types, 32 item instances** for every item-adding mod together | `pe_host/content` (`PEC1`) in `pe_inventory_api.c` (`ledger[12] > 12 || ledger[13] > 32`) | **format** |
| `pe_host/content` exactly 2,048 bytes | `validate_load` (378); `companion.rs:132` | format rule |
| 8,192 bytes, 16 sections, 2,048 content | `save-editor/src/companion.rs` | second implementation |

Today the companion is about 7.4 KB full before most mods write. All 16 section slots are
registered, and a 17th is refused. Eight calls ignore the result: `pe_extension_store.c:116`,
`pe_inventory_api.c:135`, `pe_profile_transactions.c:111`, `pe_shop_api.c:76-77` and
`pe_ex_carryover.c:138-144`. So whichever mod starts last loses its saves silently (audit SV-1).
`pe_shops` already splits one archive in two to fit.

**The binding limits are constants, not format** (audit RE2-2):
- `PEEX` 1 stores section sizes, offsets and the file size in 32 bits, and the section count in 16
  bits.
- The extlink's count byte allows 255 sections.
- The API's `uint16_t` size allows 65,535 bytes a section.

Raising the constants is therefore enough (Stages 0a and 0b). A build with the old constants refuses
a larger companion, and with it the load: loudly, and without changing anything.

`PEC1` content ids are good: they go through a dictionary of keys stored in the save, not
registration order, so mod order can't change them. Only its sizes are a problem.

### 1.3 Imported games

- One section, `PeReSaved` v3, 1,954 bytes. **One imported game per PE save**: starting RE1 in a PE
  save holding RE2 progress overwrites it without a warning.
- **Flag groups 10-35** keep their first 128 bits. No room script sets a higher bit (the
  2026-12-06 scanner, over every room script), so nothing a script reads is lost. Flags the engine
  sets outside scripts are not checked yet, which is why there is a round-trip test in 7.5.
- **Flag groups 36-39 (ExData)** aren't kept. They hold the Dual Shock disc's Extreme Battle variant
  picks (opcodes `0x8D`/`0x8E`) and one flag in room B-16. Where cross-scenario ("zapping") data
  lives is not verified.
- **Typewriter saves** use PE1's card screen, and every imported game shares PE1's 15 card slots.
  The slot list doesn't say which game a slot holds (audit RE2-7).
- **The ink ribbon is already a transaction.** It's taken when Aya says yes, the progress is
  encoded with it already used, and it's given back unless a card save publishes
  (`pe_re_play.c`, `on_committed`). A failed write never costs a ribbon (audit RE2-6, checked:
  doesn't hold).
- **`re_play_checkpoint.bin`** is a convenience for testers (the "last room" menu entry), not a
  supported resume path. It is written in place and holds no Aya state.

### 1.4 Save code already in the engine

| Piece | Where | What it does | Gap |
|---|---|---|---|
| Card writes | `src/main/memcard/save_flow.c` | `.pe-save-<port>-<ns>.tmp`, `SDL_FlushIO`, history copy, publish through `pe_mod_save_publish` (`_commit` + `MoveFileExA(REPLACE_EXISTING | WRITE_THROUGH)`), old name retired after | `SDL_FlushIO` durability unverified; no retry on a sharing violation; the no-mods build publishes with `SDL_RenamePath` |
| Slot history | `src/main/memcard/card_history.c` | `CardHistory_KeepFile` copies the 8 KB card (`CardStore_WriteAtomic`) before it is replaced, skips identical copies, keeps `CARD_HISTORY_KEEP`; `CardHistory_List`, `CardHistory_Restore` (journaled) | Card only, no companion; skipped on PS5. Checks only that the file is 8 KB, so a corrupt current save is kept and pushes a good copy out (audit SV-5). A companion commit deletes the previous generation, so restoring an older copy finds its companion gone. |
| Card store and profile | `CardStore`, `CardProfile` (`pe1/card_history.h`) | where card saves live; journaled operations | — |
| Quick save | `mods/pe_quicksave/pe_quicksave.c` | runs on any scene once a game is running, including imported-game rooms | saves the old way there |
| Durability (POSIX) | `pe_file_io.h` | `fsync` the file, `rename()` | the folder is not fsynced |
| File APIs (Windows) | `pe_file_io.h`, `pe_extension_store.c` | `MoveFileExA`, `GetFileAttributesA`, `fopen` | paths are UTF-8 (`SDL_GetPrefPath`), the A functions read them in the ANSI code page: a non-ASCII Windows user name breaks saves; no UTF-8 `activeCodePage` manifest found in `CMakeLists.txt` |
| Card root | `Host_FormatCardRoot` (`main.c`) | next to the preferences file under `SDL_GetPrefPath` (`%APPDATA%\Parasite Eve`), sometimes with a `\\?\` prefix | not synced by default, but players may sync it |
| History result | `save_flow.c` | calls `CardHistory_KeepFile` before publishing | **ignores its result**: the save is published even when no copy was kept |
| Companion binding | `pe_extension_store.c` | `s_disk`, `s_committed_path`, `s_generation`, `s_previous_file` hold the last loaded or committed companion; `plan()` carries unknown sections forward from `s_disk` | must be rebound on every restore (I1) |

### 1.5 What already works and must be kept

Unknown and newer records survive; layout upgrades (`version`, `upgrade()`, `min_reader`);
`check()` / `check_native()`; `release()` for mods present but off; `wants_alone()`; transactions
and save admission; crash recovery without mod code; owner-prefixed keys; saving and loading without
the card screen (`pe_checkpoint_build_card`, `pe_checkpoint_commit_portable`); a careful container
parser (`parse()` checks every offset, size, order and CRC).

---

## 2. Principles

1. **One save, one file.** Each save is a single self-contained file. No sidecar belongs to it.
2. **Only saves live in save folders.** No index, lock or thumbnail files beside them, and history
   copies go in their own `history/` folder: extra files are what cloud sync, antivirus and copying
   by hand break.
3. **A save is readable without our tools.** Its manifest is UTF-8 text inside the file.
4. **A save is identified by its manifest, never its file name.** Sync clients rename files.
5. **A save is one consistent snapshot.** It holds every `MOD_STATE` record, the `GAME_PROGRESS`
   of its own game only, and the host's state. A load replaces all of it.
6. **Every record has an explicit state.** "Removed on purpose" is never confused with "missing,
   use defaults".
7. **Applicability decides what runs, never what is saved.**
8. **Mods change native game state only through host APIs that record ownership.**
9. **The previous save always survives.** History is kept before every replace.
   - **A failed history copy:** the save isn't published unless the player is told and agrees
     (5.2 step 4).
   - **No previous file:** nothing to keep, and no question.
   - **PS5:** keeps one copy.
10. **Old saves always load,** except the refusals listed in 7.1. Originals are never changed in
    place.
11. **Save bytes are untrusted.** Strict parsers, bounded readers, no paths from file contents.
12. **No small fixed format limits.** Fields are 32-bit; memory is protected by a policy cap, not
    by the format.
13. **Deterministic bytes.** The same state gives the same record bytes.
14. **Reuse the engine.** History, card store, card write path and checkpoint path already exist.
15. **Every restore rebinds everything.** After any restore, every in-memory copy of saved state (the
    companion store's carry-forward buffer, the card tail's carried records, the crash snapshots)
    comes from the save just restored, and nothing from before.
16. **File calls are Unicode.** Paths are UTF-8 in our code and UTF-16 at the Windows API.

---

## 3. Architecture

```text
            mods / host adapter / guest runtime
                         |
                 pe_store_register()            one API (shared core)
                         |
        +----------------+----------------+
        |       Save service (shared)     |    registry, record kinds and states, applicability,
        |  pe_store_core.c                |    sizing, migration order, transactions,
        +----------------+----------------+    crash snapshot, native-state ledger
                         |
              one record codec (3.7)
                         |
        +---------+------+------+
        |         |             |
   card tail  companion     .pesave file
   (PEMC 1,   (PEEX 2,      (game saves, quick saves, checkpoints,
   frozen)    PE1 native)    crash snapshots)
```

### 3.1 Layers

| Layer | Owns | Lives in |
|---|---|---|
| Codec | One record-container format: manifest, records, CRCs, versions. Reads every old version. Used by the companion, `.pesave` and crash snapshots. | Shared core: grow `pe_save_core.*` |
| Service | Registry, kinds, states, applicability, sizing, migration order, transactions, crash snapshot, ledger. | Shared core: `pe_store_core.*` |
| Backends | Bytes on disk: card tail, companion, `.pesave`. | Host and shared |
| Owners | Mods, the host adapter (HOST), the guest runtime (GUEST parts). | Mods, `re_host_*`, `pe_re_play` |

### 3.2 Each game has its own save

| Game being played | Its save | Holds |
|---|---|---|
| PE1 itself | PE1 card file + `.pex` companion (PE's format) | card block, tail records, every `MOD_STATE` record |
| RE2 inside PE1 | `saves/pe1/re2/slot-NN.pesave` | manifest, PE1 card block (HOST), every `MOD_STATE` record, RE2's `GAME_PROGRESS` |
| RE1 inside PE1 | `saves/pe1/re1/slot-NN.pesave` | same, for RE1 |
| A later host | `saves/<host>/<game>/...` | that host's snapshot |

### 3.3 Scope

A save holds per-save state (`RUN`). **Profile state already exists and is never rolled back by a
load** (audit DS-1). `pe_profile_transactions.c` registers its own companion section, and replays
receipts with an ownership check before promoting an unlock to the profile.

**Rules:**
- **Kind:** profile records are a fourth kind, `PROFILE` (3.4). A save may carry their receipts,
  but a load never restores profile values from it.
- **Inventory:** Stage 1 lists every existing key as `RUN` or `PROFILE` (Junk, Catalog unlocks,
  BP, `pe1/rat`-style keys), and `MOD_API.md` documents the list.
- **Loading an older save:** a load that replaces PE state from an older save first shows what
  will be replaced and from when: "This also restores your Parasite Eve progress from <date>."
  This covers audit DS-11.
- **What isn't designed:** new shared-across-saves state, such as a crossover Aya, is still a
  separate design. It goes through the same transactions.

### 3.4 Record kinds, applicability, switching games

**Kinds:**

| Kind | Saved in | On loading a save of another game | If it can't be read | Examples |
|---|---|---|---|---|
| `HOST_STATE` | every save | replaced from that save | **the load is refused**, as for HOST | `pe_host/ledger`, `pe_host/content2`, every `pe_host/*` record |
| `MOD_STATE` | every save, active or not, plus carried records | replaced from that save | that mod gets defaults (`defaulted`) | ammo types, BP, shops |
| `GAME_PROGRESS` | only saves of its own game | cleared to defaults | the load is refused | `re2/flags`, `re1/pocket` |

`HOST_STATE` records describe what is inside HOST (the inventory's custom item ids, who owns what),
so they can never be defaulted while HOST loads (I3).

**Applicability:** `active_in` lists `host`, `all`, or game ids. No wildcards. Families are added
when a second family of games exists.

**Switching games at runtime:**

- The host calls a mod's hooks only while the current game is in its `active_in`.
- `PE_EVENT_GAME_ENTER` / `PE_EVENT_GAME_LEAVE` (game id in the payload) run for every mod.
- Order: `GAME_LEAVE` for the old game; **its checkpoint written** (`checkpoint-<run>`, a
  free-field snapshot) so nothing since the last room change is lost; its `GAME_PROGRESS` cleared;
  `GAME_ENTER` for the new one. If the snapshot can't be taken, the player is asked before leaving
  (I8).

### 3.5 Registration API (sketch)

```c
typedef enum { PE_STORE_HOST_STATE, PE_STORE_MOD_STATE, PE_STORE_GAME_PROGRESS } PeStoreKind;
typedef enum { PE_ON_MISSING_DEFAULTS, PE_ON_MISSING_KEEP } PeOnMissing;

/* The only way mod code sees save bytes: every read is checked against what is left. */
typedef struct PeReader PeReader;
int pe_read_u8(PeReader *, uint8_t *);
int pe_read_u16(PeReader *, uint16_t *);
int pe_read_u32(PeReader *, uint32_t *);
int pe_read_bytes(PeReader *, void *out, uint32_t n);
uint32_t pe_read_left(const PeReader *);

typedef struct PeStoreRecord {
    uint32_t struct_size;          /* grows at the end, like ReHost */
    const char *key;               /* "owner/thing": permanent, owner-prefixed */
    PeStoreKind kind;
    const char *game;              /* GAME_PROGRESS only */
    const char *const *aliases;    /* keys this record was saved under before (3.9) */
    const char *const *depends_on; /* keys whose ids this record holds (3.9); also the migration order */
    PeOnMissing on_missing_dependency; /* what this mod does when a dependency is missing (3.9) */
    int native_writer;             /* still writes native state directly (3.8); shown when it is missing */
    const char *const *active_in;  /* "host", "all" or game ids */
    uint16_t version, min_reader;
    void *data;
    uint32_t size;                 /* fixed size; or 0 with encode/decode and max_size */
    uint32_t max_size;
    uint32_t (*encode)(const void *data, PeWriter *out);   /* deterministic; bounded writer (DS-12) */
    int (*decode)(void *data, PeReader *in, uint16_t version);
    int (*upgrade)(void *data, PeReader *old, uint16_t from_version);       /* one step: from -> from+1 */
    int (*check)(const void *data);
    int (*check_with_host)(const void *data, const void *host_blob, uint32_t host_size);
    /* Optional: the record was detached (its content stripped while the mod was missing).
     * Gets the detached bytes AFTER its own upgrade chain, the content that is gone, and the
     * touched-value notes still recorded for it; repairs itself, or returns non-zero for defaults. */
    int (*reconcile)(void *data, PeReader *detached, const char *const *gone_content,
                     PeReader *touched_notes);
    void (*reset)(void *data);
    void (*release)(void *data);
    int (*wants_alone)(const void *data);
} PeStoreRecord;

/* Init only. OK, DUPLICATE, KEY_NOT_OWNED, BAD_FIELDS, OVER_POLICY_CAP, TOO_LATE, NO_MEMORY.
 * Never silent: a refusal is logged and shown in the F1 panel. */
int pe_store_register(const PeStoreRecord *record);
```

- `PeSaveRecord` and `PeExtensionSection` stay as wrappers; existing mods keep working. Old
  `upgrade()`s that jump versions are wrapped as a single step.
- `PeExtensionSection2` / `pe_extension_register2` add a 32-bit size.
- **Isolation the API enforces** (against sloppy mods): the service owns every buffer; mods see
  bytes only through `PeReader`; keys must start with the owner's id; one mod's failure can't abort
  another's load. **What it can't enforce:** mods are in-process C and can write any memory. Mods
  are trusted code; the API protects against mistakes, not malice.
- **Card-tail ids** (FNV-32, names not stored): the ~20 tail record names are listed in one file in
  the repo, and CI fails on a new name whose id collides with any listed one, current or retired.

### 3.6 Sizing and memory

- 32-bit sizes; no format cap below 4 GB.
- **Policy cap:** 1 MB per record by default, raisable per mod in the user's config. Over the cap,
  registration is refused, loudly.
- Write buffers sized at start-up; load buffers from the real sizes on disk, after size and CRC
  checks, never above the cap. Nothing large on the stack.
- Crash snapshots copy only records whose change counter moved since the last room.
- The F1 panel shows each mod's share and flags any above 64 KB.

### 3.7 The codec and the `.pesave` file

One record-container codec is used by `.pesave` files and crash snapshots. The card tail (`PEMC` 1),
`pe_host.extlink` 1 and the companion (`PEEX` 1) stay as they are, with raised limits.

```text
.pesave
0   "PESAVE\r\n"                      8 bytes; line-ending damage shows at once (as in PNG)
8   u32 format version (2), u32 header size, u64 file size, u32 header CRC
    block table: { u32 kind, u64 offset, u64 size, u32 CRC } for MANIFEST, HOST, RECORDS,
                 and optionally THUMB
MANIFEST  UTF-8 text, one "key = value" per line (format in 3.7.1)
HOST      opaque; the host adapter's format and version
RECORDS   payloads in manifest order (sorted by key); deterministic bytes
THUMB     optional small image; never needed to load
```

**The companion stays `PEEX` 1** with raised limits (1.2, Stages 0a and 0b). Two ideas are
deferred:
- a `PEEX` 2 companion, which would be the same MANIFEST and RECORDS blocks without HOST
  (`SAVE_FORMATS.md` B1);
- extlink v2.

Either comes only if a companion needs a manifest.

**PE1's HOST block is a `PECP` 1 payload** (audit DS-3). `PECP` 1 is frozen, and its admission and
validation code is reused as is.

**Format rules added by the audit** (DS-9; exact wording in `SAVE_FORMATS.md` B1 and B2):
- **Contiguous blocks:** blocks have no gaps between them.
- **RECORDS size:** the record sizes add up exactly to the RECORDS block.
- **The manifest wins over the file system:** a manifest's `game` or `slot` that differs from its
  folder or file name is followed, and the slot list says so.
- **`machine`:** regenerated when the profile's path or volume changes.

#### 3.7.1 The manifest

```text
pesave     = 2
host       = pe1 USA SLUS-00662 rev1
game       = re2 USA SLUS-00421 original pack=2026.12.07
slot       = 1
run        = 8f3a9c21d4e5f607
parent     = 1c2d77e0aa13b2c4@14
generation = 15
machine    = 5e0c71d2a9b34f16
saved      = 2026-12-07T22:45:10Z
room       = R.P.D. Main Hall
scenario   = Leon A
play_time  = 03:12:44
saves      = 7
mod        = 1 pe_bp 1.4 active
mod        = 2 pe_stacks 0.9 inactive
record     = pe_bp/run 2 18 a1b2c3d4 live
record     = old_mod/x 1 40 99aa00ff carried
record     = gone_mod/y - - - removed
migrated   = pe_economy/catalog 1>2
```

- `mod` lines: every mod in load order at write time, with version and active state.
- `record` lines: key, version, size, CRC, state (3.10), in key order.
- `saved` is for display; `generation` orders saves.
- `machine` is a random id made once per install (never the PC's name); it decides which temp files
  this machine may recover (5.3).
- Free text (room, scenario) has its own keys, so it can contain any character except LF and CR.
- The exact grammar is fixed in `docs/SAVE_FORMATS.md` (section 8.1). Strings never become paths.

### 3.8 Native-state ownership (uninstalled mods)

- **Mods change native state only through host APIs** (inventory, story variables, stats, shops),
  which record ownership in `pe_host/ledger` (`MOD_STATE`).
- **Owned content** (an item instance, a shop entry that exists because mod X added it) is tagged
  with X's key. **Touched values** (a variable or stat X changed) are only noted.
- **On load with an owner missing:** the player sees which content will be removed and which values
  stay as they are; continue or cancel. Continue strips the owned content, recomputes PE's card CRC
  on the edited copy, runs `validate()`, and sets the missing mod's records to `detached` (3.10).
- **Compaction:** an owned-content entry is dropped when the content is gone; a touched-value note
  when the game resets the value. Notes whose owner is missing stay, and are handed to the owner's
  `reconcile()` if it returns, so it knows what it already applied (I7).
- **Removing a record also strips its owner's content** (I6). In a save from before the ledger
  existed, removal is offered only when PE's native item pool holds no ids outside PE's own range.
- **Restoring a history copy without its companion** (7.2) is allowed only when the card's native
  item pool holds no ids outside PE's own range; otherwise it is refused and the history copy with a
  complete pair is named (I4).
- **Saves from before the ledger:** a `carried` record whose mod still has items in HOST exists only
  in these. It is handled by the two rules above.
- **Direct writes are a bug:** debug builds compare native state around each mod hook.
- **`pe_host/content` limits** (12 types, 32 instances, 2,048 bytes) are replaced by a new key,
  `pe_host/content2`, without those limits, upgraded from `PEC1`. `pe_host/content` is never
  changed in place.

### 3.9 Mod churn

- **Renames and splits:** `aliases`; a load matches the key, then each alias; the next save writes
  the current key. The ledger's tags follow aliases.
- **References between mods:** content ids that cross mods go through the host's content ledger;
  `depends_on` lists the keys whose ids a record holds. A missing dependency is reported to the
  record's `upgrade()` and `check()`, after the dependency's content has been stripped (5.8). The
  mod's `on_missing_dependency` decides (defaults or keep); the player sees one combined prompt per
  load, not one per mod.
- **Cycles in `depends_on`** are found once all mods have registered: the records in a cycle are
  ordered by key, the cycle is logged and shown in the F1 panel, and nothing is refused.
- **Orphans:** "Remove data from mods that aren't installed", per save, from the slot list; writes
  `removed` tombstones. Nothing purges automatically.

### 3.10 Record states

| State | Meaning | Bytes in the file | On load |
|---|---|---|---|
| `live` | owner installed, data current | yes | decoded |
| `defaulted` | owner installed but older than the data: ran from defaults | the newer bytes, kept | the player was asked (5.6); kept bytes return when a newer build is asked to use them |
| `carried` | owner not installed | yes, unchanged | carried forward; loaded when the owner returns |
| `detached` | owner was missing and its content was stripped | yes, for diagnosis | never loaded as is: `reconcile()` or defaults |
| `removed` | the player removed it | no (tombstone line only) | owner starts from defaults; nothing returns from history by accident |

A key **not listed at all** means the mod didn't exist when the save was written: defaults. A key
listed `removed` means it was removed on purpose. This is the only way absence is interpreted.

---

## 4. Host and guest

### 4.1 HOST

```c
uint32_t (*snapshot)(uint8_t *out, uint32_t capacity, uint16_t *version);
int (*restore)(const uint8_t *in, uint32_t size, uint16_t version, char *why, size_t n);
int (*validate)(const uint8_t *in, uint32_t size, uint16_t version, char *why, size_t n);
PeCompat (*compat)(const PeDiscId *saved, const PeDiscId *current);
```

PE1: `snapshot` = `pe_checkpoint_build_card()`; `restore` = `pe_checkpoint_commit_portable()` /
`_from_title()`; `validate` = `pe_checkpoint_native_valid()` extended to every field PE's loader
trusts (9.2); `compat` refuses a JP card block in a USA build and the reverse (quick save already
keeps them apart: `quicksave_jp_%d.pec`, `PE_CHECKPOINT_BINDING`).

### 4.2 GUEST parts (`GAME_PROGRESS`)

| Key | Contents |
|---|---|
| `<game>/where` | stage, room, camera, x, z, facing, floor, playing |
| `<game>/flags` | every flag group, all bits (RE2: 40 incl. ExData) |
| `<game>/work` | script work variables |
| `<game>/pocket`, `<game>/box` | items |
| `<game>/rounds` | equipped weapon, loaded and reserve rounds |
| `<game>/unlocked` | lock flags opened |
| `<game>/<game-specific>` | anything only that game has |

### 4.3 Game compatibility

Each game adapter has `compat(saved disc and pack, current disc and pack) → OK / CONVERT / REFUSE`,
default `REFUSE`. A different host id is always refused.

---

## 5. Files and flows

### 5.1 Layout

Under the engine's card store profile (`CardStore`, `CardProfile`):

```text
<profile>/
  bu00/ bu10/ + .pe-ext/                        PE native card files + companions (unchanged)
  saves/<host>/<game>/
    slot-01.pesave … slot-20.pesave
    quick-1.pesave …                            quick saves made inside this game
    checkpoint-<run>.pesave                     room checkpoint, one per run

<history root>/                                 local, never synced (W9); configurable
  <profile hash>/<host>/<game>/<file>/<YYYYMMDD-HHMMSS>-NN.pesave
  <profile hash>/cards/…                        CardHistory copies of PE card saves, with companions
```

- **History is local.** Default root: `%LOCALAPPDATA%\Parasite Eve\save-history` on Windows, the
  XDG state folder on Linux. A synced save folder would multiply its file count by
  `CARD_HISTORY_KEEP + 1` (Steam Cloud has per-game file and size quotas) and two machines could
  write history at the same second. History copies are copies, never renames, so they can be on
  another volume. The loader's history fallback is therefore local to this machine.
- No other files in save folders. Temp files are `<name>.<pid>.tmp`, written next to their target
  (an atomic rename needs the same volume); leftovers older than a day are removed.
- **Files On-Demand** (OneDrive): a cloud-only file (`FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS` or
  `FILE_ATTRIBUTE_OFFLINE`) is not opened by the slot list, which would download it. It is listed as
  "not downloaded", using the slot number in its name, and downloaded only when picked.
- **No index file.** The slot list reads each file's header and manifest (a few KB at the front), and
  caches them in memory by (path, size, mtime).
- **No lock files.** One named mutex per profile (released if the process dies); a second game
  instance or the save editor opens read-only.
- **No `.prev`.** The newest history copy is the previous save.
- Names stay short. Windows paths use the `\\?\` prefix, which only lifts the 260-character limit
  for the W functions (W2).

**File calls (W1-W3).** Every path in our code is UTF-8. On Windows every call converts to UTF-16
and uses the W functions (`CreateFileW`, `MoveFileExW`, `GetFileAttributesW`, `SetFileAttributesW`,
`FlushFileBuffers`), or goes through SDL's file I/O, which converts already. `fopen` is not used on
save paths. Reads open with `FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE`, read the
header and manifest into memory and close at once, so our own handles never block a replace.

### 5.2 Writing a save

1. Admission: every owner's `check()`; a refusal publishes nothing.
2. Build in memory: header, manifest (next generation; the run and parent), HOST, records.
3. Write `<name>.<pid>.tmp`, flush and commit (`FlushFileBuffers`).
4. Keep the current file in history (`CardHistory_KeepFile`, extended to `.pesave` and, for card
   saves, the companion generation).
   - **The result:** `KeepFile` returns one of
     - `OK`, `NO_PREVIOUS` or `IDENTICAL`, all of which go on to publish;
     - `CORRUPT`: the current file fails validation. It goes to `history/quarantine/`, which
       doesn't count towards `CARD_HISTORY_KEEP` and is never pruned before a valid copy exists.
       The save then publishes, because the current file wasn't a save worth keeping (audit SV-5);
     - `FAILED`.
   - **On `FAILED`:** retry under the rules below. If it still fails, the temp file is kept and the
     player is asked: "Couldn't keep a copy of your previous save. Save anyway?" No keeps the old
     save untouched (W8, audit SV-4 and DS-4). `save_flow.c` changes to check the result.
5. Publish with `MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)`.
6. Announce `PE_EVENT_SAVE_COMMITTED`.

**Retries (W4).** Only `ERROR_SHARING_VIOLATION` and `ERROR_LOCK_VIOLATION` are retried, with
backoff, for about one second (antivirus, indexers, sync clients hold files briefly).
`ERROR_ACCESS_DENIED` on a read-only target: clear the attribute and retry once. Any other
`ERROR_ACCESS_DENIED` (Defender's Controlled Folder Access blocks it every time) fails at once with a
plain message: "Windows blocked writing the save; check Controlled Folder Access". The card write
(`save_flow.c`, `pe_mod_save_publish`, `CardStore_WriteAtomic`) gets the same rules.

**POSIX (W7):** `rename`, then `fsync` the folder. No `link()` (it fails on FAT and exFAT); history
uses copies.

**Durability (W6):** what protects the data is flushing the **temp file** before the rename.
`pe_mod_save_publish` reopens the temp file and `_commit`s it, which flushes the file's cached data
whichever handle wrote it. `MOVEFILE_WRITE_THROUGH` documents a flush for moves done as copy and
delete. For a same-volume rename it is best effort, and nothing relies on it (audit SV-8).

**Off the game thread (audit SV-7):**
- **On the game thread:** the snapshot and the encoding.
- **On a worker:** the file work (temp, history, publish, retries), which touches no mod code.
- **Meanwhile:** the game shows "Saving…".
- **When it finishes:** `PE_EVENT_SAVE_COMMITTED` fires and the typewriter continues.

Until the worker exists, retries on the game thread stop after 100 ms.

`ReplaceFileW` is not used: its documented failure codes (1175, 1176, 1177) can leave the save
under its temporary name.

### 5.3 Loading a save

1. **Find it:** the slot file; else the newest local history copy that validates; else a temp file
   that validates in full **and whose `machine` is this install**. Say which was used.
2. **Check** the magic, header CRC, file size, block table and block CRCs, before allocating.
3. **Parse** the manifest strictly.
4. **Compatibility:** host, then game.
5. **Diff report:** mods added, missing, newer, older, reordered; records by state. If anything
   differs from the running build, it is shown before anything applies. The same code runs as a
   dry-run "check all saves" from the slot list.
6. **Ask once:** missing mods (what will be stripped, which values stay), newer data than a mod can
   read, missing dependencies. Cancel loads nothing.
7. **Migrate and strip in memory**, in the order of 5.8.
8. **Restore and rebind** (principle 15): restore the host; set the companion store's carry-forward
   buffer, path and generation from this save (as `pe_extension_new_game` resets them, then loaded
   from this save); the card tail's carried records come with the restored card block; drop both
   crash room snapshots (`host_room_snapshot = -1`) and take a new one at the next free-field frame
   (I1, I2). Apply the records, resume. Nothing on disk has changed.

**Unfinished saves (I9).** At start-up, a temp file that validates in full, whose `machine` is this
install and whose generation is higher than its slot's, is offered: "A save didn't finish (power
loss?). Recover it?" Recovering publishes it through 5.2.

### 5.4 Cloud sync, copies and conflicts

- Saves are found by reading every `*.pesave` in a game folder, **whatever its name**. Slot, run and
  generation come from the manifest.
- Two files claiming the same slot (a sync client's `slot-01-PCNAME.pesave` or
  `slot-01 (conflicted copy …).pesave`): the slot list shows the extra one as "from another machine"
  with its generation and time, and offers keep, delete or move to a free slot.
- A file from another profile or machine loads like any other (compatibility permitting): no
  absolute paths are stored.
- **The native pair** (card + `.pex` generation) can arrive split. If the card's companion
  generation is missing, the loader tries the newest generation that validates against this card,
  then offers "load without mod data (mods start from defaults)". Never silently.
- **Temp files may be uploaded** by any sync client; the design doesn't rely on clients skipping
  them. Another machine's temp files are never offered (their `machine` differs) and are removed
  after a day (W10).

### 5.5 Lifecycle

| Event | Result |
|---|---|
| Mod added | Starts from defaults; the next save writes its record `live`. |
| Mod disabled | `release()` as today; record `live`, saved unchanged. |
| Mod uninstalled | Records `carried`; content stripped after the player agrees, records `detached`. |
| Mod reinstalled | `carried` loads; `detached` goes through `reconcile()` or defaults. |
| Player prunes orphans | `removed` tombstones. |
| Mod updated | Step-by-step `upgrade`. |
| Mod rolled back | `defaulted`, newer bytes kept (5.6). |
| Mod renamed or split | `aliases`. |
| Game removed | Folder stays; listed "not installed"; never deleted. |
| Game returns | Loads again, compatibility permitting. |
| Save deleted | From the slot list, to the recycle bin where available; its history stays until pruned. |
| Cleanup | Only temp leftovers older than a day and history past `CARD_HISTORY_KEEP`. Never a save. |

### 5.6 Mod rollback

A record newer than its installed mod: the player is asked before loading ("continue with X's
defaults, the newer data is kept, or cancel"). Continuing marks it `defaulted`. A build with the
newer X asks which state to keep. Nothing is chosen silently.

### 5.7 Flows inside an imported game

| Moment | What is saved, where |
|---|---|
| Starting a game from PE | Current PE state is HOST; new `run` (parent: the PE card's name and generation); `checkpoint-<run>.pesave` at the first room. Nothing written to PE's card. |
| Room change | `checkpoint-<run>.pesave` replaced. Runs never overwrite each other. |
| Typewriter | The game's slot list. Overwriting a slot holding a **different run** asks first. |
| Loading an old save and saving elsewhere | A fork: same run, new slot; `parent` records where it came from. |
| Quick save (F10) in an imported room | `quick-<n>.pesave` in the game's folder; F11 loads those. PE rooms keep PE's quick save. |
| PE's save screen in an imported room | Not offered: the pause menu's save opens the game's slot list. |
| Returning to PE | `GAME_LEAVE`; the player is told the game's progress lives in its save and is offered a PE save. |
| Crash in an imported game | The crash snapshot is a `.pesave`; the rebuild tool writes `recovered-<run>.pesave` into the game's folder. |
| Crash in PE | As today: a card. |

### 5.8 Migration order

All in memory; nothing is written until the player saves; the file on disk is never touched.

1. Container format (old readers produce the current in-memory form).
2. HOST, by the host adapter.
3. `HOST_STATE` records (ledger, `content2`).
4. **Strip missing owners' content** from the in-memory HOST and the `HOST_STATE` records; recompute
   PE's card CRC on the copy (I5).
5. `GAME_PROGRESS` records.
6. `MOD_STATE` records in `depends_on` order (ties and cycles by key), each told the missing owners
   and the stripped content.
7. `reconcile()` for detached records, after their own upgrade chain.
8. `check_with_host()` for every record, against the final HOST; `validate()` on the final HOST.
9. Restore and rebind (5.3 step 8).

Each record steps one version at a time (v1→v2→v3), so mods write each step once and steps compose.
A failure in steps 1-5 or in a `HOST_STATE` or `GAME_PROGRESS` check refuses the load with the
report. A failure in one `MOD_STATE` record gives that mod its defaults, marks it `defaulted`, and
the report says so. Every applied step is listed as a `migrated` line on the next save.

### 5.9 Exporting for the original game (PS1 or emulator)

**What exists.** `CardTransfer_ExportImage` (`card_transfer.c`) writes a card's saves into a 128 KB
PS1 card image, each 8 KB block copied as stored, each in its own slot letter. It is reached from
the in-game export picker (`Host_ExportPoll`), `--card export 1|2 <file.mcd>`, and the save
editor's `export-card` and `card export`. The image is exact, which is right for bringing saves back
into this port, but the original game (on a PS1 **or in an emulator**, which runs the same code)
doesn't know what mods did to a save (X1):

| In the exported block | In the original game |
|---|---|
| Mod records in the tail (0x1C90 onward) | Not read; covered by the card's CRC, which stays valid. Harmless, but carries mod data out. |
| Keys in the key pocket (`pe_qol.keys`) | Missing from the bag: **can soft-lock the story**. |
| Extra stacked copies (`pe_stacks/counts`, in the companion) | Lost: only one copy per slot is in the block. |
| Rounds split across ammo types (`pe_ammo_types`) | Pools hold only the bound type's share; the rest is in the mod's state. |
| Items a mod added (`pe_host/content`, ids outside PE's range) | Ids the original's tables don't have: wrong names, glitches, possibly a crash. |
| Values a mod changed (stats, story variables) | Kept; fine while inside the original's ranges. |
| Companion data (BP, Chrysler Building, RE-Play) | Not in the block; not exported. |

**The PS1 export** builds a separate copy of each block for the original game. The save and its
companion on disk are never changed. It runs in C (native validation is C only, 8.1); the save
editor's `card export --ps1` calls the game's export, as `card export` already does.

1. **Read the pair.** The card block and its companion generation (5.4's pairing rules). Without
   the companion, what only the companion holds (extra stacks) can't be given back: the report
   says so.
2. **Give back.** For each record in the save, in `depends_on` order (by key before Stage 1),
   its owner's `give_back`:
   ```c
   /* Optional. Pure: edits a copy of the 8 KB native block (no game state, no other mod's data)
    * so the original game sees what only this record holds; same result as release() on that
    * save, given the original's limits. Returns 0, or PE_GIVE_BACK_REFUSE with why filled in. */
   int (*give_back)(const void *data, uint8_t native[8192], PeGiveBackReport *report);
   ```
   - `pe_qol.keys`: pocketed keys into free bag slots, up to the save's own bag limit. **A key that
     doesn't fit refuses that save** (X2): "Make room for 2 key items in the bag, save, then export."
   - `pe_stacks`: extra copies into free slots of their list (bag or storage); what doesn't fit is
     dropped from the copy and listed.
   - `pe_ammo_types`: each type merged back into its native pool (unpooling); past the original's
     cap the rest is dropped from the copy and listed.
   - A record with `release()` and no `give_back` refuses the save (X3); so does a record whose owner
     isn't installed and which isn't known to hold nothing (X4). The report names the mod.
3. **Strip.** Every item id the original's tables don't have is removed from the bag, storage and
   shop lists of the copy; the ledger, where present (Stage 1), names the owner. **An equipped
   weapon or armor that would be stripped refuses the save** (X5): "Unequip X, save, then export."
4. **Check against the original's limits** (X6): item ids, counts, bag size, rounds, stat and level
   ranges, from the decomp and listed in `docs/SAVE_FORMATS.md`. A value outside them refuses the
   save and names the field; nothing is clamped silently. Then `pe_checkpoint_native_valid()`.
5. **Clear the tail** (0x1C90..0x1FFF to zero) and recompute PE's CRC-16 (X7).
6. **Write** the image with `CardCodec_WriteImage`, as today: each block keeps its slot letter and
   name, so USA saves (`BASLUS-00662…`) show only on a USA disc and JP saves only on a JP disc. The
   report lists each save's region.

**The report**, shown before anything is written and printed by the command line, lists per save:
exported unchanged, exported with changes (what was given back, what was stripped or dropped), or
refused (why, and what the player can do). Refused saves are left out; the rest are exported. The
player can cancel.

**Choosing.** The in-game picker asks "For a PS1 or emulator" (this export, the default) or "Exact
copy, to bring back into this port" (today's export). Command line: `--card export-ps1 1|2 <file>`
beside `--card export`. `CardCodec_WriteImage` writes a RAW card (`.mcd`/`.mcr`) only; GME and
MCS are import-only today (SAVE_FORMATS.md A11).

**Not exported:** `.pesave` game saves (an RE2 PS1 save from RE-Play progress is a separate idea, not
planned), quick saves and checkpoints (export the card slot they were saved over instead), and
companion-only mod progress (X8): the report says the mods' progress stays in this port.

**Tests.** For each mod with `give_back`: from generated states, release() in the running game
followed by a card build must equal `give_back` on the same block (byte-for-byte, outside the tail).
Exported images open in the save editor and pass `CardProfile_Check`. Before Stage P ships: a
retail save written by the original game in DuckStation, to confirm the decomp's all-zero tail
(SAVE_FORMATS.md B5) and that an exported save loads there; one export loaded on a real PS1 through a card writer.

---

## 6. Stages

| Stages | Where they land |
|---|---|
| 0, 1, 4, P | Shared mod host (`mods/host/pe_save*`, `pe_extension_store*`, `pe_file_io.h`, `include/pe_hooks.h`, `src/main/memcard/*`, `save-editor`): upstream (khasinski) PRs, each on its own branch off `origin/main` (never off `feat/re-play`, which would carry RE-Play commits into the PR), merged quickly. |
| 2, 3 | RE-Play and its host adapter: `feat/re-play`. |

**Dependencies:**

```text
0a ──► 0b ──► 0c ──► 4
 │             ▲
 ├────► 1 ─────┤
 │      │
 │      ▼
 └────► 3 ◄── 2
```

- 0b needs 0a released in **both** release lines (upstream builds and `re-play-X.Y`).
- 0c needs 0b released, and Stage 1's wrapper for `pe_economy.catalog`.
- **3 doesn't need 0b** (RB): `.pesave` game saves are new files no older build opens. It needs 0a
  (the codec and readers), 1 and 2.
- 4 needs 0c and 1. 2 can start any time.
- **P (PS1 export) needs nothing** but the original's limits in `docs/SAVE_FORMATS.md`; it can
  ship on its own. Once Stage 1's ledger exists, its report names stripped items' owners.

**Release lines (RC).** If upstream hasn't shipped 0a, the `re-play` line keeps writing card
companions and quick saves in the old formats, so card saves stay readable in upstream builds.
`.pesave` game saves ship on their own schedule.

### Stage 0a: read-ahead and safety

The build **reads** the new formats and still **writes the old ones**.

- **Raised companion limits, read side** (1.2): a reader that accepts up to 255 sections, 64 KB a
  section and 1 MB a file. It still writes within the old limits.
- **Every buffer at once:**
  - the five stack arrays to the heap;
  - `s_candidates`;
  - the `PECP` read and write bounds;
  - `PE_RECOVERY_COMPANION_MAX` and the engine's two snapshots;
  - `save-editor/src/companion.rs`.

  A crash snapshot that doesn't fit is refused, never truncated (audit SV-2, SV-3).
- The codec (3.7) as a reader for `.pesave` and crash snapshots.
- `PeExtensionSection2`; `PeModRecoverySnapshot` v2 with buffers from the service.
- `PeReader` for the old APIs' callbacks.
- **Loud registration failures:** a must-check attribute on `pe_save_register(_conditional)`,
  `pe_extension_register`, `pe_extension_enable` and `pe_hook_add`; the eight `(void)` callers fixed
  (1.2); a CI grep for `(void)pe_` (audit SV-1).
- Retry on sharing violations in `pe_mod_save_publish` and `CardStore_WriteAtomic`; POSIX folder
  `fsync`; check `SDL_FlushIO` durability; the no-mods build's publish.
- `CardHistory_KeepFile` keeps the companion generation with the card; PS5 keeps one copy.
- `re_play_checkpoint.bin` through temp-and-replace; a warning before one imported game overwrites another.
- **`pe_economy.catalog` read from either place** (the tail, or the companion), the newer winning by
  the tail-CRC rule (Stage 0b), so a 0a build loading a 0c save keeps the catalog (RA).
- Unicode W file APIs, read sharing flags, the retry rules, history required before publish, local
  history root, Files On-Demand checks (W1-W5, W8, W9).
- **`docs/SAVE_FORMATS.md`**: every format, byte by byte, every version; a generator makes test files
  from known states; the C code and the Rust save editor must pass the same files. No real saves.
- **`pe-save inspect | diff | check`** in the Rust save editor: header, manifest, records with CRC
  status, mod differences against a build's mod list.

### Stage 0b: write the new formats, catalog in both places

- **Raised companion limits, write side:** companions may exceed 8 KB, 16 sections and 2 KB a
  section, still as `PEEX` 1. Quick saves stay `PECP` 1, with the raised bounds.
- `pe_economy.catalog` written to the tail **and** the companion. The companion copy stores a CRC of
  the tail copy as it wrote it; on load, a tail copy that no longer matches was written by an older
  build, so it wins and goes through `upgrade()` (the same mechanism the tail already uses for its
  legacy window).
- `pe_host.extlink` stays conditional: nothing in the tail is freed yet (RA).

### Stage 0c: free the tail

- Ships at least one release after 0b, in both release lines.
- `pe_economy.catalog` no longer written to the tail.
- `pe_host.extlink` unconditional.

### Stage 1: the save service

- `pe_store_core.*`: registry, kinds, states, applicability, policy cap, migration order,
  transactions, change-tracked crash snapshot.
- Hook dispatch by game; `GAME_ENTER` / `GAME_LEAVE`.
- The ledger (ownership tags, compaction, strip and detach) for the APIs that exist, inventory
  first; `pe_host/content2`; the debug check for direct writes.
- Aliases, `depends_on`, orphan removal, `reconcile()`.
- The CI list of card-tail ids.
- Wrappers for the old APIs; native PE1 saves byte-for-byte as 0c writes them.
- `HOST_STATE` kind for every `pe_host/*` record; restore-and-rebind (principle 15) for every
  restore path, including quick load.
- Fuzz targets for the codec, the manifest parser and every record's `decode`/`upgrade`.

### Stage 2: host snapshot and restore from imported-game rooms

- `ReHost.snapshot`, `restore`, `validate`, `compat` in `re_host_pe1.c`.
- The snapshot is taken on the first free-field frame after the typewriter prompt closes; the
  typewriter waits for it.
- Crash room snapshots dropped on restore (I2).
- From RE rooms: free field at a typewriter; same-room reload with an RE session; resume order.
- Snapshot, restore and compare against a real card load.
- List every pointer-like field in PE's card block (9.2).
- Fallback: keep the PE1 card slot and store only `GAME_PROGRESS` in the game save.

### Stage 3-min: RE-Play's own game saves (audit DS-2)

This stage ships on the `re-play` line, in `mods/pe_re_play` only, with no shared-host change.

- **The file:** `.pesave` with MANIFEST and RECORDS only, holding `GAME_PROGRESS` plus a reference to
  the PE card slot and generation it was made with. No HOST block. This is Stage 2's own fallback.
- **Per-game records:** `re2/flags`, `re2/pocket` and the rest are written with real flag-group
  widths, all 40 groups (audit RE2-1).
- **One persistence API:** `register_progress` (`RE_HOST_ADAPTERS.md`) becomes a front for
  `encode`/`decode` with a `max_size` (audit HA-1).
- **When enabling progress is refused:** no save-committed event, no ribbon spent, and the player is
  told (audit HA-2).
- **Lifecycle order:** on any load or game switch, `new-game` (clear) runs before `save-read`
  (apply), so nothing from the previous run leaks (audit HA-3).
- **Switching games is a transaction with an abort path back** (audit DS-6). The checkpoint is
  taken before `GAME_LEAVE` runs, and leave handlers may not change saved state. HOST and
  `GAME_PROGRESS` come from one quiet frame: the script VM, audio cues and battle handoff are
  between steps.
- **Structured scenario keys:** `character` and `scenario_id`, separate from the display text
  (audit RE2-9).
- **Slot rows:** they name the game. Overwriting a different game's slot asks first (audit RE2-7).
- **Later:** Stage 3 adds an embedded HOST (a `PECP` 1 payload) once Stage 2 says go. The file
  format doesn't change.

### Stage 3: each game has its own save

- `.pesave` game saves, history, the slot list reading manifests, conflicts (5.4).
- `GAME_PROGRESS` parts; game `compat`.
- The flows in 5.7.
- Moving old RE-Play progress (7.4).
- Files On-Demand placeholders in the slot list.

### Stage 4: relieve the PE1 card tail further

- `pe_stacks.counts`, `pe_ammo_types.state`, `pe_phone.heard` to the service, each the way 0b/0c
  move the catalog: both places with the tail-CRC rule for one release, then the tail is freed.

### Stage P: export for the original game

- `give_back` in `PeSaveRecord` (a versioned struct beside the old, R7) and in
  `PeExtensionSection2`; `pe_qol.keys`, `pe_stacks`, `pe_ammo_types` implement it.
- The export pipeline (5.9) in `src/main/memcard/card_transfer.c`, using `card_codec.c` as today.
- The original's limits table in `docs/SAVE_FORMATS.md`; the checker reads it.
- The picker's two choices; `--card export-ps1`; the save editor's `card export --ps1`.
- Tests: `give_back` against `release()`; DuckStation and real-PS1 checks (5.9).

### Compatibility across builds

| Written by → / read by ↓ | pre-0a | 0a | 0b | 0c | Stage 3 game saves |
|---|---|---|---|---|---|
| **pre-0a** | ✓ | ✓ (0a writes the old formats) | ✗ refused, unchanged (companion over the old limits) | ✗ refused, unchanged | not seen |
| **0a** | ✓ | ✓ | ✓ | ✓ (catalog from the companion) | listed as "needs a newer build" |
| **0b** | ✓ | ✓ | ✓ | ✓ | same |
| **0c** | ✓ (catalog from the tail, upgraded) | ✓ | ✓ (tail-CRC rule) | ✓ | same |
| **Stage 1+** | ✓ | ✓ | ✓ | ✓ | ✓ |

Sharing card saves across branches is safe while every build involved is 0a or later. Going back to
a pre-0a build is refused, never damaging.

---

## 7. Upgrading from the old way

### 7.1 Rules

1. Read every old format forever: `PEMC` 1, extlink v1, `PEEX` 1, `PECP` 1, `.mcd` quick saves,
   `PECR` 1, `PeReSaved` v1-v3, raw `re_play_checkpoint.bin`.
2. Never change an original in place. Before any upgrade writes, the original goes into history
   (the same `CardHistory` copy every save makes); there is no separate backup folder.
3. Upgrade on write, not on read.
4. Moving RE-Play progress is offered to the player, never silent.
5. Every move is idempotent (source hash).
6. **The refusals** (principle 10, audit XD-6). They are reported, never silent:
   - a legacy partial PS5 component file;
   - a required format newer than the build;
   - a companion over the build's limits;
   - a card from the other release (USA and JP each have their own slots; `PECP` 1's identity field
     is the same for both, `SAVE_FORMATS.md` D3).

### 7.2 What happens to each old thing

| Old | Becomes | When | Original |
|---|---|---|---|
| PE1 card + `.pex` v1 | card + `.pex` v1; past the old limits from 0b on | Next PE1 save | In history, with its companion |
| Section through the old API | same key, same bytes, through the wrapper | — | — |
| Quick save `PECP` v1 / `.mcd` | `PECP` v1 (frozen; audit DS-3) | Next quick save to that slot | `.mcd` left unused, as today. A quick save from a build that wrote no companion is loaded only after "This older quick save has no mod data (RE progress, custom items). Load anyway?" (audit RE2-5) |
| RE-Play progress in a PE card save | A game save | When the player accepts (7.4) | **Unchanged**, card and companion. The move is recorded only in the new game save (source hash). |
| `re_play_checkpoint.bin` | A game save, built from a PE slot the player picks or from labelled defaults | Only when the player accepts "Create an RE2 save from your last session?" (audit DS-7) | **Unchanged and not renamed**; the source hash stops a repeat offer |
| Tail records moved out (0b, 4) | service records via each owner's `upgrade()` | First save after loading | Written in both places for one release |
| History copies without a companion | Listed as before; restoring one whose companion is gone says so and restores the card alone only if the player agrees | — | Unchanged |
| `PECR` v1 crash reports | rebuild tool reads v1 and `.pesave` | — | — |

### 7.3 First start of a new build

1. Take the profile mutex.
2. Nothing is upgraded at start-up. `re_play_checkpoint.bin` is offered, never moved (7.2).
3. Nothing else is automatic either: card saves and quick saves upgrade on their next write, each kept in
   history first.

### 7.4 Moving RE-Play progress into game saves

- On load of a card save with RE-Play progress: "This save has RE2 progress (Leon A, R.P.D. Main
  Hall). Move it to its own RE2 save?" A free slot, or not now.
- Moving builds a `.pesave` from the card block (HOST), every `MOD_STATE` record, and `PeReSaved`
  upgraded into `GAME_PROGRESS`. A new run; `parent` = the card's name and generation; the manifest
  stores the source hash.
- **The card is not changed** (audit DS-8). The new game save records the source hash. A card whose
  progress hash matches a game save's source hash shows "moved to RE2 slot N" and isn't offered
  again.
- If an older build keeps playing the card copy, its hash changes, and the next new build offers to
  move it into a **new** slot.
- **Truncated flags** (audit RE2-1): progress from `PeReSaved` v1–v3 lacks groups 36–39. Its game
  save gets a manifest line `note = flags-truncated`, and is shown once as "made by an older build;
  Extreme Battle progress isn't included". The slot list marks it.

| `PeReSaved` v3 | Part | Notes |
|---|---|---|
| game, player, stage, room, camera, facing, floor, x, z, playing | `<game>/where` | |
| unlocked[32] | `<game>/unlocked` | |
| pocket | `<game>/pocket` | |
| flag groups 0-9, 10-35 (first 128 bits) | `<game>/flags` | missing bits start zero |
| item box (v2+) | `<game>/box` | v1: empty |
| work variables (v2+) | `<game>/work` | v1: zeros |
| equipped + 24 rounds (v3) | `<game>/rounds` | v1-v2: zeros, as `pe_re_save_upgrade` gives |

### 7.5 Tests

No real saves are committed; a generator and test-only copies of the old writers build inputs.

- Round trips per format; v2 given to a v1 reader is refused and nothing changes.
- RE-Play moves from v1, v2, v3; idempotence; forks into a new slot.
- Interrupted writes at every step; a sharing violation during publish: a save or its history copy
  always loads.
- Conflicted copies under sync-client names: found, grouped, offered.
- A card whose companion generation is missing: fallback and prompt.
- Record states: carried → reinstalled; stripped → detached → `reconcile()`; removed → defaults;
  rollback → defaulted → newer build.
- Kinds: a PE save after RE2 holds no `re2/*`; an RE2 save holds no `re1/*`.
- Game switch: hooks dispatched by game; enter/leave order.
- Migration order: host before records; `depends_on` order; a failing mod defaults alone.
- Determinism: the same state saved twice gives identical RECORDS blocks.
- Manifest parser: malformed lines refused; unknown keys kept.
- The C reader and `pe-save inspect` agree on every generated file.
- Scale: 200 mods, 5,000 saves across 15 game folders: slot list and load times against 10.3.
- **From the audit (section 8 there):**
  - every bit of all 40 RE2 flag groups survives save and load;
  - all persistent RE runtime state, compared before save and after load;
  - a v3 load is marked truncated;
  - a cross-game overwrite is prompted;
  - a torn checkpoint write leaves the old file or the new one;
  - a 17th (or 257th) section is refused loudly;
  - a companion near the new maximum goes through every path (read, `PECP`, crash snapshot, editor);
  - a corrupt current save never evicts a good history copy;
  - the history-failure policy;
  - a non-ASCII profile path, including with `\\?\`;
  - a tail round trip 0c→0a→0c;
  - a profile unlock isn't rolled back by an old save;
  - C and Rust agree on every file.
- **Baseline:** CI compares failures with the base commit and fails only on new ones (audit ST-2).
  Save tests also run on Linux (audit ST-4).

---

## 8. Serialization

- **Container:** binary blocks, self-describing at the record level, with a text manifest.
- **HOST:** opaque, the host's native format.
- **Mod records:** binary, owned by each mod, read only through `PeReader`, encoded
  deterministically (fields in a fixed order, padding zeroed, no timestamps). An optional
  tagged-field encoder (`tag u16, size u32, bytes`) is offered for new mods.
- **No compression:** saves are kilobytes.
- **Full snapshots:** one save, one file, one replace.

### 8.1 What `docs/SAVE_FORMATS.md` fixes before Stage 0a

The C runtime and the Rust save editor must agree byte for byte. The spec fixes:

**Bytes**
- Little-endian everywhere; no padding; no alignment between blocks.
- Two checksums, named: containers use CRC-32/ISO-HDLC (polynomial `0xEDB88320` reflected, init
  `0xFFFFFFFF`, final xor `0xFFFFFFFF`); PE's card uses its own CRC-16 (polynomial `0x1021`, init
  `0xFFFF`, result inverted, stored at `0x100 + 0x12E4 + 0x8A8`).
- Coverage: the header CRC over the header with its CRC field zeroed; each block CRC over that
  block's bytes; each record CRC over its payload. No whole-file CRC: the block table covers the file.
- Block table: fixed writer order (MANIFEST, HOST, RECORDS, THUMB); duplicate kinds refused; unknown
  kinds kept and written back; offsets ascending, no overlap, inside the file size.
- The raised `PEEX` 1 limits and what older readers do with them; the exact layout of
  `pe_host/content2`. `PEEX` 2 and extlink v2 stay drafts (deferred, 3.7).
- The original game's limits for the PS1 export (5.9): item id ranges per list, counts, bag size,
  rounds per pool, stat and level ranges, each with its decomp source. Needed by Stage P only.

**Manifest grammar**
- UTF-8, no byte-order mark. Writers use LF only; readers refuse CR (the block CRC makes hand edits
  invalid anyway; `pe-save` repairs).
- A line is a key `[a-z0-9_]{1,32}`, exactly `" = "`, and a value up to LF. No trailing spaces.
  At most 512 bytes a line and 4,096 lines.
- Multi-token values (`mod`, `record`, `parent`) are separated by single spaces; tokens are printable
  ASCII without spaces; `-` means none. Version strings may not contain spaces.
- Free text (`room`, `scenario`) is UTF-8 with anything but LF and CR, never normalised.
- Writer order: header keys, `mod` lines in load order, `record` lines sorted by key bytes,
  `migrated` lines. Readers accept any order. Unknown keys are kept in order and written back.
- Numbers: `generation` and sizes decimal without leading zeros; CRCs 8 lowercase hex digits; `run`
  and `machine` 16 lowercase hex digits (64-bit random); `parent` = `<run>@<generation>`; `saved`
  RFC 3339 UTC with `Z`, display only.

**Shared meaning**
- Record kinds (`HOST_STATE`, `MOD_STATE`, `GAME_PROGRESS`), the state table (3.10) and what absence
  means.
- HOST is never edited by the Rust editor; `pe-save` reports it as "CRC OK, not validated". Native
  validation is C only.
- Policy caps are runtime settings, not format rules: the editor opens a 5 MB record.

**Test files**
- A generator and a `tests/save-formats/` set of known-good and known-bad files, each bad one
  labelled with its expected error. C and Rust both pass every one in CI. No real saves.

---

## 9. Security (saves are shared)

### 9.1 Threats

| Threat | Design |
|---|---|
| Codec or manifest parser overflow | Strict, bounded parsing; fuzzed in CI |
| A mod's decoder overflows on crafted bytes | `PeReader` only; fuzz target per record |
| PE's loader trusts crafted card fields | `ReHost.validate` before restore |
| Path traversal | No path is built from file contents; folders come from the game registry |
| Forged CRC | CRCs catch bit rot, not attackers; security is bounded parsing |
| Huge sizes | Sizes must match the file; policy cap per record |
| Thumbnail decoder | Optional block, decoded only for display, never needed to load |

### 9.2 Pointers in the HOST blob

PE's card block holds raw PSX addresses (Aya's two record links, checked by
`pe_checkpoint_native_valid`). Stage 2 lists every pointer-like field the loader reads and checks
each is validated or only used inside the emulated PSX RAM.

### 9.3 Saves from outside

A save copied in goes through the dry-run check (5.3 step 5) and is shown to the player before
anything is restored.

---

## 10. Decisions, questions, targets

### 10.1 Decisions

| Question | Decision |
|---|---|
| File model | One self-contained file per save; no sidecars; plain files only |
| Container | One codec for companions, `.pesave` and crash snapshots; text manifest inside |
| Identity | By manifest (slot, run, generation), never by file name |
| Backups | The engine's `CardHistory` before every replace, with companions; nothing else |
| Publish | `MoveFileEx` with retries; POSIX rename + folder fsync; no `ReplaceFileW` |
| Locks | A named mutex per profile; no lock files |
| Index | None on disk; manifests read and cached in memory |
| Consistency | Every `MOD_STATE` everywhere; `GAME_PROGRESS` only in its game's saves |
| Record states | `live`, `defaulted`, `carried`, `detached`, `removed`; absence only means "didn't exist" |
| Migration | In memory; container, host, game progress, mods by `depends_on`; one step at a time |
| Uninstalled mods | Owned content stripped after the player agrees; records detached |
| Limits | Lifted inside `PEEX` 1 (constants, not format); 1 MB per-record policy cap, raisable; `pe_host/content2` |
| Companion format | `PEEX` 1 kept; `PEEX` 2 and extlink v2 deferred until a companion needs a manifest |
| Quick saves | `PECP` 1, frozen; also the PE1 HOST payload |
| Scope | Per-save `RUN` state; `PROFILE` state is never rolled back by a load; new shared state is a separate design |
| First RE-Play game saves | Stage 3-min on the `re-play` line, `GAME_PROGRESS` and a card-slot reference only |
| Save I/O | On a worker; the game thread only snapshots and encodes |
| Trust | Bounded readers, strict parsers, fuzzing, host validation; mods are trusted code |
| Export for the original game | A separate copy: mods give back, unknown items stripped, limits checked, tail cleared; a save that could soft-lock is refused, never patched |

### 10.2 Former open questions, decided

| # | Question | Decision |
|---|---|---|
| 1 | `SDL_FlushIO` durability | Settled for the mods build: `pe_mod_save_publish` `_commit`s before the write-through rename (5.2). The no-mods build is upstream's. |
| 2 | Free field at a typewriter | Snapshot on the first free-field frame after the prompt closes, as PE's save screen does today; the typewriter waits. Stage 2 tests it. |
| 3 | Pointer-like fields in PE's card | `validate()` checks each against a whitelist of exact known values, as for the two record links; unknown refuses. Stage 2 makes the list. |
| 4 | Return to PE from a game save | To the PE room in the restored HOST (where Aya entered the game); the title only if the restore fails. |
| 5 | Mods writing native state directly | Stage 1's debug check lists them; until they use the APIs they declare `native_writer`, recorded in the manifest and named in the uninstall prompt. |
| 6 | Moving RE-Play progress | On load only, plus a badge in the slot list. No bulk move. |
| 7 | A missing dependency | The mod's `on_missing_dependency`; the player sees one combined prompt per load. |
| 8 | Sync clients and temp files | Assume temps are uploaded; only this machine's temps are offered (`machine`); others removed after a day. |

### 10.3 Targets (measured in Stage 3)

| Measure | Target |
|---|---|
| Slot list, 200 saves in a folder, first open | < 1 s |
| Same, cached | < 50 ms |
| Save, typical (< 64 KB) | < 1 frame of I/O |
| Load to playable | native card load + 100 ms |
| Save buffers for 200 mods | < 16 MB |

---

## 11. What was cut, and why

| Cut | Replaced by | Why |
|---|---|---|
| `index` file | manifests read and cached in memory | goes stale under sync and copying |
| `.lock` files | named mutex | stale locks sync between machines |
| `slot-NN.png` beside saves | optional THUMB block | orphaned and conflicted under sync |
| `.prev` files | newest history copy | `CardHistory` already keeps copies |
| `upgrade-backup/` with manifest and retention | history | same |
| `ReplaceFileW` | `MoveFileEx` with retries | partial-failure codes leave the save under a temp name |
| Four scopes and profile files | per-save only | not needed yet; a separate design when wanted |
| `active_in_family` | game ids | no second family yet |
| Sentinels in tail records | CI list of tail ids | ~20 known names |
| `PECR` as its own format | `.pesave` crash snapshots | a crash snapshot is a save |
| `PECP` header + META block | `.pesave` header + text manifest | diagnosable without tools |

---

## 12. Findings and risks

| # | Finding / risk | Severity | Handled in | Stage |
|---|---|---|---|---|
| F1 | Restoring HOST but keeping other saves' mod state | Fatal | 2 (5), 3.4 | 1 |
| F2 | No save after a crash during rotation | Fatal | 5.2 (history, then one replace), 5.3 | 0a, 3 |
| F3 | Tail ids without names | Fatal | 3.5 (CI id list), v2 stores keys | 1 |
| F4 | Uninstalled mods' native state | Fatal | 3.8 | 1 |
| F5 | Silent loss on mod rollback | Fatal | 3.10, 5.6 | 1 |
| F6 | Old RE-Play marker overwritten; forks | Fatal | 7.4 | 3 |
| F7 | Disc mismatch only warned | Fatal | 4.1, 4.3 | 3 |
| F8 | One mod exhausts memory | Fatal | 3.6 | 0a |
| B1 | Crash snapshot copies everything each room | High | 3.6 | 1 |
| B2 | Index rebuild cost | — | cut (11); manifests at the front | 3 |
| B3 | Thumbnails | — | THUMB block (11) | 3 |
| B4 | Many `check()`s per load | Medium | 5.8 (steps only on version change), F1 panel | 1 |
| B5 | Backups never pruned | — | history with `CARD_HISTORY_KEEP` (11) | 0a |
| B6 | Extlink pushes out minimap records | High | Stage 0b order | 0b |
| B7 | Formats flip per save | Medium | 0a reads, 0b writes | 0 |
| G1-G2 | Card write durability; POSIX folder fsync | Medium | 1.4, 5.2, Stage 0a | 0a |
| G3 | Concurrency | High | 5.1 (named mutex) | 0a |
| G4 | Removed games | Medium | 5.5 | 3 |
| G5 | Two mods writing one native value | Medium | 3.8 (host APIs) | 1 |
| G6 | Wildcards | — | cut (11) | — |
| G7 | Paths from file contents | High | 9.1 | 3 |
| G8 | Opaque mod layouts | Low | 8 (optional tagged encoder), `pe-save inspect` | 0a |
| G9 | Clock ordering | Low | generation | 3 |
| G10 | Many-file upgrade dying halfway | — | upgrades are per file, on write (7.3) | — |
| S1 | Mod decoders on untrusted bytes | High | 3.5, 9.1 | 0a, 1 |
| S2 | PE's loader on crafted fields | High | 4.1, 9.2 | 2 |
| H1 | One game's progress in other saves | Fatal | 3.4 (kinds) | 1 |
| H2 | No inactive mechanism at runtime | High | 3.4 | 1 |
| H3 | Ledger reverts | High | 3.8 | 1 |
| H4 | History without companions | High | 5.2, Stage 0a | 0a |
| H5-H6 | Card write already atomic; card store ignored | — | 1.4, 5.1 | — |
| H7-H11 | Quick save, checkpoints, first save, PE save screen, crash recovery in games | High | 5.7 | 3 |
| H12 | Host disc region | High | 4.1 | 2 |
| H13-H15 | Renames, references between mods, orphans | Medium | 3.9 | 1 |
| H16 | Two parsers | Medium | Stage 0a spec and test files | 0a |
| H17-H18 | Release lines; dependencies | Low | 6 | — |
| P1 | `ReplaceFileW` partial failures | High | 5.2 | 0a |
| P2 | Sidecars and index break under sync and copying | High | 2 (1, 2), 5.1, 11 | 3 |
| P3 | Conflicted copies under sync-client names | High | 2 (4), 5.4 | 3 |
| P4 | Temp files uploaded mid-write | Medium | 5.3 fallback, 5.4 | 3 |
| P5 | Antivirus/indexer sharing violations fail saves | High | 5.2 retries | 0a |
| P6 | Native pair split by sync | High | 5.4 | 3 |
| P7 | Saves record no mod list or order | High | 3.7.1, 5.3 diff report | 0b |
| P8 | Pruned vs missing; zombie state on reinstall | High | 3.10, 3.8 detach, `reconcile()` | 1 |
| P9 | Forks and overwriting another run's slot | Medium | 3.7.1 (`run`, `parent`), 5.7 | 3 |
| P10 | Migration composition and failure | High | 5.8 | 1 |
| P11 | Not diagnosable without a hex editor | Medium | text manifest, `pe-save inspect/diff/check`, dry-run | 0a |
| P12 | Non-deterministic bytes | Low | 2 (13), 8 | 1 |
| P13 | `pe_host/content` 12 types / 32 instances for all item mods | High | 3.8 (`pe_host/content2`) | 1 |
| P14 | Long paths in redirected folders | Low | 5.1 | 3 |
| R1 | Stack arrays overflow | High | 3.6 | 0a |
| R2 | Older builds can't read new formats | Medium | 0a read-ahead in both release lines | 0 |
| R3 | Silent registration refusals | High | 3.5 | 0a |
| R4 | `re_play_checkpoint.bin` breaks on a crash | Medium | Stage 0a | 0a |
| R5 | Another imported game overwrites progress | High | Stage 0a warning, 3.2 | 0a, 3 |
| R7 | Public API changes | High | versioned structs beside the old | 0a |
| R8 | Wrappers change native bytes | High | byte-for-byte tests | 1 |
| R9-R10 | Free field; same-room reload | Medium | Stage 2 | 2 |
| R11 | PE progress only inside a game save | Medium | 5.7 | 3 |
| R13-R14 | Conflicts with other sessions; upstream acceptance | Medium | own branches; small PRs | 0, 1, 4 |
| I1 | Companion store keeps the previous card's carry-forward buffer and path after a game-save load | Fatal | principle 15, 5.3 step 8 | 1 |
| I2 | Crash snapshots from before a load survive it | High | 5.3 step 8 | 2 |
| I3 | `pe_host/*` records defaulted while HOST loads | Fatal | 3.4 (`HOST_STATE`) | 1 |
| I4 | Card-only history restore leaves unknown item ids | High | 3.8 | 0a |
| I5 | Mods run before missing owners' content is stripped | High | 5.8 | 1 |
| I6 | Removing an orphan leaves its content ownerless | Medium | 3.8 | 1 |
| I7 | `reconcile()` inputs undefined (raw or upgraded; touched values) | Medium | 3.5, 3.8 | 1 |
| I8 | Leaving a game loses progress since the last room change | Medium | 3.4 | 3 |
| I9 | A complete save lost to power loss before publish | Low | 5.3 (unfinished saves) | 3 |
| W1-W3 | ANSI file APIs, `\\?\` with A functions, our own handles blocking replaces | High | 5.1 (file calls) | 0a |
| W4 | Retrying errors that never clear; read-only targets | Medium | 5.2 (retries) | 0a |
| W5 | Files On-Demand downloads every save to list slots | Medium | 5.1 | 3 |
| W6 | `SDL_FlushIO` durability | — | settled (5.2) | — |
| W7 | POSIX `link()` on FAT/exFAT; folder fsync | Medium | 5.2 | 0a |
| W8 | Save published when the history copy failed | High | 5.2 step 4 | 0a |
| W9 | History in synced folders | Medium | 5.1 (local history root) | 0a |
| W10 | Temp files uploaded by sync clients | Low | 5.3, 5.4 (`machine`) | 3 |
| RA | 0b both frees the tail and dual-writes the catalog | High | Stages 0b and 0c | 0b, 0c |
| RB | Stage 3 wrongly waited for 0b | Low | 6 (dependencies) | — |
| RC | `re-play` writing new card formats before upstream reads them | High | 6 (release lines) | 0b |
| X1 | Exact export of a modded save run by the original game (PS1 or emulator) | High | 5.9 | P |
| X2 | Pocketed keys missing from the bag: story soft-lock | Fatal | 5.9 step 2 (refuse when they don't fit) | P |
| X3 | A mod with `release()` but no `give_back` | High | 5.9 step 2 (refuse, name the mod) | P |
| X4 | A record whose owner isn't installed | Medium | 5.9 step 2 | P |
| X5 | Equipped item stripped | High | 5.9 step 3 (refuse) | P |
| X6 | Values outside the original's ranges | High | 5.9 step 4, 8.1 | P |
| X7 | Mod data carried out in the tail | Low | 5.9 step 5 | P |
| X8 | Companion-only progress not exported | Low | 5.9 (report says so) | P |

### 12.1 Partner audit (2026-12-08), checked against the code

Verdicts:
- **Holds:** confirmed in the code or the docs.
- **Partly:** the point stands with a correction.
- **Doesn't hold:** the code already does it.

| Audit ID | Verdict | Handled in |
|---|---|---|
| RE2-1 flags truncated | **Partly.** 10-35 cut at 128 bits loses nothing a script reads; 36-39 are Dual Shock Extreme Battle data. Low on the original discs, medium on Dual Shock. | 1.3, 7.4, Stage 3-min, 7.5 |
| RE2-2 limits are constants | **Holds.** Older builds refuse a larger companion (the audit missed this), so read first, then write. | 1.2, 3.7, Stages 0a, 0b |
| RE2-3 one imported game a save | Holds | Stage 0a (warning), Stage 3-min |
| RE2-4 checkpoint written in place | Holds. The file is `re_play_checkpoint.bin` and is a tester convenience. | Stage 0a, 7.2 |
| RE2-5 older quick saves without mod data | Holds | 7.2 |
| RE2-6 ribbon transaction | **Doesn't hold.** The ribbon is returned unless a card save publishes. | 1.3 |
| RE2-7 shared card slots unlabeled | Holds | 1.3, Stage 3-min |
| RE2-8 RE part list completeness | Holds; a property test. | 7.5 |
| RE2-9 scenario as free text | Holds | Stage 3-min |
| SV-1 ignored registration results | **Holds**: 8 calls. | 1.2, Stage 0a |
| SV-2 stack arrays | Holds | Stage 0a |
| SV-3 crash snapshot truncation | **Partly.** It refuses, not truncates, but would fall back to an older room once limits rise. | Stage 0a |
| SV-4 publish without history | Holds | 5.2 step 4 |
| SV-5 corrupt save rotates history | **Holds.** `KeepFile` checks size only. | 1.4, 5.2 step 4 |
| SV-6 ANSI file APIs | Holds | 5.1, Stage 0a |
| SV-7 retries on the game thread | Holds | 5.2 |
| SV-8 write-through wording | Holds | 5.2 (W6) |
| SV-9 id collisions | **Doesn't hold.** `pe_save_register` refuses a clashing id and logs both names. The dotted-to-slash name mapping still needs a test vector. | 3.5 |
| SV-10 conditional tail records | Partly. Live records come first, carried ones are dropped when there's no room (`PeSavePlan.dropped`). `pe_stacks.counts` has since moved to the companion. The drop must be loud. | Stage 0a |
| SV-11 raw struct example | Holds | `MOD_API.md` (outside this doc) |
| DS-1 profile state | **Holds.** `pe_profile_transactions.c` exists. | 3.3 |
| DS-2 no minimal slice | Holds | Stage 3-min |
| DS-3 PECP and PEHYB001 | Partly. PR #62 merged 2026-11-08 and is in the base. `PEHYB001` is in the PS5 build only. `PECP` frozen as quick save and HOST payload. | 3.7, 7.2, 10.1 |
| DS-4 strict history refusal | Holds | Principle 9, 5.2 |
| DS-5, SV-7 save feedback | Holds | 5.2 |
| DS-6 game-switch transaction | Holds | Stage 3-min |
| DS-7 checkpoint upgraded silently | Holds | 7.2, 7.3 |
| DS-8 card "untouched" vs re-keyed | Holds | 7.2, 7.4 |
| DS-9 format gaps | Holds | 3.7, `SAVE_FORMATS.md` B1-B2 |
| DS-10 0c→0a→0c round trip | Holds | 7.5 |
| DS-11 rollback surprise | Holds | 3.3 |
| DS-12 unbounded encode | Holds | 3.5 |
| DS-13 Stage P scope | Holds; already parked in `SAVE_ROLLOUT_PLAN.md` Tier 4. | Stage P |
| DS-14 upstream dependency | Holds | Stage 3-min; `SAVE_ROLLOUT_PLAN.md` |
| HA-1 to HA-4 | Hold | Stage 3-min, 7.5 |
| ST-1 to ST-5 | Hold. The leftover `.mcd` from ST-5 stays unused, as today; removal waits for a cleanup decision. | 7.5 |
| XD-1 to XD-10 | Resolved by the rows above. XD-10: both releases are supported, each with its own slots. | 7.1 rule 6 |
