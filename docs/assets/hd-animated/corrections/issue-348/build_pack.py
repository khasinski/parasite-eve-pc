"""Pack 0.5.3, step 2: add smooth cut-outs of the police car to M058 and M374 (issue #348).

Usage: build_pack.py BASE CUT OUTPUT
BASE is the output of issue-395/build_pack.py, CUT the last output of hd_matte.py (see README).
Only the two car atlases, their markers, two underlays and the manifest differ from BASE.
"""
import hashlib, json, shutil, struct, subprocess, sys
from pathlib import Path
from PIL import Image

base, cut, out = map(Path, sys.argv[1:4])
sha = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
assert not out.exists(), 'output must be a new folder'
m = json.loads((base / 'manifest.json').read_text())
assert m['version'] == '0.5.3' and 'correction_m228' in m
shutil.copytree(base, out)


def encode(key, e, native):
    """Split hd_matte.py's RGBA picture into the pack's lossy WebP (exact alpha) and its PNG reference."""
    with Image.open(cut / f'{key}.png') as image:
        w, h = image.size
        top = image.crop((0, 0, w, h // 2)).convert('RGBA')
        bottom = image.crop((0, h // 2, w, h)).convert('RGBA')
    tmp, target, ref = out / f'{key}.source.png', out / f'{key}.webp', out / f'{key}.ref.png'
    top.save(tmp)
    target.unlink(missing_ok=True)
    subprocess.run(['cwebp', '-quiet', '-q', '95', '-m', '6', '-exact', str(tmp), '-o', str(target)], check=True)
    tmp.unlink()
    if native:                                    # the original picture stays byte identical
        assert Image.open(ref).convert('RGB').tobytes() == bottom.convert('RGB').tobytes(), key
    else:
        bottom.save(ref)
    rgba = Image.open(target).convert('RGBA')
    assert rgba.getchannel('A').tobytes() == top.getchannel('A').tobytes()
    e.update(file=target.name, atlas_sha256=sha(target), reference_file=ref.name, reference_sha256=sha(ref),
             pixel_sha256=hashlib.sha256(rgba.tobytes() + Image.open(ref).convert('RGBA').tobytes()).hexdigest(),
             compressed_bytes=target.stat().st_size + ref.stat().st_size)


for room, key, geometry in (('M058', 'e1ac3ba432e2c84f', 'efee8d9c81b626df'),
                            ('M374', '7fac83254138a51a', '58c2ad6bbf54487a')):
    e = next(a for a in m['atlases'] if a['key'] == key)
    assert e['room'] == room
    e['source_atlas_sha256'] = sha(cut / f'{key}.png')
    encode(key, e, True)
    side = cut / f'{geometry}-under.bin'
    under = '%016x' % struct.unpack_from('<IIQ', side.read_bytes(), 8)[2]
    record = {'key': under, 'room': room, 'group': 0, 'presentation': 'underlay'}
    encode(under, record, False)
    m['atlases'].append(record)
    for name in (f'{key}-matte.bin', side.name):
        shutil.copyfile(cut / name, out / name)
        m['extras'].append({'file': name, 'sha256': sha(out / name)})
m['correction_m058'] = 'Issue #348: smooth cut-outs of the police car in M058 and M374; every other room unchanged.'
m['image_bytes'] = sum(f.stat().st_size for f in out.iterdir() if f.is_file() and f.name != 'manifest.json')
m['distribution_bytes'] = m['image_bytes']
while True:
    data = (json.dumps(m, indent=2) + '\n').encode()
    if m['distribution_bytes'] == m['image_bytes'] + len(data):
        break
    m['distribution_bytes'] = m['image_bytes'] + len(data)
(out / 'manifest.json').write_bytes(data)
listed = {a[k] for a in m['atlases'] for k in ('file', 'reference_file')} | {x['file'] for x in m['extras']}
names = {f.name for f in out.iterdir()} - {'manifest.json'}
print('files', len(names), 'not listed', sorted(names - listed)[:5], 'missing', sorted(listed - names)[:5])
assert names == listed
print('changed', sorted(n for n in names if not (base / n).exists() or sha(base / n) != sha(out / n)))
