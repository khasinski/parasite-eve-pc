"""Real-disc test of an imported enemy (mods/pe_enemy_import): F1 > PE Enhancements > Debug > Fights with Imported enemy set
to a pack. The imported enemy joins the battle as an enemy of its own (a new actor with its own
battle record and its own fight logic); nothing of the room is replaced.

A New Game is played to the first free field (as enemy_import_fights.py), Aya goes to level 30 and
God mode keeps her up, and the picker starts M075's Bear fight with the pack's enemy.
  alone   Room's enemies "Sent away": the battle's only enemy is the imported one (its own actor
          type, the pack's HP); its model is drawn every frame and its texture is loaded (texture=),
          but not into the game's own VRAM.
          Aya waits: it walks to her (the distance shrinks), its time bar fills, it attacks and its
          blow lands through the game's enemy-hit path (Aya loses HP: the game's damage from the
          pack's attack power). Then Aya shoots: its HP goes down, it plays its hurt animation,
          then its death animation; the battle is won, the picker says "won", the status
          "beaten", and the texture is released.
  with    Room's enemies "Fight too": the Bear and the imported enemy are both in the battle, the
          imported one standing apart; Aya runs away, the picker says "ran away" and the imported
          enemy is gone with the battle ("left behind").
  late    M118 (Giant Dogman), Room's enemies "Sent away", with a slow player: the battle opens on
          a story line that waits for a button. Aya waits past the mod's opening limit: the
          imported enemy joins, but the Dogman stays (the opening's scene uses it; sent away
          mid-scene, the scene never ended and neither did the battle). Pressed through, the clock
          runs, the Dogman goes, Aya beats the imported enemy and the battle is won.
Evidence (frames as PPM and VRAM, the battle trace) is kept in the work folder.

Needs PE_TEST_DISC (USA Disc 1) and PE_TEST_ENEMY_PACK: a pack folder built from the player's own
files (the enemy importer's build_enemy_pack.py). Either missing: skipped (77).
"""
import json
import os
import shutil
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import enemy_import_fights as F   # noqa: E402

AREA, FIGHT, MAP = 1, 10, '75'     # Day 2 Central Park, M075: Bear
LATE_AREA, LATE_FIGHT, LATE_MAP = 2, 8, '118'   # Day 3 museum, M118: Giant Dogman, opens on a story line
LATE_WAIT = 2400                   # vblanks on the opening line: past the mod's PE_OPEN_LIMIT (900 battle frames)
TEST_HP = 100
REACH = 900                        # the pack's longest attack reach (read from enemy.json)
FOE_TYPE = 0xEE                    # the imported enemy's actor type
HAS_SOUNDS = False                 # the pack lists sounds and its walk or attacks mark sound frames: they play


def status(game):
    """The picker's Imported status row as a dict (hp, anim, frames, tris, seen, hits, damage, dist...)."""
    text = game.picker()['Imported status']
    out = {'text': text}
    for part in text.split():
        if '=' in part:
            k, v = part.split('=', 1)
            out[k] = v
    out['seen'] = set(out.get('seen', '').split('+')) - {''}
    return out


def num(st, key):
    try:
        return int(st.get(key, '-1').split('/')[0])
    except ValueError:
        return -1


def texture_in(vram, rows):
    """Whether the texture's first full, not blank rows are anywhere in the game's VRAM."""
    data = Path(vram).read_bytes()
    busy = [row for row in rows if len(set(row)) > 8][:4]
    return any(row in data for row in busy)


def wait_joined(game, limit=3000):
    """The battle state once the imported enemy is in it."""
    end = game.vblank + limit
    while game.vblank < end:
        b = game.battle()
        if b['active'] and any(e['type'] == FOE_TYPE for e in b['enemies']):
            return b
        game.adv(10)
    raise F.Failed(f'the imported enemy never joined: {game.picker()}')


def part_alone(game, work, rows, tex_w, tex_h):
    game.ask("ini-set PE Enhancements/Debug/Fights/Room's enemies 1")
    F.start_fight(game, AREA, FIGHT)
    F.check(F.wait_battle(game) is not None, 'alone: the M075 battle did not start')
    F.check(game.room()['map'] == MAP, f'alone: the battle is not in M{MAP}: {game.room()}')
    wait_joined(game)
    game.adv(10)
    b = game.battle()
    types = [e['type'] for e in b['enemies']]
    F.check(types == [FOE_TYPE], f"alone: the room's enemies are still there: {b['enemies']}")
    F.check(b['enemies'][0]['max_hp'] == TEST_HP, f"alone: HP {b['enemies'][0]['max_hp']}, not the pack's {TEST_HP}")
    game.adv(30)
    game.raw(f'capture {work / "appears"}')
    st = status(game)
    F.check(num(st, 'tris') > 0 and num(st, 'frames') > 0, f'alone: not drawn: {st["text"]}')
    F.check(st.get('texture') == 'loaded', f'alone: the pack texture is not loaded: {st["text"]}')
    F.check(not texture_in(work / 'appears.vram', rows), "alone: the pack texture is in the game's VRAM")
    first_dist = num(st, 'dist')
    print(f'alone: joined: {st["text"]}', flush=True)

    # Aya waits: it comes to her and its blow lands
    end, min_dist, captured = game.vblank + 6000, first_dist, False
    while game.vblank < end:
        st = status(game)
        if num(st, 'dist') >= 0:
            min_dist = min(min_dist, num(st, 'dist'))
        if not captured and st.get('anim') == 'attack':
            game.adv(20)
            game.raw(f'capture {work / "attack"}')
            captured = True
        if num(st, 'hits') >= 1 and num(st, 'damage') > 0:
            break
        game.adv(20)
    st = status(game)
    print(f'alone: came from {first_dist} to {min_dist}: {st["text"]}', flush=True)
    F.check('walk' in st['seen'], f'alone: it never walked: {st["text"]}')
    F.check(min_dist < first_dist - 100 or first_dist <= REACH, f'alone: it never came to Aya: {st["text"]}')
    F.check('attack' in st['seen'], f'alone: it never attacked: {st["text"]}')
    F.check(num(st, 'hits') >= 1, f'alone: no blow landed: {st["text"]}')
    F.check(num(st, 'damage') > 0, f'alone: its blow took no HP: {st["text"]}')
    if HAS_SOUNDS:
        F.check(num(st, 'sounds') > 0, f'alone: none of its sound frames played: {st["text"]}')

    # Aya shoots until it is beaten
    hp_seen, shots, seen, end = [TEST_HP], 0, set(), game.vblank + 40000
    while game.vblank < end:
        b = game.battle()
        if not b['active']:
            break
        ours = [e for e in b['enemies'] if e['type'] == FOE_TYPE]
        if ours:
            hp_seen.append(ours[0]['hp'])
        st = status(game)
        seen |= st['seen']
        if 'die' in st['seen'] and not (work / 'dies.ppm').exists():
            game.adv(15)
            game.raw(f'capture {work / "dies"}')
        if b['player']['atb'] >= 9000:
            game.press(F.CROSS, 20)
            game.press(F.CROSS, 90)
            shots += 1
            if shots == 2:
                game.raw(f'capture {work / "shot"}')
        else:
            game.adv(30)
    print(f'alone: {shots} attacks by Aya, its HP {TEST_HP} -> {min(hp_seen)}, seen {sorted(seen)}', flush=True)
    F.check(min(hp_seen) < TEST_HP, 'alone: Aya never hurt it')
    F.check('hurt' in seen, 'alone: no hurt animation')
    F.check('die' in seen, 'alone: no death animation')
    F.wait_home(game)
    last = game.picker()['Last fight']
    text = game.picker()['Imported status']
    print(f'alone: {last}; {text}', flush=True)
    F.check(last.endswith(': won'), f'alone: Last fight is {last!r}')
    F.check('beaten (beaten 1 of 1)' in text, f'alone: Imported status says {text!r}')
    game.raw(f'capture {work / "after"}')
    log = (game.config / 'pe_mods.log').read_text(encoding='utf-8', errors='replace')
    F.check('texture released' in log, 'alone: the texture was not given back')


def shoot_until_over(game, limit=40000):
    """Aya attacks whenever her time bar is full until the battle is over; once the imported enemy
    is down, the button goes on through what the room shows after (M118: a story line)."""
    end = game.vblank + limit
    while game.vblank < end:
        b = game.battle()
        if not b['active']:
            return
        if 'die' in status(game)['seen']:
            game.press(F.CROSS, 60)
        elif b['player']['atb'] >= 9000:
            game.press(F.CROSS, 20)
            game.press(F.CROSS, 90)
        else:
            game.adv(30)
    raise F.Failed(f'the battle never ended by vblank {game.vblank}: {status(game)["text"]}')


def part_late(game, work):
    game.ask("ini-set PE Enhancements/Debug/Fights/Room's enemies 1")
    F.start_fight(game, LATE_AREA, LATE_FIGHT)
    F.check(F.wait_battle(game) is not None, 'late: the M118 battle did not start')
    F.check(game.room()['map'] == LATE_MAP, f'late: the battle is not in M{LATE_MAP}: {game.room()}')
    game.adv(LATE_WAIT)
    b = game.battle()
    types = [e['type'] for e in b['enemies']]
    F.check(FOE_TYPE in types, f'late: the imported enemy did not join during the opening: {status(game)["text"]}')
    F.check(any(t != FOE_TYPE for t in types), f'late: the Dogman was sent away mid-scene: {b["enemies"]}')
    F.check(b['player']['atb'] == 0, f"late: the clock runs before the opening line was pressed: {b['player']}")
    game.raw(f'capture {work / "late-opening"}')
    end = game.vblank + 3000
    while game.vblank < end and game.battle()['player']['atb'] == 0:
        game.press(F.CROSS, 60)
    F.check(game.battle()['player']['atb'] > 0, 'late: the clock never ran after the opening line')
    game.adv(30)
    types = [e['type'] for e in game.battle()['enemies']]
    F.check(types == [FOE_TYPE], f"late: the room's enemies did not go when the clock ran: {types}")
    shoot_until_over(game)
    F.wait_home(game)
    last = game.picker()['Last fight']
    text = game.picker()['Imported status']
    print(f'late: {last}; {text}', flush=True)
    F.check(last.endswith(': won'), f'late: Last fight is {last!r}')
    F.check('beaten (beaten 1 of 1)' in text, f'late: Imported status says {text!r}')


def part_with(game, work):
    game.ask("ini-set PE Enhancements/Debug/Fights/Room's enemies 0")
    F.start_fight(game, AREA, FIGHT)
    F.check(F.wait_battle(game) is not None, 'with: the M075 battle did not start')
    wait_joined(game)
    game.adv(30)
    b = game.battle()
    ours = [e for e in b['enemies'] if e['type'] == FOE_TYPE]
    room = [e for e in b['enemies'] if e['type'] != FOE_TYPE]
    F.check(len(ours) == 1 and room, f"with: the room's enemies and the imported one should both fight: {b['enemies']}")
    gap = min(((ours[0]['position'][0] - r['position'][0]) ** 2 + (ours[0]['position'][2] - r['position'][2]) ** 2) ** 0.5
              / 65536 for r in room)
    game.raw(f'capture {work / "with"}')
    print(f'with: room enemies {[(e["id"], e["hp"]) for e in room]}, imported {ours[0]["hp"]} HP, {gap:.0f} apart', flush=True)
    F.check(gap > 300, f'with: the imported enemy stands inside a room enemy ({gap:.0f} apart)')
    F.escape(game)
    F.wait_home(game)
    last = game.picker()['Last fight']
    text = game.picker()['Imported status']
    print(f'with: {last}; {text}', flush=True)
    F.check(last.endswith(': ran away'), f'with: Last fight is {last!r}')
    F.check('left behind' in text, f'with: Imported status says {text!r}')


def run(exe, disc, pack, work):
    tex = (pack / 'texture.bin').read_bytes()
    tex_w, tex_h, pals = struct.unpack_from('<3H', tex, 6)
    pixels = tex[12 + 512 * pals:]
    rows = [pixels[y * tex_w:(y + 1) * tex_w] for y in range(tex_h)]
    spec = json.loads((pack / 'enemy.json').read_text())
    global HAS_SOUNDS, REACH
    HAS_SOUNDS = bool(spec.get('sounds')) and sound_frames(pack, spec)
    REACH = max([a.get('range', 0) for a in spec.get('attacks', [])] or [REACH])

    def setup(config):
        dst = config / 'pe_enemies' / 'test-enemy'
        shutil.copytree(pack, dst)
        (dst / 'enemy.json').write_text(json.dumps(dict(spec, hp=TEST_HP)))

    game = F.Game(exe, disc, work / 'fight', ini='Cheats/God mode=1\nCheats/Infinite ammo and PE=1\n', limit=F.FIELD + 120000, setup=setup)
    try:
        game.ask('set-stat level 30')
        game.ask('trace on')
        game.ask('ini-set PE Enhancements/Debug/Fights/Imported enemy 1')
        part_alone(game, work, rows, tex_w, tex_h)
        part_with(game, work)
        part_late(game, work)
        losses = []
        trace = game.ctl / 'battle.jsonl'
        for line in (trace.read_text().splitlines() if trace.exists() else []):
            e = json.loads(line)
            if e.get('event') == 'hp_loss_admitted' and e.get('source') == 1:
                losses.append(e['loss'])
        print(f"Aya's HP losses to enemy blows (trace): {losses}")
    finally:
        game.quit()


def sound_frames(pack, spec):
    """Whether the walk or an attack (the moves this test sees) marks a sound frame (PEEA v2 events)."""
    names = [spec['anims'].get('walk')] + [spec['anims'].get(a['anim']) for a in spec.get('attacks', [])]
    for name in filter(None, names):
        data = (pack / name).read_bytes()
        version, bones, frames = struct.unpack_from('<3H', data, 4)
        if version < 2:
            continue
        at = 12 + frames * (3 + 3 * bones) * 2
        if any(e & 0xff for e in struct.unpack_from(f'<{frames}H', data, at)):
            return True
    return False


def main():
    exe, work = Path(sys.argv[1]), Path(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp())
    disc, pack = os.getenv('PE_TEST_DISC'), os.getenv('PE_TEST_ENEMY_PACK')
    if not disc or not Path(disc).exists() or not pack or not (Path(pack) / 'enemy.json').exists():
        print('PE_TEST_DISC or PE_TEST_ENEMY_PACK is not set: skipped')
        return 77
    work.mkdir(parents=True, exist_ok=True)
    try:
        run(exe, disc, Path(pack), work)
    except F.Failed as error:
        print(f'FAILED: {error}')
        return 1
    print('ok')
    return 0


if __name__ == '__main__':
    sys.exit(main())
