# RE-Play Interaction Menus & Inventory Integration

**Status:** Revised design proposal; implementation not authorized by this document  
**Review baseline:** `feat/re2-sce-decomp`, commit `e1206bd90` (2026-12-20)  
**Scope:** Interaction UI, inventory ownership, item box, recovery, map/files, host contracts, persistence, and regression coverage  
**Initial deployment:** Existing RE-Play integration on the PE1 host; additional providers and hosts are compatibility goals, not completed features.

## 1. Objective and design decisions

Replace the current dialogue-carousel inventory experience with an original, readable, controller-friendly interface, without destabilizing room scripts, encounters, native equipment, or saved progression. The shared runtime must remain host-free; the presentation and native inventory adapters must be independently replaceable.

**Recommended direction:** one inventory *view*, not a second physical inventory. Keep authoritative ownership where it already resides, expose it through a portable facade, and commit mutations exactly once. Preserve current gameplay capacity and pickup routing by default until a deliberate balance decision says otherwise.

The design deliberately separates:

- **Guest pocket:** constrained carried items used by guest progression and puzzles.
- **Guest item box:** persisted, shared storage.
- **Guest weapons:** owned equipment, with native host records as a runtime projection.
- **Host supplies:** native equipment, recovery items, ammo reserves, and attributes that the guest does not own.
- **Presentation:** a combined view of these sources; a row is not an additional copy of an item.

Do not replace the native combat item and equipment menus wholesale. Extend them through a supported host interface, and make the field overlay a convenient entry point. Use an original interface and generic placeholders where authorized catalog assets are not available. Do not make visual fidelity to another game's menus a requirement.

### 1.1 Review findings that must be resolved first

Status checked against the code and tests on 2026-12-22 (Claude, re-play channel thread): every P0 below is resolved or held by a test.

| Priority | Finding | Required correction |
| --- | --- | --- |
| P0 | Storing a mounted weapon as `{item, loaded}` loses the selected ammo type. | Resolve a durable representation and round-trip migration **before** enabling two-way weapon storage. **Resolved** (Phase D, save v6): a stored weapon keeps its rounds, ammo type and endless state, and a v5 card upgrades; `mod-re-inv` `test_weapon_storage_phase_d`, `mod-re-save`. |
| P0 | Unmounting first and inserting into the box later can delete the weapon if the destination fails. | Preflight every participant; commit atomically or restore all affected state. **Resolved**: a failed store or withdraw, a full box and a refusing weapon router leave every field and the revision as they were; `test_weapon_storage_phase_d`, `test_stale_handles_and_box_transactions`. |
| P0 | Battle recovery mirroring can duplicate an item or consume it twice. | Expose non-owning entries referencing the original item; resolve and consume once at the effect-commit boundary. **Resolved** (Phase E): the battle list is non-owning; an item is used up only when its effect lands, never on no effect or a failure, and a second use of the same row is refused; `test_battle_recovery_phase_e`. |
| P0 | Menu selection uses mutable array positions; a stale row can target another item after compaction, sorting, script changes, or a native menu round-trip. | Use validated handles and an inventory/session revision; reject stale commands. **Resolved**: rows carry revision-checked handles (`PeReInvRef`), and an old row or a row from the wrong list is refused with nothing changed; `test_stale_handles_and_box_transactions`. |
| P0 | Save v5 occupies 2,046 bytes of a 2,048-byte section. | No assumption that additional records fit. Treat durable schema changes as their own gated design task. **Held**: v6 added only a spare bit (still 2,046 bytes); `mod-re-save` fails the build if the section passes 2,048 bytes or the version moves without a new frozen image (T0-9). |
| P1 | A simple nearest-zone prompt can disagree with the action resolver, and modal pauses can interfere with script-owned stops. | Reuse existing interaction arbitration; use explicit modal input/time ownership, not script-flag rewrites. |
| P1 | The original provider contract relies on a game-wide capacity and a boolean combine recipe. | Resolve capacity by play context; model ingredient quantities, outputs, effects, and destination requirements. |
| P1 | The current architecture promises rich map/files UI without verifying catalog availability, map geometry, acquisition state or storage. | Gate features by data coverage and provenance; provide an honest text fallback. |

## 2. Current-state audit

This audit is based on the local checkout named above, not on a fresh integration branch or a runtime playtest. The shared handoff identifies RE2 as the shipped rules provider; tests covering scenario routes are not evidence that every encounter, UI interaction, and native-save path has been manually completed.

| Area | Existing implementation | Implication |
| --- | --- | --- |
| Menus | `pe_re_play.c`: `s_pick`, `open_pocket`, `open_status`, `open_item_box`, choice-result dispatch; `hosts/pe1/pe_re_box.*` supplies dialogue choices. | Separate list presentation from state transition and execution. |
| Inventory | `pe_re_rules.h`: `PeReHeld {item,count}`, pocket backing capacity 64, default logical capacity 8, box capacity 64, weapon ownership table 24. | Physical backing length is not logical slot usage. Existing mounted weapons are separate from pocket capacity. |
| Box | `pe_re_box_put`, `pe_re_box_take`, `pe_re_box_take_routed`. The box list uses positional indices and routes some withdrawals to host weapons. | Preserve existing routes initially; add reverse transfer only after lossless storage is designed. |
| Weapon bridge | `hosts/pe1/pe_re_weapons.c`: `mount`, `remove_mounted`, `sync`, `restore`, `pe_re_weapon_pickup`, `pe_re_weapon_loadout`, `pe_re_weapon_unload`. | Reuse adapter primitives. Current pickup grants may credit surplus ammo and reject duplicate owned weapon IDs; do not use pickup as a generic restore operation. |
| Weapon state | `PeReOwnedWeapon` stores item, loaded amount and ammo item; `equipped_weapon` is an item ID, not a native slot. Mounted records contain changing combat ammo. | Synchronize runtime state at every relevant boundary. Native slot IDs must not be serialized. |
| Reserve ammo | `hosts/pe1/pe_re_ammo.c` routes ammo via the optional typed-ammo service, with a native fallback path. | Display the actual mode. Never independently count the same pooled reserve under several labels. |
| Pickup/interaction | `pe_re_session_step`, `pe_re_zone_check`, `take_pickup`, fallback door/pickup/message checks. | Prompts and confirm-on-pickup must follow the very same action decision. |
| Script interactions | `pe_re_session_use`, script inventory get/lost/check/equip operations and zone handoff. | Menu facade alone does not cover all mutation paths. Audit the script and progression transitions as well. |
| Map | Existing session helpers query visited rooms, stage room lists, current room and exits. | Implement structured map information first; spatial overlays require verified coordinates and mapping. |
| Persistence | `pe_re_save.h`, `pe_re_save.c`, companion extension store and checkpoint code. | Explicit serialized layout and older version upgrades; changes to C structs alone are insufficient. |
| Portability | `re_host.h`, `RE_HOST_HAS`, `mod-re-portability`, `mod-re-portability-guard`, `test-host-free-link` (CTest: `mod-host-free-link`), session and host stub tests. | Extend the existing boundary, not a parallel host singleton or new dependency on PE1 globals. |

Retain script-facing behavior, including scripted inventory capacity failures, item acquisition and use, save token semantics, special modal choices, and the distinction between room-entry checkpoints and ordinary saves. The current selection modes include save, computer, and special encounter choices; do not accidentally remove these when replacing general inventory navigation.

Claims about exact weapon coverage, recovery effects, and asset availability should be maintained in capability/coverage tests or generated catalog reports, not as permanent hardcoded status claims in this document.

## 3. Target UX

### 3.1 Field status overlay

Use a compact four-tab interface with clear labels and one consistent back action.

| Tab | Contents |
| --- | --- |
| Inventory | Guest pocket, usable slot count, selected item description and available actions; separate carried gear and reserve strip; concise host vitals and a link to native gear/abilities where supported. |
| Map | Current area, room, visited and available exit information; optionally a verified map image and room highlight. |
| Files | Acquired documents only, with readable paging and an empty state. If collection tracking is not implemented, hide/disable the tab rather than presenting the entire catalog as acquired. |
| System | Resume, relevant settings/status, checkpoint or title actions, bug report and recovery actions where supported. Confirm destructive or run-ending choices. |

The first actionable item is focused on opening; return from a sub-menu to the same item if it still exists. Distinguish full/empty, selected/equipped, disabled/unsupported, and unlimited ammo states through text or symbols, not color alone. Use actual configured input glyphs and readable text at 320×240 and larger surfaces.

**Capacity decision (recommended compatibility mode):** retain the existing logical pocket cap and separate host-mounted gear/reserves. Do not display a combined “8 slots used” total that includes equipment outside that pocket. If a stricter combined capacity mode is desired later, make it an opt-in policy, define the treatment of mounted gear/ammo and validate progression and older saves. Do not silently tighten storage on existing runs.

### 3.2 Item box

Left: carried guest pocket and eligible guest equipment, with separate pocket capacity and host gear indicators. Right: stored entries, with counts, categories and selection feedback. Native equipment and mixed native reserves are read-only or excluded unless a later, explicitly supported policy makes them storable.

- Select, transfer whole stack by default, and optionally offer quantity selection when split transfers are supported. Never present partial transfers as whole-stack success.
- Disabled reasons include full box, insufficient pocket width, no host equipment slot, incompatible/unsupported weapon, and non-storable story item.
- Sort/filter the **view**; do not reorder serialized data merely to change the UI. Preserve focus after transfer, and show empty/full states.
- Equipped weapons require a valid replacement or a safe, supported unequipped state. Confirm only when the action has a meaningful gameplay consequence.
- Defer the weapon-to-box action until its persistence, compatibility and atomicity gates pass. Keep ordinary transfers functional throughout migration.

### 3.3 Recovery, ammunition, gear

The field and battle item lists should communicate the same ownership. Show pocket recovery items in the supported battle item list as references, not native owning copies. A successful effect consumes one original item exactly once.

Show a separate ammo strip, with real loaded rounds and reserve amounts; only show independent ammo categories when the host confirms independent pools. In pooled mode label the single pool accordingly. Round changes, reloads, and upgrades must be ordinary validated inventory commands, not direct renderer calls.

A weapon upgrade should preserve supported state and modifiers, apply only when destination capacity and host support are established, and explicitly handle overflow rounds. Do not infer unsupported weapons or upgrades from names or item IDs. Missing host support must leave the item intact under existing guest rules.

### 3.4 Context interactions

An optional, unobtrusive prompt should identify the actionable target (pick up, examine, open, save, use item). It must disappear during cutscenes, modal input, transitions and battles where field interaction is unavailable. Do not reveal unknown puzzle solutions or unrevealed destinations.

The contextual item picker may prioritize relevant categories, but it must not hide legitimate script inputs or disclose the answer to a puzzle by default. Use a generic selection action and retain all legally usable candidates. Confirm-on-pickup is a preference, not a new pickup implementation: cancel must leave the item, model, pickup flags and script state unchanged.

## 4. Architecture and ownership

```mermaid
flowchart TD
    Runtime[Session and lifecycle] --> Menu[Portable menu controller]
    Runtime --> Inv[Portable inventory command facade]
    Menu --> Inv
    Inv --> Rules[Provider rules and catalog descriptors]
    Menu --> Rules
    Inv --> Contract[Host capability and transaction interface]
    Runtime --> Contract
    Contract --> Adapter[Native inventory adapter]
    Menu --> Frame[Read-only UI snapshot]
    Frame --> Renderer[Host renderer or text adapter]
    Adapter --> Native[Native runtime state]
```

The shared runtime may depend on portable contracts, provider rules, and catalog APIs. PE1 native globals and renderer primitives belong only in the PE1 adapter. The portable facade does **not** import a concrete adapter. Input and mutation flow back through controller commands, not the rendered frame.

| State | Source of truth | Synchronization/persistence |
| --- | --- | --- |
| Pocket, ordinary box items, progression flags | Guest progress | Existing explicit byte serializer. |
| Owned guest weapons | Guest ownership record; live host equipment is a projection while mounted | Synchronize loaded ammo/equipped state before serializing, stowing, unmounting, changing session, or evaluating a command. |
| Native gear/vitals | Host runtime | Query only, mutate through adapter. Never persist a second copy in guest progress. |
| Ammo reserve | Actual active ammo service or native pooled counter | Verify native save/checkpoint behavior, mode switches, restart and run isolation. Do not scale already credited ammo again when transferring. |
| Selection, filters, menu stack and prompts | Session-local controller state | Rebuild on load, exit, or room/session invalidation. Do not serialize transient pointers. |
| Collected files and map acquisition | Validated guest progression records/flags, or a future versioned durable store | Define and prove coverage before enabling the feature; no fabricated discovery state. |

### 4.1 Game provider

Introduce a neutral provider interface incrementally (follow naming conventions already in the checkout). Do not duplicate item tables that are already available in the catalog. Migrate item-category, stack policy, slot width, save-token and effect rules only where the portable controller needs them; broad script translation is not part of the menu refactor.

Provider queries take the active game, variant/character and mode where applicable. Rules must define:

- Item descriptor: stable source ID, category, display name, optional description/authorized asset reference, stack/quantity policy, slot width, allowed locations, permitted actions.
- Pocket and box logical capacity; scripted placement and consumption semantics; whether a unique item can be carried/stored or duplicated.
- Combinations: ingredient roles and quantities; resulting item(s), recovery/ammo effect or a weapon transition; valid contexts; destination and capacity constraints; whether ordering matters.
- Recovery: effect type, bounded amount, applicable status conditions, field/battle eligibility and failure semantics.
- Ammo: eligible weapon/ammo compatibility, unlimited representation and source-unit conversion policy.
- Context: save token and exemptions, interaction descriptors, optional map/file acquisition and metadata queries.

Do not claim a new provider needs zero shared-code changes. The gate is that a second, synthetic provider can run the same facade/controller tests with different capacities, item IDs and rules without hardcoded branches in shared menu code. Real additional providers are separate implementation work.

### 4.2 Inventory facade and command contract

Use a single command execution path (proposed files `pe_re_inv.{h,c}`). Existing script/session APIs can remain wrappers while mutation sites are migrated. At minimum, cover grants, script get/lost, equipment routing, pickup, box put/take, consume/use, combine, equip, ammo loading/round changes, battle recovery, lifecycle restore and host inventory callbacks.

Indicative shape, not an approved ABI:

```c
typedef enum {
    PE_RE_INV_POCKET, PE_RE_INV_BOX, PE_RE_INV_GUEST_WEAPON,
    PE_RE_INV_HOST_GEAR, PE_RE_INV_HOST_RECOVERY, PE_RE_INV_RESERVE
} PeReInvSource;

typedef struct {
    uint32_t session_generation;
    uint32_t revision;
    PeReInvSource source;
    uint32_t entry_key;       /* opaque within the current revision */
} PeReInvRef;

typedef enum {
    PE_RE_INV_OK, PE_RE_INV_STALE, PE_RE_INV_UNAVAILABLE,
    PE_RE_INV_FULL, PE_RE_INV_INCOMPATIBLE, PE_RE_INV_NO_EFFECT,
    PE_RE_INV_FAILED
} PeReInvResult;
```

A view row contains its reference, source item ID if applicable, quantity, explicit unlimited flag, slot width, category, display metadata, action availability and disabled reasons. A weapon also exposes loaded amount, ammo identity and equipped state. Use unsigned bounded quantities consistent with each underlying service, not a single narrow field for all reserve types.

Queries are read-only to the caller and return a bounded snapshot with total count or a paging mechanism. Commands identify a ref, requested action, optional partner/destination/amount, and current interaction context. Return a structured result and optional localized player message. Do not use displayed text, native transient indices, or array offsets presented to the player as durable identity.

**Transaction sequence**

1. Validate session generation, revision, context, item identity, eligibility and quantities. Query/synchronize live authoritative values.
2. Calculate a complete transfer/effect plan without side effects. Preflight destination capacity, required host capability, equipment fallback, duplicate restrictions, reserve bounds and persisted representation.
3. Acquire the required host reservation or snapshot/undo journal. The adapter must guarantee commit or complete rollback for all native records, equipment selection, derived stats and changed ammo pools. If it cannot, disable that command.
4. Commit source and destination as one operation at the correct gameplay boundary. On failure preserve original ownership, quantities, selected weapon, flags, and visuals. No pickup flag or success feedback until commit succeeds.
5. Increment revision, refresh the snapshot, publish a single success notification, and log diagnostic reason codes on failure without leaking unrelated data.

Avoid reentrant mutations from rendering or callback notifications. If host callbacks can fail after a partially applied change, add failure injection tests and compensating rollback before release. A transaction is not achieved simply by naming the functions transactional.

### 4.3 Weapon storage and durable format (mandatory gate)

Current ordinary box records have just two 16-bit fields. The existing weapon records include an extra ammo-type field but describe **carried** weapons. Keeping a stored gun in that table without changing consumers risks treating it as carried, granting script possession, or remounting it on load.

Evaluate two designs before coding:

| Option | Benefits | Risks |
| --- | --- | --- |
| Versioned storage retaining explicit location and ammo identity | Clear semantics, robust for additional weapon state | Requires an approved extension-store layout/version and capacity strategy. |
| Compatibility encoding in existing fields/records | May retain v5 size | Must prove no collisions, unambiguous old-save decoding, bounded values, and correct handling by all readers. Avoid undocumented sentinel or bit-packing tricks. |

**Recommendation:** prefer the explicit location-aware representation if extension-store budget and migration allow it. Do not ship an incomplete or lossy v5 weapon-storage implementation. Until then preserve existing carried-weapon and ordinary-box behavior.

For each store/withdraw operation, retain exact loaded amount, selected ammo type, unlimited semantics and any supported upgrade identity. Define whether host-specific tuning is supported or locked; no silent stat changes, lost attachments or duplicated native equipment. Distinguish fresh pickup from restoration (the existing pickup path may credit surplus). Re-equip a known valid native fallback or refuse transfer if the host cannot safely do so. Verify uniqueness across pocket/box/owned records and ensure stored gear cannot satisfy carried-item script checks.

### 4.4 Menu controller and presentation

Introduce `pe_re_menu.{h,c}` as a controller owned by the active runtime session. Use a bounded modal stack with explicit enter/exit/reset semantics, saving a focus reference and navigation state per screen. Start with status, item actions, combine selection and box; migrate quick-use, structured map and system actions; preserve native save and special script/dialogue choices until individually adapted.

Use a read-only frame (proposed `PeReUiFrame`) containing:

- Frame/session revision, screen and modal state, focused handle, visible panes, total/paged counts.
- Pocket and gear occupancy/limits, vitals and capability flags.
- Semantic actions and availability, labels/descriptions, control hints and a result/notification.
- Map/file payload only when supported; bounded text, explicit pagination and asset identifier.
- No mutable state pointers and no native render structures.

Avoid fixed combined-array assumptions such as 32 carried rows: gear, pocket and reserves have independent bounds. The item box and fallback list must support maximum capacity without unreachable entries. Use explicit action identifiers and a frame lifetime contract for strings; avoid borrowing labels from temporary buffers beyond their lifetime.

Host integration should render a snapshot and deliver normalized input events. Map actual configured keyboard/controller controls to semantic commands. Use edge-triggered confirm/cancel, repeat only for navigation, and block held-button bleed on enter/exit/native return. A text fallback may adapt semantic actions into existing `choose`/`dialogue_choice` calls, with bounded pagination. It must not run as a competing state machine or advance game logic twice. Headless tests can drive the same controller directly without a renderer.

### 4.5 Host interface

Extend `ReHost` append-only, check both a non-null host and `RE_HOST_HAS` before calling optional tail fields. Do not reorder existing members or assume all hosts share the new size. Publish a capability group only when the full operation can succeed (e.g. inventory read does not imply transactional store support).

| Proposed capability | Contract |
| --- | --- |
| Inventory/weapon/round snapshot | Stable view of native gear, live loaded rounds, actual reserve mode, eligible actions; no mutation from drawing. |
| Transactional guest gear removal/restore/upgrade | Preflight, commit/abort and result, using the existing weapon bridge internally; include fallback equip and derived-stat/list refresh. |
| Constrained recovery | Validate host effect, commit once with the original guest reference; field/battle context and no-effect policy declared. |
| Host vitals and native menu handoff | Optional fields and supported destinations; explicit open, accepted, closed or aborted lifecycle. |
| UI frame renderer | No ownership of input progression or inventory mutations; cache resources according to host texture lifetime. |
| Field prompt renderer | Optional visual presentation of a read-only, resolved actionable target. |
| Modal capture/release | Host acknowledges input/time ownership; repeated calls and forced cleanup are safe. |

Use existing host services where possible. These are responsibilities, not a requirement to add one callback per row. Agree on signatures, error conventions, lifetime, registrations, and compatibility tests before implementing. Avoid creating a second global host registry.

### 4.6 Interaction and input arbitration

Extract a side-effect-free action-target query from the existing `pe_re_session_step` selection path, preserving ordered zone checks, facing, floor, script enablement, and existing permissive fallback behavior. A target identifies the session/room generation and zone or pickup identity. Re-resolve on confirm; if stale, dismiss rather than granting an item or executing a different target. Walking into automatic zones remains under the session's existing per-frame logic.

Define one input owner per frame: room transition/cutscene or other mandatory host lifecycle, native battle/menu, script dialogue, portable modal, and free field, according to current runtime precedence. Audit the actual order before replacing it. Normal status cannot open while an incompatible owner is active; a script-requested picker must return the result to its originating context.

A field modal suppresses field movement, encounters and progression that must not advance while the player is making a menu decision. Do not overwrite imported script stop flags to simulate pause. Preserve scripted wait semantics and script-owned choices; distinguish user pause from a script that requires ticks or dialogue completion. Battle recovery complies with the native battle command lifecycle, not a field freeze.

Capture release/reset paths: cancel, final selection, room change, native menu handoff, checkpoint restore, game over, app/game exit, session unload, renderer failure and unexpected capability loss. Clear stale choice results and sample held controls on return. Test repeated open/close and pause during blocked states.

## 5. Persistence and compatibility

Current facts in `pe_re_save.h`: v5 is 2,046 bytes; v4 is 1,958 bytes; v3 is 1,954 bytes; v2 is 1,808 bytes; v1 is 1,040 bytes. The companion store documents a 2 KiB per-section limit and an aggregate mod budget. Only two bytes remain in the current section. The serializer is an explicit little-endian layout, not a struct dump.

- Phase A refactors must preserve v1–v5 compatibility and byte-level v5 layout. Add golden fixtures and checkpoint-size rejection tests. Persist no cursor/filter/UI selection.
- Any added weapon metadata, acquired-file flags, alternate capacity policy or new durable collection must prove it fits an existing documented representation or request a new schema. Audit extension-store capacity, section registration, companion-store lifecycle and native save behavior before deciding. Additional sections also consume aggregate budget.
- A new format needs explicit version, minimum reader, sizes, upgrade path, defensive decode constraints and defined downgrade behavior. Never reinterpret old saves silently or overwrite a save unreadable by an older build without a documented compatibility policy.
- Ordinary save, room-entry checkpoint and session resume have different progression semantics. Preserve pre-script entry snapshots, sync the correct native state, and check that inventory, equipment and reserve state restore consistently with those snapshots. Do not assume host-native persistence automatically makes guest checkpoints consistent.
- A save is not committed while an inventory command is half applied. On failure, leave the last valid save intact. Preserve save-token consumption rules and the distinction between opening, canceling and committing a native save.

## 6. Implementation roadmap

Build in small commits. Each phase must leave the previous UI usable through existing dialogue adapters or a documented fallback. Do not mark work complete for code compilation alone.

| Phase | Deliverable | Exit gate |
| --- | --- | --- |
| 0 — Baseline & contracts | Confirm current integration tip, list mutation sites, capability/asset coverage, existing tests, persistence budget and capacity policy. Add a baseline test matrix and claim task in AI handoff. | Existing route/session/host tests recorded; no unexplained regressions; owner approves persistence and capacity decision where necessary. |
| A — Portable inventory foundation | Provider descriptors, read-only inventory facade, validated commands for existing pocket/box transfers, script/pickup wrappers, revisions and structured errors. Keep current visuals and old save layouts. | Ordinary transfers, full/invalid/stale commands and save cancel/commit behavior pass; no mutation on failure; host-free tests pass. |
| B — Controller and text fallback | Semantic controller, modal stack, normalized input, status/item actions and box adapted to existing text interface. | Every maximum-length list entry reachable; cancel and focus restore; no input leak or field/script regression; old special choices intact. |
| C — Presentation and interaction | Original rich status and two-pane box UI, description/toast, structured map, prompt query and contextual picker. Optional pickup confirmation after stale-target tests. | 320×240 and widescreen captures checked; controller and keyboard equivalence; prompt/action agreement, no accidental pickup, safe fallback. |
| D — Transactional equipment | Approved durable format, exact weapon store/withdraw, supported upgrades, ammo integration. | Round-trip identical ammo identity and amount, equipped fallback, failure injection, save/load/checkpoint tests; unsupported operations disabled. |
| E — Battle recovery/native handoff | Non-owning recovery actions in host battle menu; validated consumption/effect; entry/return from native gear/abilities UI. | Cancel/defeat/failed/no-effect cases do not duplicate or consume incorrectly; native equipment/host save state intact. |
| F — Optional content/UI polish | Verified file acquisition and spatial map metadata, accessible paging, additional provider capabilities, user-tested navigation. | Correct availability/discovery, verified data mapping, bounded resource use; second-provider fixture and manual device playtest completed. |

D/E can advance independently after A if their contracts and boundaries are stable. The first playable UI milestone is A–C, not full content/weapon parity. Prefer one vertical slice that covers view → selection → command → failure/success → save before expanding. Do not bundle unrelated combat balance or importer changes.

## 7. Verification and acceptance matrix

Use the repository's documented verification commands in `RE_PLAY_AI_HANDOFF.md`, validate current executable/test names in `mods/CMakeLists.txt`, and record actual commands/results in the handoff. Reuse `tests/pe_mod_re_session_test.c`, `tests/pe_re_host_stub_test.c`, `tests/pe_re_headless_host.c` and route fixtures. Add focused inventory/menu unit tests instead of growing one oversized end-to-end test.

| Category | Required cases |
| --- | --- |
| Inventory invariants | Stacks, width and logical capacity; exact-fit and full box/pocket; empty/all filtered; duplicate/unique gear; unlimited and maximum quantities; unsupported host; no partial changes after failure. |
| Transactions | Failure at every host boundary; stale selection after compaction or native menu return; pickup canceled/failed/committed; weapon swap and overflow; same command retried cannot duplicate a grant. |
| Save/checkpoint | v1–v5 decode/upgrade/round-trip; invalid byte sizes/counts; old-save fixtures; failed native save, ordinary save/load, room-entry restore and session switch; new schema if approved. |
| Rules and scripts | Script grants/loss/check/equip, capacity checks, story items, save tokens, special choices, puzzle use and flags. Existing route and scenario coverage remains green. |
| Menu transitions | Every screen, back/cancel stack, empty/full lists, last row, filtered selection, focus after transfer, modal reset on lifecycle transitions, no duplicate choice execution. |
| Interaction | Overlapping zones, different floors, facing, disabled/consumed pickups, scripted changes, transitions, held confirm on opening and closing, automatic zones. |
| Native integration | Mounted/native equipment separation, typed and pooled reserves, room entry/exit, native menu return, combat action commitment, defeat and teardown. |
| Renderer | Test missing icon/map/file and unsupported capability; longest strings; counts and unlimited indicators; selection visibility; clipping; cache release and repeated open/close. |
| Portability | `mod-re-portability`, `mod-re-portability-guard`, `mod-host-free-link`, host stub with truncated optional callback tail, synthetic second provider. |
| Regression | Current targeted RE-related CTests; existing route/save/battle smoke; full mod sweep before integration; disc-backed and real host playtests as available. |

Navigation usability goals: opening the status/box requires no extra confirmation; tab/pane navigation is predictable; a normal transfer is one confirm after focus; a combine previews possible actions and does not consume until commit. Do not claim every screen is reachable within three presses regardless of list position.

Run acceptance with the current supported scenarios and a fixture covering meaningful mixed inventory. Capture visual evidence and explicitly distinguish automated route success from visual/feel approval. Measure cache/memory changes under repeated opens, scene transitions and fight loading; use the existing texture API and allocation scopes only after checking their lifetime and budgets. No unsupported assumptions about VRAM allocation or a particular asset format.

## 8. Scope exclusions and decisions awaiting approval

- No changes to combat balance, source-game imports, scene scripting rules or native host save format merely to ship a menu improvement.
- No claim that all catalog items, maps, files, upgrades or alternate hosts are implemented.
- No copying of proprietary menu layouts or bundling unauthorized assets; use authorized content already available through the catalog or placeholders.
- Do not change the default slot economy, item-box capacity, ammo economy, or progression semantics without explicit approval and a migration/route assessment.
- Defer durable acquisition markers, weapon-location format, and any unsupported native gear storage until schema/capability decisions are recorded.

Open decisions for the project owner:
1. Confirm compatibility-mode capacity (recommended) vs. a later opt-in combined carried-capacity policy.
2. Approve a durable schema strategy after Phase 0 budget and backward-compatibility findings.
3. Define handling of native tuning on projected guest gear: preserve an explicitly modeled subset or prevent unsupported operations.
4. Decide the optional pickup-confirm preference and map/file scope after the first UI slice is tested.

## 9. Contributor handoff

Before modifying runtime code, consult and update `docs/RE_PLAY_AI_HANDOFF.md` with the current worktree, branch, task claim, overlapping files and verification baseline. Start with Phase 0/A; coordinate any change to the weapon, save, session, or native menu code with the active contributors. Do not reset, clean, switch or overwrite another contributor's worktree. At the end of each slice, record behavior changes, migration implications, tests actually run, visual checks still outstanding and the next independent task.

This revision is a design/code audit only. No runtime changes, new save format, feature implementation or test pass is claimed. Compare against the integration branch again before implementation.
