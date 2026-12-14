"""Untimed spike counts. Argument: directory containing the three seed_*.py scenes.
Exercise real registered callbacks, not scheduling or playback: seed endpoint-inclusive
nominal exact-clock calls; use stand-in tracker values and count an M1 refusal separately.
"""

from collections import Counter
from inspect import signature
from pathlib import Path
from runpy import run_path
import sys

from palladion import Dot, VGroup
from palladion.animation import bake, updaters
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait


class Counting(bake._Working):
    def __init__(self, serve):
        super().__init__(None)
        self.serve = serve
        self.counts = Counter()
        self.reached = set()

    def read(self, node, prop):
        self.counts["source"] += 1
        self.counts[node.type_name] += 1
        self.reached.add(id(node))
        if prop == "value":
            return (self.frame * .2, 0.) if self.serve else None
        return super().read(node, prop)


def count(name, scene, calls, *, serve=True):
    source = Counting(serve)
    b = bake.Builder(source)
    fns = [(h, fn, "dt" in signature(fn).parameters)
           for top in scene._handles for h in top.get_family() for fn in updaters._attached_now(h)]
    c = source.counts
    assert fns
    for k in range(calls):
        source.frame = k
        for h, fn, dt in fns:
            source.reached.clear()
            c["calls"] += 1
            try:
                got = b.call(h, [(fn, (0. if k == 0 else .1) if dt else None)], k)
            except DiagnosticError as e:
                assert not serve and "BAKE_ANIMATED_READ" in str(e)
                c["refused"] += 1
                break
            for (_, prop), (n, val) in got.items():
                source.write(n, prop, val, k)
                source.reached.add(id(n))
                c["writes"] += 1
            c["nodes incl root"] += len(source.reached)
    print(name, dict(c), flush=True)


def scatter():
    # A dense dot plot. Sixty-four independent highlights follow individual points.
    pts = [Dot((i % 128 * .1 - 6.4, i // 128 * .1 - 4., 0.), radius=.022) for i in range(128 * 80)]
    highlights = []
    for i in range(64):
        h = Dot(radius=.05)
        target = pts[i * 157]
        h.add_updater(lambda m, dt, target=target: m.move_to(target).shift(dt * C.UP).set_fill(opacity=.8))
        highlights.append(h)
    s = Scene(fps=10)
    s.add(VGroup(*pts), VGroup(*highlights))
    s.timeline = Sequential(Wait(10))
    print("scatter:", len(s.core.root.children), "nodes,", sum(len(h._pts) for h in pts + highlights), "points",
          flush=True)
    count("scatter first two frames", s, 2)


if __name__ == "__main__":
    for file in sorted(Path(sys.argv[1]).glob("seed_*.py")):
        make = run_path(str(file))["make"]
        spin = file.stem == "seed_dt_spin"
        if not spin:
            count(file.stem + " denied", make(), 1, serve=False)
        count(file.stem, make(), 9 if spin else 8)
    scatter()
