"""Check ratios of neighbourhood sums against the best available base.

Keeps glints and unblocked first-hit light from the target. Of the target's
*indirect* light, only the two material colours enter the calculation.
"""

import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from time import perf_counter

import numpy as np
from fit import mean
from fit_batch import names, records, truth
from fit_io import Record
from fit_split import components, score


def images(src, dst, guard):
    lamp, shadow, matte, mirror = components(src)
    # The carrier shares change across an edge. Sum over the rays that
    # belong to the lobe before dividing, never average light/carrier.
    num = np.concatenate([(lamp + shadow).clip(0), matte, mirror], -1)
    den = np.concatenate([lamp, src.albedo, src.metal], -1).clip(0)
    whole = np.concatenate([num, den], -1)

    def apply(s):
        a, b = np.split(s, 2, -1)
        lit, f, g = np.split(a / b.clip(1e-8), 3, -1)
        lit = np.where(b[..., :3] > 1e-8, lit.clip(0, 1), 1)
        incoming = f * dst.albedo + g * dst.metal
        weight = dst.cover / dst.cover.mean(2, keepdims=True).clip(1e-8)
        # Leave emission outside lamp visibility.
        glow = np.minimum(dst.quiet, dst.own[:, :, None])
        return glow + (dst.quiet - glow) * lit[:, :, None] + weight[..., None] * incoming[:, :, None]

    if not guard:
        for r in (0, 1, 2):
            yield f"box{r}", apply(mean(whole, r))
        return

    # A narrow bilateral check, with different support for each signal.
    # More sensitive to surface tilt for mirrors than diffuse bounce.
    def shift(x):
        return np.roll(x, (i, j), (0, 1))

    def diff(x):
        return ((x - shift(x)) ** 2).sum(-1)

    s = whole.copy()
    for radius in (1, 2):
        for i in range(-radius, radius + 1):
            for j in range(-radius, radius + 1):
                if max(abs(i), abs(j)) != radius:
                    continue
                tilt = diff(src.normal)
                material = diff(src.albedo) + diff(src.metal)
                dz = ((src.z - shift(src.z)) / (0.02 * src.z + 0.0001)) ** 2
                agreement = np.exp(-8 * material - dz - 5 * tilt)
                if i < 0:
                    agreement[i:] = 0
                if i > 0:
                    agreement[:i] = 0
                if j < 0:
                    agreement[:, j:] = 0
                if j > 0:
                    agreement[:, :j] = 0
                other = shift(whole)
                for k, w in enumerate((agreement * np.exp(-8 * tilt), agreement, agreement * np.exp(-40 * tilt))):
                    for m in (3 * k, 9 + 3 * k):
                        s[..., m : m + 3] += other[..., m : m + 3] * w[..., None]
        yield f"edge{radius}", apply(s)


def run(args):
    root, name, n = args
    folder = records(root, name)
    ref = Record(next(folder.glob(f"{name}-ref-*.told")))
    answer, noise = truth(root, name, ref)
    assert noise is not None
    trial = Record(folder / f"{name}-s1-{n}.told")
    start = perf_counter()
    for guard in (False, True):
        for label, x in images(trial.p, ref.p, guard):
            v = score(ref.look(x), answer, noise, n)
            assert np.isfinite(v).all()
            print(name, "s1", n, label, *[round(float(k), 3) for k in v], flush=True)
    print(name, n, "seconds", round(perf_counter() - start, 2), flush=True)


if __name__ == "__main__":
    root, ns = sys.argv[1:]
    with ProcessPoolExecutor(2) as pool:
        list(pool.map(run, [(Path(root), name, int(n)) for n in ns.split(",") for name in names]))
