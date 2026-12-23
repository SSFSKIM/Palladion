"""Writes cpp/render/shadows/src/points.inc: where a lamp is asked, and from where in a pixel and when.

    python3 shaders/shadows/points.py > cpp/render/shadows/src/points.inc        (needs scipy)

Two tables, for 2 and for 4 rays a pixel: four runs of 32, and of 64, points of a scrambled Sobol sequence in five
dimensions, two over the lamp, two over the pixel, one over the shutter. Every run, and every few in a row of one, are
well spread by themselves. The k-th of each run lies in the same cell of a grid on the lamp, so one of each k is even
whichever runs they come from, and all four runs together are four times as fine. How neighbouring pixels share them is
shared_rays.slang's. Of 200 scrambles the one whose points stand farthest apart is taken.
"""

import math

import numpy as np
from scipy.stats import qmc

BLOCK, RUNS = 16, 4  # the pixels of a block, which share a run


def spread(points, size):
    head = points[:size]
    apart = np.abs(head[:, None] - head[None]) + np.eye(size)[..., None] * 9
    on = lambda a, b: np.sqrt((apart[..., a:b] ** 2).sum(2)).min() * math.sqrt(size)  # noqa: E731
    return on(0, 2) + 0.5 * on(2, 4)


def best(run, each):
    found = [qmc.Sobol(5, scramble=True, seed=seed).random(run * RUNS) for seed in range(200)]
    return max(found, key=lambda points: sum(spread(points, size) for size in {each, 4 * each, run * RUNS}))


def nested(points, run):
    bits = int(math.log2(run))
    across, down = 1 << (bits + 1) // 2, 1 << bits // 2
    cell = lambda p: np.floor(p[:, 0] * across).astype(int) * down + np.floor(p[:, 1] * down).astype(int)  # noqa: E731
    first = cell(points[:run])
    assert len(set(first)) == run
    out = [points[:run]]
    for k in range(1, RUNS):
        part = points[k * run : (k + 1) * run]
        at = {c: i for i, c in enumerate(cell(part))}
        out.append(part[[at[c] for c in first]])
    return np.concatenate(out)


print("// Written by shaders/shadows/points.py, in parts of 2^24.")
for each in (2, 4):
    run = BLOCK * each
    print(f"constexpr std::uint32_t kPoints{each}[{run * RUNS}][5] = {{")
    for row in np.floor(nested(best(run, each), run) * 2**24).astype(int):
        print("{" + ", ".join(str(v) for v in row) + "},")
    print("};")
