"""How much of the matte light's change from pixel to pixel in a neighbourhood can be told from what is known: the reference's own E fitted in windows by features"""
from wide import *
f = sys.argv[1]
ref, two = there(f, 'ref-4096'), there(f, 's10-4096')
both = Mean(ref, two); g = Base(both); J = Judge(raw(ref), raw(two), 32)
P = parts(both); true = [ratio(*p) for p in P]
b = body(g, 4)
one = np.ones(g.far.shape, np.float32)
at0 = np.stack([box(g.at[..., c] * g.has, 7) / np.maximum(box(g.has.astype(np.float32), 7), 1e-6) for c in range(3)], -1)
depth = ((g.at - at0) * b.n).sum(-1) / g.unit                      # pixels above the coat's mean, along the body
V = lum(true[0])
F = {'1': [one], '1 n': [one, *np.moveaxis(g.n, -1, 0)], '1 n depth': [one, *np.moveaxis(g.n, -1, 0), np.clip(depth, -20, 20) / 10], '1 n V': [one, *np.moveaxis(g.n, -1, 0), V], '1 n depth V': [one, *np.moveaxis(g.n, -1, 0), np.clip(depth, -20, 20) / 10, V],
     '1 n depth V colour': [one, *np.moveaxis(g.n, -1, 0), np.clip(depth, -20, 20) / 10, V, lum(P[1][1])]}
w = (lum(P[1][1]) ** 2).astype(np.float32) * g.has
print(f, 'the paths column is the error of the fit alone, as if of 32 paths')
for r in (3, 7):
    for name, fs in F.items():
        k = len(fs)
        A = np.zeros((*one.shape, k, k)); Y = np.zeros((*one.shape, k, 3))
        for i in range(k):
            for j in range(i, k):
                A[..., i, j] = A[..., j, i] = box(w * fs[i] * fs[j], r)
            for c in range(3):
                Y[..., i, c] = box(w * fs[i] * true[1][..., c], r)
        for i in range(k):
            A[..., i, i] += 1e-3 * A[..., 0, 0] + 1e-9
        X = np.linalg.solve(A, Y)
        E = np.maximum(sum(X[..., i, :] * fs[i][..., None] for i in range(k)), 0)
        J(f'window {2 * r + 1}: {name}', picture(g, true[0], np.where(g.has[..., None], E, true[1]).astype(np.float32), true[2]))
