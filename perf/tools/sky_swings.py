#!/usr/bin/env python3
"""How much a film's error against the exact one swings, tile by tile: what is seen as pulsing or stepping light.

  sky_swings.py OURS.rgba EXACT.rgba [--size 1920x1080] [--first 36] [--tile 24] [--window 24] [--worst 5]

Two films of the same frames as `pld-sky-frames` writes them: RGBA8 in a row, no header. By the mean luma of tiles of 24 x 24
pixels, in codes of 255, the difference from the exact film is followed over windows of 24 frames, one every 4. Its rms about
its own mean in a window is the tile's swing, and a tile counts by its worst window: over .9 a whole area that steps is seen,
over .34 a dark blotch may be. A constant error doesn't count, so read the mean beside it. Then the worst places, each with all
tiles about it that swing at least half as much in the same window.
"""
import argparse

import numpy as np


def tiles(path, w, h, t):
    film = np.memmap(path, np.uint8, "r").reshape(-1, h, w, 4)
    down, across = h // t, w // t
    luma = np.array([0.2126, 0.7152, 0.0722], np.float32)
    return np.stack([(f[: down * t, : across * t, :3].astype(np.float32) @ luma).reshape(down, t, across, t).mean((1, 3)) for f in film])


def about(near, y, x):
    seen, todo = {(y, x)}, [(y, x)]
    while todo:
        a, b = todo.pop()
        for c, d in ((a + 1, b), (a - 1, b), (a, b + 1), (a, b - 1)):
            if 0 <= c < near.shape[0] and 0 <= d < near.shape[1] and near[c, d] and (c, d) not in seen:
                seen.add((c, d))
                todo.append((c, d))
    return seen


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("ours")
p.add_argument("exact")
p.add_argument("--size", default="1920x1080")
p.add_argument("--first", type=int, default=0, help="the films' first frame, for the report alone")
p.add_argument("--tile", type=int, default=24)
p.add_argument("--window", type=int, default=24)
p.add_argument("--worst", type=int, default=5)
a = p.parse_args()
w, h = map(int, a.size.split("x"))
ours, exact = (tiles(f, w, h, a.tile) for f in (a.ours, a.exact))
if len(ours) != len(exact) or len(ours) < 2:
    raise SystemExit(f"{len(ours)} and {len(exact)} frames: the two films must have the same ones, two at least")
error = ours - exact
steps = np.abs(np.diff(error, axis=0))
long = min(a.window, len(error))
starts = range(0, len(error) - long + 1, 4)
swing = np.stack([error[s : s + long].std(0) for s in starts])
most = swing.max(0)
print(f"error: mean of tiles {np.abs(error).mean():.3f}; from a frame to the next p99 {np.quantile(steps, .99):.2f}, max {steps.max():.2f}")
print(f"swing within {long} frames: rms p99 {np.quantile(most, .99):.2f}, max {most.max():.2f}; of {most.size} tiles over .34: {(most > .34).sum()}, over .9: {(most > .9).sum()}")
done = np.zeros_like(most, bool)
for k in np.argsort(-most.ravel()):
    y, x = divmod(int(k), most.shape[1])
    if done[y, x]:
        continue
    if a.worst == 0:
        break
    a.worst -= 1
    at = int(swing[:, y, x].argmax())
    patch = about(swing[at] > 0.5 * most[y, x], y, x)
    for c in patch:
        done[c] = True
    down, across = [c[0] for c in patch], [c[1] for c in patch]
    e = error[starts[at] : starts[at] + long, y, x]
    high, low = int(e.argmax()), int(e.argmin())
    print(f"  at ({x * a.tile}, {y * a.tile}): rms {most[y, x]:.2f}, {np.ptp(e):.1f} codes peak to peak in {abs(high - low)} frames from frame {a.first + starts[at] + min(high, low)}, "
          f"{(max(across) - min(across) + 1) * a.tile} x {(max(down) - min(down) + 1) * a.tile} pixels; " + " ".join(f"{v:.1f}" for v in e))
