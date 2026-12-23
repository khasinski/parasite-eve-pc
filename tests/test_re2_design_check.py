"""tools/re2_design_check.py models the inventory and drops design the way the design doc says (no disc needed)."""
import os
import sys
import unittest
from dataclasses import replace

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools"))
import re2_balance_sim as sim  # noqa: E402
import re2_design_check as d  # noqa: E402
import re2_preset_check as pc  # noqa: E402


def presets():
    return {p.name: p for p in pc.parse_presets(pc.TUNING_C.read_text(encoding="utf-8"))}


class Presets(unittest.TestCase):
    def test_presets_read_from_re2_game_pack(self):
        # the game-pack move once broke this parse; every design preset must be found in the C table
        found = presets()
        self.assertEqual(set(found), set(d.DESIGNS))
        self.assertEqual(found["Classic RE2"].hp[0], 1.0)

    def test_classic_gets_no_drops_and_no_band(self):
        self.assertEqual(d.DESIGNS["Classic RE2"].drop_per_kill, 0)
        self.assertIsNone(d.BANDS["Classic RE2"])
        r = d.play(presets()["Classic RE2"], d.DESIGNS["Classic RE2"], "leon_a", "fight", 3, 1, 0.75)
        self.assertEqual(r["drops"], 0)

    def test_rpg_drops_are_rare(self):
        r = d.play(presets()["RPG Balanced"], d.DESIGNS["RPG Balanced"], "leon_a", "fight", 10, 1, 0.75)
        self.assertGreater(r["drops"], 0)
        found = sum(f for _, f, _ in r["ammo"].values())
        self.assertLess(r["drops"], 0.1 * found)


class Cap(unittest.TestCase):
    def test_sim_cap_matches_the_game(self):
        # the C side (pe_re_tuning_re2.c ammo_cap_slots, generated Item_max) and the sim must agree
        import re
        tuning = pc.TUNING_C.read_text(encoding="utf-8")
        slots = {m.group(1): int(re.search(r"\.ammo_cap_slots = (\d+)", m.group(2)).group(1))
                 for m in re.finditer(r'\.preset = "([^"]+)"(.*?)(?=\.preset = "|\Z)', tuning, re.S)}
        for name, design in d.DESIGNS.items():
            self.assertEqual(slots[name], design.cap_mult, name)
        header = (pc.TUNING_C.parent / "pe_re2_decomp.h").read_text(encoding="utf-8")
        body = re.search(r"#define PE_RE2_ITEM_MAX \{(.*?)\}", header, re.S).group(1)
        item_max = [int(v) for v in re.findall(r"\d+", body)]
        ids = {"handgun": 0x14, "shotgun": 0x15, "magnum": 0x16, "grenade": 0x18, "smg": 0x1B, "spark": 0x1C, "bolts": 0x1D}
        for kind, item in ids.items():
            self.assertEqual(item_max[item], d.RE2_ITEM_MAX[kind], kind)

    def test_sim_baton_matches_the_game(self):
        # pe_re_tuning_re2.c melee_attack is the sim's club Attack times baton_scale, preset by preset
        import re
        tuning = pc.TUNING_C.read_text(encoding="utf-8")
        attack = {m.group(1): int(re.search(r"\.melee_attack = (\d+)", m.group(2)).group(1))
                  for m in re.finditer(r'\.preset = "([^"]+)"(.*?)(?=\.preset = "|\Z)', tuning, re.S)}
        club = next(w for w in d.sim.WEAPONS if w.ammo_type == "none")
        for name, design in d.DESIGNS.items():
            self.assertEqual(attack[name], max(1, round(club.base_atk * design.baton_scale)), name)

    def test_pickup_over_the_cap_stays_behind_whole(self):
        ammo, bank = {"handgun": 245}, {}
        self.assertEqual(d.add_ammo(ammo, bank, "handgun", 15, 250), 0)
        self.assertEqual((ammo["handgun"], bank["handgun"]), (245, 15))
        self.assertEqual(d.add_ammo(ammo, bank, "handgun", 5, 250), 5)
        self.assertEqual(d.add_ammo(ammo, bank, "handgun", 15, None), 15)

    def test_trip_back_fetches_up_to_the_cap(self):
        ammo, bank = {"handgun": 200}, {"handgun": 90}
        d.refill(ammo, bank, {"handgun": 250})
        self.assertEqual((ammo["handgun"], bank["handgun"]), (250, 40))

    def test_tight_cap_leaves_rounds_behind(self):
        p = presets()["Classic RE2"]
        tight = d.play(p, d.DESIGNS["Classic RE2"], "leon_a", "melee", 3, 1, 0.75)
        loose = d.play(p, replace(d.DESIGNS["Classic RE2"], cap_mult=None), "leon_a", "melee", 3, 1, 0.75)
        self.assertGreater(tight["behind"], 0)
        self.assertEqual(loose["behind"], 0)


class Band(unittest.TestCase):
    band = d.BANDS["RPG Balanced"]

    def test_inside_the_band_changes_nothing(self):
        self.assertEqual(d.band_effect(self.band, 13, 13.0), (1.0, 1.0))
        self.assertEqual(d.band_effect(self.band, 16, 13.0), (1.0, 1.0))
        self.assertEqual(d.band_effect(None, 1, 30.0), (1.0, 1.0))

    def test_lower_half_only(self):
        # Chris chose the band's lower half (doc 13.4): HP drops below it, nothing rises above, no catch-up EXP
        self.assertEqual(d.band_effect(self.band, 40, 13.0), (1.0, 1.0))
        hp, exp = d.band_effect(self.band, 6, 13.0)
        self.assertLess(hp, 1.0)
        self.assertEqual(exp, 1.0)
        self.assertGreaterEqual(d.band_effect(self.band, 1, 40.0)[0], 1.0 - self.band.down_cap)

    def test_game_band_matches_the_sim(self):
        # pe_re_tuning_re2.c band_width/band_step_pct/band_cap_pct and expected_level against BANDS and LEVELS
        levels = pc.TARGETS["RPG Balanced"]["levels"]
        for name, p in presets().items():
            band = d.BANDS[name]
            if band is None:
                self.assertEqual((p.band, p.expected_level), ((), ()), name)
                continue
            self.assertEqual(p.band, (band.width, round(band.down_step * 100), round(band.down_cap * 100)), name)
            self.assertEqual(p.expected_level, tuple(levels[min(i, len(levels) - 1)] for i in range(8)), name)

    def test_game_hp_cut_is_the_half_bp_compensation(self):
        # pe_re_tuning_re2.c hp_cut is upgrade_compensation with BP buying half the gap (doc 13.4); Classic none
        want = d.upgrade_compensation(bp=(2, 5, 9, 14, 20, 27, 32))
        ps = presets()
        self.assertEqual(ps["Classic RE2"].hp_cut, (1.0,) * 8)
        self.assertEqual(ps["RPG Balanced"].hp_cut, want)
        self.assertEqual(ps["Survival Hard"].hp_cut, want)
        self.assertEqual(d.with_hp_cut(ps["Classic RE2"]), ps["Classic RE2"])
        self.assertLess(d.with_hp_cut(ps["RPG Balanced"]).boss_hp[5], ps["RPG Balanced"].boss_hp[5])

    def test_expected_level_follows_the_preset(self):
        self.assertIsNone(d.expected_level("Classic RE2", 3, 0.5))
        self.assertEqual(d.expected_level("RPG Balanced", 2, 1.0), pc.TARGETS["RPG Balanced"]["levels"][1])


class Styles(unittest.TestCase):
    def test_avoid_route_has_fewer_fights_and_keeps_bosses(self):
        enemies = sim.build_enemy_table(sim.parse_re2_life())
        rooms = {e.room: e for e in sim.ENCOUNTERS}
        full, avoid = d.route("leon_a", "fight"), d.route("leon_a", "avoid")
        count = lambda r: sum(n for rows in r.values() for _, n in rows)  # noqa: E731
        self.assertLess(count(avoid), count(full))
        bosses = lambda r: sorted(room for rows in r.values() for room, _ in rows  # noqa: E731
                                  if any(enemies[em].boss for em in rooms[room].initial_foes))
        self.assertEqual(bosses(avoid), bosses(full))

    def test_melee_saves_ammo(self):
        p = presets()["RPG Balanced"]
        gun = d.play(p, d.DESIGNS["RPG Balanced"], "leon_a", "fight", 3, 1, 0.75)
        club = d.play(p, d.DESIGNS["RPG Balanced"], "leon_a", "melee", 3, 1, 0.75)
        self.assertEqual(gun["club"], 0)
        self.assertGreater(club["club"], 0)
        self.assertLess(club["ammo"]["handgun"][0], gun["ammo"]["handgun"][0])


class Parts(unittest.TestCase):
    def test_parts_only_help_leon(self):
        p, base = presets()["RPG Balanced"], d.DESIGNS["RPG Balanced"]
        for sc, helps in (("leon_a", True), ("claire_a", False)):
            with_parts = d.play(p, base, sc, "fight", 4, 7, 0.75)
            without = d.play(p, replace(base, parts=False), sc, "fight", 4, 7, 0.75)
            if helps:
                self.assertNotEqual(with_parts, without)
            else:
                self.assertEqual(with_parts, without)

    def test_bp_points_go_to_the_weapon_they_were_bought_for(self):
        p, base = presets()["RPG Balanced"], d.DESIGNS["RPG Balanced"]
        plain = d.play(p, base, "leon_a", "fight", 3, 5, 0.75)
        baton = d.play(p, replace(base, bp_baton=(30,)), "leon_a", "fight", 3, 5, 0.75)
        guns = d.play(p, replace(base, bp_attack=(30,)), "leon_a", "fight", 3, 5, 0.75)
        self.assertEqual(plain, baton)          # the fight style never swings the baton
        self.assertLess(guns["ammo"]["handgun"][0], plain["ammo"]["handgun"][0])
        melee = d.play(p, base, "leon_a", "melee", 3, 5, 0.75)
        strong = d.play(p, replace(base, bp_baton=(30,)), "leon_a", "melee", 3, 5, 0.75)
        self.assertLess(strong["club"], melee["club"])

    def test_bp_shrinks_the_hp_cut(self):
        full, half = d.upgrade_compensation(), d.upgrade_compensation(bp=(2, 5, 9, 14, 20, 27, 32))
        self.assertTrue(all(f <= h <= 1.0 for f, h in zip(full, half)))
        self.assertLess(full[3], half[3])
        self.assertEqual(d.upgrade_compensation(bp=(999,) * 8), (1.0,) * 8)

    def test_compensation_lowers_rpg_hp_and_keeps_classic(self):
        f = d.upgrade_compensation()
        self.assertTrue(all(0 < k <= 1 for k in f))
        self.assertEqual(list(f), sorted(f, reverse=True))
        ps = presets()
        self.assertEqual(d.compensate(ps["Classic RE2"]), ps["Classic RE2"])
        self.assertLess(d.compensate(ps["RPG Balanced"]).hp[3], ps["RPG Balanced"].hp[3])


if __name__ == "__main__":
    unittest.main()
