"""RE-Play's three presets played with the inventory and drops design (Dec 22, 2026), not just as built.

    python3 tools/re2_design_check.py [--trials 200] [--seed 42] [--find-rate 0.75] [--detail]
                                      [--baton-check]

What the design adds on top of tools/re2_preset_check.py (the presets as pe_re_tuning_re2.c has them):

  no PE upgrades   no workbench, Tools or Mod Permits, so Aya's guns get no "+" from PE's upgrade items
  rare bullets     the only drop: a few rounds about one kill in 30 (Survival Hard half as often, Classic none),
                   through the carry cap like a pickup
  carry cap        each ammo type holds RE2's one-slot amount (Item_max) times the preset; a pickup over it
                   stays behind and is fetched at the next stage (a trip back to the room or the box)
  melee            the baton makes no gunfire noise, so a room's bystanders don't join; its strength is a
                   preset value (baton_scale)
  RE2 gun parts    Leon only: Handgun Parts (needs Leon's handgun from the first box), Magnum Parts, Shotgun
                   Parts each make that gun's custom version, a step stronger on the same ammo
  RE2 blows        a fixed share of Aya's max HP whatever her level or armor (the simulator already does this)
  BP upgrades      optional (--bp-attack, --bp-baton): gun and baton Attack points Aya buys with BP by each
                   stage's end, in place of the upgrades; how much BP RE2 kills pay isn't in the repo yet (a disc
                   row asks for it)
  level band       optional: each preset expects a level per stage (the middle of it, as the build can't see
                   how far in she is); below the band enemy HP drops a little. Only the lower half is built
                   (Chris, doc 13.4): no HP rise above it and no catch-up EXP
  HP cut           the build's enemy HP cut for the PE gun upgrades BP doesn't buy back (pe_re_tuning_re2.c
                   hp_cut) is played by default; --compensate works it out again from --bp-attack

Three play styles: "fight" clears every room with guns, "melee" clears every room but takes small zombie
groups with the baton, "avoid" plays RE2's way and fights only bosses and rooms that block the way.

A model, like the simulator it builds on: it orders choices and finds outliers. Where the design leaves a
value open (drop rate, cap, baton, band, how strong a custom gun is, which stage a part lies in), the value
here is a starting point marked as such, and a playtest has the last word.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, field, replace
import random
import statistics

import re2_balance_sim as sim
import re2_preset_check as pc

STYLES = ("fight", "melee", "avoid")
MAIN = ("leon_a", "leon_b", "claire_a", "claire_b")

# RE2's one-slot amount per ammo type (ST_SUB04.C Item_data_tbl, first field): the pack's carry cap before the
# preset multiplies it. Handgun 0x14, shells 0x15, magnum 0x16, grenades 0x18-0x1A, SMG 0x1B, spark 0x1C, bolts 0x1D.
RE2_ITEM_MAX = {"handgun": 250, "shotgun": 250, "magnum": 250, "grenade": 250, "smg": 100, "spark": 100, "bolts": 240}

# The rare drop's rounds, per ammo type (a handful; mostly handgun). Starting points, set with this tool.
DROP_ROUNDS = {"handgun": (5, 8), "shotgun": (2, 3), "magnum": (1, 2), "grenade": (1, 2), "bolts": (3, 5),
               "smg": (10, 15), "spark": (10, 10)}
DROP_HANDGUN_SHARE = 0.7

# RE2 gun parts (Leon only). Stage each lies in: an assumption until a disc run confirms it (a playtest row in
# docs/RE_PLAY_PLAYTEST.md). How much stronger a custom gun is: the design says "a step stronger", 25-30% here.
PARTS_STAGE = {"handgun": 2, "magnum": 4, "shotgun": 6}
CUSTOM_DAMAGE = {"handgun": 1.25, "magnum": 1.30, "shotgun": 1.25}
CUSTOM_SHOTGUN_AOE = 0.3

ZOMBIES = {0x10, 0x11, 0x1F}
STREET_ROOMS = {"1-00", "1-03"}       # an avoider runs past the opening crowds


@dataclass(frozen=True)
class Band:
    width: int               # levels either side of the expected level that change nothing
    up_step: float           # enemy HP added per level above the band
    up_cap: float
    down_step: float         # enemy HP taken off per level below the band
    down_cap: float
    catchup_step: float      # EXP bonus per level below the band
    catchup_cap: float


@dataclass(frozen=True)
class Design:
    pe_upgrades: bool = False
    drop_per_kill: float = 0.0
    cap_mult: float | None = None        # None: no carry cap
    baton_scale: float = 1.0
    parts: bool = True
    take_box_handgun: bool = True
    band: Band | None = None
    bp_attack: tuple = ()                # gun Attack points bought with BP by the end of each stage (none by default)
    bp_baton: tuple = ()                 # baton Attack points bought with BP by the end of each stage (melee upgrades)


# The design's values per preset (doc sections 5.3, 11.2, 11.3, 11.5 and 12.3). Starting points.
DESIGNS = {
    "Classic RE2": Design(drop_per_kill=0.0, cap_mult=1.0, baton_scale=1.0),
    "RPG Balanced": Design(drop_per_kill=1 / 30, cap_mult=2.0, baton_scale=1.0),
    "Survival Hard": Design(drop_per_kill=1 / 60, cap_mult=1.0, baton_scale=0.8),
}
# The lower half only (Chris, doc 13.4): HP drops below the band, nothing above it, no catch-up EXP. The game's
# values are pe_re_tuning_re2.c band_width/band_step_pct/band_cap_pct; a test keeps the two the same.
BANDS = {
    "Classic RE2": None,
    "RPG Balanced": Band(width=3, up_step=0.0, up_cap=0.0, down_step=0.05, down_cap=0.25, catchup_step=0.0,
                         catchup_cap=0.0),
    "Survival Hard": Band(width=2, up_step=0.0, up_cap=0.0, down_step=0.04, down_cap=0.15, catchup_step=0.0,
                          catchup_cap=0.0),
}


def route(scenario: str, style: str) -> dict[int, tuple[tuple[str, int], ...]]:
    """The rooms fought per stage. "avoid": every boss fight, other rooms once a stage, the street run past."""
    fights = sim.SCENARIO_FIGHTS[scenario]
    if style != "avoid" or scenario == "hunk":
        return fights
    enemies = sim.build_enemy_table(sim.parse_re2_life())
    rooms = {e.room: e for e in sim.ENCOUNTERS}
    out = {}
    for st, rows in fights.items():
        kept = []
        for room, times in rows:
            if any(enemies[em].boss for em in rooms[room].initial_foes):
                kept.append((room, times))
            elif room not in STREET_ROOMS:
                kept.append((room, 1))
        out[st] = tuple(kept)
    return out


def melee_room(enc: sim.RoomEncounter) -> bool:
    """A small zombie group the melee style takes with the baton (no gunfire, so bystanders stay away)."""
    foes = enc.initial_foes + enc.bystanders
    return len(foes) <= 3 and all(em in ZOMBIES for em in foes)


def expected_level(preset: str, stage: int, done: float) -> float | None:
    """The level the preset expects partway (done 0..1) through a 1-based stage."""
    levels = pc.TARGETS[preset]["levels"]
    if not levels:
        return None
    start = 1 if stage == 1 else levels[min(stage - 2, len(levels) - 1)]
    end = levels[min(stage - 1, len(levels) - 1)]
    return start + (end - start) * done


def band_effect(band: Band | None, level: int, expect: float | None) -> tuple[float, float]:
    """(enemy HP multiplier, EXP multiplier) for Aya's level against the expected level."""
    if band is None or expect is None:
        return 1.0, 1.0
    over, under = level - (expect + band.width), (expect - band.width) - level
    if over > 0:
        return 1.0 + min(band.up_cap, band.up_step * over), 1.0
    if under > 0:
        return 1.0 - min(band.down_cap, band.down_step * under), 1.0 + min(band.catchup_cap, band.catchup_step * under)
    return 1.0, 1.0


def add_ammo(ammo: dict, bank: dict, kind: str, n: int, cap: int | None) -> int:
    """Take n rounds through the carry cap: a pickup that doesn't fit whole stays behind. Returns rounds taken."""
    if n <= 0:
        return 0
    if cap is not None and ammo.get(kind, 0) + n > cap:
        bank[kind] = bank.get(kind, 0) + n
        return 0
    ammo[kind] = ammo.get(kind, 0) + n
    return n


def refill(ammo: dict, bank: dict, caps: dict) -> None:
    """A trip back: fetch what was left behind, as far as the cap allows (left-behind rounds come whole or not)."""
    for kind, n in list(bank.items()):
        cap = caps.get(kind)
        room = n if cap is None else max(0, cap - ammo.get(kind, 0))
        take = min(n, room)
        ammo[kind] = ammo.get(kind, 0) + take
        bank[kind] = n - take


@dataclass
class Tally:
    st1: float = 0.0
    late: float = 0.0
    boss_lost: float = 0.0
    heals: float = 0.0
    club: float = 0.0
    drops: float = 0.0
    behind: float = 0.0
    fights: float = 0.0
    boss_s: list = field(default_factory=list)
    levels: dict = field(default_factory=dict)
    spent: dict = field(default_factory=dict)
    found: dict = field(default_factory=dict)
    dry: dict = field(default_factory=dict)
    lost: dict = field(default_factory=dict)


def play(preset: pc.Preset, design: Design, scenario: str, style: str, trials: int, seed: int,
         find_rate: float) -> dict:
    enemies, rules, rng = sim.build_enemy_table(sim.parse_re2_life()), sim.parse_re2_rules(), random.Random(seed)
    rooms = {e.room: e for e in sim.ENCOUNTERS}
    base_guns = {w.ammo_type: pc.with_headshots(w, preset) for w in sim.WEAPONS}
    fights = route(scenario, style)
    hunk, claire = scenario == "hunk", scenario.startswith("claire")
    leon = not hunk and not claire
    if hunk:
        table, unlocks = sim.HUNK_AMMO_BY_STAGE, {}
    elif claire:
        table, unlocks = sim.CLAIRE_AMMO_BY_STAGE, {1: {"bolts", "grenade"}, 2: {"smg"}, 5: {"spark"}}
    else:
        table, unlocks = sim.LEON_A_AMMO_BY_STAGE, {1: {"shotgun"}, 2: {"magnum", "smg"}}
    caps = {k: round(v * design.cap_mult) for k, v in RE2_ITEM_MAX.items()} if design.cap_mult else {}
    t = Tally(levels={st: [] for st in fights})
    for _ in range(trials):
        ammo, bank, ran_dry, customs = {}, {}, set(), set()
        owned = {"handgun", "none"} | ({"shotgun", "magnum"} if hunk else set())
        total = float(pc.LEVEL_EXP[(23 if pc.TARGETS[preset.name]["levels"] else 13) - 1]) if hunk else 0.0
        for st in sorted(fights):
            owned |= unlocks.get(st, set())
            refill(ammo, bank, caps)
            for k, n in table[st].items():
                gain = n if hunk else round(n * find_rate * preset.ammo)
                t.found[k] = t.found.get(k, 0) + gain
                add_ammo(ammo, bank, k, gain, caps.get(k))
            if leon and design.parts:
                for gun, at in PARTS_STAGE.items():
                    if st >= at and (gun != "handgun" or design.take_box_handgun):
                        customs.add(gun)
            guns = dict(base_guns)
            for gun in customs:
                w = guns[gun]
                guns[gun] = replace(w, base_atk=round(w.base_atk * CUSTOM_DAMAGE[gun]),
                                    aoe_targets=w.aoe_targets + (CUSTOM_SHOTGUN_AOE if gun == "shotgun" else 0.0))
            club = guns["none"]
            guns["none"] = replace(club, base_atk=max(1, round(club.base_atk * design.baton_scale)))
            plan = [(room, n) for room, times in fights[st] for n in range(times)]
            for i, (room, _) in enumerate(plan):
                enc = rooms[room]
                at = (enc.stage if hunk else st) - 1
                level = pc.level_of(total)
                # the middle of the stage, as the build does (pe_re_tuning_expected_level)
                hp_mult, exp_mult = band_effect(design.band, level, None if hunk else
                                                expected_level(preset.name, st, 0.5))
                if style == "melee" and melee_room(enc):
                    gun = guns["none"]
                else:
                    gun = sim.choose_campaign_weapon(enc, enemies, ammo, owned, guns)
                band = pc.band_at(level, at + 1)
                if not design.pe_upgrades:
                    pts = design.bp_baton if gun.ammo_type == "none" else design.bp_attack
                    band = replace(band, gun_plus=pts[min(at, len(pts) - 1)] if pts else 0)
                r = sim.simulate_encounter(
                    enc, enemies, gun, band, rules, 1, rng.randint(1, 10**9),
                    headshot_scale=1.0, hp_scale=preset.hp[at] * hp_mult, boss_hp_scale=preset.boss_hp[at] * hp_mult,
                    attack_gap_override=preset.gap or None, bystander_delay_mult=preset.hearing[at] ** -1.25,
                    use_pe_offense=True, boss_cap=preset.boss_cap)
                t.fights += 1
                turns = round(r["avg_turns"])
                if gun.ammo_type == "none":
                    t.club += turns
                else:
                    used = min(ammo.get(gun.ammo_type, 0), turns * gun.shots)
                    ammo[gun.ammo_type] -= used
                    t.spent[gun.ammo_type] = t.spent.get(gun.ammo_type, 0) + used
                    if ammo[gun.ammo_type] < gun.shots:
                        ran_dry.add(gun.ammo_type)
                t.heals += r["avg_hp_lost"] / 50.0
                boss = any(enemies[em].boss for em in enc.initial_foes)
                if boss:
                    t.boss_s.append(r["avg_s"])
                if r["death_pct"]:
                    t.lost[room] = t.lost.get(room, 0) + 1
                    if st == 1 and not hunk:
                        t.st1 += 1
                    else:
                        t.late += 1
                    if boss:
                        t.boss_lost += 1
                # a lost fight is fought again and won: its EXP and kills come either way
                foes = enc.initial_foes + (enc.bystanders if gun.ammo_type != "none" else ())
                total += sum(max(1, round(min(999, max(5, enemies[em].hp // 6)) * preset.exp[at] * exp_mult))
                             for em in foes)
                for _ in foes:
                    if design.drop_per_kill and rng.random() < design.drop_per_kill:
                        kinds = [k for k in owned if k not in ("none", "handgun") and k in DROP_ROUNDS]
                        kind = "handgun" if not kinds or rng.random() < DROP_HANDGUN_SHARE else rng.choice(sorted(kinds))
                        lo, hi = DROP_ROUNDS[kind]
                        n = rng.randint(lo, hi)
                        took = add_ammo(ammo, {}, kind, n, caps.get(kind))   # a full type gets nothing
                        t.drops += took
                        t.found[kind] = t.found.get(kind, 0) + took
            t.levels[st].append(pc.level_of(total))
        t.behind += sum(bank.values())
        for k in ran_dry:
            t.dry[k] = t.dry.get(k, 0) + 1
    n = trials
    return {"st1": t.st1 / n, "late": t.late / n, "boss_lost": t.boss_lost / n, "heals": t.heals / n,
            "club": t.club / n, "drops": t.drops / n, "behind": t.behind / n, "fights": t.fights / n,
            "boss_s": statistics.mean(t.boss_s) if t.boss_s else 0.0,
            "levels": [round(statistics.mean(t.levels[st])) for st in sorted(t.levels)],
            "lost": {k: v / n for k, v in sorted(t.lost.items(), key=lambda kv: -kv[1])},
            "ammo": {k: (t.spent.get(k, 0) / n, t.found[k] / n, t.dry.get(k, 0) * 100 / n) for k in t.found if t.found[k]}}


def upgrade_compensation(stages: int = 8, bp: tuple = ()) -> tuple[float, ...]:
    """Per stage, the share of a handgun shot left once PE's gun upgrades are gone (no workbench, no Tools), at the
    level RPG Balanced expects. Enemy HP times this keeps fights as long as the presets were tuned for. With bp (gun
    Attack points bought by each stage's end), the cut only covers what BP doesn't: "a bit of both"."""
    w = next(x for x in sim.WEAPONS if x.ammo_type == "handgun")
    levels = pc.TARGETS["RPG Balanced"]["levels"]
    out = []
    for st in range(1, stages + 1):
        b = pc.band_at(levels[min(st, len(levels)) - 1] if st <= len(levels) else levels[-1] + 1, min(st, 7))
        base = b.aya_atk_stat / 5 + w.base_atk
        bought = min(bp[min(st, len(bp)) - 1], b.gun_plus) if bp else 0
        out.append(round((base + bought) / (base + b.gun_plus), 2))
    return tuple(out)


def with_hp_cut(p: pc.Preset) -> pc.Preset:
    """The preset with the build's own HP cut (pe_re_tuning_re2.c hp_cut), as the game plays it."""
    return replace(p, hp=tuple(round(h * k, 2) for h, k in zip(p.hp, p.hp_cut)),
                   boss_hp=tuple(round(h * k, 2) for h, k in zip(p.boss_hp, p.hp_cut)))


def compensate(p: pc.Preset, bp: tuple = ()) -> pc.Preset:
    """A preset with enemy HP lowered to make up for the PE gun upgrades the design removes (Classic stays). With bp,
    only the part BP gun Attack points don't make up."""
    if p.name == "Classic RE2":
        return p
    f = upgrade_compensation(len(p.hp), bp)
    return replace(p, hp=tuple(round(h * k, 2) for h, k in zip(p.hp, f)),
                   boss_hp=tuple(round(h * k, 2) for h, k in zip(p.boss_hp, f)))


def baton_check(presets: list[pc.Preset], trials: int, seed: int, pts: tuple = ()) -> None:
    """The baton against one zombie (should be fair on RPG Balanced) and against each boss (should stay slow)."""
    enemies, rules = sim.build_enemy_table(sim.parse_re2_life()), sim.parse_re2_rules()
    club = next(w for w in sim.WEAPONS if w.ammo_type == "none")
    lone = sim.RoomEncounter("lone", "one zombie", 1, (0x10,), (), 99.0)
    print(f"\n=== Baton check: one zombie, and each boss, baton Attack points {pts or 'none'} ===")
    for p in presets:
        d = DESIGNS[p.name]
        w = replace(pc.with_headshots(club, p), base_atk=max(1, round(club.base_atk * d.baton_scale)))
        row = []
        for st, lvl in zip(range(1, 8), (pc.TARGETS["RPG Balanced"]["levels"] + (34,))):
            band = replace(pc.band_at(lvl, st), gun_plus=pts[min(st, len(pts)) - 1] if pts else 0)
            r = sim.simulate_encounter(lone, enemies, w, band, rules, trials, seed, headshot_scale=1.0,
                                       hp_scale=p.hp[st - 1], attack_gap_override=p.gap or None, use_pe_heal=False,
                                       boss_cap=p.boss_cap)
            row.append(f"St{st} {r['avg_s']:4.1f}s {r['avg_hp_lost']:3.0f}%")
        print(f"{p.name:<14} lone zombie (time, HP lost, no healing): " + "  ".join(row))
        bosses = []
        for enc in sim.ENCOUNTERS:
            if any(enemies[em].boss for em in enc.initial_foes):
                lvl = (pc.TARGETS["RPG Balanced"]["levels"] + (34,))[enc.stage - 1]
                band = replace(pc.band_at(lvl, enc.stage), gun_plus=pts[min(enc.stage, len(pts)) - 1] if pts else 0)
                r = sim.simulate_encounter(enc, enemies, w, band, rules, trials, seed, headshot_scale=1.0,
                                           hp_scale=p.hp[enc.stage - 1], boss_hp_scale=p.boss_hp[enc.stage - 1],
                                           attack_gap_override=p.gap or None, boss_cap=p.boss_cap)
                bosses.append(f"{enc.room} {r['avg_s']:3.0f}s/{r['death_pct']:3.0f}%")
        print(f"{'':<14} baton-only boss (time/deaths): " + "  ".join(bosses))


def summarise(rows: list[dict]) -> dict:
    keys = ("st1", "late", "boss_lost", "heals", "club", "drops", "behind", "fights", "boss_s")
    out = {k: statistics.mean(r[k] for r in rows) for k in keys}
    out["late_worst"] = max(r["late"] for r in rows)
    out["levels"] = [round(statistics.mean(lv)) for lv in zip(*(r["levels"] for r in rows))]
    hg = [r["ammo"].get("handgun", (0, 1, 0)) for r in rows]
    out["hg_spent"] = statistics.mean(a for a, _, _ in hg)
    out["hg_found"] = statistics.mean(b for _, b, _ in hg)
    out["hg_dry"] = statistics.mean(c for _, _, c in hg)
    lost = {}
    for r in rows:
        for k, v in r["lost"].items():
            lost[k] = lost.get(k, 0) + v / len(rows)
    out["lost"] = sorted(lost.items(), key=lambda kv: -kv[1])[:4]
    return out


def lost_text(s: dict) -> str:
    return " ".join(f"{room} {v:.2f}" for room, v in s["lost"] if v >= 0.05)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--trials", type=int, default=200)
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--find-rate", type=float, default=0.75, help="share of the disc's ammo a player finds")
    ap.add_argument("--detail", action="store_true", help="a row per scenario, not the average of Leon and Claire")
    ap.add_argument("--hp-scale", type=float, default=1.0,
                    help="try every preset with enemy HP times this (a tuning probe; the presets stay as built)")
    ap.add_argument("--compensate", action="store_true",
                    help="try RPG Balanced and Survival Hard with enemy HP lowered for the missing PE gun upgrades "
                         "(with --bp-attack, only for what BP doesn't buy)")
    ap.add_argument("--bp-attack", default="",
                    help="gun Attack points Aya buys with BP by the end of each stage, e.g. 2,5,9,14,20,27,32")
    ap.add_argument("--bp-baton", default="",
                    help="baton Attack points Aya buys with BP by the end of each stage (melee upgrades)")
    ap.add_argument("--baton-check", action="store_true", help="also time the baton against a zombie and each boss")
    args = ap.parse_args()
    presets = pc.parse_presets(pc.TUNING_C.read_text(encoding="utf-8"))
    base = list(presets)                          # with PE's upgrades, as before the design: no HP cut
    bp_attack = tuple(int(x) for x in args.bp_attack.split(",") if x)
    if args.compensate:
        presets = [compensate(p, bp_attack) for p in presets]
        print("Enemy HP times, per stage,", upgrade_compensation(bp=bp_attack))
    else:
        presets = [with_hp_cut(p) for p in presets]
        print("Enemy HP times, per stage (the build's hp_cut),", presets[1].hp_cut if len(presets) > 1 else ())
    if args.hp_scale != 1.0:
        presets = [replace(p, hp=tuple(h * args.hp_scale for h in p.hp),
                           boss_hp=tuple(h * args.hp_scale for h in p.boss_hp)) if p.name != "Classic RE2" else p
                   for p in presets]
    jobs = {}
    with ProcessPoolExecutor(max_workers=6) as pool:
        for p in presets:
            for style in STYLES:
                for banded in (False, True):
                    if banded and BANDS[p.name] is None:
                        continue
                    d = replace(DESIGNS[p.name], band=BANDS[p.name] if banded else None,
                                bp_attack=tuple(int(x) for x in args.bp_attack.split(",") if x),
                                bp_baton=tuple(int(x) for x in args.bp_baton.split(",") if x))
                    for sc in MAIN + ("hunk",):
                        if sc == "hunk" and (style != "fight" or banded):
                            continue
                        jobs[p.name, style, banded, sc] = pool.submit(play, p, d, sc, style, args.trials, args.seed,
                                                                      args.find_rate)
        # the presets as built (PE upgrades on, no drops, no cap, no parts), for comparison
        built = {(p.name, sc): pool.submit(play, p, Design(pe_upgrades=True, parts=False), sc, "fight", args.trials,
                                           args.seed, args.find_rate) for p in base for sc in MAIN}
        done = {k: f.result() for k, f in jobs.items()}
        built = {k: f.result() for k, f in built.items()}
    for p in presets:
        print(f"\n=== {p.name} ===")
        print(f"{'Style':<7} {'Band':<4} {'Fights':>6} {'St1Die':>6} {'Later':>6} {'Worst':>6} {'BossL':>5} {'Heals':>5} "
              f"{'Baton':>5} {'Drops':>5} {'Behind':>6} {'HG spent/found':>15} {'HGdry':>5}  Level by stage / rooms lost most")
        b = summarise([built[p.name, sc] for sc in MAIN])
        print(f"{'built':<7} {'-':<4} {b['fights']:6.0f} {b['st1']:6.2f} {b['late']:6.2f} {b['late_worst']:6.2f} "
              f"{b['boss_lost']:5.2f} {b['heals']:5.1f} {b['club']:5.0f} {b['drops']:5.0f} {b['behind']:6.0f} "
              f"{b['hg_spent']:7.0f}/{b['hg_found']:<7.0f} {b['hg_dry']:5.0f}  {'/'.join(map(str, b['levels']))}  {lost_text(b)}")
        for style in STYLES:
            for banded in (False, True):
                rows = [done[k] for k in done if k[:3] == (p.name, style, banded) and k[3] != "hunk"]
                if not rows:
                    continue
                s = summarise(rows)
                print(f"{style:<7} {'on' if banded else 'off':<4} {s['fights']:6.0f} {s['st1']:6.2f} {s['late']:6.2f} "
                      f"{s['late_worst']:6.2f} {s['boss_lost']:5.2f} {s['heals']:5.1f} {s['club']:5.0f} {s['drops']:5.0f} "
                      f"{s['behind']:6.0f} {s['hg_spent']:7.0f}/{s['hg_found']:<7.0f} {s['hg_dry']:5.0f}  "
                      f"{'/'.join(map(str, s['levels']))}  {lost_text(s)}")
                if args.detail:
                    for sc in MAIN:
                        r = done[p.name, style, banded, sc]
                        ammo = " ".join(f"{k}:{a:.0f}/{b2:.0f}({c:.0f}%)" for k, (a, b2, c) in r["ammo"].items())
                        print(f"   {sc:<9} later {r['late']:.2f} boss lost {r['boss_lost']:.2f} levels "
                              f"{'/'.join(map(str, r['levels']))}  {ammo}")
        h = done[p.name, "fight", False, "hunk"]
        ammo = " ".join(f"{k}:{a:.0f}/{b2:.0f}({c:.0f}%)" for k, (a, b2, c) in h["ammo"].items())
        print(f"HUNK: deaths {h['late']:.2f} a run, {ammo}")
    if args.baton_check:
        baton_check(presets, max(50, args.trials // 2), args.seed,
                    tuple(int(x) for x in args.bp_baton.split(",") if x))


if __name__ == "__main__":
    main()
