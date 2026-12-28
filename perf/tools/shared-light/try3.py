"""the mirrored part, by the surface that is mirrored"""
from wide import *
frames, N = sys.argv[1].split(','), int(sys.argv[2])
for f in frames:
    s0 = time.time()
    ref, two, t, h, looks = there(f, 'r9-4096'), there(f, 'r10-4096'), there(f, f's1-{N}'), there(f, f's1-{N // 2}'), there(f, 's2-64')
    J = Judge(raw(ref), raw(two), N)
    both = Mean(ref, two)
    known, own = Base(both), Base(t)
    true = [ratio(*p) for p in parts(both)]
    J(f + f' {N} raw', raw(t))
    J('known, true', picture(known, *true))
    P, v = parts(t), chance(t)
    V, E = share(known, *P[0][:2], v[0], 1, k=2., npow=32), share(known, *P[1][:2], v[1], 0, k=2., npow=8, ptol=8.)
    R1 = share(known, *P[2][:2], v[2], 0, k=2., rough=2., npow=np.clip(.4 / np.maximum(known.width, 1e-2) ** 2, 4, 1000), ptol=3.)
    J('shadow, matte shared; mirrored true', picture(known, V, E, true[2]))
    J('shadow, matte true; mirrored as traced', picture(known, true[0], true[1], ratio(*P[2])))
    J('shadow, matte true; mirrored by the first surface', picture(known, true[0], true[1], R1))
    for name, a, b in (('k 2', dict(k=2.), {}), ('k 4', dict(k=4.), {}), ('k 1', dict(k=1.), {}), ('k 2 n64', dict(k=2., npow=64), {}), ('k 2 n4', dict(k=2., npow=4), {}), ('k 2 wide 0', dict(k=2.), dict(wide=0.)), ('k 2 wide 4', dict(k=2.), dict(wide=4.)), ('k 2 p3', dict(k=2., ptol=3.), {})):
        g2 = Second(t, known, **b)
        M0, S2 = mirrored_ratio(t, h, known, g2, levels1=0, **a)
        r = [J(f'  {name}: behind alone', picture(known, true[0], true[1], M0))]
        for k1 in (1., 2.):
            r.append(J(f'  {name}: and along the first, k1 {k1:.0f}', picture(known, true[0], true[1], mirrored_ratio(t, h, known, g2, k1=k1, S2=S2)[0])))
    g2 = Second(t, known)
    S2 = second(t, g2)
    for name, x in (('lamps', (0,)), ('matte', (1,)), ('mirrored', (2,))):
        J(f'  behind: {name} as shared, the others there true', picture(known, true[0], true[1], None, sum((q * d for q, d in zip([S2[i] if i in x else ratio(*parts2(both)[i]) for i in range(3)], (both.b2, both.m2, both.c2))), both.sky2)))
    J('  behind: all as shared, on what is truly behind', picture(known, true[0], true[1], None, mirrored_by(both, S2)))
    J('  behind: true ratios, on what the paths met', picture(known, true[0], true[1], None, mirrored_by(t, [ratio(*p) for p in parts2(both)])))
    J('  behind: the same, then along the first', picture(known, true[0], true[1], mirrored_ratio(t, h, known, g2, k1=1., S2=[ratio(*p) for p in parts2(both)])[0]))
    print('%.0f s' % (time.time() - s0), flush=True)
