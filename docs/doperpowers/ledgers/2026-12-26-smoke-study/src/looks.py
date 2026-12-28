"""python looks.py SCENE DIR NAME [each= cell= x0= x1= y0= y1= z1= ...]: a film and a sheet of a run's palladion.field/1 files (pld_sim_gas), by the study's own light."""
import glob, os, sys
import numpy as np
from card import Card
from smoke import SCENES, Look
from view import film, sheet
SCENES.setdefault('fan', dict(SCENES['ball'], size=(16, 10, 12), low=(-8, -5, 0), eye=(0, -24, 5), at=(0, 0, 4.5)))
SCENES.setdefault('kind', dict(SCENES['chimney']))
SCENES.setdefault('burst', dict(SCENES['heap'], size=(14, 14, 12), low=(-7, -7, 0), eye=(0, -26, 4), at=(0, 0, 4.5)))
HEAD = np.dtype([('magic', 'S24'), ('n', 'u4', 3), ('f', 'f4', 2), ('none', 'u4'), ('factor', 'f4', 4), ('most', 'f4', 4), ('at', 'u8', 4), ('bytes', 'u8'), ('level', 'i4', (8, 8))])
def dense(b, low, n, cell, seen=0):
    """The stuff in a box of n cells of `cell` from cell `low` on, for level `seen` of the file: the finest level that a cell's place has a brick of, its own number alone."""
    h = np.frombuffer(b[:HEAD.itemsize], HEAD)[0]; out = np.zeros(n[::-1], 'f4'); bricks, levels, channels = h['n']
    if not bricks: return out
    r = np.frombuffer(b, 'f4', 2 * int(bricks), int(h['at'][1])).reshape(-1, 2); c = np.frombuffer(b, 'u1', 512 * int(bricks), int(h['at'][2])).reshape(-1, 8, 8, 8)
    for l in reversed(range(levels)):
        first, across, t = h['level'][l][:3], h['level'][l][3:6], h['level'][l][6]
        table = np.frombuffer(b, 'u4', int(np.prod(across)), int(h['at'][0]) + 4 * int(t)).reshape(across[::-1])
        for z, y, x in np.argwhere(table != 0xffffffff):
            i = table[z, y, x]; v = r[i, 0] + c[i] * r[i, 1]; k = l - seen; a = (np.array([x, y, z]) + first) * 8
            if k > 0: v = v.repeat(1 << k, 0).repeat(1 << k, 1).repeat(1 << k, 2); a = a << k
            elif k < 0: s = 1 << -k; v = v.reshape(8 // s, s, 8 // s, s, 8 // s, s).mean((1, 3, 5)); a = a >> -k
            a = a - low; w = v.shape[0]; p, q = np.maximum(a, 0), np.minimum(a + w, n)
            if (p < q).all(): out[p[2]:q[2], p[1]:q[1], p[0]:q[0]] = v[p[2] - a[2]:q[2] - a[2], p[1] - a[1]:q[1] - a[1], p[0] - a[0]:q[0] - a[0]]
    return out
if __name__ == '__main__':
    q = dict(SCENES[sys.argv[1]]); files = sorted(glob.glob(os.path.expanduser(sys.argv[2]) + '/*.field')); name = os.path.expanduser('~/p3/out/' + sys.argv[3]); o = {k: float(v) for k, v in (a.split('=') for a in sys.argv[4:])}; seen = int(o.get('seen', 0)); far = o.get('far', 0)
    if 'r' in o:  # a scene of any size: as wide and as high as so many radii
        r, w, h, lean = o['r'], o.get('wide', 24), o.get('high', 34), o.get('lean', 0); q.update(size=(w * r, w * r * .6, h * r), low=((lean - .5) * w * r, -.3 * w * r, 0), eye=(lean * w * r, -h * r * 1.75, h * r * .3), at=(lean * w * r, 0, h * r * .48), fov=36, sun=(-.6, -.35, .6), dense=o['dark'], albedo=o.get('albedo', .93), ground=o.get('ground', 1), ball=None)
    if far: q.update(size=(20 + far, 16, 24), low=(-4, -8, 0), eye=(8 + far / 4, -30 - far * .8, 6), at=(8 + far / 2, 0, 9))
    files = files[::int(o.get('each', 1))]; cell = float(np.frombuffer(open(files[0], 'rb').read(HEAD.itemsize), HEAD)[0]['f'][0]) * 2 ** seen; n = np.array([int(np.ceil(a / cell / 8)) * 8 for a in q['size']]); low = np.floor(np.array(q['low']) / cell + .5).astype(int); card = Card(); v = Look(card, q, cell, n.tolist()); B = card.buffer(None, int(np.prod(n)) * 2, 'f4'); shots = []
    for f in files:
        s = dense(open(f, 'rb').read(), low, n, cell, seen); a = np.zeros(s.shape + (2,), 'f4'); a[..., 0] = s; B.put(a.ravel()); shots.append(v.frame(B, ball=None))
    film(name + '.mp4', shots, 24); sheet(name + '.jpg', [shots[int(i)] for i in np.linspace(len(shots) / 12, len(shots) - 1, 9)], 3)
