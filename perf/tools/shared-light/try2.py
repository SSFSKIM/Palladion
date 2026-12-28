"""each part alone, the others true: which form shares best"""
from wide import *
frames, N = sys.argv[1].split(','), int(sys.argv[2])
which = [int(c) for c in sys.argv[3]] if len(sys.argv) > 3 else [0, 1, 2]
forms = {'k2': {}, 'k1': dict(k=1.), 'k4': dict(k=4.), 'k2 n16': dict(npow=16), 'k2 n4': dict(npow=4), 'k2 n16 p3': dict(npow=16, ptol=3.), 'k2 body': dict(body=1), 'k2 body p3': dict(body=1, ptol=3.), 'k2 6 levels': dict(levels=6)}
for f in frames:
    ref, two, t = there(f, 'ref-4096'), there(f, 's10-4096'), there(f, f's1-{N}')
    J = Judge(raw(ref), raw(two), N)
    both = Mean(ref, two)
    known = Base(both)
    body = Base(both); n = np.stack([box(known.n[..., c], 2) for c in range(3)], -1); body.n = (n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)).astype(np.float32)
    true = [ratio(*p) for p in parts(both)]
    J(f + ' raw', raw(t))
    P, v = parts(t), chance(t)
    for i in which:
        r = []
        for name, o in forms.items():
            o = dict(dict(k=2., rough=2. if i == 2 else 0.), **o)
            g = body if o.pop('body', 0) else known
            Q = list(true); Q[i] = share(g, *P[i][:2], v[i], P[i][2], **o)
            m = tiles((picture(known, *Q) - J.truth) ** 2) - J.noise.mean()
            r.append(f'{name} {N * np.maximum(m / 9, 0).mean():.1f}')
        print('   ', ('shadow', 'matte', 'mirrored')[i], ' | '.join(r), flush=True)
