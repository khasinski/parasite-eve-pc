"""The Better AI audit only registers steering points that the enemy's script can run."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from better_ai_audit import Instr, reachable_words

IMM, LOCAL = 0, 1


def script(*rows):
    """(word, opcode, args, modes) rows, as walk() would return them."""
    return [Instr(0, word * 2, op, args, modes) for word, op, args, modes in rows]


def switch(assign, case=5):
    """Set L18, then `switch (L18) { case N: spawn 60 }`; the routine at 60 is the one in question."""
    return script(
        (0, *assign),
        (10, 29, (18, case, 40), (LOCAL, IMM, IMM)),
        (20, 18, (60,), (IMM,)),
        (40, 32, (), ()),
        (60, 226, (19, 21, 8, 90, 23), (1, 1, 0, 0, 1)),
        (80, 32, (), ()),
    )


class Reachability(unittest.TestCase):
    def test_case_whose_value_is_never_set(self):   # the Bat's unused retreat
        self.assertEqual(reachable_words(switch((10, (18, 4), (LOCAL, IMM)))), {0, 10, 40})

    def test_case_whose_value_is_set(self):
        self.assertIn(60, reachable_words(switch((10, (18, 5), (LOCAL, IMM)))))

    def test_variables_start_at_zero(self):
        self.assertIn(60, reachable_words(switch((10, (18, 4), (LOCAL, IMM)), case=0)))

    def test_variable_set_from_another_value(self):
        self.assertIn(60, reachable_words(switch((10, (18, 7), (LOCAL, LOCAL)))))

    def test_variable_an_opcode_may_write(self):
        self.assertIn(60, reachable_words(switch((26, (18, 0, 8), (LOCAL, IMM, IMM)))))

    def test_routine_nothing_starts(self):
        words = reachable_words(script((0, 32, (), ()), (10, 226, (), ()), (20, 32, (), ())))
        self.assertEqual(words, {0})

    def test_contact_routine(self):
        self.assertIn(20, reachable_words(script(
            (0, 20, (2, 20), (IMM, IMM)), (10, 32, (), ()), (20, 32, (), ()))))

    def test_computed_address_keeps_everything(self):
        self.assertIn(20, reachable_words(script(
            (0, 18, (3,), (LOCAL,)), (10, 32, (), ()), (20, 32, (), ()))))


if __name__ == "__main__":
    unittest.main()
