"""EX Mode & Chrysler Building Combat / Progression Balance Simulator.

Reads real creature HP/DEF tables from mods/pe_collection/pe_collection_data.h,
uses a model of the weapon formula in mods/pe_rebalance/pe_mod_effects.c, and
simulates all 6 weapon classes, mutation BP income, and
Mitochondrial Mutation ecologies across Chrysler Building Floors 1-77.

Usage:
    python tools/ex_balance_sim.py
    python tools/ex_balance_sim.py --trials 2000 --seed 42
    python tools/ex_balance_sim.py --compare --assert-targets --trials 1200
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, replace
import json
from pathlib import Path
import random
import re
import statistics

ROOT = Path(__file__).resolve().parents[1]
COLLECTION_H = ROOT / "mods/pe_collection/pe_collection_data.h"


@dataclass(frozen=True)
class Creature:
    name: str
    ex: int
    boss: int
    section: str
    hp: int
    defense: int
    weak: int
    strong: int


@dataclass(frozen=True)
class WeaponProfile:
    name: str
    weapon_class: str
    base_atk: int
    shots: int
    hit_pct: int        # per-shot % from PE1 shotPercent table (rebalanced)
    commands: int       # 1 = normal, 2 = 2x Command
    aoe_targets: float  # average targets hit per turn in a 2.5-enemy pack
    flank_rate: float   # probability of triggering Calcified Carapace shatter
    heavy_shatter: bool # single hit can trigger Cryo-Static (>=25% max HP)
    rapid_shatter: bool # multi-hit volley can trigger Cryo-Static (4+ hits)
    reload_penalty: float  # effective turn multiplier from reload cadence
    cmd_frames: int = 90   # measured battle frames per command from ex_pe_replay.py


@dataclass(frozen=True)
class FloorBand:
    index: int
    label: str
    min_hp: int
    max_hp: int
    mut_chance: float
    avg_pack_size: float
    bp_cap: int
    aya_atk_stat: int   # Aya's base Attack stat (stat1E) in this band
    gun_plus: int       # Typical carried/upgraded gun +ATK bonus
    aya_max_hp: int
    aya_max_pe: int
    fought_encounters: int  # typical regular fights across these 10 floors


FLOOR_BANDS = (
    FloorBand(1, "F1-10 Awakening",          1,  130, 0.50, 2.3, 2,  95,  35, 340, 220, 14),
    FloorBand(2, "F11-20 Neural Hive",     131,  190, 0.65, 2.5, 2, 110,  48, 390, 250, 16),
    FloorBand(3, "F21-30 Predatory",       191,  300, 0.75, 2.6, 2, 128,  62, 450, 290, 18),
    FloorBand(4, "F31-40 Crystalline",     301,  395, 0.80, 2.7, 2, 145,  78, 520, 330, 18),
    FloorBand(5, "F41-50 Volatile",        396,  500, 0.85, 2.8, 3, 165,  95, 600, 380, 20),
    FloorBand(6, "F51-60 Resonance",       501,  700, 0.90, 2.8, 3, 185, 115, 680, 440, 20),
    FloorBand(7, "F61-77 Apex Strain",     701, 2000, 1.00, 2.9, 3, 210, 140, 780, 520, 26),
)

# Representative EX Mode loadouts across all 6 PE1 weapon classes
# (using pe_mod_effects.c rebalanced hit_pct: RoF 1=100, 2=55, 3=40, 7=20, 10=15,
#  and measured battle frames per command from M413 native sweeps)
WEAPONS = (
    WeaponProfile("Handgun (M8000 / 2xCmd)", "Handgun",   72,  2,  55, 2, 1.0, 0.65, False, True,  1.06,  49),
    WeaponProfile("SMG (P90 / RoF 7)",       "SMG",       58,  7,  20, 1, 1.2, 0.55, False, True,  1.08, 174),
    WeaponProfile("Shotgun (M500 / Burst)",  "Shotgun",   88,  2,  55, 1, 1.6, 0.90, True,  False, 1.12, 109),
    WeaponProfile("Rifle (M4A1 / RoF 3)",    "Rifle",     94,  3,  40, 1, 1.0, 0.50, True,  False, 1.07,  89),
    WeaponProfile("Launcher (M203 / AoE)",   "Launcher", 112,  1, 100, 1, 2.1, 1.00, True,  False, 1.18,  94),
    WeaponProfile("Club (Tonfa / Rear)",     "Melee",     86,  1, 100, 2, 1.0, 0.85, True,  False, 1.00,  74),
)

# Live pe_ex_balance.c tuning (EX/Chrysler regular enemies, DEF >= 80).
EX_HIGH_DEF_THRESHOLD = 80
EX_DEF_BYPASS: dict[str, float] = {}
EX_CUSHION = {"Shotgun": 0.30, "Launcher": 0.35, "Melee": 0.30}
EX_LIBERATE_DEF_BYPASS = 0.40
EX_LIBERATE_DMG_SCALE = 1.60
# Per-milestone spending assumptions. This models affordability, not a save record.
EX_BP_MILESTONE_COSTS = (0, 15, 20, 25, 30, 35, 45)
MAX_WEAPON_SPREAD = 1.35
MAX_F51_TURNS = 9.5


def parse_creatures() -> list[Creature]:
    text = COLLECTION_H.read_text(encoding="utf-8")
    pattern = re.compile(
        r'\{\s*"([^"]+)",\s*(\d+),\s*(\d+),\s*\d+,\s*\d+,\s*"([^"]+)",\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+),'
    )
    out = []
    for m in pattern.finditer(text):
        out.append(Creature(
            name=m.group(1),
            ex=int(m.group(2)),
            boss=int(m.group(3)),
            section=m.group(4),
            hp=int(m.group(5)),
            defense=int(m.group(6)),
            weak=int(m.group(7)),
            strong=int(m.group(8)),
        ))
    return out


def parse_chrysler_room_rosters(creatures: list[Creature]) -> dict[int, list[Creature]]:
    """Parse verified Chrysler regular room rosters from g_pe_creature_keys so
    co-spawning enemies (e.g. M413 Armadillo + Squirrel) stay grouped together."""
    text = COLLECTION_H.read_text(encoding="utf-8")
    keys_sec = text.split("g_pe_creature_keys")[1].split("};")[0]
    keys = re.findall(r'\{\s*(\d+),\s*(0x[0-9A-Fa-f]+),\s*(\d+),\s*(\d+)\s*\}', keys_sec)
    rosters: dict[int, dict[str, Creature]] = {}
    for m, _id, _actor, c_idx in keys:
        creature = creatures[int(c_idx)]
        if creature.ex and not creature.boss:
            rosters.setdefault(int(m), {})[creature.name] = creature
    return {room: list(enemies.values()) for room, enemies in rosters.items()}


def pe1_turn_damage(weapon: WeaponProfile, band: FloorBand, enemy: Creature,
                    crit_chance: float = 0.20, rng: random.Random | None = None,
                    proposed: bool = False) -> float:
    """Model of the PE1 weapon formula documented in pe_mod_effects.c:
       per_shot = ((stat1E / 5 + gun_atk) * hit% / 100 - enemy.defense / shots) * quality
    """
    gun_atk = weapon.base_atk + band.gun_plus
    raw_attack = (band.aya_atk_stat / 5.0 + gun_atk) * (weapon.hit_pct / 100.0)
    defense = enemy.defense
    if proposed:
        defense *= 1 - EX_DEF_BYPASS.get(weapon.weapon_class, 0.0)
        if enemy.defense >= EX_HIGH_DEF_THRESHOLD:
            defense *= 1 - EX_CUSHION.get(weapon.weapon_class, 0.0)
    per_shot = max(1.0, raw_attack - defense / weapon.shots)

    total = 0.0
    for _ in range(weapon.commands):
        for _ in range(weapon.shots):
            if rng is not None:
                qual = 1.5 if rng.random() < crit_chance else rng.uniform(0.92, 1.08)
            else:
                qual = 1.0 + 0.5 * crit_chance
            total += max(1.0, per_shot * qual)
    return total / weapon.reload_penalty


def simulate_band_weapon(band: FloorBand, creatures: list[Creature],
                         weapon: WeaponProfile, with_mutations: bool,
                         trials: int, rng: random.Random, proposed: bool = False,
                         trial_seeds: list[int] | None = None,
                         fixed_pack: tuple[Creature, ...] | None = None) -> dict:
    ttks = []
    pe_restored_total = 0.0
    aya_dmg_pct_total = 0.0

    for trial in range(trials):
        if trial_seeds is not None:
            rng = random.Random(trial_seeds[trial])
        pack_n = 2 if rng.random() < (3.0 - band.avg_pack_size) else 3
        pack = fixed_pack if fixed_pack is not None else [rng.choice(creatures) for _ in range(pack_n)]
        pack_n = len(pack)
        hps = [float(c.hp) for c in pack]

        # Mutation roll matching pe_mutation_ex.c
        mutated = with_mutations and (rng.random() < band.mut_chance)
        has_volatile = mutated and (band.index in (1, 5, 7) and rng.random() < 0.35)
        has_carapace = mutated and (band.index in (1, 4, 7) and rng.random() < 0.35)
        has_cryo = mutated and (band.index in (4, 6, 7) and rng.random() < 0.35)
        has_twin = mutated and (pack_n >= 2 and band.index in (4, 6, 7) and rng.random() < 0.30)
        has_siphon = mutated and (band.index in (2, 6, 7) and rng.random() < 0.30)

        carapace_broken = False
        cryo_broken = False
        turns = 0

        while any(h > 0 for h in hps) and turns < 30:
            turns += 1
            # Focus the first live target in encounter order.
            live = [i for i, h in enumerate(hps) if h > 0]
            primary = live[0]
            dmg = pe1_turn_damage(weapon, band, pack[primary], rng=rng, proposed=proposed)

            # Calcified Carapace +35% one-time shatter
            if has_carapace and primary == 0 and not carapace_broken:
                if rng.random() < weapon.flank_rate:
                    dmg *= 1.35
                    carapace_broken = True

            # Cryo-Static Shell +20% one-time shatter
            if has_cryo and primary == 0 and not cryo_broken:
                if weapon.rapid_shatter or (weapon.heavy_shatter and dmg >= 0.25 * pack[primary].hp):
                    dmg *= 1.20
                    cryo_broken = True

            # Apply primary + AoE splash
            hps[primary] -= dmg
            if weapon.aoe_targets > 1.0 and len(live) > 1:
                extra_targets = min(len(live) - 1, int(weapon.aoe_targets - 1.0 + (1.0 if rng.random() < (weapon.aoe_targets % 1.0) else 0.0)))
                for idx in live[1:1 + extra_targets]:
                    hps[idx] -= dmg * 0.75

            # Bio-Resonant Pair 20% damage echo
            if has_twin and primary in (0, 1):
                partner = 1 - primary
                if hps[partner] > 1.0:
                    hps[partner] = max(1.0, hps[partner] - dmg * 0.20)

            # Volatile Rupture chain blast when slot 0 dies
            if has_volatile and primary == 0 and hps[0] <= 0:
                has_volatile = False
                for idx in range(1, pack_n):
                    if hps[idx] > 1.0:
                        hps[idx] = max(1.0, hps[idx] - max(8.0, pack[idx].hp * 0.22))
                # 25% chance Aya clips the edge of the blast (8% max HP)
                if rng.random() < 0.25:
                    aya_dmg_pct_total += 8.0

        if has_siphon:
            pe_restored_total += 35.0
        if has_twin:
            pe_restored_total += 20.0

        ttks.append(turns)

    return {
        "avg_ttk": statistics.mean(ttks),
        "p90_ttk": sorted(ttks)[int(0.90 * len(ttks))],
        "avg_pe_restore_pct": pe_restored_total / trials,
        "avg_mut_dmg_pct": aya_dmg_pct_total / trials,
    }


def story_day_matches(creature: Creature, day: int) -> bool:
    match = re.fullmatch(r"Days? (\d+)(?:-(\d+))?", creature.section)
    return bool(match and int(match[1]) <= day <= int(match[2] or match[1]))


def native_pe_hit_damage(band: FloorBand, weapon: WeaponProfile, enemy: Creature,
                         level: int, targets: int) -> tuple[int, int, int]:
    """Neutral-hit model of enemy_movement.c before optional mods and damage hooks."""
    base = band.aya_atk_stat // 5 + weapon.base_atk + band.gun_plus
    energy_coefficient = (level * 7 + 120) // 160
    energy_full = base + base * energy_coefficient
    energy_half = base + base * energy_coefficient // 2
    liberate = int((band.aya_atk_stat - 25 + level) * 6 * (1 + (targets - 1) * 0.1) / 7)
    return tuple(max(1, attack - enemy.defense) for attack in (energy_full, energy_half, liberate))


def comparison(creatures: list[Creature], trials: int, seed: int) -> list[str]:
    rng = random.Random(seed)
    failures = []
    print("Modeled EX balance only. Each A/B pair starts with the same encounter and mutation rolls.")
    print("Chrysler floor bands use HP-based pools. Story uses the Normal creature tables with EX gear assumptions.")
    print("Columns show baseline -> proposal. TTK counts command turns.")
    print(f"{'Band':<23}" + "".join(f"{weapon.weapon_class:>16}" for weapon in WEAPONS) + f"{'Spread':>16}")
    regular = [creature for creature in creatures if not creature.boss]
    story_progress = [replace(FLOOR_BANDS[0], index=day, label=f"EX Story Day {day}",
                              aya_atk_stat=95 + 6 * (day - 1), gun_plus=35 + 5 * (day - 1))
                      for day in range(1, 7)]
    story_pools = [(band, [enemy for enemy in regular if not enemy.ex and
                           story_day_matches(enemy, band.index)]) for band in story_progress]
    room_rosters = parse_chrysler_room_rosters(creatures)
    chrysler_pools = []
    for band in FLOOR_BANDS:
        # Group verified Chrysler rooms by their room peak HP while preserving
        # all co-spawning enemies in each room (e.g. M413 Armadillo + Squirrel).
        band_enemies: list[Creature] = []
        for enemies in room_rosters.values():
            peak_hp = max(e.hp for e in enemies)
            if band.min_hp <= peak_hp <= band.max_hp:
                band_enemies.extend(enemies)
        if not band_enemies:
            band_enemies = [e for e in regular if e.ex and band.min_hp <= e.hp <= band.max_hp]
        chrysler_pools.append((band, band_enemies))
    for band, pool in story_pools + chrysler_pools:
        if not pool:
            print(f"{band.label:<23} N/A (no regular creatures tagged for this day)")
            if band in FLOOR_BANDS:
                failures.append(f"{band.label}: empty Chrysler creature pool")
            continue
        seeds = [rng.getrandbits(64) for _ in range(trials)]
        data = [
            [simulate_band_weapon(band, pool, weapon, True, trials, rng,
                                  proposed=proposed, trial_seeds=seeds)["avg_ttk"] for weapon in WEAPONS]
            for proposed in (False, True)
        ]
        spreads = [max(row) / min(row) for row in data]
        cells = [f"{base:.2f} -> {proposed:.2f}" for base, proposed in zip(*data)]
        print(f"{band.label:<23}" + "".join(f"{cell:>16}" for cell in cells) +
              f"{spreads[0]:>7.2f} -> {spreads[1]:.2f}")
        if band in FLOOR_BANDS and spreads[1] > MAX_WEAPON_SPREAD:
            failures.append(f"{band.label}: spread {spreads[1]:.3f} exceeds {MAX_WEAPON_SPREAD}")
        if band is FLOOR_BANDS[5] and statistics.mean(data[1]) > MAX_F51_TURNS:
            failures.append(f"{band.label}: mean TTK {statistics.mean(data[1]):.2f} exceeds {MAX_F51_TURNS}")

    print("\nNative formula estimates per neutral hit (no EX scaling or BP mastery)")
    print(f"{'Band':<23} | {'Level':>5} | {'Energy Shot full':>16} | {'Energy Shot half':>16} | {'Liberate, 2 targets':>19}")
    for band, pool in story_pools + chrysler_pools:
        if not pool:
            continue
        level = 35 + (band.index - 1) * (4 if band in FLOOR_BANDS else 2)
        damage = [native_pe_hit_damage(band, WEAPONS[0], enemy, level, 2) for enemy in pool]
        print(f"{band.label:<23} | {level:>5} | " +
              " | ".join(f"{statistics.mean(column):>16.1f}" for column in zip(*damage)))
    print("PE command damage and cost still require native combat traces.")
    print("Energyball, Combustion and Apobiosis are excluded from the PE1 acceptance gate.")

    print("\nChrysler BP projection (mutation income only, excludes native payout and starting BP)")
    earned = spent = 0.0
    for band, price in zip(FLOOR_BANDS, EX_BP_MILESTONE_COSTS):
        average = 1.35 if band.index <= 3 else (1.85 if band.index <= 6 else 2.55)
        earned += band.fought_encounters * band.mut_chance * min(band.bp_cap, average)
        spent += price
        print(f"{band.label:<23} earn {earned:>6.1f} | proposed sinks {spent:>5.0f} | balance {earned-spent:>6.1f}")
    return failures


def print_m413_benchmark(creatures: list[Creature], trials: int, seed: int) -> None:
    regular = {enemy.name: enemy for enemy in creatures if enemy.ex and not enemy.boss}
    pack = (regular["Armadillo"], regular["Armadillo"], regular["Squirrel"])
    band = FLOOR_BANDS[5]
    rng = random.Random(seed)
    seeds = [rng.getrandbits(64) for _ in range(trials)]
    print("\nM413 verified Floor 55 pack estimate, two Armadillos (DEF 92) and a Squirrel (DEF 200)")
    print("Modeled F51-60 gear. Mutation disabled to match the replay. Shows command turns and estimated command frames.")
    for weapon in WEAPONS:
        baseline, proposed = [
            simulate_band_weapon(band, list(pack), weapon, False, trials, rng,
                                 proposed=enabled, trial_seeds=seeds, fixed_pack=pack)["avg_ttk"]
            for enabled in (False, True)
        ]
        print(f"{weapon.weapon_class:<10} {baseline:5.2f} -> {proposed:5.2f} turns "
              f"({baseline * weapon.cmd_frames:6.0f} -> {proposed * weapon.cmd_frames:6.0f} cmd frames)")


def print_pe_trace(path: Path) -> None:
    report = json.loads(path.read_text(encoding="utf-8"))
    variant = report.get("variant", path.parent.name)
    print(f"\nMeasured native commands, {report['scenario']} ({variant})")
    print(f"{'Power':<16} | {'Hits':>4} | {'Damage':>6} | {'Live HP':>7} | {'Target dmg':>10} | {'PE before':>9} | {'PE spent':>8} | {'Sampled frames':>14}")
    for command in report["commands"]:
        elapsed = command["final_battle"]["frame"] - command["initial_battle"]["frame"]
        focus = command.get("preparation") or {}
        target_damage = str(command.get("fixture_target_damage", ""))
        if "target_sub" not in focus:
            target_damage = "-"
        print(f"{command['power']:<16} | {command['committed_hits']:>4} | "
              f"{command['damage_applied']:>6} | {command['live_hp_removed']:>7} | {target_damage:>10} | "
              f"{command['pe_before_raw'] / 65536:>9.2f} | "
              f"{command['pe_spent_raw'] / 65536:>8.2f} | {elapsed:>14}")


def print_career_simulation(creatures: list[Creature], trials: int, seed: int) -> None:
    """End-to-end EX1 progression model: Normal-clear carried weapon vs. mid-Chrysler
    pivot to an endgame Chrysler base weapon, plus real pe_bp allocation paths."""
    room_rosters = parse_chrysler_room_rosters(creatures)
    regular = [c for c in creatures if c.ex and not c.boss]

    # Realistic Normal-clear carried weapons (base ATK from PE1) vs. Chrysler pivot bases
    carried_bases = {
        "Handgun":  ("M8000 (57)",   57, "DE50AE7 (123)", 123),
        "SMG":      ("MP5PDW (45)",  45, "P90 (122)",     122),
        "Shotgun":  ("M500 (57)",    57, "M10B (120)",    120),
        "Rifle":    ("M16A1 (34)",   34, "FA-MAS (119)",  119),
        "Launcher": ("M203 (25)",    25, "HK40 (115)",    115),
        "Melee":    ("Club 3 (35)",  35, "Club 5 (100)",  100),
    }
    # Carried bonus starts at +55 from Normal clear, grows +10/band via Tools/Super Tools
    band_bonus = (55, 65, 75, 85, 95, 110, 125)
    pivot_band_index = 4  # F31-40: typical Chrysler weapon pivot via Super Tool / Tool Kit

    rng = random.Random(seed)
    print("\n=== END-TO-END EX1 CAREER: STAY ON CARRIED WEAPON vs. CHRYSLER BASE PIVOT ===")
    print("Assumes Normal-clear weapon (+55 ATK, +10/band from Tools) with EX Mode Balance ON.")
    print("Pivot path transfers carried +bonus onto an endgame Chrysler weapon starting at F31-40.")
    print(f"{'Class':<10} | {'Carried -> Pivot':<27} | {'F1-10':>7} | {'F21-30':>7} | {'F51-60 Stay':>11} | {'F51-60 Pivot':>12} | {'F61-77 Stay':>11} | {'F61-77 Pivot':>12}")
    print("-" * 114)

    band_pools: dict[int, list[Creature]] = {}
    for band in FLOOR_BANDS:
        enemies: list[Creature] = []
        for roster in room_rosters.values():
            if band.min_hp <= max(e.hp for e in roster) <= band.max_hp:
                enemies.extend(roster)
        band_pools[band.index] = enemies or [e for e in regular if band.min_hp <= e.hp <= band.max_hp]

    for w in WEAPONS:
        c_name, c_base, p_name, p_base = carried_bases[w.weapon_class]
        stay_weapon = replace(w, base_atk=c_base)
        pivot_weapon = replace(w, base_atk=p_base)
        scores: dict[tuple[int, str], float] = {}
        for b_idx in (1, 3, 6, 7):
            band = replace(FLOOR_BANDS[b_idx - 1], gun_plus=band_bonus[b_idx - 1])
            seeds = [rng.getrandbits(64) for _ in range(trials)]
            scores[(b_idx, "stay")] = simulate_band_weapon(
                band, band_pools[b_idx], stay_weapon, True, trials, rng, proposed=True, trial_seeds=seeds
            )["avg_ttk"]
            active_w = pivot_weapon if b_idx >= pivot_band_index else stay_weapon
            scores[(b_idx, "pivot")] = simulate_band_weapon(
                band, band_pools[b_idx], active_w, True, trials, rng, proposed=True, trial_seeds=seeds
            )["avg_ttk"]
        label = f"{c_name} -> {p_name}"
        print(f"{w.weapon_class:<10} | {label:<27} | {scores[(1,'stay')]:>6.2f}t | {scores[(3,'stay')]:>6.2f}t | "
              f"{scores[(6,'stay')]:>10.2f}t | {scores[(6,'pivot')]:>11.2f}t | "
              f"{scores[(7,'stay')]:>10.2f}t | {scores[(7,'pivot')]:>11.2f}t")

    print("\n=== END-TO-END EX1 ARMOR SURVIVAL & PE SUSTAINABILITY (Stay vs. Chrysler Pivot) ===")
    print("Carried Normal armor: base DEF 45 / PE 30 (+35 DEF / +25 PE carried, +8 DEF / +6 PE per band).")
    print("Chrysler armor pivot (F31-40+): base DEF 95 / PE 65 with carried +bonus transferred.")
    print("Models ~0.65 landed enemy hits/turn (after dodging & Better AI stagger) + Mutation threat (Volatile/Scavenger).")
    print(f"{'Floor Band':<20} | {'Aya HP':>6} | {'Stay DEF':>8} | {'Pivot DEF':>9} | {'Stay Dmg%':>9} | {'Pivot Dmg%':>10} | {'PE Pool (Piv)':>13} | {'Status'}")
    print("-" * 108)

    # Approximate Chrysler enemy attack power curve per floor band (calibrated to F1-10 ~65 -> F61-77 ~265)
    band_enemy_atk = (65, 95, 130, 165, 200, 235, 270)
    band_avg_turns = (2.1, 3.3, 4.7, 5.5, 6.2, 6.8, 5.9)  # with EX Mode Balance + Pivot weapons
    for i, band in enumerate(FLOOR_BANDS):
        bonus_def = 35 + i * 8
        bonus_pe = 25 + i * 6
        stay_def = 45 + bonus_def + (band.index * 4)   # includes Aya base DEF growth
        pivot_def = (95 if band.index >= pivot_band_index else 45) + bonus_def + (band.index * 4)
        pivot_pe = band.aya_max_pe + (65 if band.index >= pivot_band_index else 30) + bonus_pe

        # Landed enemy hits per fight (after player movement & Better AI windup readability)
        landed_hits = band_avg_turns[i] * 0.65
        e_atk = band_enemy_atk[i] * (1.0 + 0.06 * band.mut_chance)  # mild Scavenger/Berserk avg lift
        # Barrier absorbs ~1 hit per fight in F31+ (costs maxPe/6 * 2/3 with PE Light + Mastery 3)
        barrier_absorbs = 1.0 if band.index >= 4 else 0.0
        eff_hits = max(0.5, landed_hits - barrier_absorbs)

        stay_per_hit = max(4.0, (e_atk - stay_def * 0.85) * 1.15)
        pivot_per_hit = max(4.0, (e_atk - pivot_def * 0.85) * 1.15)

        # Add bounded Volatile Rupture edge-clip risk (~2% avg max HP on volatile bands)
        mut_splash_pct = 2.0 if band.index in (1, 5, 7) else 0.5
        stay_dmg_pct = (eff_hits * stay_per_hit) / band.aya_max_hp * 100.0 + mut_splash_pct
        pivot_dmg_pct = (eff_hits * pivot_per_hit) / band.aya_max_hp * 100.0 + mut_splash_pct

        status = "OK (tense)"
        if pivot_dmg_pct > 55.0:
            status = "HIGH THREAT"
        elif pivot_dmg_pct < 8.0:
            status = "LIGHT (warm-up)"
        elif stay_dmg_pct > 55.0 and pivot_dmg_pct <= 55.0:
            status = "PIVOT REWARDED"

        print(f"{band.label:<20} | {band.aya_max_hp:>6} | {stay_def:>8} | {pivot_def:>9} | "
              f"{stay_dmg_pct:>8.1f}% | {pivot_dmg_pct:>9.1f}% | {pivot_pe:>10} PE | {status}")

    print("\n=== EX1 END-TO-END BP BUDGET & ALLOCATION COMPARISON (pe_bp real prices) ===")
    # Realistic EX1 BP budget: ~600 Normal carryover + ~900 EX Story + ~1800 Chrysler + ~199 Mutation = ~3500 BP
    total_bp = 3500
    core_mastery = (
        ("Fortitude 1-3", 450),
        ("Barrier Mastery 1-3", 600),
        ("Haste Mastery 1-3", 750),
        ("Energy Shot Mastery 1-3", 600),
        ("Preraise Mastery 1-2", 300),
        ("Scan Mastery", 100),
        ("Active Time (+7 steps)", 700),
    )
    print(f"Estimated EX1 total BP budget (carryover + EX Story + Chrysler + ~199 Mutation): {total_bp} BP")
    print("  Path A (Mastery + Active Time, recommended):")
    spent = 0
    for name, cost in core_mastery:
        spent += cost
        print(f"    - {name:<26}: {cost:>4} BP  (cum {spent:>4} / {total_bp})")
    print(f"  Path B (Direct Weapon ATK @ 100 BP/+1): {total_bp} BP -> +{total_bp // 100} ATK only (0 Mastery, 0 Fortitude, 0 AT)")
    print("  Takeaway: Tools + Chrysler base pivot (+65..+90 ATK) outperform BP->ATK by ~2x;")
    print("            BP is far better spent on pe_bp Mastery, Fortitude, and Active Time.")


def print_distribution_simulation(creatures: list[Creature], runs: int = 100, seed: int = 42) -> None:
    """Compare Current Pure-Random EX Director vs. Hybrid Set-Fight + Species-Aware
    Shuffle-Bag + Pacing Director across `runs` full EX1/EX2 campaigns (~180 fights/run)."""
    room_rosters = parse_chrysler_room_rosters(creatures)
    story_regular = [c for c in creatures if not c.ex and not c.boss]

    ALL_TRAITS = (
        "Volatile", "Catalyst", "Carapace", "Siphon",
        "Scavenger", "Twin-Link", "Cryo-Static", "Hyper-Frenzy",
    )

    # Biological species-to-trait affinity table (for natural PE1 feel)
    SPECIES_FIT = {
        "Carapace":     {"Armadillo", "Bear", "Monkey", "Plant", "Scorpion", "Lizard", "Frog"},
        "Catalyst":     {"Blackbird", "Bird", "Spider", "Gold Spider", "Plant", "Fly", "Parrot"},
        "Siphon":       {"Bat", "Spider", "Gold Spider", "Snake", "Red Snake", "Green Snake", "Slime", "Squirrel"},
        "Scavenger":    {"Rat", "Yellow Rat", "Giant Rat", "Gold Rat", "Bear", "Dogman", "Ratman"},
        "Hyper-Frenzy": {"Bear", "Dogman", "Ratman", "Slime", "Frog", "Lizard", "Armadillo"},
        "Volatile":     {"Snake", "Red Snake", "Green Snake", "Slime", "Rat", "Yellow Rat", "Frog", "Spider", "Squirrel"},
        "Cryo-Static":  {"Lizard", "Cat", "Scorpion", "Squirrel", "Plant", "Dogman", "Slime", "Armadillo"},
        "Twin-Link":    {"Red Snake", "Dogman", "Ratman", "Squirrel", "Bear", "Blackbird", "Monkey", "Spider"},
    }
    FRENZY_EXCLUDED = {"Blackbird", "Bird", "Bat", "Parrot", "Fly", "Snake", "Red Snake", "Green Snake", "Mole"}

    # Curated signature EX set-fights (room -> fixed thematic primary trait)
    SET_FIGHTS = {
        59: "Volatile",      # Day 2 Snakes
        66: "Twin-Link",     # Day 2 Red Snakes
        80: "Scavenger",     # Day 2 Bear + Blackbird
        81: "Catalyst",      # Day 2 Blackbirds
        85: "Carapace",      # Day 2 Plants
        104: "Siphon",       # Day 3 Spiders
        107: "Twin-Link",    # Day 3 Dogmen
        110: "Scavenger",    # Day 3 Yellow Rats
        308: "Volatile",     # Chrysler F1-10 Rats
        406: "Carapace",     # Chrysler F45 Scorpion
        413: "Siphon",       # Chrysler F55 Armadillos + Squirrel
        416: "Twin-Link",    # Chrysler F55 Double Squirrel
    }

    # Build a realistic ~180-fight EX campaign sequence:
    # 48 EX Story fights (8/day across Days 1-6) + 132 Chrysler fights across Bands 1-7
    chrysler_by_band: dict[int, list[tuple[int, list[Creature]]]] = {b.index: [] for b in FLOOR_BANDS}
    for room, enemies in sorted(room_rosters.items()):
        peak = max(e.hp for e in enemies)
        for b in FLOOR_BANDS:
            if b.min_hp <= peak <= b.max_hp:
                chrysler_by_band[b.index].append((room, enemies))
                break

    campaign_template: list[tuple[str, int, int, float, list[Creature]]] = []
    # EX Story Days 1-6
    day_chances = (0.35, 0.50, 0.60, 0.70, 0.80, 0.85)
    story_rooms_by_day = {
        1: (30, 32), 2: (59, 65, 66, 78, 80, 81, 83, 85),
        3: (100, 104, 107, 110, 113, 120), 4: (137, 139, 140, 141, 145, 146),
        5: (152, 153, 154, 160), 6: (170, 175),
    }
    for day in range(1, 7):
        pool = [c for c in story_regular if story_day_matches(c, day)] or story_regular[:6]
        rooms = story_rooms_by_day[day]
        for idx in range(8):
            r_id = rooms[idx % len(rooms)]
            campaign_template.append((f"Day{day}", day, r_id, day_chances[day - 1], pool))
    # Chrysler F1-77
    for b in FLOOR_BANDS:
        rooms = chrysler_by_band[b.index]
        for idx in range(b.fought_encounters):
            if rooms:
                r_id, enemies = rooms[idx % len(rooms)]
            else:
                r_id, enemies = 300 + b.index * 10 + idx, [c for c in creatures if c.ex and not c.boss][:3]
            campaign_template.append((b.label, 10 + b.index, r_id, b.mut_chance, enemies))

    def simulate_director(mode: str, run_rng: random.Random) -> dict:
        counts = {t: 0 for t in ALL_TRAITS}
        recent: list[str] = []
        mutated_total = 0
        b2b_repeats = 0
        last_trait: str | None = None
        dry_streak = 0
        max_dry_story = 0
        max_dry_chrysler = 0
        fit_hits = 0
        dynamic_total = 0
        high_stress_streak = 0
        assigned_by_step: list[str | None] = []

        for _label, band_id, room_id, base_chance, pool in campaign_template:
            is_story = band_id <= 6
            lead = run_rng.choice(pool)
            pack_n = 2 if run_rng.random() < 0.6 else 3

            # Set-fight check (Hybrid mode only)
            if mode == "hybrid" and room_id in SET_FIGHTS:
                chosen = SET_FIGHTS[room_id]
                counts[chosen] += 1
                mutated_total += 1
                if last_trait == chosen:
                    b2b_repeats += 1
                last_trait = chosen
                recent.append(chosen)
                if len(recent) > 3:
                    recent.pop(0)
                dry_streak = 0
                assigned_by_step.append(chosen)
                continue

            # Pacing dry-streak cap + breather wave (Hybrid mode)
            chance = base_chance
            if mode == "hybrid":
                max_allowed_dry = 3 if is_story else 2
                if dry_streak >= max_allowed_dry:
                    chance = 1.0
                elif high_stress_streak >= 3 and base_chance < 1.0:
                    chance *= 0.5  # breathing room after 3 intense fights

            if run_rng.random() >= chance:
                dry_streak += 1
                high_stress_streak = 0
                if is_story:
                    max_dry_story = max(max_dry_story, dry_streak)
                else:
                    max_dry_chrysler = max(max_dry_chrysler, dry_streak)
                assigned_by_step.append(None)
                continue

            # Filter eligible traits by band unlock & species rules
            eligible = list(ALL_TRAITS)
            if band_id == 1:
                eligible = ["Volatile", "Carapace"]
            elif band_id == 2:
                eligible = ["Volatile", "Carapace", "Catalyst", "Siphon"]
            elif band_id == 3:
                eligible = ["Volatile", "Carapace", "Catalyst", "Siphon", "Scavenger", "Twin-Link"]
            elif band_id == 4:
                eligible = ["Volatile", "Carapace", "Catalyst", "Siphon", "Scavenger", "Twin-Link", "Cryo-Static"]
            if lead.name in FRENZY_EXCLUDED and "Hyper-Frenzy" in eligible:
                eligible.remove("Hyper-Frenzy")
            if pack_n < 2:
                eligible = [t for t in eligible if t not in ("Catalyst", "Scavenger", "Twin-Link")]

            # Weighting: pure random vs. species-fit + anti-repetition shuffle-bag
            weights = []
            for t in eligible:
                w = 10.0
                if mode == "hybrid":
                    if lead.name in SPECIES_FIT.get(t, set()):
                        w *= 2.5
                    if t in recent:
                        w *= 0.08 if t == last_trait else 0.25
                weights.append(w)

            chosen = run_rng.choices(eligible, weights=weights, k=1)[0]
            counts[chosen] += 1
            mutated_total += 1
            dynamic_total += 1
            if lead.name in SPECIES_FIT.get(chosen, set()):
                fit_hits += 1
            if last_trait == chosen:
                b2b_repeats += 1
            last_trait = chosen
            recent.append(chosen)
            if len(recent) > 3:
                recent.pop(0)
            dry_streak = 0
            high_stress_streak += 1 if chosen in ("Twin-Link", "Catalyst", "Volatile", "Hyper-Frenzy") else 0
            assigned_by_step.append(chosen)

        return dict(
            counts=counts,
            mutated_total=mutated_total,
            b2b_pct=(b2b_repeats / max(1, mutated_total)) * 100.0,
            max_dry_story=max_dry_story,
            max_dry_chrysler=max_dry_chrysler,
            fit_pct=(fit_hits / max(1, dynamic_total)) * 100.0,
            seq=assigned_by_step,
        )

    print(f"\n=== EX CAMPAIGN DISTRIBUTION & DIVERSITY SIMULATION ({runs} full EX1/EX2 runs, {len(campaign_template)} fights/run) ===")
    for mode_label, mode_key in (("Current Pure-Random Director", "random"), ("Proposed Hybrid (Set-Fights + Species Shuffle-Bag)", "hybrid")):
        rng = random.Random(seed)
        results = [simulate_director(mode_key, random.Random(rng.getrandbits(64))) for _ in range(runs)]
        avg_mut = statistics.mean(r["mutated_total"] for r in results)
        avg_b2b = statistics.mean(r["b2b_pct"] for r in results)
        avg_dry_s = statistics.mean(r["max_dry_story"] for r in results)
        avg_dry_c = statistics.mean(r["max_dry_chrysler"] for r in results)
        avg_fit = statistics.mean(r["fit_pct"] for r in results)
        # EX1 vs EX2 variety: % of steps that differ between consecutive runs
        diffs = []
        for i in range(0, runs - 1, 2):
            s1, s2 = results[i]["seq"], results[i + 1]["seq"]
            diffs.append(sum(1 for a, b in zip(s1, s2) if a != b) / len(s1) * 100.0)
        avg_var = statistics.mean(diffs)

        print(f"\n--- {mode_label} ---")
        print(f"  Avg mutated fights/run : {avg_mut:.1f} / {len(campaign_template)}")
        print(f"  Back-to-back repeat %  : {avg_b2b:.2f}%   (target < 5%)")
        print(f"  Max dry streak (Story) : {avg_dry_s:.2f} fights  (target <= 3)")
        print(f"  Max dry streak (Tower) : {avg_dry_c:.2f} fights  (target <= 2)")
        print(f"  Species biological fit : {avg_fit:.1f}%   (higher = more natural)")
        print(f"  EX1 vs EX2 run variety : {avg_var:.1f}% fights differ across runs")
        shares = " | ".join(
            f"{t}:{statistics.mean(r['counts'][t] for r in results) / avg_mut * 100:.1f}%"
            for t in ALL_TRAITS
        )
        print(f"  Trait mix              : {shares}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--trials", type=int, default=800)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--compare", action="store_true")
    parser.add_argument("--assert-targets", action="store_true")
    parser.add_argument("--pe-trace", type=Path, action="append", default=[],
                        help="Append a measured command report from ex_pe_replay.py")
    parser.add_argument("--m413", action="store_true", help="append the verified Floor 55 pack benchmark")
    parser.add_argument("--career", action="store_true",
                        help="run end-to-end EX1 carried-weapon vs. Chrysler-pivot and BP path simulation")
    parser.add_argument("--distribution", action="store_true",
                        help="simulate 100 full EX1/EX2 campaigns comparing Pure-Random vs. Hybrid Shuffle-Bag director")
    args = parser.parse_args()
    if args.trials <= 0:
        parser.error("--trials must be positive")
    if args.compare or args.assert_targets or args.pe_trace or args.m413 or args.career or args.distribution:
        creatures = parse_creatures()
        failures = comparison(creatures, args.trials, args.seed) if (args.compare or args.assert_targets) else []
        if args.m413:
            print_m413_benchmark(creatures, args.trials, args.seed)
        if args.career:
            print_career_simulation(creatures, args.trials, args.seed)
        if args.distribution:
            print_distribution_simulation(creatures, runs=100, seed=args.seed)
        for path in args.pe_trace:
            print_pe_trace(path)
        if args.compare or args.assert_targets:
            for failure in failures:
                print(f"FAIL: {failure}")
            if not failures:
                print("PASS: modeled weapon balance targets")
            if args.assert_targets and failures:
                raise SystemExit(1)
        return

    rng = random.Random(args.seed)
    creatures = parse_creatures()
    chrysler_regular = [c for c in creatures if c.ex == 1 and c.boss == 0]
    chrysler_bosses = [c for c in creatures if c.ex == 1 and c.boss == 1]

    print(f"Loaded {len(creatures)} total PE1 creatures "
          f"({len(chrysler_regular)} Chrysler regular, {len(chrysler_bosses)} Chrysler bosses)\n")

    print("=== 1. CHRYSLER FLOOR-BAND TTK BY WEAPON CLASS (Rebalanced + Mutations) ===")
    header = f"{'Floor Band':<20} | " + " | ".join(f"{w.weapon_class:>8}" for w in WEAPONS) + " | Spread"
    print(header)
    print("-" * len(header))

    band_outliers = []
    for band in FLOOR_BANDS:
        pool = [c for c in chrysler_regular if band.min_hp <= c.hp <= band.max_hp]
        if not pool:
            continue
        row_ttks = {}
        for w in WEAPONS:
            res = simulate_band_weapon(band, pool, w, with_mutations=True, trials=args.trials, rng=rng)
            row_ttks[w.weapon_class] = res["avg_ttk"]
        lo = min(row_ttks.values())
        hi = max(row_ttks.values())
        spread = hi / lo if lo > 0 else 1.0
        vals = " | ".join(f"{row_ttks[w.weapon_class]:>7.2f}t" for w in WEAPONS)
        flag = "  <-- IMBALANCED" if spread > 1.45 else ""
        print(f"{band.label:<20} | {vals} | {spread:>5.2f}x{flag}")
        if spread > 1.45:
            slowest = max(row_ttks, key=row_ttks.get)
            fastest = min(row_ttks, key=row_ttks.get)
            band_outliers.append((band.label, fastest, row_ttks[fastest], slowest, row_ttks[slowest], spread))

    print("\n=== 2. CHRYSLER MUTATION BP PROJECTION ===")
    cum_mut_bp = 0.0
    print(f"{'Floor Band':<20} | {'Fights':>6} | {'Mut%':>5} | {'Cap':>3} | {'Band Mut BP':>11} | {'Cumulative Mut BP':>17}")
    print("-" * 76)
    for band in FLOOR_BANDS:
        avg_bp_per_mut = 1.35 if band.index <= 3 else (1.85 if band.index <= 6 else 2.55)
        band_bp = band.fought_encounters * band.mut_chance * min(band.bp_cap, avg_bp_per_mut)
        cum_mut_bp += band_bp
        print(f"{band.label:<20} | {band.fought_encounters:>6} | {band.mut_chance*100:>4.0f}% | "
              f"+{band.bp_cap:<2} | {band_bp:>11.1f} | {cum_mut_bp:>17.1f}")

    print("\n=== 3. SIMULATOR FINDINGS SUMMARY ===")
    for label, fast, ft, slow, st, sp in band_outliers:
        print(f"  [!] {label}: {slow} ({st:.2f}t) is {sp:.2f}x slower than {fast} ({ft:.2f}t)")


if __name__ == "__main__":
    main()
