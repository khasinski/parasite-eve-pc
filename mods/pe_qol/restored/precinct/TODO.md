# `pe_qol/restored/precinct` — Deferred Examine Prompts (TODO)

These examine lines were temporarily hidden because their initial `(x, z)` coordinates fired on open floor instead of next to the physical props. Re-enable once exact world coordinates are sampled in-game:

1. **Wall-Mounted First-Aid Cabinet (Red Cross box beside the metal roll-up door in M054 / M109):**
   - **Days 1–2 (`precinct/firstaid_d2`):** *"Wall-mounted trauma kit and spare magazines for Tactical Training Unit drills."*
   - **Day 3 (`precinct/firstaid_d3`):** *"Bandages and empty ampoules scattered across the shelf. Someone left in a hurry."*
   - **Target trigger:** Cross (Action) only when standing directly in front of the red-cross wall cabinet next to the roll-up door (M054/M109).

2. **Weapon Rack / Pried-Open Lockers (location TBD):**
   - **Days 1–2 (`precinct/rack_d2`):** *"Standard-issue rifles and shotguns locked in the armory rack. Wayne keeps them spotless."*
   - **Day 3 (`precinct/rack_d3`):** *"Half the rifles are gone. The remaining lockers were pried open during the chaos."*
   - **Target trigger:** Save for reuse once the exact weapon-rack / locker coordinates are confirmed.

3. **Garage Props (M053 / M110 — cruiser & crates):**
   - Re-add once exact cruiser hood and crate world coordinates are sampled in M053/M110.

4. **Armory Desk NPC (Torres → Wayne) — IMPLEMENTED:**
   - Implemented via `mods/host/pe_npc_loader.c` (Torres in M054 on Days 1–2, Wayne in M109 on Day 3+). Fine-tune `(x, y, z, yaw)` if needed after in-game visual inspection.
