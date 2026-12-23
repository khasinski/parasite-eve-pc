"""RE-Play's three combat presets, as RE2's game pack has them (pe_re_tuning_re2.c), played through all five RE2 scenarios.

    python3 tools/re2_preset_check.py [--trials 100] [--seed 42] [--find-rate 0.75]

The fights are tools/re2_balance_sim.py's. Aya's level comes from the EXP each preset pays (PE1's own table),
so a preset that pays too little leaves her weak. Prints what misses its target; exits 1 when something does.
A model: it orders presets and finds outliers. How a fight feels is a playtest's to say.
"""

from __future__ import annotations

import argparse
import bisect
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, replace
import random
import re
import statistics

import re2_balance_sim as sim

TUNING_C = sim.ROOT / "mods/pe_re_play/pe_re_tuning_re2.c"   # RE2's presets, in its game pack
SCENARIOS = ("leon_a", "leon_b", "claire_a", "claire_b", "hunk")

# PE1's cumulative EXP per level (levelExp), and Aya's HP and Attack at levels 0 to 34 (AyaLevelStats).
LEVEL_EXP = (0, 3, 8, 19, 28, 41, 68, 104, 142, 184, 240, 325, 428, 568, 868, 1120, 1460, 1920, 2906, 3744, 4875, 6403,
             8465, 11248, 17216, 22289, 29137, 43820, 56301, 73151, 95897, 126605, 168061, 224026, 299579)
LEVEL_HP = (45, 49, 53, 64, 67, 72, 92, 101, 107, 115, 123, 133, 174, 181, 189, 195, 203, 210, 273, 283, 296, 307, 320,
            335, 422, 437, 532, 547, 561, 573, 589, 604, 621, 671, 763, 765)
LEVEL_ATK = (30, 35, 40, 45, 55, 60, 65, 70, 75, 80, 85, 90, 120, 125, 130, 135, 140, 145, 170, 175, 180, 190, 195, 200,
             270, 290, 300, 310, 320, 325, 340, 345, 350, 370, 450, 460)
LEVEL_PE = ((1, 22), (7, 110), (13, 182), (18, 354), (23, 610), (28, 1060), (33, 1420), (35, 1504))   # linear between
WEAPON_CLASS = {"Handgun": "HANDGUN", "Shotgun": "SHOTGUN", "SMG": "SMG", "Rifle": "RIFLE", "Grenade": "GRENADE",
                "Bowgun": "BOWGUN", "Club": "CLUB"}

# From docs/RE_PLAY_BALANCE_REPORT.md and the presets' own comments: her level at the end of stages 1 to 6, and for the
# RPG preset (next to) no deaths after stage 1 and HUNK winnable. None: nothing is promised there.
LEVELS = (7, 13, 18, 23, 28, 33)
LEVEL_SLACK = 2
TARGETS = {
    "Classic RE2": {"late": None, "hunk": None, "levels": None},
    "RPG Balanced": {"late": 0.10, "hunk": 0.05, "levels": LEVELS},
    "Survival Hard": {"late": None, "hunk": None, "levels": LEVELS},
}


@dataclass(frozen=True)
class Preset:
    name: str
    hp: tuple
    boss_hp: tuple
    exp: tuple
    hearing: tuple
    ammo: float
    gap: int
    boss_cap: float
    headshot: dict
    # The build's HP cut and level band (inventory doc 13.4). This check plays PE's gun upgrades, so it leaves
    # them out; tools/re2_design_check.py plays the design and uses them.
    hp_cut: tuple = (1.0,) * 8
    expected_level: tuple = ()
    band: tuple = ()               # (width, step %, cap %), empty with no band


def parse_presets(text: str) -> list[Preset]:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    head = re.search(r"\w*presets\[PE_RE_TUNING_PRESETS\] = \{", text)
    if not head:
        raise SystemExit(f"{TUNING_C.name}: no presets table")
    text = text[head.end():].split("\n};")[0]
    out = []
    for body in re.split(r"\[PE_RE_TUNING_\w+\] = \{", text)[1:]:
        def floats(field):
            row = re.search(rf"\.{field}\s*=\s*\{{(.*?)\}}", body, re.S)[1]
            return tuple(float(v) for v in re.findall(r"([\d.]+)f", row))

        def number(field):
            return float(re.search(rf"\.{field}\s*=\s*([\d.]+)", body)[1])

        shots = {cls: tuple(int(v) for v in row.split(","))
                 for cls, row in re.findall(r"\[PE_RE_WCLASS_(\w+)\]\s*=\s*\{([^}]*)\}", body)}
        cut = floats("hp_cut") if re.search(r"\.hp_cut\s*=", body) else (1.0,) * 8
        lv = re.search(r"\.expected_level\s*=\s*\{(.*?)\}", body, re.S)
        band = tuple(int(number(f)) for f in ("band_width", "band_step_pct", "band_cap_pct")) \
            if re.search(r"\.band_step_pct\s*=", body) else ()
        out.append(Preset(re.search(r'\.preset = "([^"]+)"', body)[1], floats("hp_scale"), floats("boss_hp_scale"),
                          floats("exp_scale"), floats("hearing_scale"), number("ammo_pickup_scale"),
                          int(number("attack_gap_ticks")), number("boss_headshot_cap_pct") / 100, shots,
                          cut, tuple(int(v) for v in re.findall(r"\d+", lv[1])) if lv else (), band))
    if [p.name for p in out] != list(TARGETS) or any(len(f) != 8 for p in out for f in (p.hp, p.boss_hp, p.exp, p.hearing)):
        raise SystemExit(f"{TUNING_C.name}: the presets could not be read")
    return out


def level_of(total: float) -> int:
    return max(1, bisect.bisect_right(LEVEL_EXP, total))


def band_at(level: int, stage: int) -> sim.StageBand:
    """Aya at this level, with the gun a player has by this stage."""
    pe = LEVEL_PE[-1][1]
    for (l0, p0), (l1, p1) in zip(LEVEL_PE, LEVEL_PE[1:]):
        if l0 <= level <= l1:
            pe = round(p0 + (p1 - p0) * (level - l0) / (l1 - l0))
            break
    return replace(sim.PE_RPG_STAGE_BANDS[stage], aya_level=level, aya_atk_stat=LEVEL_ATK[level],
                   aya_max_hp=LEVEL_HP[level], aya_max_pe=pe)


def with_headshots(w: sim.WeaponProfile, preset: Preset) -> sim.WeaponProfile:
    chance, mult, _, decap = preset.headshot.get(WEAPON_CLASS.get(w.weapon_class, ""), (0, 100, 0, 0))
    return replace(w, headshot_pct=chance / 100, headshot_mult=mult / 100, decap_bonus=decap / 100 - 0.30)


def play(preset: Preset, scenario: str, trials: int, seed: int, find_rate: float) -> dict:
    enemies, rules, rng = sim.build_enemy_table(sim.parse_re2_life()), sim.parse_re2_rules(), random.Random(seed)
    rooms = {e.room: e for e in sim.ENCOUNTERS}
    guns = {w.ammo_type: with_headshots(w, preset) for w in sim.WEAPONS}
    fights = sim.SCENARIO_FIGHTS[scenario]
    hunk, claire = scenario == "hunk", scenario.startswith("claire")
    if hunk:
        table, unlocks = sim.HUNK_AMMO_BY_STAGE, {}
    elif claire:
        table, unlocks = sim.CLAIRE_AMMO_BY_STAGE, {1: {"bolts", "grenade"}, 2: {"smg"}, 5: {"spark"}}
    else:
        table, unlocks = sim.LEON_A_AMMO_BY_STAGE, {1: {"shotgun"}, 2: {"magnum", "smg"}}
    st1 = late = heals = club = 0.0
    levels, boss_s, spent, found, dry = {st: [] for st in fights}, [], {}, {}, {}
    for _ in range(trials):
        ammo, ran_dry = {}, set()
        owned = {"handgun", "none"} | ({"shotgun", "magnum"} if hunk else set())
        # the simulator's assumption for HUNK: he starts as strong as a player is by the sewers
        total = float(LEVEL_EXP[(23 if TARGETS[preset.name]["levels"] else 13) - 1]) if hunk else 0.0
        for st in sorted(fights):
            owned |= unlocks.get(st, set())
            for k, n in table[st].items():
                gain = n if hunk else round(n * find_rate * preset.ammo)
                ammo[k] = ammo.get(k, 0) + gain
                found[k] = found.get(k, 0) + gain
            for room, times in fights[st]:
                enc = rooms[room]
                at = (enc.stage if hunk else st) - 1          # the game counts stages from 0
                for _ in range(times):
                    gun = sim.choose_campaign_weapon(enc, enemies, ammo, owned, guns)
                    r = sim.simulate_encounter(
                        enc, enemies, gun, band_at(level_of(total), at + 1), rules, 1, rng.randint(1, 10**9),
                        headshot_scale=1.0, hp_scale=preset.hp[at], boss_hp_scale=preset.boss_hp[at],
                        attack_gap_override=preset.gap or None, bystander_delay_mult=preset.hearing[at] ** -1.25,
                        use_pe_offense=True, boss_cap=preset.boss_cap)
                    turns = round(r["avg_turns"])
                    if gun.ammo_type == "none":
                        club += turns
                    else:
                        used = min(ammo[gun.ammo_type], turns * gun.shots)
                        ammo[gun.ammo_type] -= used
                        spent[gun.ammo_type] = spent.get(gun.ammo_type, 0) + used
                        if ammo[gun.ammo_type] < gun.shots:
                            ran_dry.add(gun.ammo_type)
                    heals += r["avg_hp_lost"] / 50.0
                    if any(enemies[em].boss for em in enc.initial_foes):
                        boss_s.append(r["avg_s"])
                    if r["death_pct"]:
                        if st == 1 and not hunk:
                            st1 += 1
                        else:
                            late += 1
                    # a lost fight is fought again and won: its EXP comes either way
                    total += sum(max(1, round(min(999, max(5, enemies[em].hp // 6)) * preset.exp[at]))
                                 for em in enc.initial_foes + enc.bystanders)
            levels[st].append(level_of(total))
        for k in ran_dry:
            dry[k] = dry.get(k, 0) + 1
    return {"st1": st1 / trials, "late": late / trials, "heals": heals / trials, "club": club / trials,
            "boss_s": statistics.mean(boss_s), "levels": [round(statistics.mean(levels[st])) for st in sorted(levels)],
            "ammo": {k: (spent.get(k, 0) / trials, found[k] / trials, dry.get(k, 0) * 100 / trials) for k in found if found[k]}}


def misses(preset: Preset, scenario: str, r: dict) -> list[str]:
    want, hunk, out = TARGETS[preset.name], scenario == "hunk", []
    most = want["hunk" if hunk else "late"]
    if most is not None and r["late"] > most:
        out.append(f"{'deaths' if hunk else 'later deaths'} {r['late']:.2f} a run, at most {most:.2f}")
    if want["levels"] and not hunk:
        out += [f"level {got} after stage {i + 1}, not {aim}" for i, (got, aim) in enumerate(zip(r["levels"], want["levels"]))
                if abs(got - aim) > LEVEL_SLACK]
    return out


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--trials", type=int, default=100)
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--find-rate", type=float, default=0.75, help="share of the disc's ammo a player finds")
    args = ap.parse_args()
    presets = parse_presets(TUNING_C.read_text(encoding="utf-8"))
    with ProcessPoolExecutor(max_workers=6) as pool:
        runs = {(p.name, sc): pool.submit(play, p, sc, args.trials, args.seed, args.find_rate)
                for p in presets for sc in SCENARIOS}
        done = {k: f.result() for k, f in runs.items()}
    missed = 0
    for p in presets:
        print(f"\n=== {p.name} ===")
        print(f"{'Scenario':<9} {'St1Die':>6} {'Later':>6} {'Heals':>6} {'ClubT':>6} {'Boss s':>6}  {'Level by stage':<21} Ammo spent/found (dry%)")
        for sc in SCENARIOS:
            r = done[p.name, sc]
            ammo = " ".join(f"{k}:{a:.0f}/{b:.0f}({c:.0f}%)" for k, (a, b, c) in r["ammo"].items())
            print(f"{sc:<9} {r['st1']:6.2f} {r['late']:6.2f} {r['heals']:6.1f} {r['club']:6.1f} {r['boss_s']:6.1f}  "
                  f"{'/'.join(map(str, r['levels'])):<21} {ammo}")
            for note in misses(p, sc, r):
                print(f"          MISSED: {note}")
                missed += 1
    print(f"\n{missed} target(s) missed")
    raise SystemExit(1 if missed else 0)


if __name__ == "__main__":
    main()
