"""Paired build costs and package growth; run from the checkout root with tools/env.

Compare the same fixed-family plays with and without the stepped callbacks,
using three release fixture shapes stretched to 6 seconds / 180 frames. The
control is a build cost baseline, not an assertion of visual equivalence.
"""

import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import tempfile
from time import perf_counter

import numpy as np

sys.path.insert(0, str(Path.cwd() / "python"))

from palladion.animation.tests import test_bake_lifecycle as cases  # noqa: E402
from palladion.animation import bake  # noqa: E402


def scene(name, active):
    p, c = cases.p, cases.c
    if active:
        actors, _, change, _ = cases._actors(p, c, name)
    else:
        # No attachment at all: clear_updaters still leaves the original
        # calls in the admission history and would not be a plain baseline.
        a, b, d = p.Dot(), p.Dot(c.UP), p.Dot(c.DOWN)
        grouped = name in ("mixture", "group_hold")
        actors = [a, p.VGroup(b, d)] if grouped else [a, b, d]
        subject = actors[1] if name == "group_hold" else a
        change = subject.animate(run_time=.5).shift(2 * c.RIGHT)
    s = cases.Scene(fps=30, frame_clock="manim")
    s.add(*actors)
    s.timeline = cases.Sequential(change, cases.Wait(5.5, frozen_frame=False))
    return s


def measure(name, active, out):
    w, package = out / "scene.wire", out / "scene.pldn"
    start = perf_counter()
    s = scene(name, active)
    if active:
        samples = bake.record(s)
        s = scene(name, active)
        bake.provide(s, samples)
    recorded = perf_counter()
    wire, check = bake.compiled(s)
    w.write_bytes(wire)
    subprocess.run([os.environ["PALLADION_PLD_IR"], "build", str(w), "-o", str(package)], check=True,
                   stdout=subprocess.DEVNULL)
    bake.accept(check, package)
    end = perf_counter()
    return np.array([(end - start) * 1e3, (recorded - start) * 1e3, package.stat().st_size])


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        for name in ("bound", "group_hold", "mixture"):
            pairs = []
            for i in range(4):
                first, second = (i % 2 == 0, i % 2 != 0)
                pair = {active: measure(name, active, Path(tmp)) for active in (first, second)}
                if i:
                    pairs.append(pair)
            delta = np.median([pair[True] - pair[False] for pair in pairs], axis=0) / 180
            base = median(pair[False][0] for pair in pairs) / 180
            print(f"{name}: {base:.3f} ms/frame baseline, {delta[0]:+.3f} ms/frame total, "
                  f"{delta[1]:+.3f} ms/frame recording, {delta[2]:+.1f} bytes/frame", flush=True)
