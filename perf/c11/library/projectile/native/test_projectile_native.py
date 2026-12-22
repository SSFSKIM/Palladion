"""Geometry and zero-based observations of the S09_Angled 1080p30 movie."""
import json
import subprocess

import numpy as np
import pytest

from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline.tests.wiremodel import Model
from perf.c11 import suite
from perf.c11.library.projectile.native import scene as shot


def test_catalog_distinguishes_flight_work_from_the_baked_replay():
    original, = suite.catalog(["projectile"])["shots"]
    replay, = suite.catalog(["projectile_native"])["shots"]
    assert "sampled-tables" in original["features"]
    assert "sampled-tables" not in replay["features"]
    assert "expression-paths" in replay["features"]
    assert replay["project"] == original["project"]
    with pytest.raises(ValueError):
        suite.catalog(["projectile", "projectile_native"])


def test_trail_passes_through_the_flown_poses_and_stops_one_step_short():
    with using_measure_provider(FakeStructures()):
        ax = shot.flight_axes()
        path = shot.trail(ax).get_nth_curve_function(0)
        for step, point in [(0, (0, 0)), (72, (2.4, 1.3485)), (144, (4.8, 1.797)),
                            (216, (7.2, 1.3455)), (287, (9.566667, .018934))]:
            assert path(step/287) == pytest.approx(ax.c2p(*point), abs=2e-5)
        assert shot.position(1.2) == pytest.approx((9.6, -.006))


def test_range_opens_from_the_middle_and_the_right_tip_turns_over():
    with using_measure_provider(FakeStructures()):
        ax = shot.flight_axes()
        # Blue ink extents (px) on frames 2427, 2442, 2457. Initially
        # the two left-pointing tips overlap; halfway the right tip is edge-on.
        for progress, extent in [(0., (832, 861)), (.5, (452, 1211)), (1., (70, 1623))]:
            arrow = shot.range_arrow(ax, progress)
            edges = [960 + 135*float(p[0]) for part in arrow if part.width > 1e-8
                     for p in (part.get_left(), part.get_right())]
            assert (min(edges), max(edges)) == pytest.approx(extent, abs=2)


def test_native_flight_has_a_delayed_trail_and_a_slow_replay():
    with using_measure_provider(FakeStructures()):
        scene = shot.build()
        assert scene.frame_clock == "exact"
        model = Model(scene.to_wire())
    trim, = model.clips(model.node("trail"), fb.PropertyId.TrimEnd)
    for step, fraction in [(1, 0.), (145, 144/287), (288, 1.)]:
        assert model.clip_value(trim, step/288, (1.,)) == pytest.approx((fraction,))
    # First the replay reaches x=197 px, then x=222 px; it stops
    # short of the landing until the final cut to the resultant.
    tracker = model.node("replay"), fb.PropertyId.Value
    state = model.base[tracker]

    def read(node, channel, prop, i, captured):
        assert captured and (node, prop) == tracker
        return state[i]

    xs = []
    for move in model.clips(*tracker):
        state = model.clip_value(move, 1., state, read)
        xs.append(69 + 162 * shot.position(state[0])[0])
    assert xs[:2] == pytest.approx([197, 222], abs=1)
    assert xs[-2:] == pytest.approx([1555, 1624], abs=1)


def centre(node):
    assert node["visible"]
    xy = np.array([float.fromhex(v) for v in node["geometry"]["points"]]).reshape(-1, 2)
    world = np.array([float.fromhex(v) for v in node["world"]]).reshape(4, 4).T
    pts = xy @ world[:2, :2].T + world[:2, 3]
    x, y = (pts.min(axis=0) + pts.max(axis=0)) / 2
    return 960 + 135*x, 540 - 135*y


@pytest.mark.skipif(not all(p.exists() for p in suite.TOOLS), reason="release tools")
def test_released_movie_holds_the_ball_at_both_cuts():
    from palladion.ir import container

    native, = suite.catalog(["projectile_native"])["shots"]
    with suite.private_build(native) as (root, script, env):
        _, keys = suite._build(native, script, root/"first", env)
        assert len(keys) == 3025
        assert len(set(keys[2701:2720])) == len(set(keys[2819:])) == 1
        package = root/"first/scene.pldn"
        comp = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir).Composition()
        ids = {n.Key(): str(n.Id()) for n in (comp.Nodes(i) for i in range(comp.NodesLength()))}
        # The entering ball stays at landing while its vectors reset. At
        # the other end it stays short of the new triangle until frame 2720.
        movie = {
            843: (69, 891), 987: (846, 600), 1130: (1618, 888), 1290: (1624, 892),
            1300: (1624, 892), 1303: (1624, 892), 1304: (69, 891),
            1423: (197, 803), 1424: (197, 803), 1640: (428, 684), 2000: (807, 600),
            2259: (1085, 628), 2427: (1263, 684), 2589: (1435, 767),
            2700: (1555, 842), 2701: (1555, 842), 2719: (1555, 842), 2720: (1624, 892),
        }
        for f, expected in movie.items():
            nodes = json.loads(subprocess.check_output(
                [suite.IR, "evaluate", package, "--frames", f"{f}:{f+1}"], env=env))["nodes"]
            key = b"flight-ball" if f < 1295 else b"replay-ball"
            assert centre(nodes[ids[key]]) == pytest.approx(expected, abs=1.5), f
