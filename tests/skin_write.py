"""Production writer: faults, process death at every publish, restart and reader lock."""
import json
import os
import pathlib
import subprocess
import sys
import tempfile

binary = str(pathlib.Path(sys.argv[1]).resolve())
prefix = json.loads(os.environ.get('PE_TEST_RUNNER', '[]'))
def command(directory, *args):
    path = str(directory)
    if os.environ.get('PE_TEST_WINDOWS_PATHS'):
        path = 'Z:' + path.replace('/', '\\')
    return [*prefix, binary, path, *args]
names = ['texture.bin', 'rooms.bin', 'meta.bin', *[f'day{i}.bin' for i in range(1, 9)], 'model.bin']
def check(directory, old, committed):
    for i, name in enumerate(names):
        p = directory / name
        want = b'NEW' if committed else (b'OLD' if i in old else None)
        assert (p.read_bytes() if p.exists() else None) == want, (name, old, committed)
    assert not (directory / '.pe-skin.txn').exists(), 'Journal cleanup incomplete'

with tempfile.TemporaryDirectory() as root:
    root = pathlib.Path(root)
    faults = root / 'faults'
    faults.mkdir()
    subprocess.run(command(faults), check=True)
    for old in [set(range(12)), set(), {0, 3, 11}]:
        for crash in range(1, 15):  # READY, 12 payloads, COMMIT
            with tempfile.TemporaryDirectory(dir=root) as temp:
                directory = pathlib.Path(temp)
                for i in old:
                    (directory / names[i]).write_bytes(b'OLD')
                result = subprocess.run(command(temp, '--crash', str(crash)))
                assert result.returncode == 77, (crash, result.returncode)
                subprocess.run(command(temp, '--recover'), check=True)
                check(directory, old, crash == 14)
    for crash in range(1, 13):  # recovery may itself die after any restored file
        with tempfile.TemporaryDirectory(dir=root) as temp:
            directory = pathlib.Path(temp)
            for name in names:
                (directory / name).write_bytes(b'OLD')
            assert subprocess.run(command(temp, '--crash', '2')).returncode == 77
            assert subprocess.run(command(temp, '--recover-crash', str(crash))).returncode == 77
            subprocess.run(command(temp, '--recover'), check=True)
            check(directory, set(range(12)), False)
    with tempfile.TemporaryDirectory(dir=root) as temp:
        directory = pathlib.Path(temp)
        for name in names:
            (directory / name).write_bytes(b'OLD')
        assert subprocess.run(command(temp, '--crash', '2')).returncode == 77
        marker = directory / '.pe-skin.txn/ready'
        original = marker.read_text()
        marker.write_text(original.replace('fff ', 'ffe '))
        assert subprocess.run(command(temp, '--recover')).returncode == 1
        assert (directory / 'model.bin').read_bytes() == b'OLD'  # no guessed deletion
        assert (directory / '.pe-skin.txn/11.old').read_bytes() == b'OLD'
        marker.write_text(original)
        subprocess.run(command(temp, '--recover'), check=True)
        check(directory, set(range(12)), False)
    for mode, count, committed in [('--write-crash', 27, False), ('--remove-crash', 41, True)]:
        for crash in range(1, count + 1):
            with tempfile.TemporaryDirectory(dir=root) as temp:
                directory = pathlib.Path(temp)
                for name in names:
                    (directory / name).write_bytes(b'OLD')
                assert subprocess.run(command(temp, mode, str(crash))).returncode == 77, (mode, crash)
                subprocess.run(command(temp, '--recover'), check=True)
                check(directory, set(range(12)), committed)
    with tempfile.TemporaryDirectory(dir=root) as temp:
        holder = subprocess.Popen(command(temp, '--hold-lock'), stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        try:
            assert holder.stdout.readline().strip() == 'LOCKED'
            assert subprocess.run(command(temp, '--write')).returncode == 1
        finally:
            holder.stdin.close()
            assert holder.wait(timeout=10) == 0
        subprocess.run(command(temp, '--write'), check=True)
print('Skin transaction: 42 publish, 12 recovery, 27 staging-write and 41 cleanup crashes; cross-process lock passed')
