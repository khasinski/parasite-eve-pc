# RE-Play combat design · Who’s in the fight?

**Design proposal · Multi-game combat, first pairing RE2 and PE1 · December 2026**

**Enemies close enough to engage Aya join the fight. Every other living enemy stays in the room.** A change of camera can reveal danger. It should never be the reason that danger wakes up.

## Implementation checkpoint · feat/re-play-modular-aggro

The first pass applies player distance to ordinary reinforcements and the initial group after a lead triggers combat. It checks the direct route through the existing collision sampler. RE2 uses 36 running ticks within 2,400 units or immediate contact. The PE1 backdrop draws eligible field bystanders and marks living combatants with persistent gold triangles. Amber brackets identify an alert or queued bystander. Hollow rings identify other visible bystanders while the PE target list is open. These shapes need visual verification in crowded rooms and across camera cuts.

The PE1 firing sound event now reports the player’s room position during directed battles. By default, RE2 ground pursuers within 4,000 units on the battle floor can investigate that position for 120 running ticks. The latest audible shot replaces the prior investigation. A listener still has to qualify by proximity to join. Command pauses freeze the investigation. The current model uses straight-line hearing without wall attenuation. Reloads and empty clicks do not emit this event.

If opening pack preparation skips a roster entry or the host rejects a reinforcement, the director releases its slot and returns it to field rendering. That enemy cannot attack, grant a reward or retry until the next encounter. The optional battle_handoff callback reserves capacity while the field keeps drawing the body. PE1 confirms each successful spawn and rejects the remaining slots on a partial opening failure. Pending slots cannot be targeted, killed or granted escape protection. Verify the actual frame transition visually.

Exploration and combat share the same approach timer. Amber brackets can appear before combat. Stepping out of range or breaking the direct route resets the timer. A surviving listener continues toward the shot after victory for its remaining ticks. Escape and room changes clear that investigation.

RE2 ground pursuit checks short detours around furniture within 4,000 units. It probes up to 1,600 units to either side, then applies the usual floor and collision checks to each step. Engagement still requires a clear direct approach. If those detours fail near a barrier, the RE2 movement code searches an 11 by 11 grid in 400-unit steps for a clear approach. Long routes outside the grid remain open.

A pursuer keeps the way round it chose until it has walked it (`PeReRoute` in `pe_re_session.h`). Every tick that way is checked against the live collision map, so a door closing or Aya moving out of its last leg drops it. Choosing again from each new position made walkers swing between two ways round the same desk. At most two searches run per update, a search that found nothing waits 15 ticks before the next, and the room is walked with whole-unit positions that always keep clearance. On a way round, slow turners face the next corner before stepping. `mod-re-crowd` measures this in 1,350 made-up furniture rooms: 40 walkers never arrived before, 9 now (ways the 400-unit grid misses, and the slowest turners).

Each scripted enemy placement now increments a room-local generation counter. A replacement in the same slot starts with fresh timers and escape history even if its kind and defeat flag match. Camera cuts retain that identity. These counters expire with the room and are separate from save-game defeat flags.

During the victory sequence, movement and alert timers remain paused. The PE1 renderer holds the bystanders’ last walk or idle sample during nonzero battle modes. Check in-game that an investigating dog holds still through victory and resumes only when control returns.

### Phase 1 · Recovery and spacing

After a confirmed victory, the source provider’s `victory_ticks` controls how many free field updates block ordinary encounters. RE2 starts at 60. Zero disables the delay. Alerts remain visible and pursuit can resume. Escape protection and scripted triggers have separate rules.

The reusable `pe_crowd_clear` helper accepts positions, movement and clearance in caller units. The PE1 walking adapter uses the sum of two imported body radii. It tries forward, then short diagonals, then waits. Existing overlaps can separate. Scripted movement, jumps and knockback keep their own motion. Playtest a crowded doorway and check that large enemies can still approach.

The game provider sets the gap between independent enemy attack starts. RE2 uses 24 running battle ticks. Scripted bosses, existing combos and summons retain their timing. An enemy waiting for the gap keeps its charge. Different windup lengths can still produce simultaneous hits.

The PE1 host changes the active triangle into a longer orange point during attack windup, including at the screen edge. Test two enemies winding up from the same direction and check legibility against the selected target arrow.

Initial RE2 tuning gives dogs a 24-tick approach delay and 4,600 units of hearing. Both Licker variants use 30 ticks and 5,000 units. Other enemies retain the default 36 ticks and 4,000 units where hearing applies. These are playtest values. Contact distance stays the same.

Additional playable providers remain open. The registry currently ships with RE2. The tests use a second rules fixture.

## Current combat and proposed improvements

The local code at checkpoint `793160727` already uses proximity. The older battle plan simplifies how visibility works. This comparison covers ordinary encounters and comes from code review. The exact frames where enemies disappear still need an in-game capture.

| Situation | Current behavior | Proposed improvement |
| --- | --- | --- |
| First contact | RE2 sets a 1,400-unit encounter radius, or 1,100 on the opening street (it was 1,600 when this was written). | Keep contact distances. Add a visible warning for a sustained close approach so the player can change course. |
| Opening group | On Aya’s floor, visible enemies can join if within 600 units of a group member and 1,800 of the lead. This can pull in a chain of neighbors. | Measure each enemy’s usable route to Aya. A desk, wall or another zombie should never recruit a group by accident. |
| Reinforcements | Ordinary queued enemies must be visible and within 600 units of Aya to join. A camera cut can change eligibility. | Apply the same approach and contact rules throughout combat, with a directional warning for threats outside the frame. |
| Bystanders | The PE1 battle backdrop draws effects, masks and combat marks, then returns before the regular field draw. A foe without a battle actor can drop out of the picture. | Draw every visible nonparticipant through the field renderer during combat. Hand off each body individually when its battle actor is ready. |
| Reading danger | The existing join cue announces a change. Once it passes, players need a lasting way to tell who is fighting. | Keep a solid triangle over active foes. Show open brackets for investigation and hollow circles for unaware enemies while aiming. |

**First playtest.** Keep bystanders visible and add the status marks while retaining today’s distances. Then trial the new proximity rules in the same room. If the player can identify every threat but gets surrounded too often, tune approach distance and delay before adding gunfire reactions.

## The decision we want players to make

Aya has a zombie between her and the exit. Two more are visible past the desk. Her AT gauge is almost full. She could hold her ground for a clean shot, retreat into the open where the other two can reach her, or slip around the desk and try Escape.

The best moment here is the half second when the player looks behind Aya **before** backing up. RE2 gives that glance meaning through the layout and the cost of ammunition. Parasite Eve gives the player time to make a plan, choose a target and commit to an action. Preserve both.

A player who kills one zombie, walks around two others and leaves with ammunition to spare has played well. Give them the normal victory for the one they fought. Leave the other two exactly where the player last saw them moving.

## What the player sees

Keep every enemy at normal brightness, in its own pose, with the room’s lighting, depth and foreground masks. A quiet zombie can sway, feed or wander. It never fades, freezes into a prop or disappears when the battle HUD comes up.

| State | While moving | While aiming | What it can do |
| --- | --- | --- | --- |
| Unaware | Natural idle or patrol. No combat mark. | A small hollow circle ○ above each visible, eligible bystander. | Follow its room behavior. No attacks, damage or target lock. |
| Alert | Turns toward Aya. Two open amber brackets draw together once with a local rustle or cry. | Open brackets remain still. | Approach or investigate. Cannot strike or be selected yet. |
| Engaged | A small solid downward triangle ▼ stays above the enemy. | Solid triangle and normal PE targeting. Only the selected target gets the full reticle. | Pursue, attack after a windup and receive damage. |
| Waiting for a free slot | Holds on the approach with open brackets. | Same open brackets as Alert. | Cannot attack, pin Aya, soak shots or push her into another enemy. |

**The solid triangle is a promise.** Every enemy with one belongs to the fight. Every selectable enemy has one. Never show it until the battle actor is ready. A dimmed target reticle implies a shot is possible, so reserve the reticle for actual targets. Weapon range still uses PE’s own feedback.

First time the player aims with a bystander present, show one line beside the target list, once per profile.

> ▼ In combat　[ ] Closing in　○ Unaware

Use thick light shapes with a dark keyline, readable in grayscale against both a white corridor and a dark alley. Anchor above the silhouette, stagger overlapping marks and keep them clear of text. Hide markers behind solid scenery. Never spoil a hidden ambush or mark a scripted corpse. For an engaged enemy outside the camera, use a small directional edge triangle and retain its place in PE’s target cycle. An optional high-contrast setting keeps the hollow circles visible during movement too.

## When a fight starts and grows

Use the same proximity check before and during combat. These are **first playtest values**, measured in RE room units. Only the existing contact distances come from the current RE2 rules.

| Condition | Initial rule |
| --- | --- |
| Contact | Within 1,400 units of Aya, or 1,600 on the opening street, engage immediately. Give the enemy a full attack windup. |
| Close approach | Within 2,400 units, show Alert. After 0.6 seconds continuously in reach, engage even if Aya is facing away. |
| Breaking approach | Outside 2,400, reset the countdown. Beyond 3,200 for 1.5 seconds, return to ordinary room behavior. Losing the route immediately cancels the countdown. |
| Gunfire | An unsuppressed shot draws eligible listeners within 4,000 units of the muzzle toward the last sound for up to 2 seconds. One reaction per firing action. Only approaching close enough can bring them into combat. |
| Already engaged | Stay in the fight across camera cuts and retreat. Resolve through defeat, PE Escape or an explicit script event. |

Measure the **shortest usable route to Aya** on the same playable floor, accounting for solid walls, counters and closed doors. Two zombies a metre apart on opposite sides of a locked door cannot join each other’s fight. Start with a direct collision check and use a bounded local path search around obstacles. If reachability is unknown, keep the enemy out until the route is confirmed. Flying enemies use traversable airspace. Rooted enemies use their authored attack reach and a clear attack path.

- Check distance from Aya for each enemy independently. A joining zombie never recruits its neighbors by proximity to itself.
- An approaching enemy can start a fight from off camera. Give an audible cue and edge indicator on engagement. Require at least one second of running battle time after joining and a readable windup before damage. Never begin an unseen grab.
- Freeze perception, reinforcements, windups and movement whenever PE stops battle time for commands or targeting. A long inventory decision costs no safety.
- Fill available places with the triggering enemy first, then eligible threats nearest Aya, breaking ties by room slot. Respect the host’s combatant limit. Recheck reachability, distance and escape protection before promoting anyone. Keep waiting enemies outside contact distance without teleporting them.
- When the last active enemy dies, promote any already qualified waiting enemy on that tick. Otherwise resolve victory immediately. An investigating enemy never holds the victory screen hostage. Resume its investigation in the field after control returns.
- Keep PE’s Escape roll and the existing survivor-specific grace period. Protected survivors keep their positions and pursuit but cannot immediately rejoin through a second encounter. Other enemies remain dangerous.

## How to keep it fun

**Give the player a quiet option.** Walking around the edge of a group and using a club on an isolated enemy should be viable. A shotgun can end an immediate threat quickly, but the sound can bring another around the corner. For the first build, incidental pellets, splash and Parasite Energy affect engaged targets only. Keep quiet enemies out of the shot preview and let shots pass through them. Reassess if players repeatedly expect a line of bystanders to take damage.

**Spend the player’s attention carefully.** Joining never resets Aya’s AT, steals her current target, cancels a committed attack or replays the encounter intro. Start newcomers with empty attack timers. Stagger the first damaging attacks of a group by at least 0.4 seconds. Several crows can startle together with one flock sound. Each active bird still gets its own mark.

**Keep the room dangerous after victory.** Preserve surviving enemies’ positions, facing, animation phase and persistent health. Award experience and drops once per defeated enemy. Keep the room-cleared flag separate from victory. Resume room scripts through their existing defeat conditions.

**Protect authored scares.** Room scripts control when a window breaks, a Licker drops, the Alligator is released or Mr. X enters. Proximity must never wake a dormant boss, skip an entrance or bypass a puzzle. Scripted participants such as G’s young can join on cue. Ordinary bystanders still follow proximity rules. Preserve the Alligator’s canister solution and the Super Tyrant’s scripted finish.

## A playable example · The desk

The dots below show positions in one room. Distances are measured along walkable routes. The diagram is a test layout, not an assertion about a particular disc room.

~~~text
  ┌─────────────────────────────────────────┐
  │  ○ C          ○ B             Exit     │
  │  ┌────────────────────────┐             │
  │  │      solid desk        │   aisle     │
  │  └────────────────────────┘             │
  │     Aya        ▼ A                      │
  └─────────────────────────────────────────┘
~~~

1. A reaches Aya at 1,300 units. B is only 1,900 away in a straight line but 3,600 around the desk. C is 5,200 away. Only A joins. Aim shows one valid target and two hollow circles.
2. Aya fires. B hears the shot and heads for the aisle. C keeps feeding. The player opens the command menu. B stops mid-step until time resumes.
3. **Hold position.** Finish A before B rounds the desk. Victory returns control immediately. B is still coming. Walk left to keep the desk between them.
4. **Take the aisle instead.** B comes within 2,400 for 0.6 seconds. Its brackets close into a triangle. Aya keeps her charge and target. B telegraphs its first attack. C remains visible and uninvolved.

Both outcomes should be understandable with sound muted. If players believe the camera summoned B, the encounter has failed its first design test.

## Multi-game architecture

**One encounter director, independent source games and battle hosts.** RE2 supplies the first rooms and monster behaviors. PE1 supplies the first battle system. Adding RE1 rooms should reuse the PE1 adapter. Adding another battle host should reuse the RE2 rules. The examples above describe the RE2 and PE1 pairing. The distances, AT gauge, marker art and boss exceptions belong to that pairing.

### What to reuse and what to move

Keep the existing `PeReBattleRules` interface and extend it incrementally. It already separates combat eligibility, pursuit, encounter radius, boss participation and chase movement. Today `pe_re_battle_rules()` recognizes only RE2, and `pe_re_battle.c` owns the 600-unit link distance. Move lookup into a registry of compiled rule providers and put legacy group distances in the RE2 provider. Keep the current behavior available as a baseline while testing the new rules.

| Owner | Responsible for | Must remain independent of |
| --- | --- | --- |
| Source game provider | Translate room placements, coordinates, movement surfaces, barriers, authored encounters and persistent defeat flags into shared inputs. Supply local tuning and monster behavior. | Host actor slots, HUD, controller layout and AT rules |
| Shared encounter director | Track awareness, eligibility, waiting order, combat membership and resolution. Emit events with stable enemy identities and reasons. | Monster IDs, room numbers, camera angles, graphics and game-specific units |
| Battle host adapter | Report available actor slots and running combat time. Prepare actors, execute commands, resolve damage, revives, victory and escape. | Source scripts, enemy file formats and room flags |
| Presentation adapter | Draw field bodies, combat bodies, indicators, audio and accessibility variants from the same state snapshot. | Deciding aggro, awarding rewards or modifying scripts |

Select the source and host separately at session start. Reject duplicate registrations and invalid profiles when loading. If an unknown game lacks a provider, leave combat disabled with a clear diagnostic. Never silently apply RE2 rules. A new pairing should require registration and compatibility tests, with no branch for its game ID inside the director.

### Small contracts for new games

- **World input.** Each enemy has a stable identity made from game, room instance, placement and spawn generation. Keep its current transform, movement type, eligibility and authored restrictions separate from its temporary host actor slot. A respawn in a recycled slot must never inherit escape protection or damage from its predecessor.
- **Tuning.** Resolve immutable defaults in order from game to enemy archetype to encounter override. Include contact, alert and release distances, reaction times, hearing, pursuit and first attack delay. Validate contact ≤ alert ≤ release and nonnegative durations. Express time in simulation seconds and distances in the provider’s declared units. Convert once at the boundary. Never derive aggro from model render scale or display frame rate.
- **Geometry and senses.** Ask the provider for travel distance or an unreachable or unknown result. Supply the movement type so a flier and a walker can take different routes. A game without navigation can use an unobstructed direct path. Without reliable collision information, allow only confirmed contact or authored starts. Hearing is optional. A silent game needs no dummy sound events.
- **Host capabilities.** Negotiate active capacity, pause behavior, off-camera targeting and supported actions before entry. Use the smallest of host capacity, game limit and director storage. Never silently drop excess field enemies. If a required scripted group cannot fit, require an authored wave plan or report the unsupported encounter before locking player control.
- **Events.** The host sends simulation time, attack sounds, actor readiness, confirmed defeats and escape outcomes. The director publishes awareness changes, join requests, confirmed joins, departures and encounter completion. Each event carries an encounter ID and enemy identity where applicable. Ignore stale or duplicate acknowledgements. Only a confirmed defeat can trigger a reward or write a defeat flag.

### One enemy, one body

The field owns a waiting enemy. Reserve a combat slot, prepare the battle actor out of sight and wait for the host to acknowledge readiness. On the same simulation tick, transfer the pose and position, switch drawing ownership, enable targeting and publish the engaged marker. If preparation fails or the room unloads, release the reservation and keep the field body where applicable. Reverse the transfer on escape. Never draw both bodies or hide one before its replacement is ready.

Use one shared simulation clock. When the host pauses battle time, continue rendering and responding to menu input. Hold awareness, promotion, attack timers and movement until play resumes. Keep transient queues scoped to the encounter. Save persistent state through the source game’s existing save provider, keyed by stable placement identity rather than the temporary room instance or actor slot.

### Scaling to crowded rooms

1. Keep one lightweight awareness record per room enemy. Allocate expensive battle actors only for reserved or active slots. Reuse room buffers across ticks.
2. Filter by eligibility, connected area and squared distance before asking for a path. Use a simple scan for small rooms. Add a spatial grid only if profiling shows a need.
3. Budget route checks per tick. Prioritize imminent contact, then rotate through remaining candidates to prevent starvation. Cache results until meaningful movement or a barrier change. Invalidate a route immediately when a door closes. A deferred check cannot authorize a hit.
4. Recheck the queue once per simulation tick. Rank qualified enemies by authored priority, travel distance and stable identity. Keep queued enemies visible even when every actor slot is occupied.
5. Measure route checks, longest wait, frame time, allocations and visible body count in sparse and crowded rooms. Replay identical input at 30, 60 and 120 display frames per second. Join order and simulation timing should agree.

### Prove the second game works before expanding the roster

| Test pairing | Change supplied by the module | Evidence of reuse |
| --- | --- | --- |
| RE2 + PE1 | Existing contact distances, PE command pauses, Alligator script and canister choice | The desk scenario and both boss outcomes pass. |
| RE1-style test provider + PE1 | Different coordinate scale, corridor geometry, two walkers and no hearing support | The same desk test passes after scaling the room and thresholds. No RE2 script or enemy asset is loaded. |
| RE2 + minimal test host | Two active slots, continuous time and no off-camera targeting | A third enemy waits visibly, joins once, and cannot hit from outside the view without warning and a way to respond. |

The latter two are test fixtures, not claims of playable game support. Run the same contract tests against every registered provider. Include a failed actor load, duplicate defeat, slot reuse, save and reload, a room transition during a pending join, and an unsupported boss group. A new ordinary enemy should need only a profile and assets. Add a provider callback for a genuinely new behavior, with a documented fallback and a test.

## Implementation handoff for RE2 and PE1

The [battle plan](RE_PLAY_BATTLES.md) currently describes visible enemies joining at battle start and on camera changes. This proposal revises the visibility rules in D6, D20 and D21. Preserve D18’s escape protection and D19’s in-place joins. Record a superseding decision there when adopting the design.

| Area | Change |
| --- | --- |
| RE2 rules · `mods/pe_re_play/pe_re_battle_re2.c` | Keep existing contact radii. Supply alert distances, sound responses, movement exceptions and scripted overrides. |
| Battle director · `mods/pe_re_play/pe_re_battle.c` | Replace visibility-gated group selection and queuing with the same eligibility test on entry and subsequent ticks. Track awareness by stable enemy identity. Use visibility for presentation. |
| Field and PE1 adapter | Keep field actors drawn until their corresponding battle actors can draw at the same position on the same frame. Reverse ownership on escape. If a pack fails to load, keep the field actor visible and harmless, log the slot and avoid a stuck battle. |
| HUD and targeting | Read one shared list of active slots for triangles, target cycling, damage and victory. Keep awareness markers independent of the PE target list. |
| Save and room state | Use existing persistent enemy identities and defeat flags. Clear transient markers and queued joins on room unload. Never convert victory into a blanket room kill. |

### Build and test in this order

1. **Baseline and module boundaries.** Capture the current RE2 behavior, register the existing provider and run the second-provider and minimal-host fixtures before changing aggro.
2. **Persistence and proximity.** Start with the desk layout and no noise. Check both camera angles, a locked door, a second floor and a full roster. Step through joins and escapes frame by frame. No missing or duplicate bodies.
3. **Readability.** Add markers, targeting and the join cue. Give five first-time players two seconds each to identify who can attack in a crowded still frame. Aim for four correct answers out of five in color and grayscale. Repeat with audio muted and after a camera cut.
4. **Tactical choice.** Add sound investigation. Compare a quiet melee route and a shotgun route through the same room. Log who joined, why, time to first damage, ammunition spent and immediate repeat encounters. If every gunshot empties the room into combat, shorten investigation before reducing weapon power.
5. **Exceptions.** Test a flock, a scripted ambush, a boss with adds, escape into another group, and both Alligator outcomes. Verify that holding the aim menu for ten seconds changes no timer and that camera cuts alone add zero combatants.

The design is ready when a player can point to the dangerous enemies, predict which move will involve another one, and deliberately leave a living enemy behind.

### Phase 1 visual check for room 4-0A

The headless standard encounter reaches victory, but Aya is missing from the sampled tunnel frames. The player model had a header and a draw count of one. Disabling foreground masks and clearing visibility flags did not bring her back. The sampled battle flags were 0x82, so the normal transform update was already enabled. Next check the projected player vertices and whether the renderer submits their triangles before changing camera placement.

Run the Alligator regression with `--capture` and compare matching offsets from two runs. For example, from the repository root run

```sh
python3 tests/re_battle_capture.py before/opening-0145.ppm after/opening-0145.ppm --region 80 50 140 145 --threshold 2
```

The rectangle uses top-left pixel coordinates followed by width and height. Each pixel counts once if any RGB channel changes by more than the threshold. Use matching camera and input sequences. Movement by another actor can change the count, so inspect the frames to confirm player visibility.
