# `pe_precinct` — Restored Cut NYPD Rooms (Issue #241)

Opt-in mod (`-DPE_EXTRA_MODS=pe_precinct`) that restores the four unreachable Police HQ rooms on the US discs:

- **Days 1–2:** Wayne's Weapons Storage (**M052**) ↔ Armory / Supply Room (**M053**) ↔ Storage Garage (**M054**)
- **Day 3:** Wayne's Weapons Storage (**M108**) ↔ Armory / Supply Room (**M109**) ↔ Storage Garage (**M110**)

## Features
- **Part A — Reachable Rooms + Visual Door:** Renders a 15-bit RGB5551 NYPD steel armory door (`POLY_FT4`, ordering-table bucket 4094) + optional doorway sparkle on the left wall of Wayne's Weapons Storage (M052/M108), triggers room transfer on Action (Cross), and applies an all-or-nothing byte-verified 6-site patch to M053 so its copy-pasted Day 3 exits/variables point cleanly at M052/M054.
- **Part B — Examine Lines:** Native PE1 textbox examine lines for the weapon rack, trauma kit, officer ranking board, police cruiser, and supply crates.
- **Part C — Tactical Training Unit:** Examining the Officer Ranking Board in M109 on Day 3 arms a live-fire drill in M110 (Yellow Rat / Blackbird). Runs are scored by clear time + damage taken (with a no-damage bonus), ranked against canon NYPD cast (Daniel, Wayne, Torres, Baker, Cathy), and persisted in `.pe-ext` (`pe_precinct/ranking`).
