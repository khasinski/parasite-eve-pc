# Hidden Item Sparkles Design and Investigation

## Feature decision

Add **Hidden Item Sparkles** under **F1 ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ PE Enhancements ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ QoL**, off by default. In the original Parasite Eve field, a brief, repeating glint marks the point Aya can inspect to recover an available hidden item. The glint appears as Aya explores nearby, so the room still rewards investigation while players can find interactions obscured by fixed cameras or foreground scenery.

Start with verified concealed pickups in the Soho gun store and one independently verified scenery-hidden chest. Admission follows the hidden-item rules below. Use the Day 3 precinct key and Day 4 hospital fuses as visual controls. Issue #229 describes roughly five gun-store finds, plus possible switches, drawers, lockers and a movable zoo bed. The gun-store count and positions are still authoring tasks. [Issue #229 and its reference images](https://github.com/khasinski/parasite-eve-pc/issues/229)

## What the code establishes

| Finding | Implication |
| --- | --- |
| `Script_GiveItem` calls `Inv_AddItem` and returns the result to the room script through an output argument. Opcode 167 points to that handler. | The native script decides what happens after a grant attempt. The marker needs the condition that opens the interaction, including any branches for inventory failure, rather than the presence or execution of a grant opcode. See [item grant](../src/main/script/system_opcodes.c) and [opcode table](../src/main/script/flow_opcodes.c). |
| `FieldFx_DrawGlowSprite` projects a textured quad, reads field sprite-cell and CLUT settings, and links a packet into the depth ordering table. Several room effects use it. | The game has a suitable visual primitive. The observed key and fuse animations still need to be traced to their scene-specific effect IDs, texture cells and palettes. A depth-sorted glint can sit behind the same foreground that hides the pickup. See [field glow renderer](../src/main/fieldfx/sprite_render.c) and [room effects](../src/overlays/room_lib/drop_field.c). |
| The field background hook runs at defined background phases. The frame-drawn hook runs after native rendering. The existing image presenter composites above the entire frame and its transparent strips have per-upload cost. | Neither hook by itself guarantees a glint above scenery and below HUD and prompts. Check actual packet order in two cameras. Prefer a small batched primitive submission with a documented layer. See [background renderer](../src/main/render/mesh_list.c), [hook declarations](../include/pe_hooks.h) and [image presenter](../mods/host/pe_present.h). |
| The debug harness can load isolated save copies, navigate to story sections, report room state, and drive controller input. Chapter jumps can leave the native day counter out of sync. | Use real story saves or set and verify the relevant story state before comparing pickup visibility. Record room, scene, story state, position and facing for each capture. See [debug room harness](../harness/pedebug/debugroom.py) and [field diagnostics](../mods/host/debug/pe_debug_field.c). |

The PC pilot uses a procedural glint. Headless USA saves verified three Soho inspect points and the Day 1 sewer route. The native sparkle asset, remaining gun-store candidates and generic chest contents handling are follow-up work.

## Implemented pilot

| Area | Cue | Native evidence |
| --- | --- | --- |
| USA Day 3, Soho gun store M095 | Capacity chest beside the entrance | Approaching from the west and inspecting grants Bullet Capacity +1 in the test fixture. Script variable 85 gains bit 0x8000. This native bit controls availability. |
| USA Day 3, Soho gun store M095 | Tool beside the central display | Approaching from the aisle and inspecting grants the Tool. Script variable 85 gains bit 0x4000. The anchor sits above the inspect point to keep it in the playable camera's frame. |
| USA Day 3, Soho pharmacy M097 | PE Defense boost on the aisle shelf | Inspecting from the aisle grants PE Defense +1 in the test fixture. Script variable 25 gains bit 0x01000000. |
| USA Day 1, sewer M029 | Approach along the east walkway toward M030 | The point at native coordinates (1055, -148, 3100) is walkable and projects on-screen. Walking onward from the cue enters M030. The cue is absent in the destination. |

Both toggles start off. The pilot submits two small triangles per visible glint in the field ordering table. It reads the game's current room, day, position and pickup flags and requires no new save fields. The catalog is under QoL and the renderer has a fixed per-frame capacity. The USA layout is the first supported release. The PS5 compatibility export keeps its original presentation path and leaves this experimental menu section out.

## Player-facing rules

| Situation | Behavior |
| --- | --- |
| Aya approaches a hidden item | A small pale glint pulses at the inspectable spot. It appears within a tuned radius on the same playable floor and stays steady across small movements. |
| Foreground scenery covers a hidden chest | The glint appears over the scenery while Aya is in range. The projected anchor stays fixed to the accessible side of the chest across camera views. |
| Aya's bag is full or she cancels a pickup | The glint returns when free movement resumes and the native interaction still offers the item. |
| The item is taken | The glint disappears when the native interaction becomes unavailable. Revisits and save loads use that same state. |
| A chest contains more than one item or accepts deposits | The glint reflects whether the native chest still offers an item. Support deposited items where the pilot confirms the chest exposes reliable contents state. |
| The game already shows a native sparkle | The assist leaves the existing cue in charge at that spot. |
| Battle, dialogue, pause, cutscene, a room transition, or a point outside the camera | The assist is hidden. The player can turn it off immediately. |

Start by tuning the reveal distance to roughly two to three times the native inspection reach for a typical stationary pickup. Use a modest exit margin to prevent flicker at the threshold. Treat that distance as a playtest target because individual triggers and floor geometry may differ. No names or rarity cues are needed in the field.

## Implementation design

Use a room-indexed table and a read-only availability resolver. Both the art path and the eligibility checks share the same records. Add a new record after verifying its position and native interaction behavior in the corresponding story variants.

```c
typedef struct {
    unsigned id;
    unsigned room;
    unsigned variant;
    unsigned kind;
    int world_x, world_y, world_z;
    int floor;
    unsigned availability_rule;
} HiddenItemMarker;
```

A variant identifies a verified room layout and its story or release constraints. Availability rules initially cover a one-time pickup, a story-gated pickup and a container that offers items. Use a runtime actor anchor only where a verified actor owns the inspect point, and resolve that actor anew after room entry. Use fixed world anchors for stationary scenery hotspots. Suppress any record whose layout or state cannot be resolved.

Every field frame, check the option and whether Aya can explore. Select the room's records, evaluate native availability, reject other floors and out-of-range points, then project the remaining anchors using the current field camera. Clip to the rendered game viewport, including 4:3 rooms, widescreen and camera changes. Submit a small bounded number of glints after foreground scenery and before player-facing menus and text. Rebuild visible markers from current game state, with only transient animation and proximity state in the mod.

For art, trace the precinct key and one fuse from scene entry through sprite submission. If their animation cells and CLUT are reliably accessible in supported rooms, use the verified native frames through the marker layer. If those resources are room-local, use a compact procedural star made of a few PS1-style primitives and match the native cue's scale and cadence. Avoid copying scene state, owning scene texture slots or uploading a sprite per marker per frame.

Keep switches, the movable bed and puzzle actions out of the loot pilot. Hidden entrances have their own optional shine, described below. Drawers and lockers qualify when the exact fixture offers loot without a native pickup cue and passes the hidden-item admission checks. Puzzle actions remain outside both sparkle options.

## Investigation and acceptance

1. **Trace the native controls.** Capture the precinct key and a hospital fuse from valid story saves. Record effect dispatch, texture/CLUT ownership, frame cadence and when the native cue disappears. Revisit each after pickup.
2. **Build the gun-store inventory.** Start from a pre-pickup save. Walk each wall and fixture, recording the exact place and facing that opens each interaction. Inspect the script branch before and after granting the item. Repeat with a full bag and after a room revisit. Count only verified locations and check day, EX Mode or release differences where applicable.
3. **Identify one obscured chest.** Verify that the marker can be seen when scenery overlays the chest. Record empty, partially looted and replenished states if the chest actually supports them. Use a one-time chest if no reliable replenishment state is available for the pilot.
4. **Build a thin playable slice.** Add the toggle, approved records, one availability path per supported interaction type and one sparkle renderer. Capture identical camera views with the assist on and off. Exercise near/far, change cameras, walk adjacent floors or walls, and open menus at the glint.
5. **Verify the release gates.** Every glint leads to a verified inspect point. The original items, flags, inventory and save data match with the feature on or off given the same inputs. Successful pickup, bag full, cancellation, revisit and load all reflect native state. The marker stays above scenery and below UI across supported viewports, and players find the gun-store spots without mistaking the glint for a nearby door or puzzle action.

## Risks and decisions

| Risk | Mitigation |
| --- | --- |
| A marker points to a prop while the usable trigger sits elsewhere. | Author from a successful controller interaction and record both world position and facing. Test the route from at least two approaches. |
| Inventory failure or partial pickup clears the glint too early. | Use the native availability branch. Test with full and partially full bags and revisit from a fresh load. |
| Shared map IDs or story flags reveal a future pickup. | Match the verified scene and story variant. Suppress unresolved states until they have an authored rule. |
| Camera projection reveals a glint through a wall or on another floor. | Require a verified floor, range and on-screen projection. Add camera restrictions per marker where geometry alone is insufficient. |
| Native sprites rely on room-scoped textures or occlusion order. | Prove asset ownership and packet order before adopting the sprite. Keep the procedural glint available as the renderer fallback. |
| The marker lingers across a fade or covers a menu. | Gate on field control and transition state. Clear transient marker state when leaving the field. |
| A large catalog becomes hard to audit. | Require each record to have a reproducible interaction, an availability test and a reference capture. Expand by room and verify both positive and negative cases. |

## Hidden-item eligibility and gap analysis

### Admission rule

A sparkle requires a verified, currently available, direct item pickup and evidence that the game conceals its inspect point from the player. A visibly ordinary chest, even with unknown contents, provides its own interaction cue. A hidden entrance, out-of-the-way route, locked door, rare reward or randomized reward provides no evidence that the pickup itself is hidden.

Approve a marker for a specific room, story variant and camera context only after checking all four conditions.

1. **Direct pickup.** Pressing inspect at the anchor offers an item through world interaction. Walking through a doorway, moving a prop, opening a route, answering a quiz and talking to an NPC are separate actions.
2. **Actual concealment.** In a normal playable approach, the pickup is an unmarked scenery hotspot, or its physical container is obscured enough that a player cannot recognize it as loot. A container that becomes plainly visible on approach stays unmarked. Record a baseline capture with the assist off for each proposed camera. If concealment differs by camera, approve only the concealed views where the same anchor is meaningfully reachable.
3. **Native cue check.** The game provides no equivalent sparkle or pickup prompt for that interaction in the applicable state and view. Existing glints remain visual controls.
4. **State and placement.** The verified native availability rule says Aya can inspect the pickup now. The anchor leads to the actual inspect point. Quest keys can qualify when directly collected from concealed scenery and currently obtainable. Failed pickup, partial looting, repeatable sources and room reloads follow the native state.

Use an explicit allowlist of approved anchors. Never generate markers simply because a script grants an item, a chest exists, or a location appears in a walkthrough. An unknown room, camera, flag or interaction remains dark. Keep the full guide inventory as an audit backlog.

### High-risk entries and how to close them

| Entry or group | Gap | Disposition |
| --- | --- | --- |
| Gun store entrance capacity boost, southwest Tool and rack G19 | Sources identify likely concealment, but the native anchor and camera visibility are unverified. | Prioritize these three independently. Record the approach, inspect result and post-pickup state for each. |
| Gun store Range boost, M11, Club 2, Ammo +15 and Cr Vest | Guide coverage of a reward says little about its visibility. The vest's exact fixture is unconfirmed. | Review each with the assist off. Visible chests and crates remain out. Resolve the vest before classifying it. |
| Hospital chest behind the curtain and shelf Trading Card | The first is a strong occlusion example. The second may be a repeatable or story-dependent hotspot. | Pilot the curtain chest once verified. Keep the card pending native availability and repeatability checks. |
| Zoo stretcher, sewer valve, Chinatown hidden doorway and museum elevator | These actions reveal paths or expose objects. Marking them as loot would turn a pickup assist into puzzle guidance. | Keep them out of the loot catalog. A concealed entrance may qualify for the separate entrance option once the route opens. Evaluate any pickups inside independently. |
| Zoo Key drawer, gate pickups, NYPD locker and Brooklyn Bridge officer | A fixture might grant loot directly, while an adjoining prompt, scripted exchange or corpse inspection may account for the reward. | Verify the exact action and visibility. Exclude NPC exchanges. A corpse qualifies only as a direct, unmarked search interaction. |
| NYPD refill containers and Chrysler storerooms | Refill or procedural placement can be mistaken for concealment. Chrysler can also contain encounter chests. | Use visible refills as negative controls. Defer Chrysler until a verified layout can resolve the real concealed loot and reject encounter chests. |
| Warehouse leads, Carnegie Hall fixtures and Day 6 | Guide descriptions overlap or lack exact targets. An empty guide section does not establish that a day has no hidden pickups. | Deduplicate Warehouse by native trigger. Audit Carnegie Hall and Day 6 room scripts before claiming complete coverage. |

### Verification gates

- **Per entry.** Record release, room and story variant, camera, trigger or actor identity, world anchor, native availability condition, before and after screenshots, and observed interaction result. Track each entry as pending, approved or excluded, with the reason. For random contents, verify the interaction once per distinct availability path.
- **Negative controls.** Include a visible gun-store chest, the already-glinting precinct key and hospital fuses, a visible chest beyond a hidden doorway, a locked fixture before eligibility, a story NPC reward, a puzzle switch, and a looted or empty container. Each must produce zero loot sparkles.
- **Coverage audit.** Reconcile each authored room against the reachable inspect and container scripts. Give every possible reward interaction an explicit disposition. Record unverified releases, story variants and generated rooms as open audit work. Define verified pilot coverage separately from whole-game completeness.
- **Pilot pass.** Every emitted sparkle has an approved record and directs Aya to a successfully verified hidden pickup. Every excluded or unverified case emits none. Full bag, cancel, camera transition, revisit and save/load checks pass without modifying native reward state.

## Secret Entrance Shine

Add **Secret Entrance Shine** as a separate off-by-default QoL toggle. Use a brief, low-contrast glint on the floor or wall near the mouth of a verified hidden passage. The glint should read as a place to investigate. A smaller, slower pulse at floor level distinguishes it from the loot sparkle when both options are active.

Approve only concealed passages and openings Aya can currently reach and enter. Doors already visible from the normal approach, alternate routes with obvious entrances, puzzle switches, and future entrances that are still blocked stay dark. Lighting an entrance gives no information about the room's contents. Once Aya crosses it, the shine can stay quiet until she leaves the source room, with no save data required for the first version.

### Day 1 Carnegie Hall sewer pilot

The Day 1 side room is reached by following the east wall after the girl's scene. The actual transition can sit beyond the camera image. Put the shine on the **last visible walkable point along the correct approach**, just inside the rendered viewport. Author that point for the specific source camera and room variant. The shine should suggest continuing along the wall while leaving the route for the player to follow. [Day 1 sewer route](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/4076)

Store the real transition and visible approach anchor separately. Use the transition to verify that the passage is open and to detect crossing. Use the authored approach anchor to draw the glint. If the camera clips that anchor, hide it. Avoid clamping an arbitrary off-screen point to the viewport edge because it can point at a solid wall or another floor. If a view offers no safe visible approach point, leave that view unmarked until a usable anchor is verified.

Test from a pre-entry Day 1 save. Record the exact camera, walking line, visible anchor, native unlock condition and destination room. Confirm that players can follow the hint without relying on a walkthrough. Repeat with the passage blocked, the wrong floor, a camera change, 4:3 and widescreen, and each combination of the two toggles. Each toggle must control its own marker, including when an eligible hidden item sits beyond the entrance.

### Day 1 Carnegie Hall storeroom wall

The cracked wall beside the closet in M016 is a second concealed passage. Its script answers the action button for x -752 to -645 and z 809 to 965 with Aya facing the wall, breaks it, and sets `var[24] & 0x800000`. Aya can then crawl through. The glint sits on the exposed brick and goes dark once that bit is set, because the open hole is visible.

## Hidden item location inventory

This is a guide-backed sweep of the original 1998 campaign and EX dungeon. A **marker candidate** is an unmarked inspection, concealed container, or directly loot-bearing fixture. A **route lead** is a hidden room, access mechanism, or detour that may contain ordinary visible loot. This inventory is a research backlog. A candidate earns a shipped record only after passing every hidden-item admission check. No listed row is approved by this source review alone. Item alternatives vary by game state or loot roll and should share one marker per interaction.

### Day 1 and Day 2

| ID | Day | Area | Inspect or search | Reported item | Classification |
| --- | --- | --- | --- | --- | --- |
| H01 | 1 | Carnegie Hall backstage storeroom | Inspect the closet again after the rat event | P220 | Implemented (M016) |
| H02a | 1 | Carnegie Hall dressing room M017 | Search unmarked locker | Ammo +6 | Implemented (M017) |
| H02b | 1 | Carnegie Hall dressing room M018 | Search unmarked vanity drawer | Rehearse Key | Pending (replay blocker recorded in ledger) |
| H02c | 1 | Carnegie Hall dressing room M018 | Search unmarked wardrobe closet | Ammo +6 | Implemented (M018) |
| H02d | 1 | Carnegie Hall dressing room M021 | Search unmarked locker | Medicine 1 | Implemented (M021) |
| H02e | 1 | Carnegie Hall dressing room M022 | Search unmarked wardrobe closet | Ammo +6 | Implemented (M022) |
| H03 | 1 | Carnegie Hall sewers | Check the foot of the left stair in the room with two stairways | M1911A1 | Excluded (visible chest outline at stair foot) |
| H04 | 1 | Carnegie Hall sewers | Check the rear left after the girl's scene | Medicine 1 or Ammo +6 | Excluded (visible chest in rear corner) |
| H05 | 1 | Carnegie Hall sewers | Check the rear right after the girl's scene | Offense +1 or +2 | Excluded (visible chest in rear corner) |
| H06 | 1 | Carnegie Hall sewers | Check behind the metal staircase on the pursuit route | Ammo +6 or Medicine 1 | Implemented (M031) |
| H07 | 1 | Carnegie Hall sewers | Follow the east wall into the side room after the girl's scene | Four chests in M334 | Excluded (route lead; entrance covered by M029 Secret Entrance Shine) |
| H08a | 2 | NYPD locker room | Inspect second locker from west | Medicine 2 or Cure-P | Implemented (M045) |
| H08b | 2 | NYPD locker room | Inspect second locker from east | Cm Vest 1 | Implemented (M045) |
| H08c | 3 | NYPD locker room | Inspect second locker from east on Day 3 revisit | Medicine 3 | Implemented (M102) |
| H08d | 3 | NYPD locker room | Inspect second locker from west on Day 3 revisit | Medicine 2 or Cure-P | Implemented (M102) |
| H09 | 2 | Central Park entrance path | Check behind tree trunk and lamppost north of bend | Ammo +6 or Medicine 1 | Implemented (M059) |
| H10a | 2 | Central Park gates | Inspect the closed west gate arch | Medicine 1 or Ammo +6 | Implemented (M060) |
| H10b | 2 | Central Park gates | Inspect the closed east gate arch | Medicine 1 or Ammo +6 | Implemented (M060) |
| H11a | 2 | Zoo office by the phone | Inspect the unmarked desk drawer | Zoo Key | Pending (replay blocker recorded in ledger) |
| H11b | 2 | Zoo office by the phone | Inspect the unmarked wall cabinet | Sp Vest 1 | Pending (replay blocker recorded in ledger) |
| H12 | 2 | Zoo office by the phone | Inspect the exposed cabinet after moving the stretcher | M203 | Pending (replay blocker recorded in ledger) |
| H13 | 2 | Zoo exhibit | Pass through the broken glass to reach the forest-side chests | Medicine 2, Cure-P and Defense boost | Excluded (route lead to visible chests) |
| H14 | 2 | Zoo exterior | Check chest outside Zoo | Ammo +15 | Excluded (plainly visible chest beside bench/lamp) |
| H15a | 2 | Central Park amphitheater route | Search left side behind stone pavilion wall | Ammo +15 or Tool | Implemented (M074) |
| H15b | 2 | Central Park amphitheater route | Search right side behind stone pavilion wall | Revive | Implemented (M074) |
| H16 | 2 | Zoo exterior | Follow the opening partly occluded by the roof | Side chests | Excluded (route lead to visible chests) |

[Carnegie Hall location notes](https://parasiteeve.fandom.com/wiki/Carnegie_Hall) · [Early campaign walkthrough and pavilion](https://ps.vgf.com/faqs/eve/index.htm) · [Sewer and zoo inspection points](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/4076)

### Day 3 and Day 4

| ID | Day | Area | Inspect or search | Reported item | Classification |
| --- | --- | --- | --- | --- | --- |
| H17 | 3 | Soho street | Search the rubbish beside the garbage can west of Maeda's apartment | Trading Card | Implemented (M093) |
| H18 | 3 | Gun store | Just south of the entrance | Bullet Capacity +1 or +2 | Implemented (M095) |
| H19 | 3 | Gun store | Southwest of the middle display | Tool | Implemented (M095) |
| H20 | 3 | Gun store | Northeast of Daniel | Range +1 or +2 | Excluded (plainly visible chest; negative control) |
| H21 | 3 | Gun store | Unmarked north wall shelf northwest of Daniel | M11 | Implemented (M095) |
| H22 | 3 | Gun store | Unmarked north wall shelf north of Maeda | Club 2 | Implemented (M095) |
| H23 | 3 | Gun store | Northwest of Maeda | Ammo +15 | Excluded (plainly visible crate/chest; negative control) |
| H24 | 3 | Gun store | Unmarked west weapon rack | G19 | Implemented (M095) |
| H25 | 3 | Gun store | Unmarked southwest display rack | Cr Vest 1 | Implemented (M095) |
| H26 | 3 | Soho pharmacy | Stand behind the counter near the phone | Defense +1 or +2 | Implemented (M097) |
| H27 | 3 | Soho pharmacy | Westernmost shelving | Medicine 3 | Implemented (M097) |
| H28 | 3 | Soho pharmacy | Right side of Maeda's aisle | PE defense +1 or +2 | Implemented (M097) |
| H29 | 3 | Soho pharmacy | Shelf by the Medicine 2 chest at the north end | Cure-M | Implemented (M097) |
| H30 | 3 | Soho pharmacy | Northwest back room | Tool and Critical Evasion boost | Excluded (route lead through visible doorway) |
| H31 | 3 | NYPD locker room | Open the locked locker after receiving the Locker Key | Trading Card | Implemented (M102, gated on Locker Key flag) |
| H32 | 3 | NYPD press or meeting room | Revisit the press room after the precinct attack | Cm Vest 2 | Excluded (plainly visible chest beside podium) |
| H33 | 3 | NYPD 3F Storage Room B | Check the northeast hidden doorway | N Jacket | Excluded (route lead to plainly visible chests) |
| H34 | 3 | NYPD weapons storage | Check the desk and southeast medicine chest after returning from the city map | Ammo and medicine refills | Excluded (visible refill container negative control) |
| H35 | 4 | Hospital patient room after restoring power | Search behind the shifted cabinet after rescuing doctor and patient | Trading Card | Implemented (M146, gated on rescue flag) |
| H36 | 4 | Hospital patient room | Check the chest at the middle bed behind the curtain | PE defense +1 or +2 | Implemented (M146) |
| H37 | 4 | Hospital basement | Open the desk drawer in the room off the hall with the girl | Elevator Key | Excluded (story-gated sequence with native room cues) |
| H38 | 3–4 | NYPD interrogation room and hospital basement | Inspect the already-glinting precinct key and hospital fuses | Weapons Department key and Fuse 1–3 | Excluded (native visual controls) |

The gun store has up to **eight reported rewards** across walkthroughs. That number includes visible or partly visible chests. Six have landmark-specific positions in the modern walkthrough, and older guides also list the rack handgun and vest. Verify each spot before assigning a sparkle. [Day 3 location walkthrough](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/80267/day-3-selection) · [Day 3 item cross-check](https://shrines.rpgclassics.com/psx/pe/day3.shtml) · [Pharmacy and hospital inspection points](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/4076) · [NYPD hidden and refill examples](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/13947)

### Day 5, Day 6, EX Game, and Unlisted Script-Audit Finds

| ID | Day | Area | Inspect or search | Reported item | Classification |
| --- | --- | --- | --- | --- | --- |
| H39a | 5 | Chinatown hidden room | Inspect unmarked southeast corner behind foreground pots | Tool | Implemented (M164) |
| H39b | 5 | Chinatown hidden room | Open chest in center of room | M1911A2 | Excluded (plainly visible chest in hidden room) |
| H40 | 5 | Chinatown sewers | Check behind rubble in the east branch | Offense +1 or Defense +1 | Pending (replay blocker recorded in ledger) |
| H41 | 5 | Chinatown sewers | Inspect the obscured chest behind foreground pipe wall at junction | M870 | Pending (replay blocker recorded in ledger) |
| H42 | 5 | Chinatown sewers | Check glowing floor pickups along the tunnel network | Ammo / glowing floor drops | Excluded (native glints in M168/M169/M172) |
| H43 | 5 | Brooklyn Bridge | Inspect fallen officer on the bridge detour | Gate Key | Excluded (plainly visible fallen officer body) |
| H44 | 5 | Pier 3 Warehouse | Check behind the solid metal gate at exterior | Tool | Pending (replay blocker recorded in ledger) |
| H45 | 5 | Pier 3 Warehouse | Check the dark corner just after walking beneath the catwalk bridge | M203_2 | Implemented (M263) |
| H46 | 5 | Museum exterior | Check the exterior/fossil corner chest | Medicine 4 | Excluded (visible chest or cutscene-gated exterior) |
| H47a | 5 | Museum exhibit routes | Inspect west obscured chest behind wooden partition off upstairs quiz area | Cr Evade +1 or PE +1 | Implemented (M193) |
| H47b | 5 | Museum exhibit routes | Inspect east obscured chest behind wooden partition off upstairs quiz area | Offense +1 or Defense +1 | Implemented (M193) |
| H48 | 5 | Museum heads/side exhibit | Search chest beside display shelves | Tool / variable item | Excluded (plainly visible chest next to shelves) |
| H49 | 5 | Museum courtyard | Search inside the Museum Shop tent | Tool and variable second item | Excluded (route lead / cutscene-gated exterior) |
| H50 | 5 | Museum security office | Examine the northwest corner | MP5PDW | Excluded (cutscene-gated security office with visible corner chest) |
| H51 | 5 | Museum security office | After deactivating the alarm, follow the concealed elevator to 4F | M500, B Jacket 1, Tool, Cure-D, Full Recover | Excluded (route lead / alarm puzzle to visible storage chests) |
| H52 | 5 | Museum nature exhibit and adjoining rooms | Follow concealed wall opening and move box to side room | Ammo +30, Trading Card, Tool | Excluded (route lead / puzzle box action) |
| H53 | 5 | Museum lower exhibits | Use broken display glass after T-Rex sequence | M9_3, Tool, Cr Vest 2, Super Tool | Excluded (route lead to visible side-room chests) |
| H54 | 6 | Cruiser engine room | Check chest completely hidden behind tall black electrical cabinet | Offense +2 or +3 | Pending (replay blocker recorded in ledger) |
| H55 | EX | Chrysler Building | Check storeroom slot placement, contents, and special encounter chests | EX storeroom loot | Excluded (visible containers & ambiguous Treasurebox groups stay dark) |
| H56a | 3 | NYPD Morgue | Search unmarked morgue wall locker (north) | Full Cure | Pending (replay blocker recorded in ledger) |
| H56b | 3 | NYPD Morgue | Search unmarked morgue wall locker (south) | Medicine 3 | Pending (replay blocker recorded in ledger) |
| H57a | 4 | Hospital Sperm Bank lab | Search unmarked lab equipment (north) | Medicine 3 | Pending (replay blocker recorded in ledger) |
| H57b | 4 | Hospital Sperm Bank lab | Search unmarked lab equipment (south) | Tool | Pending (replay blocker recorded in ledger) |

[Chinatown and bridge route](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/80267/day-5-evolution-part-1) ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â· [Sewer chest landmarks](https://revolutionarena.com/english/parasite-eve-complete-walkthrough-step-by-step-guide/) ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â· [Warehouse and museum route](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/80267/day-5-evolution-part-2) ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â· [EX storerooms](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/80267/ex-game)

### Closing the coverage gap

Run `python harness/audit_hidden_inventory.py --output build-mods/pickup-coverage` for a report of every guide lead. Pass `--exe`, `--save`, `--disc1`, and `--disc2` to replay every implemented pickup in the same batch. The report includes missing dispositions, native flag checks, and evidence paths. Use `--require-complete` to make unresolved leads fail the coverage gate. A guide lead may describe several interactions, so split its row into individual records after the room audit identifies them. Once a pickup is approved, `--write-catalog` emits its runtime row from the ledger. The default audit checks that the generated catalog matches the reviewed records. Keep verified exclusions in the report.

Use `python harness/audit_hidden_pickup.py --help` to capture an individual candidate from a clean USA fixture. Supply the expected room, story state, approach coordinates, movement direction and expected inventory slot value. The tool follows the native inspect path and writes before/after screenshots, a replay and a script bank diff to an isolated output folder. Review the captures to confirm concealment and distinguish the collection bit from unrelated state changes. Only then add the anchor and mask to the catalog. An item that merges into an existing stack needs an independent confirmation because this capture currently checks inventory slot values.


Guides can locate candidates but cannot prove completeness. To close the list, audit the original room scripts by disc and story variant for reachable inspection-triggered item grants and container opens. Record each trigger's map, callback or script node, coordinates, state change, release, and before/after capture. Classify each as hidden, visible, already marked, access-only, or an NPC/cutscene reward. Deduplicate repeated grants at one inspect point. Follow up any candidate without a script path and any inspection grant without a player-facing location. Run a separate EX audit against generated Chrysler rooms and preserve the control for fake or encounter-spawning chests.

### Chrysler storeroom eligibility check

The Chrysler minimap branch identifies a storeroom as layout room type 5. Its resolver reads the active floor, layout and selected room slot, then checks that the loaded map matches the layout's expected room. It also handles a fixed-layout case where entering a boss room directly from M294 leaves the selector on the storeroom tile. A map number, room type or selected tile alone therefore gives insufficient evidence for either shine. The minimap resolver covers floors 2 through 70. Coverage above that range would need its own validation. [Chrysler minimap source](https://github.com/sirebacon/parasite-eve-pc/blob/feat/chinatown-sewer-minimap/mods/pe_qol/pe_chrysler_map.c)

| Question | Finding and disposition |
| --- | --- |
| Does a storeroom qualify as a secret entrance? | A storeroom is a normal destination in the floor layout. Finding a room in a maze is different from finding a concealed passage. Leave storeroom doors unmarked unless a specific approach is shown to conceal the actual opening. |
| Does storeroom loot qualify as a hidden item? | A recognizable chest provides an interaction cue. Rare contents and generated placement leave that classification unchanged. No specific scenery-hidden Chrysler pickup was established in this check. Keep Chrysler out of the item allowlist for the pilot. |
| Can we mark real rewards and skip Treasureboxes? | Selective marking inside an ambiguous group would let players identify safe chests. Keep every chest in that group dark, including real rewards. Treasurebox battles stay outside the feature. |
| What would establish an exception? | Capture a genuinely concealed inspect spot from a playable approach. Resolve it against the actual floor, layout, loaded room and camera. Verify native availability before and after interaction, and check that a shine reveals nothing about nearby encounter chests. |

Coverage is based on the minimap code and walkthrough evidence. An in-game capture across representative floors could establish a specific exception. [EX floor structure](https://gamefaqs.gamespot.com/ps/198265-parasite-eve/faqs/80267/ex-game) · [Treasurebox examples](https://shrines.rpgclassics.com/psx/pe/chrysler.shtml)

## Rollout status and audit findings

All 450 USA maps in `PE.IMG` (Disc 1 & Disc 2) were statically scanned for `Script_GiveItem` (opcode 167), `Script_RunInvCommand` (opcode 233), `PointInPoly` (opcodes 21/119) hotspots, chest actors (`SetEntityVec3` + `EquipSwap`), `g_ScriptVariableBank` collection/prerequisite masks, and native field glints (`DispatchScriptCmd` 2400/2402). The original 55 guide leads were split by individual fixture and reconciled against room scripts, yielding **71 tracked leads** (including 4 unlisted concealed hotspots discovered in `M120` and `M152` plus a concealed Day 6 Cruiser chest in `M283`).

### Current totals (`harness/hidden_pickup_coverage.json`)

- **Implemented & replay-verified (`33 / 33 passed`)**: `H01`, `H02a`, `H02c`, `H02d`, `H02e`, `H06`, `H08a`, `H08b`, `H08c`, `H08d`, `H09`, `H10a`, `H10b`, `H15a`, `H15b`, `H17`, `H18`, `H19`, `H21`, `H22`, `H24`, `H25`, `H26`, `H27`, `H28`, `H29`, `H31`, `H35`, `H36`, `H39a`, `H45`, `H47a`, `H47b` (+ `M029 -> M030` and `M016` cracked wall Secret Entrance Shine).
- **Excluded (`26`)**: `H03`, `H04`, `H05`, `H07`, `H13`, `H14`, `H16`, `H20`, `H23`, `H30`, `H32`, `H33`, `H34`, `H37`, `H38`, `H39b`, `H42`, `H43`, `H46`, `H48`, `H49`, `H50`, `H51`, `H52`, `H53`, `H55`.
- **Pending with recorded blockers (`12`)**:

| ID | Room / Day | Item | Native flag(s) | Exact replay blocker |
| --- | --- | --- | --- | --- |
| `H02b` | `M018` (Day 1) | Rehearse Key | `var[24] & 0x80000` | Requires backstage entry state (`node[18]==1`) not set by direct warp from base save. |
| `H11a` | `M064` (Day 2) | Zoo Key | `var[54] & 0x2` | Requires Day 2 Zoo arrival state and drawer-open animation sequence. |
| `H11b` | `M064` (Day 2) | Sp Vest 1 | `var[54] & 0x4` | Requires Day 2 Zoo arrival state and cabinet-open animation sequence. |
| `H12` | `M064` (Day 2) | M203 | `var[54] & 0x10` (req `var[54] & 0x8`) | Requires Day 2 Zoo arrival state and post-stretcher move sequence. |
| `H40` | `M170` (Day 5) | Offense/Defense +1 | `var[88] & 0x10000` | Rubble chest at `(637, 364)` needs exact chest-facing approach fixture. |
| `H41` | `M167` (Day 5) | M870 | `var[88] & 0x1000` | Weapon-equip prompt after pickup leaves `save-block` outside free field. |
| `H44` | `M260` (Day 5) | Tool | `var[85] & 0x200000` | Gate-occluded chest at `(-888, 1188)` needs exact gate-side facing approach after `var[47] & 1`. |
| `H54` | `M283` (Day 6) | Offense +2/+3 | `var[85] & 0x1000000` | Engine-room cabinet-occluded chest at `(618, -4759)` needs Day 6 Cruiser fixture with exact chest-facing approach. |
| `H56a` | `M120` (Day 3) | Full Cure | `var[44] & 0x10000000` | Unlisted NYPD Morgue wall locker requires Day 3 morgue inspection prerequisite state. |
| `H56b` | `M120` (Day 3) | Medicine 3 | `var[44] & 0x08000000` | Unlisted NYPD Morgue wall locker requires Day 3 morgue inspection prerequisite state. |
| `H57a` | `M152` (Day 4) | Medicine 3 | `var[67] & 0x800` | Unlisted Hospital Sperm Bank lab hotspot requires Day 4 lab room-entry state. |
| `H57b` | `M152` (Day 4) | Tool | `var[67] & 0x400` | Unlisted Hospital Sperm Bank lab hotspot requires Day 4 lab room-entry state. |

### Verification gates passed
- `cmake --build build-mods --target parasite-eve-pc`
- `python harness/audit_hidden_inventory.py --jobs 6 ...` (`33/33 replay_passed`, `0 replay_failed`)
- Edge-case verification: full bag (`fill-bag`), chest cancel, room revisit, 4:3, widescreen, independent toggles, and Day 1 `M029` sewer approach
- `node tests/pe_compatibility_export_test.cjs` (`PASS`)
