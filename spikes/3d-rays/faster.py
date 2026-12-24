"""faster.py OUT PART...: the moments of neighbouring frames (pld-moments with ANGLE=360, the same draws in each) as one shutter,
so that a scene's things go faster than their author had them: for light that stays while a thing turns."""
import struct, sys, numpy as np
def read(path):
    b = open(path, 'rb').read(); h = list(struct.unpack('16I', b[:64])); o = 64
    def take(n):
        nonlocal o
        o += n
        return b[o - n:o]
    steps = h[4]
    u, c, z = take(steps * 352), take(steps * 64), take(steps * 8)
    recs, d = take(h[5] * 240), np.frombuffer(take(h[6] * 16), np.uint32).reshape(-1, 4).astype(np.int64)
    m = np.frombuffer(take(h[10] * 48), np.float32).reshape(-1, 12)
    return h, u, c, z, recs, d, m, b[o:]
parts = [read(p) for p in sys.argv[2:]]
h, recs, d, rest = list(parts[0][0]), parts[0][4], parts[0][5], parts[0][7]
all_ = sum(p[0][4] for p in parts)
assert all(len(p[5]) == len(d) and (p[5][:, 0] == d[:, 0]).all() for p in parts)
out, first = [], 0
for k in range(len(d)):
    rows = []
    for p in parts:
        r, n = p[5][k], p[0][4]
        x = p[6][r[3]:r[3] + (n if r[2] & 4 else 1)]
        rows.append(np.broadcast_to(x, (n, 12)))
    rows = np.concatenate(rows); moves = (rows != rows[0]).any()
    d[k, 2] = d[k, 2] & ~4 | (4 if moves else 0); d[k, 3] = first
    if not moves: rows = rows[:1]
    out.append(rows); first += len(rows)
m = np.concatenate(out).astype(np.float32)
h[4], h[10] = all_, len(m)
with open(sys.argv[1], 'wb') as f:
    f.write(struct.pack('16I', *h))
    for k in (1, 2, 3): f.write(b''.join(p[k] for p in parts))
    f.write(recs); f.write(d.astype(np.uint32).tobytes()); f.write(m.tobytes())
    at = [0] * len(parts)
    for _ in range(h[7]):  # a mesh that bends has its vertices at every step
        found = []
        for i, p in enumerate(parts):
            n, faces = struct.unpack('2I', p[7][at[i]:at[i] + 8]); size = (n & 0x7fffffff) * (p[0][4] if n >> 31 else 1) * 24
            found.append((n, faces, p[7][at[i] + 8:at[i] + 8 + size], p[7][at[i] + 8 + size:at[i] + 8 + size + 4 * faces])); at[i] += 8 + size + 4 * faces
        bends = any(x[0] >> 31 for x in found); each = found[0][0] & 0x7fffffff
        assert all(x[0] & 0x7fffffff == each for x in found)
        f.write(struct.pack('2I', each | (bends << 31), found[0][1]))
        f.write(b''.join(x[2] if x[0] >> 31 else x[2] * p[0][4] for x, p in zip(found, parts)) if bends else found[0][2]); f.write(found[0][3])
