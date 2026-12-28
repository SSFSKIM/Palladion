"""How far a stretch's light holds still:   motion.py EXACT ARM...   (folders of NUMBER.ppm)

The error of a picture's blocks of 8 x 8 pixels against the exact, in codes of 255, the three colours each. `off`: its rms. `step`: the rms of
its change from one frame to the next: what swims, crawls or steps does so there, however right the mean is. `over 1`, `over 3`: how many of
100 blocks change by more in a frame. `turns`: the share of that change that goes back in the next frame (flicker), against what goes on (drift):
the mean of -d(t) d(t+1) over that of d(t)^2; noise that is new in every frame has .5. Where the change is largest, and of which frame."""
import os
import sys

import numpy as np

T = 8


def blocks(path):
    with open(path, "rb") as f:
        assert f.readline().strip() == b"P6"
        w, h = map(int, f.readline().split())
        f.readline()
        a = np.frombuffer(f.read(), np.uint8).reshape(h, w, 3).astype(np.float32)
    return a[: h // T * T, : w // T * T].reshape(h // T, T, w // T, T, 3).mean((1, 3))


exact, arms = sys.argv[1], sys.argv[2:]
names = sorted(set.intersection(*[{n for n in os.listdir(d) if n.endswith(".ppm")} for d in [exact, *arms]]), key=lambda n: int(n[:-4]))
E = [blocks(f"{exact}/{n}") for n in names]
print(f"{len(names)} frames, {names[0][:-4]} to {names[-1][:-4]}")
print(f"{'arm':22s} {'off':>6s} {'step':>6s} {'over 1':>7s} {'over 3':>7s} {'turns':>6s}   most at x,y (block) frame; the ten blocks that change most, rms")
first = None
for d in arms:
    e = np.stack([blocks(f"{d}/{n}") - x for n, x in zip(names, E)])
    s = np.diff(e, axis=0)
    size = np.sqrt((s * s).mean(3))
    turns = -(s[:-1] * s[1:]).mean() / max((s * s).mean(), 1e-9)
    k, y, x = np.unravel_index(size.argmax(), size.shape)
    by = np.sqrt((s * s).mean((0, 3)))
    top = [f"{b % by.shape[1] * T},{b // by.shape[1] * T}:{by.flat[b]:.1f}" for b in np.argsort(-by, axis=None)[:200:20]]
    print(f"{os.path.basename(d.rstrip('/')):22s} {np.sqrt((e * e).mean()):6.2f} {np.sqrt((s * s).mean()):6.3f} {100 * (size > 1).mean():7.2f} {100 * (size > 3).mean():7.2f} {turns:6.2f}   {size.max():.1f} at {x * T},{y * T} {names[k + 1][:-4]}; {' '.join(top)}")
    np.save(f"{d.rstrip('/')}.step.npy", by.astype(np.float16))
