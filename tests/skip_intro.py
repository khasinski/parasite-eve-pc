"""--skip-intro on Disc 1: the title comes up at once, and is the title seen after the movie.

  python skip_intro.py GAME.exe

Set PE_TEST_DISC; otherwise this asset test is skipped (77). Headless, in a temporary folder.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

START = 8


def frame(game, disc, work, name, limit, *options):
    """The picture shown at vblank `limit`."""
    picture = work / f'{name}.ppm'
    env = dict(os.environ, SDL_AUDIO_DRIVER='dummy', PSYZ_AUDIO_CLOCK='video', PE_CONFIG_HOME=str(work))
    subprocess.run([game, '--disc', disc, '--headless', '--frame-limit', str(limit), '--dump-frame', str(picture),
                    *options], cwd=work, env=env, check=True, stdout=subprocess.DEVNULL, timeout=300)
    return picture.read_bytes()


def main():
    disc = os.environ.get('PE_TEST_DISC')
    if not disc:
        print('SKIP: set PE_TEST_DISC')
        return 77
    game = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix='pe-skip-intro-') as folder:
        work = Path(folder)
        # START stops the movie after the publisher logo; the title has faded in by 1500.
        title = frame(game, disc, work, 'title', 1500, '--pad-at', f'400:{START}', '--pad-at', '410:0',
                      '--pad-at', f'800:{START}', '--pad-at', '810:0')
        if frame(game, disc, work, 'intro', 300) == title:
            raise SystemExit('FAIL: the title is up at vblank 300 without the option')
        if frame(game, disc, work, 'skipped', 300, '--skip-intro') != title:
            raise SystemExit('FAIL: --skip-intro does not show the title at vblank 300')
        # Left idle, the title gives way to the movie as before.
        if frame(game, disc, work, 'idle', 4000, '--skip-intro') == title:
            raise SystemExit('FAIL: the idle title no longer plays the movie')
    print('PASS: --skip-intro starts at the title')
    return 0


if __name__ == '__main__':
    sys.exit(main())
