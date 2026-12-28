"""Upper bounds from c12/parts-of-chance, not ordinary .told records.

Compare pre-look second moments with the same moments costed by display
sensitivity. Reprice once more by the actually observed squared difference
of two ordinary 64-path pictures at each 8x8 tile.
"""

import json
import sys
from pathlib import Path

import numpy as np
from fit import luma
from fit_batch import names, records
from fit_io import Record, film
from fit_split import code


def tile(x):
    h, w = np.array(x.shape[:2]) // 8
    return x[: 8 * h, : 8 * w].reshape(h, 8, w, 8, *x.shape[2:]).mean((1, 3))


def variance(p, m):
    # Each plane is a square root. Half of the 1,024 samples contribute
    # each paired difference; the shader included the factor 1/2 already.
    total = p[0] ** 2 - m**2
    after = 2 * p[1] ** 2
    ray = 2 * p[2] ** 2 - after
    lamp = 2 * p[3] ** 2
    return np.stack([ray, lamp, after, total - ray - lamp - after], axis=-1)


def price(x):
    # Pool signed differences before clipping: an imprecise subtraction
    # in a pixel should not create variation where there is none.
    a = tile(x).reshape(-1, 4)
    total = a.sum(1).clip(0)
    nonnegative = a.clip(0)
    normalized = nonnegative / np.maximum(1e-20, nonnegative.sum(1, keepdims=True))
    return normalized * total[:, None]


def table(name, kind, a):
    b = a.sum(0)
    assert np.isfinite(b).all() and np.all(b >= 0)
    baseline = b.sum()
    print(
        name,
        kind,
        "weights",
        *np.round(100 * b / baseline, 2),
        "without",
        *np.round(baseline / (baseline - b), 3),
        "without two 12/13/23",
        *[round(float(baseline / (baseline - b[i] - b[j])), 3) for i, j in ((0, 1), (0, 2), (1, 2))],
        "paths",
        round(float(baseline / len(a) / 9), 2),
        flush=True,
    )
    print(
        name,
        kind,
        "8-minimum",
        *[round(float(np.maximum(8, (a.sum(1) - (0 if i < 0 else a[:, i])) / 9).mean()), 2) for i in range(-1, 4)],
        flush=True,
    )


def run(root, name):
    path = next(root.glob(f"tP/{name}-s1-1024.told"), root / f"{name}-s1-1024.told")
    with path.open("rb") as f:
        hdr = json.loads(f.read(1024))
    n, h, w = hdr["samples"], hdr["height"], hdr["width"]
    assert n == 1024
    half = np.memmap(path, dtype="<f2", mode="r", offset=1024, shape=(84, h, w))
    rgb = half[:16].reshape(4, 4, h, w)[:, :3].mean(0, dtype="f").transpose(1, 2, 0)
    shown = half[81:84].astype("f").transpose(1, 2, 0)
    lit = half[36:48].reshape(4, 3, h, w).mean(0, dtype="f").transpose(1, 2, 0)
    own = half[48:51].astype("f").transpose(1, 2, 0)
    m = luma(rgb).astype("d")
    v = variance(half[72:76].astype("d"), m)
    total = v.sum(2)
    # Same +/- one standard error finite difference as stepOf, without
    # a separate high-population second moment (not in the file).
    rel = (np.sqrt(total.clip(0) / (n - 1)) / m.clip(1e-10)).astype("f")

    def view(scale):
        return code(film(rgb * scale[..., None]) + shown)

    spread = 0.5 * (view(1 + rel) - view((1 - rel).clip(0)))
    wgt = (0.9 * spread) ** 2 * n / total.clip(1e-20)
    wgt = np.where((total > 0) & (m > 0), wgt, 0)
    cost = v * wgt[..., None]
    direct = (half[77].astype("d") ** 2 - luma(lit - own) ** 2).clip(0)
    glint = half[17:24:2].max(0) > 0
    print(
        name,
        "raw fractions",
        *np.round(v.sum((0, 1)) / total.sum(), 4),
        "display signed",
        *np.round(cost.sum((0, 1)) / cost.sum(), 4),
        "upper all direct",
        round(float((direct * wgt).sum() / cost.sum()), 4),
        "glint share",
        round(float(cost[glint].sum() / cost.sum()), 4),
        flush=True,
    )
    p = price(cost)
    table(name, "display", p)
    table(name, "no-glint", price(cost * (~glint)[..., None]))
    folder = records(root, name)

    def sample(seed):
        t = Record(folder / f"{name}-{seed}-64.told")
        return code(t.look(t.p.full))

    obs = tile((sample("s1") - sample("s2")) ** 2 * 32).ravel()
    fractions = p / np.maximum(p.sum(1, keepdims=True), 1e-20)
    # If the moment model finds no variation at a tile with raw error,
    # that error cannot be claimed for a particular cure.
    fractions[p.sum(1) == 0, 3] = 1
    table(name, "observed", fractions * obs[:, None])


if __name__ == "__main__":
    for name in sys.argv[2:] or names:
        run(Path(sys.argv[1]), name)
