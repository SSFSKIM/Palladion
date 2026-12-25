"""test.py [bend|bits|contact]: what must hold of the study's kernels."""
import sys, numpy as np
import mesh
from sim import Run, folds, FABRIC
from scenes import scene
which = sys.argv[1]
if which == 'bend':
    for kind in ('free', 'grid', 'even'):
        for ang in (0, 30, 90):
            P, F = mesh.lattice(1, 1, .03, kind); H = mesh.edges(F)[1]; r = .2; a = np.radians(ang); d = np.array([np.cos(a), np.sin(a)]); u, w = P @ d, P @ np.array([-d[1], d[0]]); X = np.stack([r * np.sin(u / r), w, r * np.cos(u / r)], 1); q = P[F]; C = folds(F, q, H, 2., 1.); e = .5 * (((C[:, :, None] * X[H]).sum(1))**2).sum(); A = np.abs(mesh.x2(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])).sum() / 2; print(kind, ang, f'energy / (k^2/2) {e / (.5 * A / r**2):.3f}, asked {2 * d[0]**2 + d[1]**2:.3f} (of the two directions)')
if which == 'bits':
    P, F, X, r, v = scene(sys.argv[2], float(sys.argv[3])); n = int(sys.argv[4]); R = Run(P, F, X, **r)
    if len(sys.argv) > 5: R.maxHits = int(sys.argv[5]); R.num['maxHits'] = R.maxHits; R.write()      # a list that must run over
    for i in range(2 * n):
        if i == n: b = R.b['S1' if R.flip else 'S0'].get(), R.b['X'].get(), R.t
        R.step()
    a = [q.tobytes() for q in R.read()]; Q = Run(P, F, X, card=R.c, verbose=False, **r); Q.b['S0'].put(b[0]); Q.b['X'].put(b[1]); Q.t = b[2]; Q.setbodies(Q.t); [Q.step() for _ in range(n)]; c = [q.tobytes() for q in Q.read()]; print('hits', R.lastcount[7], 'frames done again', R.again, 'resumed: the same bits' if a == c else 'RESUMED: OTHER BITS')
    R2 = Run(P, F, X, card=R.c, verbose=False, **r); [R2.step() for _ in range(2 * n)]; print('again: the same bits' if [q.tobytes() for q in R2.read()] == a else 'AGAIN: OTHER BITS')
