# Save Formats

Status: Part A describes what the code does today, read from `feat/re-play` at `3fce46be7`. Part B
is proposed for [MULTI_GAME_SAVES.md](MULTI_GAME_SAVES.md) and is not built.

This file is the reference the C runtime and the Rust save editor must both follow, byte for byte.
When the code and this file disagree, one of them is a bug. Fix whichever is wrong, and change both
in the same pull request.

---

## 0. Conventions

- **Byte order:** little-endian everywhere, PS1 card directory frames included. Nothing is padded
  or aligned unless a table says so.
- **Offsets** are in hex from the start of the structure named in the heading.
- **"Zero"** means the writer writes zero and the reader refuses anything else, unless the row says
  "not checked".
- **Strings** are NUL-terminated inside a fixed field. The bytes after the NUL are written as zero.

### 0.1 Checksums and hashes

| Name | Used by | Definition |
|---|---|---|
| **CRC-32** | `PEMC`, `PEEX`, `PECP`, extlink, recovery snapshot, Part B | CRC-32/ISO-HDLC: polynomial `0xEDB88320` reflected, init `0xFFFFFFFF`, final xor `0xFFFFFFFF`. Check value for `"123456789"`: `0xCBF43926`. |
| **Card CRC-16** | PE's native card block | Polynomial `0x1021`, not reflected, init `0xFFFF`, result inverted (CRC-16/GENIBUS). Check value `0xD64E`. Computed over all 8,192 bytes with bytes `0x1C8C..0x1C8F` read as zero. |
| **FNV-1a 32** | `PEMC` record ids, `PEC1` stamps | Offset basis `0x811C9DC5`, prime `0x01000193`, over the name's bytes without the NUL. |
| **Legacy block sum** | old fixed tail blocks (`PKEY`, `SORT`) | `h = (h << 5) + h + byte` (32-bit, wrapping), from a per-block seed. |

When a structure holds its own CRC, that CRC is computed with its own field set to zero. Rows say
when this differs.

---

# Part A: Today's formats

## A1. Where each file lives

`<pref>` is `SDL_GetPrefPath` (on Windows, `%APPDATA%\Parasite Eve\`). `<cards>` is the card
store's root under it.

| File | Path | Format |
|---|---|---|
| Card save | `<cards>/bu00/<card name>` (card 1), `<cards>/bu10/<card name>` (card 2) | PE card block (A2), exactly 8,192 bytes |
| Companion | `<card dir>/.pe-ext/<card name>.<generation>.pex` | `PEEX` 1 (A5) |
| Slot history | `<cards>/history/slots/<bu00\|bu10>-<letter>/<YYYYMMDD-HHMMSS>-<NN>-<card name>` | A copy of the card block (A10) |
| Quick save | `<pref>/quicksave_<n>.pec`, `<pref>/quicksave_jp_<n>.pec` | `PECP` 1 (A6) |
| Old quick save | `<pref>/quicksave_<n>.mcd`, `<pref>/quicksave_jp_<n>.mcd` | One 8,192-byte card block (A6) |
| RE-Play room checkpoint | `<import store>/../re_play_checkpoint.bin` | Raw `PeReSaved` bytes (A8) |
| Import inbox | `<cards>/import/` | Any card format (A11) |

**Card names** are 20 ASCII characters:
- Characters 0–11 give the release: `BASLUS-00662` (USA) or `BISLPS-01230` (Japan).
- Characters 12–17 are the game's own.
- Character 18 is the style: `0` for a normal save, `1` for clear data.
- Character 19 is the slot letter, `A` to `O`.

The quick-save checkpoint binds to `BASLUS-00662PEQUICKS` (USA) or `BISLPS-01230PEQUICKS` (Japan);
see A6.

## A2. PE card block (8,192 bytes)

| Offset | Size | Field |
|---|---|---|
| `0x0000` | `0x100` | PS1 save header: `"SC"` at 0, icon flags, block count, the 64-byte Shift-JIS title at `0x04`, icon palette and frames |
| `0x0100` | `0x1B8C` | The game's saved state (`SaveRuntimeState` and what follows it; `PE_RECOVERY_NATIVE_SIZE`) |
| `0x1C64` | 4 | Record link 1: zero or exactly `0x800B0CB0` |
| `0x1C68` | 4 | Record link 2: zero or exactly `0x8009D1B0` |
| `0x1C8C` | 4 | Card CRC-16 in the low 16 bits; the upper 16 bits are zero |
| `0x1C90` | `0x370` | **Tail** (880 bytes): not read by the original game's logic, but covered by the CRC. Holds `PEMC` (A3). |

The two record links lie inside the saved state, at `0x100 + 0x12E4 + 0x818 + 0x68`.

**A block is valid** (`pe_checkpoint_native_valid`) when the CRC matches, both links are zero or
their exact value, and `Inv_ValidateSavedInventory` accepts the inventory.

**The card loader** (`Save_LoadCardFileIntoRuntime`) runs the same CRC and inventory checks. With
mods, `pe_mod_load_admit` then admits the tail and companion.

## A3. Tail container `PEMC` 1

The tail is 880 bytes. Bytes `0x200..0x287` of the tail (136 bytes) are the **window**: the old
`PKEY` and `SORT` blocks, still written there for builds without the mod host. The container's bytes
run around the window: tail `0x000..0x1FF`, then tail `0x288..0x36F`. The container is therefore at
most 744 bytes (`PE_SAVE_ROOM`). Offsets below are within the container.

**Header (20 bytes)**

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `"PEMC"` |
| 4 | 1 | Format: 1 |
| 5 | 1 | Flags: 0 |
| 6 | 2 | Total bytes, header included (20..744) |
| 8 | 4 | CRC-32 of the container's `total` bytes |
| 12 | 4 | CRC-32 of the window's 136 bytes, as written with this container |
| 16 | 2 | Writer: mod API version (`PE_MOD_API_VERSION`, 1) |
| 18 | 2 | Writer: save writer revision (`PE_SAVE_WRITER`, 1) |

**Records**, from offset 20, back to back:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Id: FNV-1a 32 of the record's name (for example `"pe_qol.keys"`) |
| 4 | 2 | Layout version |
| 6 | 2 | Size of the bytes |
| 8 | 4 | CRC-32 over this record's bytes 0..7, then its data |
| 12 | size | Data |

**Writer rules**
- Records are sorted by id, and each id appears once.
- Container bytes after `total` are zero.
- The whole tail outside the container and window is zero.
- With no records to write, the loaded tail is written back byte for byte, window included.

**Reader rules**
- **Format:** format > 1, or format 1 with flags ≠ 0, is **newer**. The tail is kept and written
  back unchanged, and mods start from defaults.
- **Damaged header:** a wrong format, or a `total` outside 20..744, is a **damaged header**.
- **Container CRC fails:** each record whose own CRC matches is kept. Records that fail are lost,
  and so is the rest of the container if a size runs past `total`.
- **CRC matches but records don't parse:** the container is damaged.
- **More than 64 records** (`PE_SAVE_MAX_ENTRIES`): the rest are lost.
- **Window changed:** when the window's CRC no longer matches offset 12, another build saved here
  since. The window's old blocks (A3.1) override records with the same name, as version 0.
- **No `"PEMC"`:** the old fixed blocks (A3.1) are read wherever their magic is found.

**Ids, not names.** A reader can't recover a name from its id, and names must never change. At most
32 records are registered (`PE_SAVE_MAX_RECORDS`).

### A3.1 Old fixed blocks (read as version 0 records)

Offsets are in the tail, not the container.

| Name | Tail offset | Size | Magic |
|---|---|---|---|
| `pe_economy.loot` | `0x000` | `0x020` | `PELT` |
| `pe_economy.catalog` | `0x040` | `0x148` | `PECT` |
| `pe_economy.shop` | `0x1C0` | `0x014` | `PESH` |
| `pe_qol.keys` | `0x200` | `0x054` | `PKEY` (window) |
| `pe_qol.sort` | `0x260` | `0x028` | `SORT` (window) |

The window blocks `PKEY` and `SORT` use this 16-byte header (`pe_inventory_save`):

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic |
| 4 | 4 | 1 |
| 8 | 4 | Data size |
| 12 | 4 | Legacy block sum of the data, seeded with a per-block value (`PKEY`: `0x6B657973`) |
| 16 | size | Data (`PKEY`: `u16 count, u16 pad, u16 ids[32]`, 68 bytes) |

The whole block, header included, is passed to the owner's `upgrade()` as version 0.

## A4. `pe_host.extlink` 1 (a `PEMC` record, 20 bytes)

This record links a card block to its companion generation.

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | 1 |
| 1 | 1 | 1 |
| 2 | 2 | Zero |
| 4 | 4 | Companion generation (≠ 0) |
| 8 | 4 | Companion file size (96..8,192) |
| 12 | 4 | CRC-32 of the whole companion file as stored (its own CRC field included) |
| 16 | 1 | Section count; must equal the companion's |
| 17 | 3 | Zero |

The record's layout version is 1. No record means the save has no companion.

## A5. Companion `PEEX` 1

At most 8,192 bytes (`PE_EXT_FILE_LIMIT`) and 16 sections (`PE_EXT_SECTION_LIMIT`). A section is
at most 2,048 bytes; this is enforced when the section is registered, not in the format.

**Header (96 bytes)**

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `"PEEX"` |
| 4 | 2 | Version: 1 |
| 6 | 2 | Header size: 96 |
| 8 | 4 | Generation |
| 12 | 4 | File size |
| 16 | 2 | Section count (0..16) |
| 18 | 2 | Zero |
| 20 | 64 | Card name, NUL-terminated (1–63 of `A-Z a-z 0-9 -`); must match the file name |
| 84 | 4 | Previous generation (0 for none) |
| 88 | 4 | CRC-32 of the whole file |
| 92 | 4 | Reserved, written zero, not checked |

**Directory**, at 96, with 64 bytes per section:

| Offset | Size | Field |
|---|---|---|
| 0 | 48 | Key, NUL-terminated: 1–47 of `a-z 0-9 _ - / .` |
| 48 | 2 | Version (≥ 1) |
| 50 | 2 | Minimum reader version (≥ 1) |
| 52 | 4 | Offset of the data |
| 56 | 4 | Size (≥ 1) |
| 60 | 4 | CRC-32 of the data |

**Rules**
- Keys are strictly ascending by byte comparison.
- The first section starts right after the directory, each next section right after the one before
  it, and the file ends exactly at the last section.
- A reader that knows version `v` of a section loads it only when `min_reader ≤ v`. Otherwise it
  keeps the bytes and writes them back unchanged.
- **Generations:**
  - A save writes generation `previous + 1`, skipping any number whose file already exists (an
    orphan from an interrupted save). It never overwrites a generation.
  - The card's extlink names the generation that belongs to it.
  - The file is written to `<file>.tmp.<pid>` and then published as a new name.
- A crash snapshot's companion uses generation 1 and the name `pe-crash` (A9).

## A6. Quick save `PECP` 1

The quick save is self-contained: header, card block, then companion.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `"PECP"` |
| 4 | 4 | Version: 1 |
| 8 | 4 | Native size: 8,192 |
| 12 | 4 | Companion size `n` (0..8,192) |
| 16 | 4 | Identity `0x50455531` (written by both releases) |
| 20 | 4 | CRC-32 of the whole file |
| 24 | 8 | Zero |
| 32 | 8,192 | The card block (A2) |
| 8,224 | n | The companion (`PEEX` 1), or nothing when `n` = 0 |

**Rules**
- The file size is exactly `32 + 8,192 + n`.
- `n` ≠ 0 exactly when the block holds an extlink. The extlink's size and CRC must match the
  embedded companion.
- The companion is checked against the binding name (A1), so neither release loads the other's
  quick saves. Their file names are kept apart too.
- The file is written to `<path>.tmp.<pid>`, then replaced.
- **Old `.mcd` quick saves:** one 8,192-byte card block with no companion. They load after the
  native checks and admission. Saving to the slot writes `.pec`, and the `.mcd` is left unused.

## A7. `pe_host/content` `PEC1` (a companion section, 2,048 bytes)

This is the ledger of items and attachments that mods added. A section that is all zero means
empty.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `"PEC1"` |
| 4 | 4 | Next instance id |
| 8 | 4 | Stamp: FNV-1a over the 128 native equipment records' icon ids and fingerprints |
| 12 | 1 | Dictionary count (0..12) |
| 13 | 1 | Instance count (0..32) |
| 14 | 1 | Attachment count (0..16) |
| 15 | 1 | Zero |
| 16 | 12 × 52 | Dictionary |
| 640 | 32 × 16 | Instances |
| 1,152 | 16 × 32 | Attachments |
| 1,664 | 384 | Zero |

**Dictionary entry (52 bytes)**

| Offset | Size | Field |
|---|---|---|
| 0 | 48 | Content key, NUL-terminated, not empty |
| 48 | 2 | Revision |
| 50 | 1 | Kind: 1 for an item type, 2 for an attachment |
| 51 | 1 | Zero |

**Instance (16 bytes)**

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Id: ≠ 0, below the next instance id, unique |
| 4 | 1 | Dictionary index (kind 1) |
| 5 | 1 | Native equipment record (0..127), unique |
| 6 | 1 | State: 1 active, 2 unavailable, 3 uncertain, 4 orphaned |
| 7 | 1 | Bit 0: usable without its content provider |
| 8 | 4 | Fingerprint of the native record (FNV-1a over 8 of its bytes) |
| 12 | 4 | Zero |

**Attachment (32 bytes)**

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Instance id; that instance must exist |
| 4 | 1 | Dictionary index (kind 2) |
| 5 | 1 | Slot (0..9); unique per instance |
| 6 | 1 | Native effect byte: `group << 5 \| effect` |
| 7 | 1 | Removable (0 or 1) |
| 8 | 24 | Zero |

Ids are dictionary keys, not registration order. The section is version 1, minimum reader 1, and
the data must be exactly 2,048 bytes.

## A8. RE-Play progress `PeReSaved`

The progress is stored as the companion section `pe_re_play/progress`, version 3. Older layouts
are prefixes of the newer ones, and `pe_re_save_upgrade` fills the added fields with zero.

| Offset | Size | Field | Since |
|---|---|---|---|
| 0 | 1 | Game: 0 none, 1 RE1, 2 RE2, 3 RE3 | v1 |
| 1 | 1 | Playing (was in the game when saved) | v1 |
| 2 | 1 | Player | v1 |
| 3 | 1 | Stage | v1 |
| 4 | 1 | Room | v1 |
| 5 | 1 | Camera | v1 |
| 6 | 2 | Facing (bits 0–11) and floor (bits 12–15) | v1 |
| 8 | 4 + 4 | x and z (s32, room units) | v1 |
| 16 | 32 | Lock flags opened | v1 |
| 48 | 64 × 4 | Pocket: `u16 item, u16 count` (item 0 means empty) | v1 |
| 304 | 10 × 32 | Flag groups 0–9, 256 bits each | v1 |
| 624 | 26 × 16 | Flag groups 10–35, the first 128 bits each | v1 |
| 1,040 | 64 × 4 | Item box: `u16 item, u16 count` | v2 |
| 1,296 | 256 × 2 | Script work variables (s16) | v2 |
| 1,808 | 2 + 24 × 6 | Equipped source item; 24 × `u16 item, u16 loaded, u16 ammo item` | v3 |

The sizes are 1,040 bytes in v1, 1,808 in v2 and 1,954 in v3. Flag groups 36–39 (RE2's ExData)
aren't kept, because a section can hold at most 2 KB.

**`re_play_checkpoint.bin`** holds the same bytes with no header. It is overwritten in place on each
room change. A reader accepts only a complete known size.

## A9. Crash recovery snapshot (inside the crash report)

This snapshot isn't a file. The engine keeps `PeModRecoverySnapshot { version, companion_size,
checksum, card[8192], companion[8192] }` per room. The crash report prints the tail and the companion
as hex under `== Mod recovery snapshot v1 ==`, with the checksum.

The checksum is CRC-32 over the following, in order:
1. A 20-byte header that is not itself stored: `"PECR"`, `u32 1`, `u32 0x1B8C` (native size),
   `u32 0x370` (tail size) and `u32 companion size`.
2. The native state (`0x1B8C` bytes).
3. The tail.
4. The companion.

The companion inside is a `PEEX` 1 file named `pe-crash`, generation 1. Its `pe_host/content`
section is the ledger captured at that moment.

## A10. Slot history

`CardHistory_KeepFile` keeps a copy of the **card block only** before each card save:
- **Path:** `history/slots/<bu00|bu10>-<letter>/<YYYYMMDD-HHMMSS>-<NN>-<card name>`, in local
  time. `NN` counts from 00 within one second.
- **Duplicates:** a copy identical to the newest one isn't made.
- **Pruning:** only the newest 10 are kept (`CARD_HISTORY_KEEP`).
- **Restore:** the replaced file is moved to `history/<operation id>/was-<label>-<name>`.

## A11. Card image formats (import and export)

`card_codec.c` recognises a file by its size and contents, never by its extension.

| Format | Size | Card or save starts at | Recognised by |
|---|---|---|---|
| RAW (`.mcd .mcr .srm .mc .ps .bin`) | 131,072 | 0 | `"MC"` at the start |
| GME (DexDrive) | `0xF40` + 131,072 | `0xF40` | `"MC"` at `0xF40` |
| MCS (`.mcs .psx`) | 128 + 8,192 | 128 | Frame state `0x51` and `"SC"` at 128 |
| Single save | 8,192 | 0 | `"SC"` |

**PS1 card:**
- The card is 16 blocks of 8 KB. Block 0 is the directory: frame 0 holds `"MC"`, and frames 1–15
  describe blocks 1–15.
- A frame is 128 bytes:

  | Offset | Size | Field |
  |---|---|---|
  | 0 | 4 | State: `0x51` first block, `0x52` middle, `0x53` last, `0xA0` free |
  | 4 | 4 | File size (on the first block only) |
  | 8 | 2 | Next block's slot (`0xFFFF` ends the chain) |
  | `0x0A` | 20 | Name |
  | `0x7F` | 1 | XOR of bytes `0x00..0x7E` |

**Export:** `CardCodec_WriteImage` writes **RAW only**, with each save in its own slot under its own
card name.

**Import:** a save is accepted (`CardProfile_Check`) when:
- its name matches this release;
- it is one block long;
- its name is valid (style digit and slot letter);
- it starts with `"SC"`;
- its card CRC is correct.

## A12. Not covered here

`PEHYB001`, the PS5 file checkpoint, belongs to the PS5 build and isn't in this tree. When it
arrives it is documented here, in the same tables.

---

# Part B: Proposed formats (draft, not built)

These implement [MULTI_GAME_SAVES.md](MULTI_GAME_SAVES.md) section 3.7. Field choices are a
proposal for review. Nothing here is written by any build yet.

**After the partner audit (2026-12-08):**
- The companion stays `PEEX` 1 with raised limits (B0).
- `PEEX` 2 (B1's second magic) and extlink v2 (B3) are deferred drafts.
- `.pesave` (B1, B2) is used for game saves.

## B0. Raised `PEEX` 1 limits (proposed)

The `PEEX` 1 layout (A5) doesn't change. Only the readers' and writers' constants do.

| Limit | Today | Proposed | Bound by the format |
|---|---|---|---|
| Companion file | 8,192 (`PE_EXT_FILE_LIMIT`) | 1 MB | 32-bit file size (A5 offset 12, A4 offset 8) |
| Sections | 16 (`PE_EXT_SECTION_LIMIT`) | 255 | 16-bit count in the file; 8-bit count in extlink 1 (A4 offset 16) |
| Bytes a section | 2,048 (registration, `s_candidates`) | 64 KB | 16-bit `PeExtensionSection.size` in the API; 32-bit in the file |
| `PECP` companion part | 8,192 | Same as the companion file | 32-bit (A6 offset 12) |
| Crash snapshot companion | 8,192 (`PE_RECOVERY_COMPANION_MAX`) | Same as the companion file | Public struct; refuses, never truncates |
| `pe_host/content` | Exactly 2,048 | **Unchanged** (format rule) | — |

**What a build with today's constants does with a raised-limit companion** (`pe_extension_store.c`):

| The companion has | Older build | Outcome |
|---|---|---|
| More than 8,192 bytes, or more than 16 sections | `read_companion` / `parse` fail | **The whole card load is refused**, loudly; nothing on disk changes |
| A known section that is larger, at a higher version | `validate_load`: size or version mismatch | That section is locked, its bytes kept and written back; the mod starts from defaults |
| An unknown section | Kept | Written back unchanged |

So builds read the raised limits one release before any build writes them (MULTI_GAME_SAVES
Stages 0a and 0b).

## B1. Container (`.pesave`; `PEEX` 2 deferred)

**Header**

| Offset | Size | Field |
|---|---|---|
| 0 | 8 | Magic: `"PESAVE\r\n"` for a `.pesave`; `"PEEX"`, `0x02 0x00`, `"\r\n"` for `PEEX` 2 |
| 8 | 4 | Container version: 2 |
| 12 | 4 | Header size: 32 + 24 × block count |
| 16 | 8 | File size |
| 24 | 4 | Block count (1..16) |
| 28 | 4 | CRC-32 of the header (`header size` bytes) |
| 32 | 24 × count | Block table |

`PEEX` 2's magic puts a 2 where a `PEEX` 1 reader looks for its version. Old readers therefore
refuse the file instead of misreading it, and a damaged line ending (`\r\n`) shows at once.

**Block table entry (24 bytes)**

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Kind: `"MNFT"`, `"HOST"`, `"RECS"` or `"THMB"` |
| 4 | 8 | Offset |
| 12 | 8 | Size |
| 20 | 4 | CRC-32 of the block's bytes |

**Rules**
- **Writer order:** MNFT, HOST, RECS, THMB.
- **Which blocks:** a `.pesave` has MNFT, HOST and RECS, with THMB optional. `PEEX` 2 has MNFT and
  RECS, and never HOST.
- **Placement:** blocks are contiguous. The first block starts at the header size, each next block
  starts exactly where the one before it ends, and the file ends exactly at the last block. Bytes
  between blocks or after the last one make the file invalid (audit DS-9).
- **Duplicates and unknowns:** a duplicate kind is refused. An unknown kind is kept and written back.
- **No whole-file CRC:** the header CRC and the block CRCs cover everything.
- **Reading:** a reader checks the magic, header CRC, file size and block table before allocating
  anything. It never allocates more than the policy cap (MULTI_GAME_SAVES 3.6).
- **RECS:** the payloads of every `record` line whose state isn't `removed`, in manifest order, back
  to back. Each payload's size and CRC-32 are on its `record` line, and the sizes must add up to the
  block's size.

## B2. Manifest (the MNFT block)

**Bytes**
- UTF-8, with no byte-order mark.
- Lines end with LF only, and a CR anywhere makes the block invalid.
- At most 512 bytes a line and 4,096 lines.

**Line:** `key = value`, where:
- `key` is `[a-z0-9_]{1,32}`;
- the separator is exactly one space, `=`, one space;
- `value` runs to the LF, with no trailing space.

| Key | Value | Count |
|---|---|---|
| `pesave` | `2` | Once, first |
| `host` | `<host id> <region> <disc id> <revision>` | `.pesave` only |
| `game` | `<game id> <region> <disc id> <pack>`, or `-` | `.pesave` only |
| `slot` | Decimal, or `quick-<n>`, `checkpoint`, `recovered` | Once |
| `run`, `machine` | 16 lowercase hex digits (64-bit random) | Once |
| `parent` | `<run>@<generation>`, or `-` | Once |
| `generation` | Decimal, no leading zeros | Once |
| `saved` | RFC 3339 UTC ending in `Z`, for display only | Once |
| `room`, `scenario`, `play_time` | Free text: any UTF-8 except CR and LF | Optional |
| `saves` | Decimal | Optional |
| `mod` | `<order> <key> <version> <active\|inactive>` | One per mod, in load order |
| `record` | `<key> <version> <size> <crc> <state>`; `- - -` for version, size and CRC when `removed` | One per record, sorted by key bytes |
| `migrated` | `<key> <from>><to>` | Any |

**Tokens:** multi-token values are separated by single spaces. A token is printable ASCII with no
spaces, and `-` means none. CRCs are 8 lowercase hex digits. Record keys follow the `PEEX` key
alphabet (A5), and states follow MULTI_GAME_SAVES 3.10.

**Order:** readers accept any order. Writers write the header keys first, then `mod`, `record` and
`migrated` lines. Unknown keys are kept in order and written back.

**More keys** (audit RE2-9 and the RE2-1 migration):

| Key | Value | Count |
|---|---|---|
| `character` | `<token>`, for example `leon` | Optional; game saves |
| `scenario_id` | `<token>`, for example `a` | Optional; game saves |
| `host_slot` | `<card name>@<companion generation>`: the PE card slot a Stage 3-min game save was made with, instead of a HOST block | `.pesave` without HOST |
| `note` | `<token>`, for example `flags-truncated` | Any |

**The manifest wins over the file system** (audit DS-9):
- **Folder vs `game`:** a `game` that differs from the folder the file is in is followed, and the
  slot list shows the file under its manifest's game, with "found in another game's folder".
- **File name vs `slot`:** a `slot` that differs from the number in the file name is followed. The
  file name is only a hint (MULTI_GAME_SAVES 5.4).
- **`machine`:** regenerated when the profile's path or volume serial changes, so a copied profile
  doesn't offer another machine's temp files.

## B3. `pe_host.extlink` 2 (deferred; a `PEMC` record, 20 bytes, layout version 2)

Not needed for B0: extlink 1's count byte already allows 255 sections. This draft is kept only for
the case where a companion one day needs more.

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | 2 |
| 1 | 1 | 1 |
| 2 | 2 | Zero |
| 4 | 4 | Companion generation |
| 8 | 4 | Companion file size |
| 12 | 4 | CRC-32 of the whole companion file |
| 16 | 2 | Section count (u16) |
| 18 | 2 | Zero |

A version 1 reader refuses layout version 2, as A4's checks already do. The companion it names is
`PEEX` 2.

## B4. `pe_host/content2` (a companion section)

`content2` has the same meaning as `PEC1`, without its count limits. It is upgraded from `PEC1`, and
`pe_host/content` is never changed in place.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `"PEC2"` |
| 4 | 4 | Next instance id |
| 8 | 4 | Stamp (as `PEC1`) |
| 12 | 4 | Dictionary count |
| 16 | 4 | Instance count |
| 20 | 4 | Attachment count |
| 24 | … | Dictionary entries (52 bytes, as `PEC1`), then instances (16 bytes), then attachments (32 bytes) |

The section size is exactly `24 + 52d + 16i + 32a`. The native record index stays 0..127, because
the game has 128 equipment records, and the PE1 adapter refuses an instance past that.

## B5. The original game's limits (for the PS1 export, Stage P)

These limits are read from the decomp port in this tree, which follows the retail code. "Block"
offsets are in the 8 KB card block (A2), and the saved state starts at block `0x100`. "Retail" means
the original game's own code. "Port check" means a check the port added
(`Inv_ValidateSavedInventory`), which the original doesn't make.

**Item values.** Every bag and storage slot holds a `s16` item value:

| Value | Meaning | Limit | Source |
|---|---|---|---|
| 0 | Empty | — | `inventory_slots.h`, `Inv_LookupItemRecord` |
| 1..255 | A base item: index `value - 1` into the base item table | `value - 1` must be below the table's length, which comes from the disc (`(statGrowth - itemBaseData) / 32` in the resident data pack) | `tables.c`, `Item_LookupBaseData` |
| `0x100..0x17F` | One of the 128 equipment records (weapons, armor, and items with stats) | The record must be in use (`iconId` ≠ 0), and each record is referenced at most once across all lists | `armor_capacity.c`, `Inv_ValidateSavedInventory` (port check) |
| `0x200..0x208` | A special record: `0x200..0x202` are the three ammo pools; `0x203..0x208` are unused by retail | For the export, only `0x200..0x202` | `inventory_slots.h`; `pe_ammo_types.c` ("3-8 spare") |
| Anything else | Invalid | Refused | `Inv_ValidateSavedInventory` (port check) |

Key items are base items `0x38..0x3E` and `0xC8..0xDC` (`pe_key_items.c`, `pe_is_key`).

**Lists, sizes and stats**

| Field | Block offset | Original limit | Source |
|---|---|---|---|
| Bag slots | `0x168`, 50 × `s16` | 50 slots; only the first *bag size* are used | `aya.h`, `AyaSaveState.inventory_items` |
| Bag size | `0x12C`, `u8` | 10 at a new game; at most 50 (`0x32`), clamped | `active_list.c`, `Inv_SetAyaSlotCount` |
| Bag bonus from armor | not saved | +1, +2 or +4 from the armor's mod codes 8–10; the total is still clamped to 50 | `commands.c` (armor mods), `Inv_GetAyaSlotLimit` |
| Storage | `0x11D8`, 100 × `s16` | 100 slots | `inventory_runtime_types.h`, `InventoryRuntime.storage` |
| Special storage | `0x12A0`, 82 × `s16` | 82 slots | `InventoryRuntime.specialStorage` |
| Equipment records | `0x1CC`, 128 × 32 bytes | `kind` < 24; `tailCount` and `tailCapacity` ≤ 10 (port check) | `Inv_ValidateSavedInventory` |
| Equipped weapon | `0x140`, `s8` | -1, or a bag slot 0..49 holding an item of kind 1..8 | `Inv_ValidateSavedInventory` (port check) |
| Equipped armor | `0x142`, `s8` | -1, or a bag slot 0..49 holding an item of kind 9 | `Inv_ValidateSavedInventory` (port check) |
| Ammo pool counts | `0x11CC`, 6 × `u16` (records `0x200..0x205`) | Each pool at most its capacity (`baseStats[2] + bonusStats[2]`), and never above 999. Retail uses pools 0–2 only, so counts 3–5 are 0 in a vanilla save. | `active_list.c`, `ClampAmmo`; `game_data.c`, `Save_BuildHeader` |
| Level | `0x12A`, `u8` | 0..98 (`0x62`; the screen shows level + 1) | `aya.h`; `main_menu.c`, `Menu_DrawExpReviewPanel` |
| Total EXP | `0x120`, `u32` | Not clamped on its own; the level is looked up from the level EXP table | `main_menu.c`, `Aya_StatBinarySearch` |
| Bonus points | `0x130`, `u32` | ≤ 99,999 (`0x1869F`) | `main_menu.c`, bonus point review |
| New Game count | `0x12B`, `u8` | ≤ 99 | `game_data.c`, `INV_CMD_START_NEW_GAME` |
| Stat allocations | `0x148`, 7 × `u16` | No clamp found. Each is looked up in a 128-entry growth table, so a value past the last threshold reads as the top level. | `game_data.c`, `Aya_StatQueryLevelAndSubLevel` |
| HP and the stat block | `0x126` (max HP), `0x128` (current HP) | Derived: recomputed from level, EXP and allocations on load, so edits don't stick | `aya.h`, architecture note |
| Record links | `0x1C64`, `0x1C68` | 0, or exactly `0x800B0CB0` / `0x8009D1B0` | A2 |

**The tail as the original game writes it: all zero.** Retail `bzero`s the whole 8 KB buffer, then
writes the header, the saved state, the script variables and battle records, and the CRC.
Nothing is written from `0x1C90` on (`save_flow.c`, the card build before `Save_SerializeTail`). The
port's `PE_HOOK_SAVE_WRITE` is the only thing that writes there. A save from the original game in
DuckStation should still be compared once, as a check of the decomp (MULTI_GAME_SAVES 5.9, tests).

**Not covered yet**

| Field | Why |
|---|---|
| Shop lists | Shops aren't in the card block; they are built from disc data each visit. A mod's shop entries need no export rule. |
| Script variables (`0x800` bytes at block `0x13E4`) and story flags | Retail has no range checks; mods that change them through host APIs are noted in the ledger (MULTI_GAME_SAVES 3.8), and their values are kept. |
| Which base items each list may hold | Retail doesn't check it on load; the export only refuses values the tables can't resolve. |
| Equipment `tailData` mod codes | The export strips codes the ledger marks as mod attachments (`PEC1` attachments, A7). Native codes are 5-bit values with no load check. |

---

# Part C: Every reader

- **Size before allocation:** a reader checks the size, then the magic, then the header CRC, before
  allocating or parsing anything else.
- **Never guess:** a field outside its range makes the whole structure invalid. Readers don't clamp
  or repair, except where a row above says to (for example, `PEMC` keeps records whose own CRC
  matches).
- **Keep what you can't read:** a newer version, an unknown section or an unknown block is kept
  byte for byte and written back.
- **Strings never become paths.** The only names used in paths are the card names from A1, checked
  against their alphabet.
- **Never truncate.** A buffer too small for what was read refuses it. Never a partial copy, as in
  the crash snapshot (A9).
- **Test vectors for ids** (audit SV-9): FNV-1a 32 hashes the dotted tail name exactly.

  | Name | Id |
  |---|---|
  | `pe_economy.catalog` | `0x6FCBFDE8` |
  | `pe_host.extlink` | `0xD0DAD490` |
  | `pe_qol.keys` | `0x4EAF78D1` |

  The slash keys used by companions and manifests (`pe_economy/catalog`) are different strings and
  are never hashed into tail ids.
- **Test files:** a generator writes known-good and known-bad files to `tests/save-formats/`. Each
  bad file is labelled with the error it must give. The C code and the Rust save editor both pass
  every file in CI. No real saves, no game data.

---

# Part D: Found while writing this

1. **The RE-Play checkpoint was named wrongly in the design.** MULTI_GAME_SAVES.md called it
   `re_play_last.bin`. The code writes `re_play_checkpoint.bin` beside the import store
   (`pe_re_play.c`, `checkpoint_path`). Corrected there.
2. **The PS1 export listed formats the exporter can't write.** MULTI_GAME_SAVES 5.9 offered RAW,
   GME, MCS and single-block export. `CardCodec_WriteImage` writes **RAW only**; the other three are
   import-only. Corrected there.
3. **`PECP` 1's identity field doesn't say which release wrote it.** It is `0x50455531` for both
   releases, so only the file name and the companion's binding name keep USA and JP apart.
4. **`PEEX` 1's reserved bytes aren't checked.** Bytes 92–95 are written zero but not checked, so a
   future use of them can't be detected by version 1 readers.
5. **Extlink byte 1's meaning is unknown.** It is always 1, and its meaning isn't documented in the
   code; A4 only fixes its value.
6. **`PECR` isn't a file.** It is a checksum over a header that is never stored. Section 7.1 of
   MULTI_GAME_SAVES, which says "read every old format forever: … `PECR` 1", means reading crash
   reports.
7. **The port's inventory check is stricter than retail's.** `Inv_ValidateSavedInventory` is a port
   addition, so some B5 limits marked "port check" are not limits the original enforces. The export
   keeps them anyway: a save the port refuses shouldn't be sent to the original game.
8. **Retail saves six ammo counts, not nine.** `Save_BuildHeader` stores records `0x200..0x205`.
   Records `0x206..0x208`, which `pe_ammo_types` uses as spares, are never saved by the native
   block, so their counts live only in the mod's own record.
9. **Slot history checks only the size.** `CardHistory_KeepFile` accepts any 8,192-byte file, so a
   corrupt current save is kept and pushes a good copy out (audit SV-5; MULTI_GAME_SAVES 5.2 step 4).
10. **A companion commit deletes the previous generation's file** (`remove(s_previous_file)`), while
    history keeps only the card (A10). Restoring an older history copy finds its companion gone.
11. **The companion limits are constants, not format** (audit RE2-2). See B0 for what older builds
    do with larger files.
