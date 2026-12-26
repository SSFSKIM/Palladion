"""The surface the renderer draws through the solver's points: point-normal triangles (Vlachos 2001), n parts along an edge. And what of it crosses.
refine.py RUN SCENE SPACING [N parts] [moments]: how far it stands off the flat triangles, and whether the refined cloth cuts itself or the bodies, refined the same way."""
import sys, numpy as np
import mesh
from through import crossings
from view import normals


def curved(V, F, n=3, N=None):
    """Points and faces of the refined surface; faces first by triangle, so face k of the result lies in F[k // n^2]. Equal points of neighbours are one."""
    N = normals(V, F) if N is None else N; P, M = V[F], N[F]; w = lambda i, j: ((P[:, j] - P[:, i]) * M[:, i]).sum(1)[:, None]; e = {(i, j): (2 * P[:, i] + P[:, j] - w(i, j) * M[:, i]) / 3 for i in range(3) for j in range(3) if i != j}; E = sum(e.values()) / 6; C = E + (E - P.mean(1)) / 2
    I = [(i, j) for i in range(n + 1) for j in range(n + 1 - i)]; ix = {x: k for k, x in enumerate(I)}; out = []
    for i, j in I: b, c = i / n, j / n; a = 1 - b - c; out.append(P[:, 0] * a**3 + P[:, 1] * b**3 + P[:, 2] * c**3 + 3 * (e[0, 1] * a * a * b + e[0, 2] * a * a * c + e[1, 0] * b * b * a + e[1, 2] * b * b * c + e[2, 0] * c * c * a + e[2, 1] * c * c * b) + 6 * C * a * b * c)
    Q = np.stack(out, 1); G = np.array([(ix[i, j], ix[i + 1, j], ix[i, j + 1]) for i, j in I if i + j < n] + [(ix[i + 1, j], ix[i + 1, j + 1], ix[i, j + 1]) for i, j in I if i + j < n - 1])
    # one number for each point: corners by point, edges' inner points by edge and place, the rest by face
    m = len(F); num = np.zeros((m, len(I)), np.int64); k = F.astype(np.int64); T = len(V)
    for q, (i, j) in enumerate(I):
        h = n - i - j; z = [x for x, y in ((0, h), (1, i), (2, j)) if y]; y = (h, i, j)
        if len(z) == 1: num[:, q] = k[:, z[0]]
        elif len(z) == 2: a, b = k[:, z[0]], k[:, z[1]]; s = a < b; num[:, q] = T + (np.where(s, a, b) * T + np.where(s, b, a)) * n + np.where(s, y[z[1]], y[z[0]])
        else: num[:, q] = -1 - (np.arange(m) * len(I) + q)
    u, first, back = np.unique(num.ravel(), return_index=True, return_inverse=True); back = back.reshape(m, -1); return Q.reshape(-1, 3)[first], back[:, G].reshape(-1, 3), Q, I
def off(V, F, n=4):
    """How far the refined surface stands off its flat triangle, at most, for each face."""
    _, _, Q, I = curved(V, F, n); k = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]); k /= np.linalg.norm(k, axis=1, keepdims=True) + 1e-30; return np.abs(((Q - V[F[:, 0]][:, None]) * k[:, None]).sum(2)).max(1)
if __name__ == '__main__':
    from scenes import scene
    z = np.load(f'../out/{sys.argv[1]}.npz'); r = scene(sys.argv[2], float(sys.argv[3]))[3]; n = int(sys.argv[4]) if len(sys.argv) > 4 else 3; F = z['F']; ids = np.unique(np.linspace(0, len(z['x']) - 1, int(sys.argv[5]) if len(sys.argv) > 5 else 4).astype(int))
    for i in ids:
        x, t = z['x'][i].astype(float), z['t'][i] if 't' in z else (i + 1) / 60; o = off(x, F) * 1e3; V, G, *_ = curved(x, F, n); E = mesh.edges(G)[0]; c = [len(crossings(V, E, V, G, True)), 0, 0]; b0 = [0, 0]
        for q, f, p in r.get('bodies', []):
            if not len(f): continue
            q = np.asarray(p(t), float); M = normals(q, f); near = (np.abs(q - np.clip(q, x.min(0) - .02, x.max(0) + .02)).max(1) == 0)[f].any(1); f = f[near]
            if not len(f): continue
            b = off(q, f) * 1e3; W, H, *_ = curved(q, f, 2, M); c[1] += len(crossings(V, E, W, H)); c[2] += len(crossings(W, mesh.edges(H)[0], V, G)); b0 = [np.percentile(b, 99), b.max()]
        print(f't {t:.2f}: the curve stands off the flat cloth by {np.percentile(o, 50):.3f} mm at half the faces, {np.percentile(o, 99):.2f} at 99 of 100, {o.max():.2f} at most (last body {b0[0]:.2f}, {b0[1]:.2f}); refined cloth in itself {c[0]}, with bodies {c[1]} + {c[2]}', flush=True)
