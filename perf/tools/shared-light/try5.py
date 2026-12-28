"""the mirrored part along the first surface: how wide an angle by its roughness"""
from wide import *
frames, N = sys.argv[1].split(','), int(sys.argv[2])
for f in frames:
    ref, two, t = there(f, 'ref-4096'), there(f, 's10-4096'), there(f, f's1-{N}')
    J = Judge(raw(ref), raw(two), N)
    both = Mean(ref, two); known = Base(both)
    true = [ratio(*p) for p in parts(both)]
    P, v = parts(t), chance(t)
    W = np.maximum(known.width, 1e-2)
    print(f, 'width of the lobe, 1 in 10, half, 9 in 10', np.quantile(known.width[known.has], (.1, .5, .9)), flush=True)
    r = []
    for name, o in {'n64': {}, 'n16 p3': dict(npow=16, ptol=3.), **{f'c{c} p{p}': dict(npow=np.clip(c / W ** 2, 4, 1000), ptol=p) for c in (.5, 2., 8.) for p in (1., 3.)}}.items():
        Q = list(true); Q[2] = share(known, *P[2][:2], v[2], 0, **dict(dict(k=2., rough=2.), **o))
        m = tiles((picture(known, *Q) - J.truth) ** 2) - J.noise.mean()
        r.append(f'{name} {N * np.maximum(m / 9, 0).mean():.1f}')
    print('   mirrored', ' | '.join(r), flush=True)
