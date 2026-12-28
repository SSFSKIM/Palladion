"""Recompute the wide-fit comparison from the saved tiles and pictures.

Input: SCENE-FRAME-noise.npy, SCENE-FRAME-ref.pic.npy and
SCENE-FRAME-SEED-COUNT-METHOD[.pic].npy. Group runs before interpolating.
"""

import sys
from pathlib import Path

import numpy as np


def read(folder, stem):
    a = np.load(folder / f"{stem}.npy", allow_pickle=False)
    assert a.shape == ((540, 960) if stem.endswith(".pic") else (67, 120))
    assert np.isfinite(a).all() and np.min(a) >= 0
    return a.astype(np.float64)


def cost(mse, ns):
    """Find the first measured crossing of 3 codes. Continue as 1/N
    outside the measured bracket; interpolate log MSE against log N.
    """
    good = mse <= 9
    answer = mse[-1] * ns[-1] / 9
    for i in range(len(ns) - 2, -1, -1):
        use = (~good[i]) & good[i + 1]
        low = mse[i][use]
        high = mse[i + 1][use].clip(1e-6)
        alpha = np.log(low / high) / np.log(ns[i + 1] / ns[i])
        answer[use] = ns[i] * (low / 9) ** (1 / alpha)
    answer[good[0]] = mse[0][good[0]] * ns[0] / 9
    return answer.clip(8)


def report(folder, name):
    noise = read(folder, name + "-noise")
    ref = read(folder, name + "-ref.pic")
    for key in ["raw", "own", "first", "known", "known2", "looks"]:
        rows = []
        rounded = []
        ns = []
        for n in (16, 32, 64, 128):
            scores = []
            images = []
            for seed in ("s12",) if n == 128 else ("s1", "s2"):
                stem = f"{name}-{seed}-{n}-{key}"
                if not (folder / f"{stem}.npy").exists():
                    continue
                scores.append(read(folder, stem))
                # Repeat from half precision saved pictures, before noise
                # subtraction. Projection uses the unquantized float32 maps.
                diff = read(folder, stem + ".pic") - ref
                images.append((diff[:536] ** 2).reshape(67, 8, 120, 8).mean((1, 3)))
            if scores:
                ns.append(n)
                rows.append((np.mean(scores, 0) - noise).clip(0))
                rounded.append((np.mean(images, 0) - noise).clip(0))
        if len(ns) < 2:
            continue
        v = np.array(rows)
        count = cost(v, ns)
        again = cost(np.array(rounded), ns)
        later = np.any((v[:-1] <= 9) & (v[1:] > 9), axis=0)
        # Fraction of work paid outside the measured interval.
        beyond = count[count > ns[-1]].sum() / count.sum()
        at64 = v[ns.index(64)]
        tail = np.quantile(np.sqrt(at64), [0.99, 0.999])
        print(
            name,
            key,
            ns,
            "paths %.3f from-halves %.3f beyond %.3f recross %.3f p99 %.3f p999 %.3f RMS %.3f"
            % (count.mean(), again.mean(), beyond, later.mean(), *tail, np.sqrt(at64.mean())),
            flush=True,
        )
        if ns[-1] == 128:
            before = cost(v[:-1], ns[:-1]).mean()
            print(name, key, "using 64 as last %.3f; MSE ratio 128/64 %.3f" % (before, v[-1].mean() / at64.mean()))


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    for f in sorted(folder.glob("*-noise.npy")):
        report(folder, f.name.removesuffix("-noise.npy"))
