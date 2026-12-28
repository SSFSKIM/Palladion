"""Compare raw and single-frame fitted shots. No neighbour enters a fit.

Pass the directory containing the five low-count records and optionally
also a reference tree in fit_batch's layout. This writes one contact sheet
per frame; columns are raw / spatial, rows picture / amplified signed error.
"""

import sys
from pathlib import Path

import numpy as np
from fit import mean, rebuild
from fit_batch import records, truth
from fit_io import Record
from fit_motion import srgb
from fit_split import code, guides, predict, score
from PIL import Image


def sequence(root, scene, centre, n):
    previous = None
    for j in range(centre - 2, centre + 3):
        name = f"{scene}-{j}"
        path = next(root.glob(f"*/{name}-s1-{n}.told"), root / f"{name}-s1-{n}.told")
        t = Record(path)
        parts = predict(t.p, guides(t.p))
        raw = t.look(t.p.full)
        still = t.look(rebuild(t.p, "quiet", sum(parts)))
        pair = np.hstack([raw, still])
        panel = srgb(pair)
        try:
            folder = records(root, name)
        except StopIteration:
            folder = None
        if folder is not None:
            ref = Record(next(folder.glob(f"{name}-ref-*.told")))
            answer, noise = truth(root, name, ref)
            error = code(pair) - np.tile(code(answer), (1, 2))
            for how, x in [("raw", raw), ("still", still)]:
                print(name, "s1", n, how, *np.round(score(x, answer, noise, n), 3), flush=True)
            if previous is not None:
                for how, change in zip(["raw", "still"], np.split(error - previous, 2, axis=1)):
                    h, w = np.array(change.shape) // 8
                    block = change[: 8 * h, : 8 * w].reshape(h, 8, w, 8).mean((1, 3))
                    print(
                        name,
                        how,
                        "signed block change RMS / p99",
                        round(float(np.mean(block**2) ** 0.5), 3),
                        round(float(np.quantile(abs(block), 0.99)), 3),
                        flush=True,
                    )
                    print(
                        name,
                        how,
                        "change in error RMS, pixel and 9x9 mean",
                        round(float(np.mean(change**2) ** 0.5), 3),
                        round(float(np.mean(mean(change, 4) ** 2) ** 0.5), 3),
                        flush=True,
                    )
            previous = error
            panel = np.vstack([panel, np.repeat(np.clip(128 + 6 * error[..., None], 0, 255).astype("uint8"), 3, -1)])
        else:
            previous = None
        Image.fromarray(panel).save(f"{name}-{n}-still.jpg", quality=94, subsampling=0)
        print("saved", name, flush=True)


if __name__ == "__main__":
    root, scene, centre, n = sys.argv[1:]
    sequence(Path(root), scene, int(centre), int(n))
