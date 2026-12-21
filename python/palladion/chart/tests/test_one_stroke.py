"""A demonstrated trail covers exactly the displayed edges in a single walk."""

from collections import Counter
from pathlib import Path
import runpy

import numpy as np

from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401


def test_one_stroke(release, pld_ir, tmp_path):
    source = Path(__file__).resolve().parents[4] / "examples/one_stroke/scene.py"
    ev = _run(runpy.run_path(str(source))["build"](), tmp_path, pld_ir)
    centers = {k: ev.points("network.body." + k, 0).mean(0) for k in "ABCD"}

    def nearest(p):
        return min(centers, key=lambda k: np.linalg.norm(p - centers[k]))

    links = [k for k in ev.ids if k.startswith("network.link.")]
    for stage, (frame, verdict) in enumerate(((15, "Impossible"), (135, "Open trail"), (270, "Circuit"))):
        edges = [tuple(map(nearest, ev.points(k, frame)[[0, -1]])) for k in links if ev.visible(k, frame)]
        degrees = Counter(x for edge in edges for x in edge)
        assert set(degrees) == set(centers)
        odd = {k for k, d in degrees.items() if d % 2}
        assert len(odd) == 4 - 2 * stage
        assert {k for k in centers if ev.visible("ring." + k, frame)} == odd
        assert ev.visible("rule.label." + verdict, frame)
        if stage == 0:
            continue
        trail = [tuple(map(nearest, ev.points(f"pass{stage}.{i}", frame)[[0, -1]])) for i in range(4)]
        assert Counter(map(frozenset, trail)) == Counter(map(frozenset, edges))
        assert all(a[1] == b[0] for a, b in zip(trail, trail[1:]))
        assert (trail[0][0] == trail[-1][1]) == (stage == 2)
        assert all(ev.visible(f"pass{stage}.{i}", frame) for i in range(4))
