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
        if i == n: b = R.state()
        R.step()
    a = [q.tobytes() for q in R.read()]; Q = Run(P, F, X, card=R.c, verbose=False, **r); Q.resume(b); [Q.step() for _ in range(n)]; c = [q.tobytes() for q in Q.read()]; print('hits', R.lastcount[7], 'frames done again', R.again, 'resumed: the same bits' if a == c else 'RESUMED: OTHER BITS')
    R2 = Run(P, F, X, card=R.c, verbose=False, **r); [R2.step() for _ in range(2 * n)]; print('again: the same bits' if [q.tobytes() for q in R2.read()] == a else 'AGAIN: OTHER BITS')
if which == 'fold':
    from through import crossings
    r = scene('crushed', .01)[3]; V, B, f = r['bodies'][1]; ball, G = mesh.ball(.1, 8); print('a ball, 0 asked:', mesh.folded(ball, G, .004).sum()); two = np.concatenate([ball, ball + (.15, 0, 0)]); w = mesh.folded(two, np.concatenate([G, G + len(ball)]), .004); far = np.linalg.norm(two[:len(ball)] - (.15, 0, 0), axis=1) < .1; print('two balls in one another: inside', far.sum(), 'told', w[:len(ball)].sum(), 'missed', (far & ~w[:len(ball)]).sum())
    for t in (0., 1.4, 1.7, 2.): print(f'crushed arm t {t}: points folded away', mesh.folded(f(t), B, .004).sum(), 'of', len(V), 'it crosses itself', len(crossings(f(t), mesh.edges(B)[0], f(t), B, True)))
if which == 'card-fold':         # the card's word on folded skin beside the processor's, which sums every face exactly
    import time
    P, F, X, r, v = scene('crushed', .02); R = Run(P, F, X, **r); B, G, f = r['bodies'][1]
    for t in (0., 1.4, 1.7, 2.):
        R.t = t; R.setbodies(t); R.step(); a = R.left_out()[1]; b = np.where(mesh.folded(f(t), G, 2 * R.gap) | mesh.folded(f(t + 1 / R.fps), G, 2 * R.gap))[0]; print(f't {t}: the card leaves out {len(a)}, the processor {len(b)}, not the same {len(np.setxor1d(a, b))}')
if which == 'slope':             # a cloth on a board that is tilted: below the angle of friction it must stay for good, above it slides as Coulomb says
    for deg in (15, 25):
        a = np.radians(deg); T = np.array([[np.cos(a), 0, -np.sin(a)], [0, 1, 0], [np.sin(a), 0, np.cos(a)]]).T; P, F = mesh.lattice(.2, .2, .012); X = np.c_[P - .1, np.full(len(P), .0024)] @ T; G, H = mesh.floor(1.2, .02); G = G @ T; R = Run(P, F, X, fabric='cotton', bodies=[(G, H, lambda t: G)], verbose=False); down = np.array([0, 0, -1.]) @ T.T; down = np.array([-1., 0, 0]) @ T; s = []
        for i in range(60): R.step(); s.append((R.read()[0].mean(0) @ down))
        s = np.array(s); want = max(0, 9.81 * (np.sin(a) - .35 * np.cos(a))); w = (s[57] - s[53]) * 15, (s[33] - s[29]) * 15; print(f'{deg} degrees: from .5 s to 1 s it went {(s[59] - s[29]) * 1e3:.3f} mm; it gathers speed at {(w[0] - w[1]) / .4:.3f} m/s2, {want:.3f} asked', flush=True)
