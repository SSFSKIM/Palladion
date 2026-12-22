"""Count the paths in the evaluated drawing, including the one using both shortcuts."""

from pathlib import Path
import runpy

import numpy as np

from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.chart.tests.test_graph import sample


def test_two_shortcuts_add_seven_paths(release, pld_ir, tmp_path):
    source = Path(__file__).resolve().parents[4] / "examples/routes/scene.py"
    frames = (30, 78, 120, 168, 210)  # all three holds and the middle of each change
    ev = _run(runpy.run_path(str(source))["build"](), tmp_path, pld_ir, frames=frames)
    counts = {n["key"]: n["kind"]["value"]["source"] for n in ev.nodes if n.get("key", "").startswith("count.")}

    boxes = {}
    for v in "SABCMDEFT":
        body = "map.body." + v
        pts = ev.points(body, 30)[:, :2]
        for frame in frames:
            assert ev.visible(body, frame) and ev.visible("map.label." + v, frame)
            np.testing.assert_allclose(ev.points(body, frame)[:, :2], pts, atol=1e-6)
        boxes[v] = pts.min(0), pts.max(0)

    def port(point):
        x, y = point[:2]
        [v] = [v for v, (lo, hi) in boxes.items()
               if min(abs(x - lo[0]), abs(x - hi[0])) < 1e-6 and lo[1] < y < hi[1]]
        return v

    links = [k for k in ev.ids if k.startswith("map.link.")]
    # An empty intermediate stop means taking the shortcut.
    left, right = list("ABC"), list("DEF")
    holds = ((30, left, right), (120, [*left, ""], right), (210, [*left, ""], [*right, ""]))
    for frame, incoming, outgoing in holds:
        routes = {}
        for key in links:
            if ev.visible(key, frame):
                path = ev.points(key, frame)
                edge = port(path[0]) + port(path[-1])
                assert edge not in routes and path[0, 0] < path[-1, 0]
                routes[edge] = key

        def walks(v):
            if v == "T":
                return {"T"}
            return {v + rest for a, b in routes if a == v for rest in walks(b)}

        paths = walks("S")
        assert paths == {f"S{u}M{v}T" for u in incoming for v in outgoing}
        [count] = [label for k, label in counts.items() if ev.visible(k, frame)]
        assert count == f"{len(incoming)} × {len(outgoing)} = {len(paths)} paths"

    # Only the new link fades in. Every surviving link keeps its key and geometry.
    for edge, key in routes.items():
        path = ev.points(key, 210)
        for frame in frames:
            mid = {"SM": 78, "MT": 168}.get(edge, 0)
            assert ev.visible(key, frame) == (frame >= mid)
            if frame >= mid:
                assert ev.style(key, frame)[7] == (.5 if frame == mid else 1.)
                np.testing.assert_allclose(ev.points(key, frame), path, atol=1e-6)

    for edge, obstacle in (("SM", "C"), ("MT", "F")):
        path = ev.points(routes[edge], 210)
        lo, hi = boxes[obstacle]
        chord = np.linspace(path[0], path[-1], 101)[:, :2]
        assert np.any(np.all((lo < chord) & (chord < hi), axis=1))
        ink = sample(path)
        for v, (lo, hi) in boxes.items():
            if v not in edge:
                assert not np.any(np.all((lo - .1 < ink) & (ink < hi + .1), axis=1))
