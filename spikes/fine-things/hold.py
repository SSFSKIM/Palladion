"""hold.py NAME...: from probe-NAME.npz, how much of what a strand makes of the scattered light is left when that light is held as harmonics."""
import sys

import numpy as np

import scenes
import strand as S
from go_probe import harmonics  # noqa: E402  (its numbers alone)


class Mean:
    """The mean over a strand's width, by a table over its angle and the eye's cosine."""

    def __init__(s, b, tilt=.035, nc=33, nphi=129):
        s.b, s.tilt = b, tilt
        s.cs = np.linspace(1e-3, 1, nc)
        s.phi = np.linspace(0, np.pi, nphi)
        d = .003
        s.w, s.m = np.zeros((nc, 3, nphi)), np.zeros((nc, 3, nphi))
        s.rest = np.zeros((nc, 2))
        for i, c in enumerate(s.cs):
            a, z = S.around(s.phi, c, 0, b, n=400), S.around(s.phi, c, d, b, n=400)
            s.w[i] = a[:3]
            s.m[i] = -np.log(np.maximum(z[:3], 1e-30) / np.maximum(a[:3], 1e-30)) / d
            s.rest[i] = a[3, 0], -np.log(z[3, 0] / a[3, 0]) / d
        s.v, _ = S.widths(b)

    def __call__(s, sin_o, loss, sin_i, cphi):
        """f |cos|, by channel; sin_o [N], loss [N, 3], sin_i and cphi [N, K]"""
        cos_o = np.sqrt(np.maximum(1 - sin_o ** 2, 0))
        i = np.clip((cos_o - s.cs[0]) / (s.cs[1] - s.cs[0]), 0, len(s.cs) - 1.001)
        i0 = i.astype(int)
        fi = (i - i0)[:, None]
        phi = np.arccos(np.clip(cphi, -1, 1))
        j = np.clip(phi / (np.pi / (len(s.phi) - 1)), 0, len(s.phi) - 1.001)
        j0 = j.astype(int)
        fj = j - j0
        out = 0
        for p, lean in enumerate((-2, 1, 4, 0)):
            so = sin_o * np.cos(lean * s.tilt) + cos_o * np.sin(lean * s.tilt)
            co = np.abs(cos_o * np.cos(lean * s.tilt) - sin_o * np.sin(lean * s.tilt))
            M = S.along(s.v[p], so[:, None], co[:, None], sin_i)
            if p < 3:
                g = lambda a: (a[i0[:, None], p, j0] * (1 - fj) + a[i0[:, None], p, j0 + 1] * fj) * (1 - fi) + (a[i0[:, None] + 1, p, j0] * (1 - fj) + a[i0[:, None] + 1, p, j0 + 1] * fj) * fi
                W, m = g(s.w), (g(s.m) if p else 0)
                out = out + (M * W)[..., None] * np.exp(-loss[:, None] * np.asarray(m)[..., None] if p else 0)
            else:
                r = s.rest[i0] * (1 - fi) + s.rest[i0 + 1] * fi
                out = out + (M * r[:, :1] / 2 / np.pi)[..., None] * np.exp(-loss * r[:, 1:])[:, None]
        return out


if __name__ == "__main__":
    from card import OUT
    n = 32
    x, w = np.polynomial.legendre.leggauss(n)
    a = (np.arange(24) + .5) / 24 * 2 * np.pi
    for name in sys.argv[1:]:
        z = np.load(OUT / f"probe-{name}.npz")
        sc = scenes.make(name)
        o, p = z["out"][:1000], z["place"][:1000]
        c = sc["root"][p["strand"]] * (1 - p["along"][:, None]) + sc["tip"][p["strand"]] * p["along"][:, None]
        loss = S.loss(c, sc["roughness"])
        f = Mean(sc["roughness"], sc["tilt"])
        t, v = p["way"].astype(float), p["v"].astype(float)
        e = v - t * (v * t).sum(1, keepdims=True)
        e /= np.linalg.norm(e, axis=1, keepdims=True)
        b = np.cross(t, e)
        s, ph = np.repeat(x, 24), np.tile(a, n)
        ws = np.repeat(w, 24) * 2 * np.pi / 24
        cs = np.sqrt(1 - s * s)
        N = len(t)
        F = f((v * t).sum(1), loss, np.broadcast_to(s, (N, len(s))), np.broadcast_to(np.cos(ph), (N, len(s))))
        d = t[:, None] * s[None, :, None] + e[:, None] * (cs * np.cos(ph))[None, :, None] + b[:, None] * (cs * np.sin(ph))[None, :, None]
        Y = harmonics(d.reshape(-1, 3)).reshape(N, len(s), 16)
        want = o[:, 16, :3]
        print(f"{name}: albedo {(F * ws[None, :, None]).sum(1).mean():.3f}; mean {want.mean():.4f}")
        wy = np.array([.2627, .6780, .0593])
        for order in range(4):
            k = (order + 1) ** 2
            L = np.einsum("nsk,nkc->nsc", Y[..., :k], o[:, :k, :3])
            got = (F * np.maximum(L, 0) * ws[None, :, None]).sum(1)
            g, q = got @ wy, want @ wy
            print(f"   harmonics to {order}: sum {g.sum() / q.sum():.3f}, rms of the difference over the mean {np.sqrt(((g - q) ** 2).mean()) / q.mean():.3f}, median ratio {np.median(g / np.maximum(q, 1e-9)):.3f}, 5% and 95% {np.percentile(g / np.maximum(q, 1e-9), 5):.2f} {np.percentile(g / np.maximum(q, 1e-9), 95):.2f}")
        # noise of the samples: harmonic zero alone tells it badly; the lamps' first light for scale
        D = o[:, 17, :3] @ wy
        print(f"   lamps' first light beside it: {D.mean():.4f}")
