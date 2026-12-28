"""the matte part: how wide an angle, how thick a coat"""
from wide import *
frames, N = sys.argv[1].split(','), int(sys.argv[2])
forms = {'n16 p3': dict(npow=16, ptol=3.), 'n4 p3': dict(npow=4, ptol=3.), 'n4 p8': dict(npow=4, ptol=8.), 'n16 p8': dict(npow=16, ptol=8.), 'n16 p3 patch 2': dict(npow=16, ptol=3., patch=2), 'n16 p3 k1': dict(npow=16, ptol=3., k=1.), 'n16 p3 k4': dict(npow=16, ptol=3., k=4.)}
for f in frames:
    ref, two, t = there(f, 'ref-4096'), there(f, 's10-4096'), there(f, f's1-{N}')
    J = Judge(raw(ref), raw(two), N)
    both = Mean(ref, two); known = Base(both)
    true = [ratio(*p) for p in parts(both)]
    P, v = parts(t), chance(t)
    r = []
    for name, o in forms.items():
        Q = list(true); Q[1] = share(known, *P[1][:2], v[1], 0, **dict(dict(k=2.), **o))
        m = tiles((picture(known, *Q) - J.truth) ** 2) - J.noise.mean()
        r.append(f'{name} {N * np.maximum(m / 9, 0).mean():.1f}')
    o = dict(k=2., npow=16, ptol=3.)
    Q = list(true); Q[1] = share(known, both.rest_matte, both.matte, v[1] * 1e-3, 0, **dict(o, k=1e4))
    m = tiles((picture(known, *Q) - J.truth) ** 2) - J.noise.mean()
    r.append(f'the true light itself spread by the widest reach {N * np.maximum(m / 9, 0).mean():.1f}')
    print(f, 'matte', ' | '.join(r), flush=True)
