"""python field.py SCENE CELL FROM MOMENTS DIR [key=value ...]: moments of a scene as palladion.field/1 files (cpp/ir/include/palladion/ir/field_block.h), 24 a second."""
import os, sys
import numpy as np
from card import Card
from levels import Levels, SCENES, places
def block(s, factor, eps=.002):
    k, slots = s.keys, s.slots; stuff = s.s[s.b].get().reshape(-1, 512, 2)[slots][..., 0]; full = stuff.max(1) > eps; k, slots, stuff = k[full], slots[full], stuff[full]; lev = (k >> 60).astype(int); at = places(k); o = np.lexsort((at[:, 0], at[:, 1], at[:, 2], lev)); lev, at, stuff, slots = lev[o], at[o], stuff[o], slots[o]; n = len(o)
    u = np.zeros((n, 512, 3), 'f4')
    for l in range(s.top + 1):  # a level without a flow has the one above's
        i = lev == l
        if l >= s.first: u[i] = s.m[s.flip[l]].get().reshape(-1, 512, 10)[slots[i]][..., 1:4]
        elif i.any():
            up = s.m[s.flip[1]].get().reshape(-1, 512, 10); r = {int(a): b for a, b in zip(s.keys, s.slots)}; from levels import key
            mine = np.flatnonzero(i); parent = up[[r[int(a)] for a in key(at[i] >> 1, 1)]][..., 1:4].reshape(-1, 8, 8, 8, 3); c = np.arange(8) // 2
            for q, p, a in zip(mine, parent, at[i] & 1): u[q] = p[np.ix_(a[2] * 4 + c, a[1] * 4 + c, a[0] * 4 + c)].reshape(512, 3)
    u *= s.h / s.dt; piece = u.reshape(n, 2, 4, 2, 4, 2, 4, 3).mean((2, 4, 6)).reshape(n, 8, 3); fastest = float(np.abs(piece).max()) if n else 0.
    low, most = stuff.min(1), stuff.max(1); step = (most - low) / np.float32(255)
    while (bad := low + 255 * step < most).any(): step = np.where(bad, np.nextafter(step, np.float32(np.inf)), step)
    cells = np.where(step[:, None] > 0, np.rint((stuff - low[:, None]) / np.maximum(step[:, None], 1e-30)), 0).clip(0, 255).astype('u1'); table, level, first = [], [], 0
    for l in range(int(lev.max()) + 1 if n else 0):
        a = at[lev == l]
        if not len(a): level.append((0, 0, 0, 0, 0, 0, sum(map(len, table)), 0)); continue
        lo = a.min(0); wide = a.max(0) - lo + 1; t = np.full(int(np.prod(wide)), 0xffffffff, 'u4'); d = a - lo; t[d[:, 0] + wide[0] * (d[:, 1] + wide[1] * d[:, 2])] = first + np.arange(len(a)); level.append((*lo, *wide, sum(map(len, table)), len(a))); table.append(t); first += len(a)
    size, streams, where = 512, [np.concatenate(table) if table else np.zeros(0, 'u4'), np.stack([low, step], 1).astype('f4'), cells, np.rint(piece / max(fastest, 1e-30) * 32767).astype('i2')], []
    for x in streams: size = (size + 255) // 256 * 256; where.append(size if x.nbytes else 0); size += x.nbytes
    size = (size + 3) // 4 * 4; out = bytearray(size); head = np.zeros(1, [('magic', 'S24'), ('n', 'u4', 3), ('f', 'f4', 2), ('none', 'u4'), ('factor', 'f4', 4), ('most', 'f4', 4), ('at', 'u8', 4), ('bytes', 'u8'), ('level', 'i4', (8, 8))])
    head['magic'], head['n'], head['f'], head['factor'], head['most'], head['at'], head['bytes'] = b'palladion.field/1', (n, len(level), 1), (s.cell, fastest), (factor, 1, 1, 1), (float((low + 255 * step).max()) if n else 0, 0, 0, 0), where, size
    head['level'][0, :len(level)] = np.array(level, 'i8').astype('i4') if level else 0; out[:376] = head.tobytes(); assert head.nbytes == 376
    for a, x in zip(where, streams): out[a:a + x.nbytes] = x.tobytes()
    return bytes(out), n


if __name__ == '__main__':
    name, cell, start, count, to = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), int(sys.argv[4]), os.path.expanduser(sys.argv[5]); o = {k: float(v) for k, v in (a.split('=') for a in sys.argv[6:])}; os.makedirs(to, exist_ok=True); q = SCENES[name]; s = Levels(Card(), q, cell, **o)
    for f in range(int(start * 24) + count):
        s.frame()
        if f >= int(start * 24): b, n = block(s, q['dense']); open(f'{to}/{name}.{f - int(start * 24):03d}.field', 'wb').write(b); print(f, n, s.n, f'{len(b) / 1e6:.2f} MB', flush=True)
