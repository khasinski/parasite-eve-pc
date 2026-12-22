"""Regression checks for the offline attack contact screening and trace matching."""
import contextlib
import io
import json
from pathlib import Path
import tempfile
import unittest

from re_play_animation_audit import classify, check_trace


class AnimationAuditTests(unittest.TestCase):
    def test_hunter_contact(self):
        # Values measured from the user's Hunter Beta PS1 pack in the prior fix.
        row = dict(status="attack", move="4", frames="39", fps="30", hit="20", marked="0", marks="0",
                   contact="0", front="753", best_frame="21", best_contact="597", top="-955",
                   bottom="-534", range="874", radius="280", advance="0", role_overlap="0")
        priority, flags = classify(row)
        self.assertEqual(priority, "high")
        self.assertIn("outside_standing_contact", flags)
        self.assertIn("stronger_contact_at_other_frame", flags)
        row.update(hit="21", contact="597", front="597", top="-778", bottom="-276", range="717")
        self.assertEqual(classify(row), ("ok", []))

    def test_body_touch(self):
        # The moth's flight (EM3A.C): it hits on frame 0 of 4 by flying into Aya, so the pose
        # screen would call it a no-windup hit; a source touch blow is reported as such instead.
        row = dict(status="attack", move="4", frames="4", fps="30", hit="0", marked="0", marks="0",
                   contact="-1", front="900", best_frame="2", best_contact="400", top="-1200",
                   bottom="-300", range="900", radius="300", advance="0", role_overlap="0")
        self.assertEqual(classify(row)[0], "high")
        row["status"] = "body_touch"
        self.assertEqual(classify(row), ("ok", ["source_body_touch"]))

    def test_named_clips(self):
        # Each named clip says what the source plays it for; only a blow whose frames lie past its
        # clip's end, and a clip nobody has looked at, stay flagged.
        for status, flag in (("named_travel", "source_travel"), ("named_after_kill", "source_after_kill"),
                             ("named_death", "source_death"), ("named_blow", "source_window"),
                             ("runtime_spawn", "room_spawn")):
            self.assertEqual(classify(dict(status=status)), ("ok", [flag]))
        self.assertEqual(classify(dict(status="named_blow_outside")), ("high", ["window_outside_clip"]))
        self.assertEqual(classify(dict(status="named_unsaid")), ("review", ["named_unsaid"]))
        self.assertEqual(classify(dict(status="named_missing")), ("review", ["named_missing"]))
        self.assertEqual(classify(dict(status="runtime_clip"))[0], "review")
        self.assertEqual(classify(dict(status="mount_unplaced")), ("review", ["mount_unplaced"]))

    def test_trace_pairs_native_frames(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            (run / "config").mkdir()
            (run / "ctl").mkdir()
            (run / "config/pe_mods.log").write_text(
                "pe_enemy_import: battle: Hunter impact lunge frame 21 (battle frame 804)\n", encoding="utf-8")
            events = [dict(event="hp_loss_admitted", source=1, frame=10428, battle_frame=804, before=45, loss=22),
                      dict(event="action_mode", type=0, mode=3, frame=10428, battle_frame=804)]
            trace = run / "ctl/battle.jsonl"
            trace.write_text("\n".join(map(json.dumps, events)), encoding="utf-8")
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                self.assertEqual(check_trace(run), 1)
            self.assertIn("'matched': 1", output.getvalue())
            events[1]["frame"] += 1
            trace.write_text("\n".join(map(json.dumps, events)), encoding="utf-8")
            with contextlib.redirect_stdout(output):
                check_trace(run)
            self.assertIn("hurt_missing_or_guarded", output.getvalue())
            # Two foes can land on the same battle frame. Their native slots
            # identify each independent HP event in the extended impact log.
            (run / "config/pe_mods.log").write_text(
                "battle: Hunter impact lunge frame 21 (battle frame 804, slot 0)\n"
                "battle: Zombie impact bite frame 17 (battle frame 804, slot 1)\n", encoding="utf-8")
            events[0]["attacker_slot"] = 0
            events[1]["frame"] = 10428
            events.append(dict(events[0], attacker_slot=1, loss=4))
            trace.write_text("\n".join(map(json.dumps, events)), encoding="utf-8")
            with contextlib.redirect_stdout(output):
                self.assertEqual(check_trace(run), 2)
            self.assertIn("'matched': 2", output.getvalue())


if __name__ == "__main__":
    unittest.main()
