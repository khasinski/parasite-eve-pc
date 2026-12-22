"""Pack 0.5.3: pack 0.5.2 with two M228 atlases repaired (issues #395 and #364).

The painted wall piece (1104bb7689152989) held parts of the T-rex that the original
has only in the piece behind it. Those tiles are redrawn from the original picture,
smoothed. Two wall tiles of d0e4c3a88e5794ef lose their black specks.

Usage: build_pack.py PACK_0.5.2 OUTPUT   (needs numpy, Pillow and OpenCV; the input is only read)
"""
import hashlib, json, shutil, sys
from pathlib import Path
import cv2
import numpy as np
from PIL import Image

PACK, OUT = Path(sys.argv[1]), Path(sys.argv[2])
T = 68  # one 16-pixel tile with its border, at 4x
WALL = [(0,1),(0,2),(0,7),(0,8),(0,9),(0,12),(0,13),(0,14),(0,15),(1,1),(1,2),(1,3),(1,5),(1,10),
        (1,11),(2,0),(2,12),(3,1),(3,4),(3,7),(3,8),(3,11)]
SPECKS = [(0,10),(3,10)]


def load(name):
    return np.asarray(Image.open(PACK / name).convert('RGB'))


def grow(tile):
    """Spread the wall's colour into the cut-out, so smoothing keeps its edge clean."""
    f = tile.astype(float)
    while (z := f.sum(2) == 0).any() and not z.all():
        s, c = np.zeros_like(f), np.zeros(z.shape)
        for shift in ((0,1),(1,0),(0,-1),(-1,0)):
            q = np.roll(f, shift, (0,1)); m = q.sum(2) > 0
            s += q * m[..., None]; c += m
        g = z & (c > 0)
        f[g] = s[g] / c[g][:, None]
    return f


def wall(a, r):
    rng = np.random.default_rng(1)
    for y, x in WALL:
        box = np.s_[y*T:y*T+T, x*T:x*T+T]
        f = grow(r[box][2::4, 2::4])
        u = np.stack([np.asarray(Image.fromarray(f[..., i].astype('float32')).resize((T,T), Image.BICUBIC))
                      for i in range(3)], 2) + rng.normal(0, 1.6, (T,T,1))
        a[box] = np.where(r[box].sum(2, keepdims=True) > 0, np.clip(u, 1, 255), 0).astype('uint8')


def specks(a, r):
    for y, x in SPECKS:
        box = np.s_[y*T:y*T+T, x*T:x*T+T]
        lit = r[box].max(2)
        m = ((a[box].max(2) < 14) & (lit > 40)).astype('uint8')
        m = cv2.dilate(m, np.ones((5,5), 'uint8')) & (lit > 0).astype('uint8')
        a[box] = np.where(m[..., None] > 0, cv2.inpaint(a[box].copy(), m, 4, cv2.INPAINT_TELEA), a[box])


sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
assert not OUT.exists(), 'output must be a new folder'
m = json.loads((PACK / 'manifest.json').read_text())
assert m['version'] == '0.5.2'
shutil.copytree(PACK, OUT)
OUT.chmod(0o755)
entries = {e['key']: e for e in m['atlases']}
for key, fix in (('1104bb7689152989', wall), ('d0e4c3a88e5794ef', specks)):
    e = entries[key]
    a = load(e['file']).copy()
    fix(a, load(e['reference_file']))
    target, ref = OUT / e['file'], OUT / e['reference_file']
    target.unlink()
    Image.fromarray(a).convert('RGBA').save(target, lossless=True, exact=True)
    rgba = Image.open(target).convert('RGBA')
    assert np.array_equal(np.asarray(rgba)[..., :3], a) and sha(ref) == e['reference_sha256']
    e.update(atlas_sha256=sha(target), source_atlas_sha256=hashlib.sha256(a.tobytes()).hexdigest(),
             pixel_sha256=hashlib.sha256(rgba.tobytes() + Image.open(ref).convert('RGBA').tobytes()).hexdigest(),
             compressed_bytes=target.stat().st_size + ref.stat().st_size)
m['version'] = '0.5.3'
m['correction_m228'] = 'Issues #395/#364: T-rex parts removed from the museum wall in front of it; every other room unchanged.'
m['image_bytes'] = sum(f.stat().st_size for f in OUT.iterdir() if f.is_file() and f.name != 'manifest.json')
m['distribution_bytes'] = m['image_bytes']
while True:
    data = (json.dumps(m, indent=2) + '\n').encode()
    if m['distribution_bytes'] == m['image_bytes'] + len(data):
        break
    m['distribution_bytes'] = m['image_bytes'] + len(data)
(OUT / 'manifest.json').unlink()
(OUT / 'manifest.json').write_bytes(data)
changed = sorted(f.name for f in OUT.iterdir() if sha(f) != sha(PACK / f.name))
print('changed', changed)
assert changed == sorted(['manifest.json', '1104bb7689152989.webp', 'd0e4c3a88e5794ef.webp'])
