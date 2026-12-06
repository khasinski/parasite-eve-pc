"""petext/interfaces.py: a pack's printf templates. The compiler refuses what the game's
pe_format_well_formed / pe_format_compatible (mods/host/pe_localize.h) would turn away, so a
translator hears about it at build time instead of seeing English in the game.

  python -I -m unittest discover -s localization/tests
"""
import random
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from petext import gametext as gt, interfaces  # noqa: E402


def raw(text):
    return gt.encode(text, extended=True)   # the game's font: no ( ) * #


class WellFormedTest(unittest.TestCase):
    def test_whole_directives(self):
        for text in ('Junk %u (%d%%)', 'no directive', '%s  HP %u  Def %u  Kills %u', '%-3d %5.2f %lu'):
            self.assertTrue(interfaces.well_formed(text), text)

    def test_stray_or_dangerous(self):
        for text in ('100%', '%y', '% ', 'a %', '%n', '%*d', '%.*s', '%' * 3, '%d' * 17):
            self.assertFalse(interfaces.well_formed(text), text)


class CheckTest(unittest.TestCase):
    def test_matching_translation(self):
        self.assertEqual(interfaces.check('Need %u Junk (have %u)', raw('Faltan %u, tienes %u')), [])
        self.assertEqual(interfaces.check('Need %u Junk (have %u)', raw('%u / %u: 100%%')), [])

    def test_stray_percent(self):
        errors = interfaces.check('Need %u Junk (have %u)', raw('Faltan %u, tienes %u: 100%'))
        self.assertEqual(len(errors), 1)
        self.assertIn('stray', errors[0])

    def test_changed_directives(self):
        for text in ('Faltan %s', 'Faltan', 'Faltan %u %u'):
            self.assertTrue(interfaces.check('Need %u', raw(text)), text)
        self.assertTrue(interfaces.check('%s %u', raw('%u %s')))

    def test_label_with_a_plain_percent(self):
        # The English is a label, not a format (93 of the mods' labels have one): a % may stay.
        self.assertEqual(interfaces.check('Drop 90%', raw('Bot 90%')), [])

    def test_random_translations(self):
        # Whatever passes the compiler is well-formed, so the game's own check lets it through.
        rng = random.Random(20261206)
        sources = ('Need %u Junk, have %u', '%s  HP %u  Def %u  Kills %u', 'Loot: %u Junk', 'Drop: %s')
        alphabet = 'aZ %%dsuxn.-+0123456789lh'
        for _ in range(3000):
            source = rng.choice(sources)
            text = ''.join(rng.choice(alphabet) for _ in range(rng.randrange(0, 40)))
            if rng.random() < 0.5:
                text = text.replace('%', '') + source
            if not interfaces.check(source, raw(text)):
                self.assertTrue(interfaces.well_formed(text), text)
                self.assertEqual(interfaces.directives(source), interfaces.directives(text), text)


if __name__ == '__main__':
    unittest.main()
