"""probe.py SCENE TIME x,y [WAY]: one pixel, lamp by lamp: what each gives, how much of it arrives by today's way, and what the tile's sets say."""
from many import *
if __name__ == '__main__':
    a = sys.argv; S = Many(a[1]); t = float(a[2]); S.open(t); x, y = map(int, a[3].split(',')); k = way(a[4] if len(a) > 4 else 'm4'); e = S.d.create_command_encoder(); S.many(e, k); S.submit(e); S.d.wait_for_idle(); f = S.f
    bits = lambda v: [j for j in range(64) if v[j >> 5] >> (j & 31) & 1]; T = f['tile'].to_numpy()[y // 8, x // 8]; act = f['active'].to_numpy().view(np.uint32).reshape((S.h + 7) // 8, -1, 2)[y // 8, x // 8]; seen = f['seen'].to_numpy(); by, bx = y // 8 * 2, x // 8 * 2; B = [seen[by + j, bx + i] for j in range(-1, 3) for i in range(-1, 3)]; print('active', bits(act), 'lit', bits(T[:2]), 'contested', bits(T[2:])); V = f['V'].to_numpy()[y, x]; ref = f['ref'].to_numpy()[y, x]; print('share', V, 'ref', ref)
    p = S.tP.to_numpy()[y, x, :3]; n = S.tN.to_numpy()[y, x, :3]; print('at', p, n); D = S.lampdata(t)
    W = Way('Z', 'rays', share=4, wide=1, fast=1, n=4); S.prepare(W); S.nl = 3
    for j in range(0, len(D), 3):
        q = np.concatenate([D[j:j + 3], np.zeros((3, 28), np.float32)])[:3]; q[len(D[j:j + 3]):, 3] = 1; q[len(D[j:j + 3]):, 10] = 0; S.fr['lamps'] = S.d.create_buffer(usage=U.shader_resource, struct_size=112, data=q.copy()); e = S.d.create_command_encoder(); S.fast(e, W); S.submit(e); S.d.wait_for_idle(); v = f['V'].to_numpy()[y, x]
        for i in range(3):
            if j + i in bits(act): L = D[j + i]; c = L[:3] - p; r = np.linalg.norm(c); print('lamp', j + i, 'metres %.2f' % r, 'irradiance %.3f' % (L[20] * max(n @ c / r, 0) / r / r), 'cos to axis %.3f' % (-(L[12:15] @ c) / r), 'rim', L[16:18], 'arrives %.3f' % v[i], '| blocks that saw it lit', sum(j + i in bits(b[2:]) for b in B), 'dark', sum(j + i in bits(b[:2]) for b in B))
