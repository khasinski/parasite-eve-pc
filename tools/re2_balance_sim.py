"""RE-Play (Resident Evil 2 on PE1) Combat, Crowding & Headshot Balance Simulator.

Reads live RE2 enemy HP tables from mods/pe_src_re2/pe_src_re2_enemies.c,
RE2 aggro/crowding rules from mods/pe_re_play/pe_re_battle_re2.c, and
RE2 enemy habit damage/flinch rules from mods/pe_enemy_import/hosts/pe1/pe_enemy_battle.c.

Combines PE1's weapon/ATB/damage model (matching tools/ex_balance_sim.py and
Combat-Simulation-Toolkit) with RE2's % max-HP blow rules, crowding/gunfire
bystander joins, and a configurable Headshot % mechanic (compensating for PE1's
auto-aim where players cannot manually tilt up/down for RE2 headshots).

For the game's three presets against their targets, see tools/re2_preset_check.py.

Usage:
    python3 tools/re2_balance_sim.py
    python3 tools/re2_balance_sim.py --compare
    python3 tools/re2_balance_sim.py --sweep-headshot
    python3 tools/re2_balance_sim.py --trials 1000 --seed 42
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, replace
from pathlib import Path
import random
import re
import statistics

ROOT = Path(__file__).resolve().parents[1]
RE2_ENEMIES_C = ROOT / "mods/pe_src_re2/pe_src_re2_enemies.c"
RE2_RULES_C = ROOT / "mods/pe_re_play/pe_re_battle_re2.c"
ENEMY_BATTLE_C = ROOT / "mods/pe_enemy_import/hosts/pe1/pe_enemy_battle.c"


@dataclass(frozen=True)
class Re2Rules:
    encounter_radius_street: float = 1600.0
    encounter_radius_default: float = 1400.0
    alert_radius: float = 2400.0
    hearing_radius: float = 4000.0
    alert_ticks: int = 36          # 0.60 s at 60 Hz
    attack_gap: int = 24           # 0.40 s between foe attacks
    victory_ticks: int = 60        # 1.00 s post-victory pause
    investigate_ticks: int = 120   # 2.00 s gunfire investigation
    max_foes: int = 7


@dataclass(frozen=True)
class Re2Enemy:
    em: int
    name: str
    hp: int
    defense: int
    blow_re2: float          # average RE2 life damage out of 200 (0.10 = 20/200)
    attack_cycle_s: float    # seconds between attacks when in range (uninterrupted)
    flinch_on_hit: float     # probability a PE1 shot interrupts/delays its attack
    headshot_mult: float     # damage multiplier on headshot (1.0 = no weak head)
    decap_hp_frac: float     # zombie-style instant decap if headshot hits below this HP frac
    boss: bool = False


@dataclass(frozen=True)
class WeaponProfile:
    name: str
    weapon_class: str
    ammo_type: str           # "handgun", "shotgun", "magnum", "smg", "none"
    base_atk: int
    shots: int               # rounds consumed per Aya turn
    hit_pct: int
    atb_s: float             # seconds per Aya turn (ATB charge + anim)
    aoe_targets: float       # average targets hit per volley in a pack
    headshot_pct: float      # proposed auto-aim headshot % (0.0 in baseline)
    headshot_mult: float     # weapon-class headshot multiplier
    decap_bonus: float       # extra decap chance on zombies (shotgun/magnum feel)


@dataclass(frozen=True)
class StageBand:
    stage: int
    label: str
    aya_level: int
    aya_atk_stat: int        # PE1 stat1E
    gun_plus: int
    aya_max_hp: int
    aya_max_pe: int          # PE1 Parasite Energy pool (Heal costs ~12 PE)
    dodge_rate: float        # skilled-player sidestep/spacing avoidance fraction


@dataclass(frozen=True)
class RoomEncounter:
    room: str
    label: str
    stage: int
    initial_foes: tuple[int, ...]     # em codes starting inside encounter_radius
    bystanders: tuple[int, ...]       # em codes in room pulled by gunfire/alert
    bystander_join_s: float           # mean seconds for a gunfire-alerted bystander to join
    street: bool = False


# Real Leon A (RE2 Disc 1) ammo pickups by stage, scanned from PL0/RDT/ROOM*0.RDT Item_aot_set.
# Loaded weapon rounds: Handgun start (+18), Shotgun Stage 1 (+5), Magnum Stage 2 (+8), SMG Stage 2/6 (+100 each).
LEON_A_AMMO_BY_STAGE: dict[int, dict[str, int]] = {
    1: {"handgun": 225 + 18, "shotgun": 14 + 5, "magnum": 0,      "smg": 0},
    2: {"handgun": 315,      "shotgun": 35,     "magnum": 8 + 8,  "smg": 100},
    3: {"handgun": 250,      "shotgun": 14,     "magnum": 0,      "smg": 0},
    4: {"handgun": 60,       "shotgun": 28,     "magnum": 16,     "smg": 0},
    5: {"handgun": 30,       "shotgun": 14,     "magnum": 16,     "smg": 0},
    6: {"handgun": 0,        "shotgun": 28,     "magnum": 24,     "smg": 100},
    7: {"handgun": 0,        "shotgun": 0,      "magnum": 0,      "smg": 0},
}

# Typical Leon A campaign encounter counts per stage (fought rooms along a normal playthrough;
# players skip some street/courtyard zombies, fight most corridor packs and all mandatory bosses).
CAMPAIGN_FIGHTS_BY_STAGE: dict[int, tuple[tuple[str, int], ...]] = {
    1: (("1-00", 1), ("1-03", 1), ("2-0B", 2)),
    2: (("2-0B", 5), ("2-03", 2)),
    3: (("3-00", 2), ("3-03", 2), ("2-0B", 2)),
    4: (("4-01", 2), ("4-0A", 1), ("4-0B", 1)),
    5: (("5-07", 2), ("5-08", 1), ("2-0B", 2)),
    6: (("6-05", 3), ("6-0E", 1)),
    7: (("7-02", 1), ("7-03", 1)),
}

# RPG full-clear playthrough (players fight most rooms for EXP/BP, using PE Heal & Baton fallback).
RPG_FIGHTS_BY_STAGE: dict[int, tuple[tuple[str, int], ...]] = {
    1: (("1-00", 1), ("1-03", 1), ("2-0B", 4)),
    2: (("2-0B", 9), ("2-03", 3)),
    3: (("3-00", 3), ("3-03", 3), ("2-0B", 5)),
    4: (("4-01", 3), ("4-0A", 1), ("4-0B", 1), ("2-0B", 2)),
    5: (("5-07", 2), ("5-08", 1), ("2-0B", 4)),
    6: (("6-05", 5), ("6-0E", 1), ("2-0B", 3)),
    7: (("7-02", 1), ("7-03", 1)),
}
# Real Claire (RE2 Disc 2) ammo pickups by stage, scanned from PL1/RDT/ROOM*1.RDT Item_aot_set.
# Loaded weapon rounds: Handgun (+13), Bowgun St 1 (+18), G.Launcher St 1 (+6), SMG St 2/6 (+100), Sparkshot St 5 (+100).
CLAIRE_AMMO_BY_STAGE: dict[int, dict[str, int]] = {
    1: {"handgun": 225 + 13, "bolts": 18, "grenade": 6 + 6 + 6, "smg": 0,   "spark": 0},
    2: {"handgun": 240,      "bolts": 36, "grenade": 24 + 6,    "smg": 100, "spark": 0},
    3: {"handgun": 250,      "bolts": 36, "grenade": 12 + 6,    "smg": 0,   "spark": 0},
    4: {"handgun": 60,       "bolts": 36, "grenade": 12 + 18,   "smg": 0,   "spark": 0},
    5: {"handgun": 30,       "bolts": 0,  "grenade": 6 + 6,     "smg": 0,   "spark": 100},
    6: {"handgun": 0,        "bolts": 0,  "grenade": 30 + 6 + 6,"smg": 100, "spark": 0},
    7: {"handgun": 0,        "bolts": 0,  "grenade": 0,         "smg": 0,   "spark": 0},
}

# HUNK (4th Survivor): fixed starting kit (no pickups along route: 60 HG, 12 SG, 16 Magnum).
HUNK_AMMO_BY_STAGE: dict[int, dict[str, int]] = {
    1: {"handgun": 60, "shotgun": 12, "magnum": 16, "smg": 0},
}

# Scenario B adds Mr. X stalker fights (St 2/3/5), G1/G3/G4/Super Tyrant/G5, and skips 1-00 street.
SCENARIO_FIGHTS: dict[str, dict[int, tuple[tuple[str, int], ...]]] = {
    "leon_a": RPG_FIGHTS_BY_STAGE,
    "leon_b": {
        1: (("1-03", 1), ("2-0B", 4)),
        2: (("2-0B", 8), ("2-03", 3), ("5-07", 1)),
        3: (("3-00", 3), ("3-03", 3), ("2-0B", 4), ("5-07", 1)),
        4: (("4-01", 3), ("4-0A", 1), ("4-0B", 1)),
        5: (("5-07", 2), ("5-08", 1), ("2-0B", 4)),
        6: (("6-05", 5), ("6-0E", 1)),
        7: (("7-02", 1), ("7-03", 1)),
    },
    "claire_a": {
        1: (("1-00", 1), ("1-03", 1), ("2-0B", 4)),
        2: (("2-0B", 9), ("2-03", 3)),
        3: (("3-00", 3), ("3-03", 3), ("2-0B", 5)),
        4: (("4-01", 3), ("4-0B", 1), ("2-0B", 2)),
        5: (("5-08", 1), ("2-0B", 4)),
        6: (("6-05", 5), ("6-0E", 1), ("2-0B", 3)),
        7: (("7-03", 1),),
    },
    "claire_b": {
        1: (("1-03", 1), ("2-0B", 4)),
        2: (("2-0B", 8), ("2-03", 3), ("5-07", 1)),
        3: (("3-00", 3), ("3-03", 3), ("2-0B", 4), ("5-07", 1)),
        4: (("4-01", 3), ("4-0A", 1), ("4-0B", 1)),
        5: (("5-07", 2), ("5-08", 1), ("2-0B", 4)),
        6: (("6-05", 5), ("6-0E", 1)),
        7: (("7-02", 1), ("7-03", 1)),
    },
    "hunk": {
        # Gauntlet from Sewers (3-04) through RPD to Roof (2-13), modeled at Stage 4 power band
        1: (("4-01", 1), ("3-00", 2), ("2-0B", 3), ("3-03", 1), ("6-05", 1), ("5-07", 1)),
    },
}

WEAPONS = (
    WeaponProfile("Handgun (M84F/M92F)", "Handgun", "handgun", 18, 2, 92, 2.2, 1.0, 0.14, 1.85, 0.10),
    WeaponProfile("Shotgun (M870)",      "Shotgun", "shotgun", 26, 1, 95, 2.7, 1.8, 0.28, 2.10, 0.45),
    WeaponProfile("SMG (MP5)",           "SMG",     "smg",     12, 4, 86, 2.1, 1.2, 0.08, 1.55, 0.05),
    WeaponProfile("Rifle / Magnum",      "Rifle",   "magnum",  36, 1, 98, 2.8, 1.0, 0.24, 2.25, 0.40),
    WeaponProfile("G.Launcher (M203)",   "Grenade", "grenade", 34, 1, 96, 2.8, 2.1, 0.10, 1.40, 0.00),
    WeaponProfile("Bowgun (3-bolt)",     "Bowgun",  "bolts",   14, 3, 90, 2.3, 1.6, 0.12, 1.60, 0.05),
    WeaponProfile("Sparkshot",           "Spark",   "spark",   16, 4, 96, 2.4, 1.0, 0.05, 1.35, 0.00),
    WeaponProfile("Club / Baton",        "Club",    "none",    22, 1, 95, 2.0, 1.0, 0.05, 1.50, 0.00),
)

STAGE_BANDS = {
    1: StageBand(1, "Stage 1: Street & Opening",  2,  24,  4,  70,  22, 0.35),
    2: StageBand(2, "Stage 2: RPD Main Halls",    5,  38, 10, 115,  42, 0.40),
    3: StageBand(3, "Stage 3: RPD Basement",      9,  54, 18, 170,  68, 0.40),
    4: StageBand(4, "Stage 4: Sewers",           13,  72, 26, 235,  96, 0.40),
    5: StageBand(5, "Stage 5: Factory / Yard",   17,  90, 34, 310, 128, 0.42),
    6: StageBand(6, "Stage 6: Umbrella Lab",     21, 110, 44, 395, 160, 0.42),
    7: StageBand(7, "Stage 7: Lab Escape",       24, 126, 52, 460, 185, 0.45),
}

# Accelerated Parasite Eve RPG stage bands (Lv 1 -> 34 so Liberate unlocks for St 6-7 Lab/Escape).
# Stats taken directly from PE1's AyaLevelStats table (pe-aya-level-stats-2026-10-18.json).
PE_RPG_STAGE_BANDS = {
    1: StageBand(1, "Stage 1: Street & Opening",   7,  65,  4,  92,  110, 0.35),
    2: StageBand(2, "Stage 2: RPD Main Halls",    13, 120, 10, 174,  182, 0.40),
    3: StageBand(3, "Stage 3: RPD Basement",      18, 145, 18, 210,  354, 0.40),
    4: StageBand(4, "Stage 4: Sewers",            23, 195, 28, 320,  610, 0.40),
    5: StageBand(5, "Stage 5: Factory / Yard",    28, 310, 40, 547, 1060, 0.42),
    6: StageBand(6, "Stage 6: Umbrella Lab",      33, 350, 55, 621, 1420, 0.42),
    7: StageBand(7, "Stage 7: Lab Escape",        34, 370, 65, 671, 1504, 0.45),
}

# Per-stage multipliers for the Parasite Eve RPG preset (regular HP, boss HP, bystander delay).
PE_RPG_STAGE_HP = {1: 1.5, 2: 2.2, 3: 2.8, 4: 3.5, 5: 4.5, 6: 5.5, 7: 6.0}
PE_RPG_BOSS_HP  = {1: 2.0, 2: 3.2, 3: 3.6, 4: 4.0, 5: 3.5, 6: 2.4, 7: 3.8}
# Stage 1 tighter hearing_radius (4000 -> 2200) slows distant zombie swarm joins in 1-00 / 1-03.
PE_RPG_JOIN_DELAY = {1: 2.4, 2: 1.1, 3: 1.0, 4: 1.0, 5: 1.0, 6: 1.0, 7: 1.0}
ENCOUNTERS = (
    RoomEncounter("1-00", "Opening Street (6 zombies, 2+4)",     1, (0x1F, 0x1F), (0x1F, 0x1F, 0x1F, 0x1F), 3.8, street=True),
    RoomEncounter("1-03", "RPD Courtyard (7-cap crowd)",         1, (0x10, 0x10, 0x10), (0x10, 0x10, 0x10, 0x10), 4.2),
    RoomEncounter("2-0B", "RPD West Corridor (3 zombies)",       2, (0x10, 0x10), (0x10,), 3.5),
    RoomEncounter("2-03", "RPD Licker Hall (1 Licker)",          2, (0x22,), (), 99.0),
    RoomEncounter("3-00", "Kennels (3 Cerberus dogs)",           3, (0x20, 0x20), (0x20,), 2.2),
    RoomEncounter("3-03", "Basement Corridor (2 Lickers)",       3, (0x22, 0x22), (), 99.0),
    RoomEncounter("4-01", "Sewer Tunnel (2 Giant Spiders)",      4, (0x25, 0x25), (), 99.0),
    RoomEncounter("4-0A", "Alligator Boss (standard fight)",     4, (0x23,), (), 99.0),
    RoomEncounter("4-0B", "Adult G + Embryo",                    4, (0x28,), (), 99.0),
    RoomEncounter("5-07", "Factory Catwalk (Mr. X)",             5, (0x2A,), (), 99.0),
    RoomEncounter("5-08", "Turntable (G1 Birkin)",               5, (0x30,), (), 99.0),
    RoomEncounter("6-05", "Lab Corridor (2 Ivy + 1 Evo Licker)", 6, (0x2E, 0x24), (0x2E,), 4.5),
    RoomEncounter("6-0E", "Lab Platform (G3 Birkin)",            6, (0x33,), (), 99.0),
    RoomEncounter("7-02", "Escape Lift (Super Tyrant)",          7, (0x2B,), (), 99.0),
    RoomEncounter("7-03", "Train Finale (G5 Birkin)",            7, (0x36,), (), 99.0),
)


def parse_re2_life() -> dict[int, int]:
    text = RE2_ENEMIES_C.read_text(encoding="utf-8")
    sec = text.split("k_life[]")[1].split("};")[0]
    out = {}
    for em_s, life_s in re.findall(r"\{\s*(0x[0-9A-Fa-f]+)\s*,\s*(\d+)\s*\}", sec):
        out[int(em_s, 16)] = int(life_s)
    return out


def parse_re2_rules() -> Re2Rules:
    text = RE2_RULES_C.read_text(encoding="utf-8")
    def grab(field: str, default: float) -> float:
        m = re.search(rf"\.{field}\s*=\s*(\d+(?:\.\d+)?)", text)
        return float(m.group(1)) if m else default
    return Re2Rules(
        alert_radius=grab("alert_radius", 2400.0),
        hearing_radius=grab("hearing_radius", 4000.0),
        alert_ticks=int(grab("alert_ticks", 36)),
        attack_gap=int(grab("attack_gap", 24)),
        victory_ticks=int(grab("victory_ticks", 60)),
        investigate_ticks=int(grab("investigate_ticks", 120)),
    )


def build_enemy_table(life_map: dict[int, int]) -> dict[int, Re2Enemy]:
    # Defense values reflect default_balance (tall / 80: ~6 for upright, ~3 for crawlers, ~12 for bosses).
    # Blow damages match mods/pe_enemy_import/hosts/pe1/pe_enemy_battle.c habits (out of 200 RE2 life).
    specs = [
        (0x10, "Zombie",         6, 20.0, 3.2, 0.85, 1.00, 0.45, False),
        (0x1F, "Street Zombie",  6, 20.0, 3.2, 0.85, 1.00, 0.45, False),
        (0x11, "Brad Zombie",    8, 20.0, 3.0, 0.70, 1.00, 0.35, False),
        (0x20, "Cerberus Dog",   4, 20.0, 2.1, 0.75, 0.90, 0.00, False),
        (0x21, "Crow",           2,  5.0, 2.0, 0.95, 0.70, 0.00, False),
        (0x22, "Licker",         5, 20.0, 2.3, 0.35, 0.95, 0.00, False),
        (0x24, "Evolved Licker", 6, 20.0, 2.1, 0.30, 0.95, 0.00, False),
        (0x25, "Giant Spider",   5, 20.0, 2.8, 0.70, 0.85, 0.00, False),
        (0x2E, "Ivy Plant",      8, 18.0, 2.8, 0.00, 0.80, 0.00, False),
        (0x23, "Alligator",     12, 60.0, 3.4, 0.15, 0.75, 0.00, True),
        (0x28, "Adult G",       12, 30.0, 3.0, 0.25, 0.80, 0.00, True),
        (0x2A, "Mr. X",         12, 32.0, 2.7, 0.20, 0.85, 0.00, True),
        (0x2B, "Super Tyrant",  12, 22.0, 2.0, 0.20, 0.80, 0.00, True),
        (0x30, "G1 Birkin",     12, 25.0, 2.7, 0.25, 0.80, 0.00, True),
        (0x31, "G2 Birkin",     12, 20.0, 2.5, 0.25, 0.80, 0.00, True),
        (0x33, "G3 Birkin",     12, 18.0, 2.2, 0.20, 0.75, 0.00, True),
        (0x34, "G4 Birkin",     12, 22.0, 2.1, 0.00, 0.75, 0.00, True),
        (0x36, "G5 Birkin",     12, 40.0, 3.3, 0.20, 0.70, 0.00, True),
    ]
    out = {}
    for em, name, def_, blow, cyc, flinch, hs_m, decap, boss in specs:
        out[em] = Re2Enemy(em, name, life_map.get(em, 100), def_, blow, cyc, flinch, hs_m, decap, boss)
    return out


def shot_damage(weapon: WeaponProfile, band: StageBand, enemy: Re2Enemy,
                rng: random.Random, headshot_scale: float,
                crit_chance: float = 0.15, boss_cap: float = 0.65) -> tuple[float, bool, bool]:
    """Return (damage, was_headshot, was_decap_roll) for one Aya turn."""
    gun_atk = weapon.base_atk + band.gun_plus
    raw = (band.aya_atk_stat / 5.0 + gun_atk) * (weapon.hit_pct / 100.0)
    per_shot = max(1.0, raw - enemy.defense / weapon.shots)

    total = 0.0
    any_hs = False
    decap_roll = False
    hs_prob = min(0.75, weapon.headshot_pct * headshot_scale * enemy.headshot_mult)

    for _ in range(weapon.shots):
        if hs_prob > 0.0 and rng.random() < hs_prob:
            # Auto-aim headshot replaces standard crit on that shot.
            mult = 1.0 + (weapon.headshot_mult - 1.0) * (boss_cap if enemy.boss else 1.0)
            total += max(1.0, per_shot * mult * rng.uniform(0.95, 1.05))
            any_hs = True
            if enemy.decap_hp_frac > 0.0 and rng.random() < (0.30 + weapon.decap_bonus):
                decap_roll = True
        else:
            qual = 1.5 if rng.random() < crit_chance else rng.uniform(0.92, 1.08)
            total += max(1.0, per_shot * qual)
    return total, any_hs, decap_roll


def simulate_encounter(enc: RoomEncounter, enemies: dict[int, Re2Enemy],
                       weapon: WeaponProfile, band: StageBand, rules: Re2Rules,
                       trials: int, seed: int, headshot_scale: float = 0.0,
                       hp_scale: float = 1.0, boss_hp_scale: float = 1.0,
                       attack_gap_override: int | None = None,
                       bystander_delay_mult: float = 1.0,
                       use_pe_heal: bool = True,
                       use_pe_offense: bool = False, boss_cap: float = 0.65) -> dict:
    rng = random.Random(seed)
    gap_s = (attack_gap_override if attack_gap_override is not None else rules.attack_gap) / 60.0
    alert_s = rules.alert_ticks / 60.0
    dt = 0.1  # 10 Hz simulation step (fine enough for 0.4s attack_gap and 0.6s alert_ticks)

    ttks_s = []
    turns_list = []
    hp_lost_pcts = []
    deaths = 0
    headshots = 0
    decaps = 0
    total_shots = 0
    joined_counts = []
    max_active_list = []

    for _ in range(trials):
        # Active foes: [enemy, hp, max_hp, attack_cd]
        active = []
        for em in enc.initial_foes[:rules.max_foes]:
            e = enemies[em]
            scale = boss_hp_scale if e.boss else hp_scale
            mhp = max(1.0, e.hp * scale)
            active.append([e, mhp, mhp, alert_s + rng.uniform(0.4, e.attack_cycle_s * 0.7)])

        # Pending gunfire-alerted bystanders: [em, join_time_s]
        pending = []
        for i, em in enumerate(enc.bystanders):
            jt = enc.bystander_join_s * bystander_delay_mult * (0.75 + 0.35 * i + rng.uniform(0.0, 0.4))
            pending.append([em, jt])

        t = 0.0
        aya_hp = float(band.aya_max_hp)
        aya_pe = float(band.aya_max_pe)
        pe_heals = 0
        aya_cd = weapon.atb_s * 0.6  # opening ATB head-start
        global_attack_cd = 0.0
        turns = 0
        joined = 0
        max_active = len(active)
        fired_gun = False

        while t < 180.0 and aya_hp > 0 and any(f[1] > 0 for f in active):
            t += dt
            aya_cd -= dt
            # PE regenerates passively in combat (scales with PE level)
            aya_pe = min(float(band.aya_max_pe), aya_pe + dt * (band.aya_max_pe * 0.045))
            global_attack_cd = max(0.0, global_attack_cd - dt)

            # Bystanders join after gunfire alerts them (up to max_foes cap)
            if fired_gun and pending:
                live_n = sum(1 for f in active if f[1] > 0)
                still = []
                for em, jt in pending:
                    if t >= jt and live_n < rules.max_foes:
                        e = enemies[em]
                        scale = boss_hp_scale if e.boss else hp_scale
                        mhp = max(1.0, e.hp * scale)
                        active.append([e, mhp, mhp, alert_s + rng.uniform(0.3, 1.0)])
                        live_n += 1
                        joined += 1
                    else:
                        still.append([em, jt])
                pending = still
                max_active = max(max_active, live_n)

            # Aya takes a turn when ATB fills
            if aya_cd <= 0.0:
                live = [f for f in active if f[1] > 0]
                if live:
                    heal_cost = 60.0 if band.aya_level < 14 else (120.0 if band.aya_level < 26 else 500.0)
                    heal_frac = 0.35 if band.aya_level < 14 else (0.45 if band.aya_level < 26 else 0.65)
                    has_boss_live = any(f[0].boss for f in live)
                    if use_pe_heal and aya_hp < band.aya_max_hp * 0.48 and aya_pe >= heal_cost:
                        aya_pe -= heal_cost
                        aya_hp = min(float(band.aya_max_hp), aya_hp + band.aya_max_hp * heal_frac)
                        pe_heals += 1
                        aya_cd = weapon.atb_s * 0.9
                    elif use_pe_offense and band.aya_level >= 33 and has_boss_live and aya_pe >= band.aya_max_pe * 0.95:
                        # Liberate (Lv 33, full PE bar): ~910-1030 burst damage, 0 ammo
                        aya_pe = 0.0
                        lib_dmg = (550.0 + (band.aya_level - 30) * 120.0) * rng.uniform(0.92, 1.08)
                        live[0][1] -= lib_dmg
                        aya_cd = weapon.atb_s * 1.4
                    elif use_pe_offense and band.aya_level >= 6 and (has_boss_live or len(live) >= 3) and aya_pe >= band.aya_max_pe * 0.95:
                        # Energyshot (Lv 6+, full PE bar): ~2.2x weapon shot, 0 extra ammo
                        aya_pe = 0.0
                        dmg, _, _ = shot_damage(weapon, band, live[0][0], rng, headshot_scale=0.0)
                        live[0][1] -= dmg * 1.45
                        if live[0][1] > 0 and rng.random() < live[0][0].flinch_on_hit:
                            live[0][3] = max(live[0][3], 1.1)
                        aya_cd = weapon.atb_s * 1.1
                    else:
                        turns += 1
                        total_shots += 1
                        fired_gun = weapon.ammo_type != "none"
                        target = live[0]
                        dmg, was_hs, decap_roll = shot_damage(weapon, band, target[0], rng, headshot_scale, boss_cap=boss_cap)
                        if was_hs:
                            headshots += 1
                        target[1] -= dmg
                        if decap_roll and target[1] > 0 and target[1] <= target[2] * target[0].decap_hp_frac:
                            target[1] = 0.0
                            decaps += 1
                        # Flinch delays the target's next attack
                        if target[1] > 0 and rng.random() < target[0].flinch_on_hit:
                            target[3] = max(target[3], 0.9)
                        # AoE splash (e.g. shotgun cone)
                        if weapon.aoe_targets > 1.0 and len(live) > 1:
                            extra = int(weapon.aoe_targets - 1.0 + (1.0 if rng.random() < (weapon.aoe_targets % 1.0) else 0.0))
                            for other in live[1:1 + extra]:
                                other[1] -= dmg * 0.70
                                if other[1] > 0 and rng.random() < other[0].flinch_on_hit * 0.7:
                                    other[3] = max(other[3], 0.6)
                        aya_cd = weapon.atb_s

            # Live foes tick and attack respecting global attack_gap
            for f in active:
                if f[1] <= 0:
                    continue
                f[3] -= dt
                if f[3] <= 0.0 and global_attack_cd <= 0.0:
                    # Does Aya dodge/space it? Crowded packs reduce dodge chance.
                    live_n = sum(1 for x in active if x[1] > 0)
                    crowd_pen = max(0.0, (live_n - 1) * 0.07)
                    eff_dodge = max(0.05, band.dodge_rate - crowd_pen)
                    if rng.random() >= eff_dodge:
                        blow_hp = band.aya_max_hp * (f[0].blow_re2 / 200.0)
                        aya_hp -= blow_hp
                    f[3] = f[0].attack_cycle_s * rng.uniform(0.85, 1.15)
                    global_attack_cd = gap_s
                    if aya_hp <= 0:
                        break

        if aya_hp <= 0:
            deaths += 1
            hp_lost_pcts.append(100.0)
        else:
            hp_lost_pcts.append(max(0.0, (band.aya_max_hp - aya_hp) / band.aya_max_hp * 100.0))
        ttks_s.append(t)
        turns_list.append(turns)
        joined_counts.append(joined)
        max_active_list.append(max_active)

    ttks_sorted = sorted(ttks_s)
    return {
        "avg_s": statistics.mean(ttks_s),
        "p90_s": ttks_sorted[int(0.90 * len(ttks_sorted))],
        "avg_turns": statistics.mean(turns_list),
        "avg_hp_lost": statistics.mean(hp_lost_pcts),
        "death_pct": deaths * 100.0 / trials,
        "hs_pct": headshots * 100.0 / max(1, total_shots),
        "decap_pct": decaps * 100.0 / trials,
        "avg_joins": statistics.mean(joined_counts),
        "avg_max_foes": statistics.mean(max_active_list),
    }


def print_report(title: str, enemies: dict[int, Re2Enemy], rules: Re2Rules,
                 trials: int, seed: int, headshot_scale: float,
                 hp_scale: float = 1.0, boss_hp_scale: float = 1.0,
                 attack_gap_override: int | None = None) -> None:
    print(f"\n=== {title} ===")
    print(f"Rules: alert={rules.alert_ticks}t ({rules.alert_ticks/60:.2f}s), "
          f"attack_gap={attack_gap_override or rules.attack_gap}t ({(attack_gap_override or rules.attack_gap)/60:.2f}s), "
          f"hearing={rules.hearing_radius:.0f}, max_foes={rules.max_foes}, "
          f"headshot_scale={headshot_scale:.2f}, hp_scale={hp_scale:.2f}, boss_hp_scale={boss_hp_scale:.2f}")
    hg = WEAPONS[0]
    sg = WEAPONS[1]
    print(f"{'Room':<6} {'Encounter':<36} {'Wpn':<7} {'Turns':>5} {'TTK(s)':>6} {'HP%':>6} {'Die%':>5} {'HS%':>5} {'Decap%':>6} {'Joins':>5}")
    print("-" * 102)
    for enc in ENCOUNTERS:
        band = STAGE_BANDS[enc.stage]
        # Show Handgun on every room, plus Shotgun on key crowd/boss rooms
        wpns = [hg, sg] if enc.room in ("1-00", "1-03", "3-03", "4-0A", "5-07", "6-05", "7-02") else [hg]
        for w in wpns:
            r = simulate_encounter(enc, enemies, w, band, rules, trials, seed,
                                   headshot_scale=headshot_scale, hp_scale=hp_scale,
                                   boss_hp_scale=boss_hp_scale, attack_gap_override=attack_gap_override)
            print(f"{enc.room:<6} {enc.label:<36} {w.weapon_class:<7} "
                  f"{r['avg_turns']:5.1f} {r['avg_s']:6.1f} {r['avg_hp_lost']:5.1f}% "
                  f"{r['death_pct']:4.1f}% {r['hs_pct']:4.1f}% {r['decap_pct']:5.1f}% {r['avg_joins']:5.1f}")


def print_headshot_sweep(enemies: dict[int, Re2Enemy], rules: Re2Rules, trials: int, seed: int) -> None:
    print("\n=== Headshot % Sweep (Auto-Aim Compensation) ===")
    focus = [e for e in ENCOUNTERS if e.room in ("1-00", "1-03", "2-03", "3-00", "4-0A", "5-07", "6-05", "7-02")]
    scales = [0.0, 0.5, 1.0, 1.5, 2.0]
    for w in (WEAPONS[0], WEAPONS[1], WEAPONS[3]):
        print(f"\nWeapon: {w.name} (base HS%={w.headshot_pct*100:.0f}%, mult={w.headshot_mult:.2f}x)")
        hdr = f"{'Room':<6} {'Encounter':<34} " + " ".join(f"{'x'+str(s)+' (TTK/Die%)':>15}" for s in scales)
        print(hdr)
        print("-" * len(hdr))
        for enc in focus:
            band = STAGE_BANDS[enc.stage]
            cols = []
            for s in scales:
                r = simulate_encounter(enc, enemies, w, band, rules, trials, seed, headshot_scale=s)
                cols.append(f"{r['avg_s']:5.1f}s/{r['death_pct']:4.1f}%  ")
            print(f"{enc.room:<6} {enc.label:<34} " + " ".join(f"{c:>15}" for c in cols))


def choose_campaign_weapon(enc: RoomEncounter, enemies: dict[int, Re2Enemy],
                           ammo: dict[str, int], owned: set[str],
                           wpn_by_ammo: dict[str, WeaponProfile]) -> WeaponProfile:
    """Pick the best owned weapon with ammo for this room (RE2 player instincts)."""
    has_boss = any(enemies[em].boss for em in enc.initial_foes)
    crowd_n = len(enc.initial_foes) + len(enc.bystanders)
    has_tough = any(em in (0x22, 0x24, 0x2E) for em in enc.initial_foes)
    if has_boss:
        prefs = ["magnum", "grenade", "spark", "shotgun", "smg", "bolts", "handgun", "none"]
    elif crowd_n >= 4 or has_tough:
        prefs = ["shotgun", "grenade", "bolts", "smg", "spark", "handgun", "magnum", "none"]
    else:
        prefs = ["handgun", "bolts", "smg", "shotgun", "grenade", "spark", "magnum", "none"]
    for a in prefs:
        if a == "none":
            return wpn_by_ammo["none"]
        if a in owned and ammo.get(a, 0) >= wpn_by_ammo[a].shots:
            return wpn_by_ammo[a]
    return wpn_by_ammo["none"]


def simulate_scenario(scenario: str, enemies: dict[int, Re2Enemy], rules: Re2Rules,
                      trials: int, seed: int, headshot_scale: float = 0.0,
                      hp_scale: float = 1.0, boss_hp_scale: float = 1.0,
                      attack_gap_override: int | None = None,
                      ammo_pickup_scale: float = 1.0,
                      ammo_find_rate: float = 0.75,
                      pe_rpg_mode: bool = False) -> dict:
    """Simulate Leon A/B, Claire A/B, or HUNK with scenario-specific pickups and bosses."""
    rng = random.Random(seed)
    enc_by_room = {e.room: e for e in ENCOUNTERS}
    wpn_by_ammo = {w.ammo_type: w for w in WEAPONS}
    is_claire = scenario.startswith("claire")
    is_hunk = scenario == "hunk"
    ammo_keys = ("handgun", "bolts", "grenade", "smg", "spark") if is_claire else ("handgun", "shotgun", "magnum", "smg")
    ammo_table = HUNK_AMMO_BY_STAGE if is_hunk else (CLAIRE_AMMO_BY_STAGE if is_claire else LEON_A_AMMO_BY_STAGE)
    fights_map = SCENARIO_FIGHTS[scenario]
    stages = sorted(fights_map.keys())

    picked_tot = {k: 0.0 for k in ammo_keys}
    spent_tot = {k: 0.0 for k in ammo_keys}
    rem_tot = {k: 0.0 for k in ammo_keys}
    dry_runs = {k: 0 for k in ammo_keys}
    club_turns_tot = 0.0
    deaths_tot = 0.0
    st1_deaths_tot = 0.0
    late_deaths_tot = 0.0
    heals_needed_tot = 0.0

    for _ in range(trials):
        ammo = {k: 0 for k in ammo_keys}
        owned = {"handgun", "none"}
        if is_hunk:
            owned.update({"shotgun", "magnum"})
        dry_seen = {k: False for k in ammo_keys}

        for st in stages:
            if not is_hunk:
                if is_claire:
                    if st >= 1:
                        owned.update({"bolts", "grenade"})
                    if st >= 2:
                        owned.add("smg")
                    if st >= 5:
                        owned.add("spark")
                else:
                    if st >= 1:
                        owned.add("shotgun")
                    if st >= 2:
                        owned.update({"magnum", "smg"})
            find_mult = 1.0 if is_hunk else (ammo_find_rate * ammo_pickup_scale)
            for k in ammo_keys:
                gain = int(round(ammo_table[st].get(k, 0) * find_mult))
                ammo[k] += gain
                picked_tot[k] += gain

            bands_src = PE_RPG_STAGE_BANDS if pe_rpg_mode else STAGE_BANDS
            band = bands_src[4 if is_hunk else st]
            st_hp = PE_RPG_STAGE_HP[4 if is_hunk else st] if pe_rpg_mode else hp_scale
            st_bhp = PE_RPG_BOSS_HP[4 if is_hunk else st] if pe_rpg_mode else boss_hp_scale
            st_jdel = PE_RPG_JOIN_DELAY[4 if is_hunk else st] if pe_rpg_mode else 1.0
            for room_id, reps in fights_map[st]:
                enc = enc_by_room[room_id]
                for _rep in range(reps):
                    w = choose_campaign_weapon(enc, enemies, ammo, owned, wpn_by_ammo)
                    res = simulate_encounter(
                        enc, enemies, w, band, rules, trials=1,
                        seed=rng.randint(1, 10**9),
                        headshot_scale=headshot_scale, hp_scale=st_hp,
                        boss_hp_scale=st_bhp, attack_gap_override=attack_gap_override,
                        bystander_delay_mult=st_jdel, use_pe_offense=pe_rpg_mode,
                    )
                    turns = int(round(res["avg_turns"]))
                    if w.ammo_type == "none":
                        club_turns_tot += turns
                    else:
                        used = min(ammo[w.ammo_type], turns * w.shots)
                        ammo[w.ammo_type] -= used
                        spent_tot[w.ammo_type] += used
                        short = max(0, turns * w.shots - used)
                        if short > 0:
                            club_turns_tot += short / max(1, w.shots)
                            dry_seen[w.ammo_type] = True
                        if ammo[w.ammo_type] < w.shots:
                            dry_seen[w.ammo_type] = True
                    heals_needed_tot += res["avg_hp_lost"] / 50.0
                    if res["death_pct"] > 0:
                        deaths_tot += 1.0
                        if st == 1 and not is_hunk:
                            st1_deaths_tot += 1.0
                        else:
                            late_deaths_tot += 1.0

        for k in ammo_keys:
            rem_tot[k] += ammo[k]
            if dry_seen[k]:
                dry_runs[k] += 1

    return {
        "scenario": scenario,
        "ammo_keys": ammo_keys,
        "picked": {k: picked_tot[k] / trials for k in ammo_keys},
        "spent": {k: spent_tot[k] / trials for k in ammo_keys},
        "rem": {k: rem_tot[k] / trials for k in ammo_keys},
        "dry_pct": {k: dry_runs[k] * 100.0 / trials for k in ammo_keys},
        "club_turns": club_turns_tot / trials,
        "deaths_per_run": deaths_tot / trials,
        "st1_deaths": st1_deaths_tot / trials,
        "late_deaths": late_deaths_tot / trials,
        "heals_per_run": heals_needed_tot / trials,
    }


def simulate_campaign(enemies: dict[int, Re2Enemy], rules: Re2Rules,
                      trials: int, seed: int, headshot_scale: float = 0.0,
                      hp_scale: float = 1.0, boss_hp_scale: float = 1.0,
                      attack_gap_override: int | None = None,
                      ammo_pickup_scale: float = 1.0,
                      ammo_find_rate: float = 0.75,
                      playstyle: str = "rpg") -> dict:
    """Full Leon A Stage 1-7 campaign simulation tracking weapon pickups, ammo pools,
    dry-outs, headshots, decaps, and survival."""
    rng = random.Random(seed)
    enc_by_room = {e.room: e for e in ENCOUNTERS}
    wpn_by_ammo = {w.ammo_type: w for w in WEAPONS}
    ammo_keys = ("handgun", "shotgun", "magnum", "smg")

    picked_tot = {k: 0.0 for k in ammo_keys}
    spent_tot = {k: 0.0 for k in ammo_keys}
    rem_tot = {k: 0.0 for k in ammo_keys}
    dry_runs = {k: 0 for k in ammo_keys}
    club_turns_tot = 0.0
    deaths_tot = 0.0
    heals_needed_tot = 0.0
    stage_stats: dict[int, dict[str, float]] = {
        s: {"deaths": 0.0, "hp_lost": 0.0, "hg_spent": 0.0, "sg_spent": 0.0,
            "mg_spent": 0.0, "smg_spent": 0.0, "dry": 0.0}
        for s in range(1, 8)
    }

    for t_idx in range(trials):
        ammo = {k: 0 for k in ammo_keys}
        owned = {"handgun", "none"}
        dry_seen = {k: False for k in ammo_keys}

        for st in range(1, 8):
            # Weapon pickups unlocked in this stage
            if st >= 1:
                owned.add("shotgun")
            if st >= 2:
                owned.add("magnum")
                owned.add("smg")
            # Ammo pickups collected in this stage (scaled by find_rate & pickup_scale)
            for k in ammo_keys:
                raw = LEON_A_AMMO_BY_STAGE[st][k]
                gain = int(round(raw * ammo_find_rate * ammo_pickup_scale))
                ammo[k] += gain
                picked_tot[k] += gain

            band = STAGE_BANDS[st]
            fights_map = RPG_FIGHTS_BY_STAGE if playstyle == "rpg" else CAMPAIGN_FIGHTS_BY_STAGE
            for room_id, reps in fights_map[st]:
                enc = enc_by_room[room_id]
                for rep in range(reps):
                    w = choose_campaign_weapon(enc, enemies, ammo, owned, wpn_by_ammo)
                    res = simulate_encounter(
                        enc, enemies, w, band, rules, trials=1,
                        seed=rng.randint(1, 10**9),
                        headshot_scale=headshot_scale, hp_scale=hp_scale,
                        boss_hp_scale=boss_hp_scale, attack_gap_override=attack_gap_override,
                    )
                    turns = int(round(res["avg_turns"]))
                    if w.ammo_type == "none":
                        club_turns_tot += turns
                    else:
                        used = min(ammo[w.ammo_type], turns * w.shots)
                        ammo[w.ammo_type] -= used
                        spent_tot[w.ammo_type] += used
                        short = max(0, turns * w.shots - used)
                        if short > 0:
                            club_turns_tot += short / max(1, w.shots)
                            dry_seen[w.ammo_type] = True
                            stage_stats[st]["dry"] += 1.0
                        if ammo[w.ammo_type] < w.shots:
                            dry_seen[w.ammo_type] = True
                        if w.ammo_type == "handgun":
                            stage_stats[st]["hg_spent"] += used
                        elif w.ammo_type == "shotgun":
                            stage_stats[st]["sg_spent"] += used
                        elif w.ammo_type == "magnum":
                            stage_stats[st]["mg_spent"] += used
                        elif w.ammo_type == "smg":
                            stage_stats[st]["smg_spent"] += used

                    stage_stats[st]["hp_lost"] += res["avg_hp_lost"]
                    heals_needed_tot += res["avg_hp_lost"] / 50.0  # ~1 herb/heal per 50% HP lost
                    if res["death_pct"] > 0:
                        deaths_tot += 1.0
                        stage_stats[st]["deaths"] += 1.0

        for k in ammo_keys:
            rem_tot[k] += ammo[k]
            if dry_seen[k]:
                dry_runs[k] += 1

    return {
        "picked": {k: picked_tot[k] / trials for k in ammo_keys},
        "spent": {k: spent_tot[k] / trials for k in ammo_keys},
        "rem": {k: rem_tot[k] / trials for k in ammo_keys},
        "dry_pct": {k: dry_runs[k] * 100.0 / trials for k in ammo_keys},
        "club_turns": club_turns_tot / trials,
        "deaths_per_run": deaths_tot / trials,
        "heals_per_run": heals_needed_tot / trials,
        "stages": {
            s: {k: v / trials for k, v in d.items()} for s, d in stage_stats.items()
        },
    }


def print_campaign_report(title: str, res: dict) -> None:
    print(f"\n=== {title} ===")
    print(f"{'Ammo Type':<12} {'Picked':>8} {'Spent':>8} {'Left':>8} {'Usage%':>8} {'Dry%':>7}")
    print("-" * 57)
    for k in ("handgun", "shotgun", "magnum", "smg"):
        p = res["picked"][k]
        s = res["spent"][k]
        r = res["rem"][k]
        pct = (s / p * 100.0) if p > 0 else 0.0
        print(f"{k:<12} {p:8.1f} {s:8.1f} {r:8.1f} {pct:7.1f}% {res['dry_pct'][k]:6.1f}%")
    print(f"Summary: deaths/run={res['deaths_per_run']:.2f}, heals_needed~{res['heals_per_run']:.1f}, "
          f"fallback_club_turns={res['club_turns']:.1f}")
    print(f"{'Stage':<7} {'Deaths':>7} {'HP Lost%':>9} {'HG':>6} {'SG':>6} {'MG':>6} {'SMG':>6} {'DryEv':>6}")
    for st in range(1, 8):
        d = res["stages"][st]
        print(f"St {st:<4} {d['deaths']:7.2f} {d['hp_lost']:8.1f}% {d['hg_spent']:6.1f} "
              f"{d['sg_spent']:6.1f} {d['mg_spent']:6.1f} {d['smg_spent']:6.1f} {d['dry']:6.2f}")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--trials", type=int, default=400, help="Monte Carlo trials per encounter")
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--compare", action="store_true", help="Compare baseline vs headshot + crowding tuning proposal")
    ap.add_argument("--sweep-headshot", action="store_true", help="Sweep headshot multiplier scales")
    ap.add_argument("--campaign", action="store_true", help="Run Stage 1-7 weapon pickup & ammo economy campaign sim")
    ap.add_argument("--headshot-scale", type=float, default=0.0, help="Custom headshot scale (e.g. 1.0)")
    ap.add_argument("--hp-scale", type=float, default=1.0, help="Non-boss enemy HP multiplier")
    ap.add_argument("--boss-hp-scale", type=float, default=1.0, help="Boss HP multiplier")
    ap.add_argument("--attack-gap", type=int, default=None, help="Override global attack_gap in 60Hz ticks")
    ap.add_argument("--ammo-pickup-scale", type=float, default=1.0, help="Multiplier on RE2 ammo pickup counts")
    ap.add_argument("--ammo-find-rate", type=float, default=0.75, help="Fraction of disc ammo pickups a player finds")
    ap.add_argument("--playstyle", choices=("rpg", "re2"), default="rpg", help="RPG full-clear vs RE2 skip-heavy fight density")
    ap.add_argument("--all-scenarios", action="store_true", help="Run all 5 scenarios (Leon A/B, Claire A/B, HUNK)")
    args = ap.parse_args()

    life_map = parse_re2_life()
    rules = parse_re2_rules()
    enemies = build_enemy_table(life_map)

    if args.all_scenarios:
        for label, hs, hp_s, bhp_s, gap, pe_rpg in (
            ("BASELINE (no HS%, raw RE2 life, gap=24t)", 0.0, 1.0, 1.0, None, False),
            ("PARASITE EVE RPG (Lv 1->34 + Liberate + HS% + St1 crowd relief + stage HP)", 1.0, 1.0, 1.0, 42, True),
        ):
            print(f"\n=== ALL 5 SCENARIOS: {label} ===")
            print(f"{'Scenario':<10} {'Die/Run':>7} {'St1Die':>7} {'St2+Die':>7} {'Heals':>6} {'ClubT':>6}  Ammo Usage (spent/picked, dry%)")
            print("-" * 106)
            for sc in ("leon_a", "leon_b", "claire_a", "claire_b", "hunk"):
                r = simulate_scenario(sc, enemies, rules, args.trials, args.seed,
                                      headshot_scale=hs, hp_scale=hp_s, boss_hp_scale=bhp_s,
                                      attack_gap_override=gap,
                                      ammo_pickup_scale=args.ammo_pickup_scale,
                                      ammo_find_rate=args.ammo_find_rate,
                                      pe_rpg_mode=pe_rpg)
                ammo_s = ", ".join(
                    f"{k}:{r['spent'][k]:.0f}/{r['picked'][k]:.0f}({r['dry_pct'][k]:.0f}%d)"
                    for k in r["ammo_keys"] if r["picked"][k] > 0
                )
                print(f"{sc:<10} {r['deaths_per_run']:7.2f} {r['st1_deaths']:7.2f} {r['late_deaths']:7.2f} "
                      f"{r['heals_per_run']:6.1f} {r['club_turns']:6.1f}  {ammo_s}")
        return

    if not args.campaign:
        print_report("BASELINE (Current RE-Play: no auto-aim headshot mechanic, raw RE2 life)",
                     enemies, rules, args.trials, args.seed, headshot_scale=args.headshot_scale,
                     hp_scale=args.hp_scale, boss_hp_scale=args.boss_hp_scale,
                     attack_gap_override=args.attack_gap)

    if args.campaign:
        base_c = simulate_campaign(enemies, rules, args.trials, args.seed,
                                   headshot_scale=0.0, hp_scale=1.0, boss_hp_scale=1.0,
                                   attack_gap_override=None,
                                   ammo_pickup_scale=args.ammo_pickup_scale,
                                   ammo_find_rate=args.ammo_find_rate,
                                   playstyle=args.playstyle)
        print_campaign_report(f"CAMPAIGN BASELINE ({args.playstyle.upper()}, PE Heal + Baton, no HS%, raw RE2 life)", base_c)
        if args.compare:
            tuned_c = simulate_campaign(enemies, rules, args.trials, args.seed,
                                        headshot_scale=1.0, hp_scale=1.35, boss_hp_scale=1.65,
                                        attack_gap_override=42,
                                        ammo_pickup_scale=args.ammo_pickup_scale,
                                        ammo_find_rate=args.ammo_find_rate,
                                        playstyle=args.playstyle)
            print_campaign_report(f"CAMPAIGN TUNED ({args.playstyle.upper()}, HS%, gap=42t (0.70s), HP 1.35x / Boss 1.65x)", tuned_c)
    elif args.compare:
        print_report("PROPOSAL A (Auto-aim Headshot % enabled, current HP & crowding)",
                     enemies, rules, args.trials, args.seed, headshot_scale=1.0)
        print_report("PROPOSAL B (Headshot % + attack_gap 54t (0.90s) + HP 1.25x / Boss 2.2x)",
                     enemies, rules, args.trials, args.seed, headshot_scale=1.0,
                     hp_scale=1.25, boss_hp_scale=2.2, attack_gap_override=54)

    if args.sweep_headshot:
        print_headshot_sweep(enemies, rules, args.trials, args.seed)


if __name__ == "__main__":
    main()
