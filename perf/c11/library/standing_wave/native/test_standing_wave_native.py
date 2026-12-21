"""S07 movie observations and the next shot's phase pickup."""
import json
import subprocess

import numpy as np
import pytest

from perf.c11 import suite
from perf.c11.library.standing_wave.native import scene as shot


def test_replacement_changes_workload_features_without_adding_an_origin():
    old, = suite.catalog(["standing_wave"])["shots"]
    new, = suite.catalog(["standing_wave_native"])["shots"]
    assert "sampled-tables" in old["features"] and "sampled-tables" not in new["features"]
    assert "expression-paths" in new["features"] and "interference" in new["features"]
    with pytest.raises(ValueError):
        suite.catalog([old["name"], new["name"]])


def test_travelling_components_cancel_at_every_node_and_reverse_at_the_flat_hold():
    xs = np.arange(-6, 6.01, 1.5)
    a, b = shot.waves(xs, 800)
    flat_a, flat_b = shot.waves(xs, 825)
    c, d = shot.waves(xs, 850)
    np.testing.assert_allclose(a + b, [0, 1.2, 0, -1.2, 0, 1.2, 0, -1.2, 0], atol=1e-12)
    np.testing.assert_allclose(c + d, -(a + b), atol=1e-12)
    np.testing.assert_allclose(flat_a + flat_b, 0, atol=1e-12)
    assert (flat_a[4], flat_b[4]) == pytest.approx((-.6, .6))


@pytest.mark.parametrize("phase,alpha,height", [
    # The movie holds the arrows, NOT the waves, through the two fades.
    (621, .05, -.41072826), (640, .98, -.41072826),
    (641, 1., -.32149608), (675, 1., .6), (825, 1., -.6),
    (830, .9, -.6), (841, .02, -.6),
])
def test_fading_arrows_stay_joined_and_cancel(phase, alpha, height):
    pair = shot.node_pair(phase, alpha)
    for arrow, x, start, end in zip(pair, [-.13, .13], [0, height], [height, 0], strict=True):
        # The shoulders and shaft meet at one level on each side of the tip.
        vertices = np.array(arrow.get_vertices(), float)
        assert float(arrow.get_fill_opacity()) == pytest.approx(alpha)
        assert vertices[3, :2] == pytest.approx([x, -.3 + end])
        assert vertices[[0, -1], 1] == pytest.approx([-.3 + start] * 2)
        neck = -.3 + end - np.copysign(min(.2, abs(height) * .4), end - start)
        assert vertices[[1, 2, 4, 5], 1] == pytest.approx([neck] * 4)
        assert np.ptp(vertices[:, 0]) == pytest.approx(min(.2, abs(height) * .4))


def test_short_displacements_have_no_billowing_arrowheads():
    for arrow in shot.node_pair(652, 1.):
        vertices = np.array(arrow.get_vertices(), float)
        assert np.ptp(vertices[:, 0]) == pytest.approx(.05)
        assert np.ptp(vertices[:, 1]) == pytest.approx(.07519994)


@pytest.mark.skipif(not all(p.exists() for p in suite.TOOLS), reason="release tools")
def test_native_phase_at_the_movie_cuts_and_exclusive_end():
    from palladion.ir import container, schema_fb as fb

    native, = suite.catalog(["standing_wave_native"])["shots"]
    with suite.private_build(native) as (root, script, env):
        _, keys = suite._build(native, script, root/"first", env)
        assert len(set(keys[1105:1184])) == 1
        assert keys[1104] != keys[1105] != keys[1184]
        package = root/"first/scene.pldn"
        wire = container.read(package.read_bytes())
        comp = fb.ScenePackage.GetRootAs(wire.ir, 0).Composition()
        ids = {n.Key(): str(n.Id()) for n in (comp.Nodes(i) for i in range(comp.NodesLength()))}
        # Yellow centre at x=388.5 px in S07 (off the later antinode guide).
        # During each fade the blue arrow height stays fixed as this line moves.
        movie = {837: 647, 900: 619, 912: 712, 913: 712, 1000: 576, 1104: 575, 1105: 580.5,
                 1183: 580.5, 1192: 664, 1232: 609.5, 1281: 523, 1359: 432, 1395: 628.5, 1517: 735}
        arrow = {900: 55.5, 912: 55.5, 913: 43.4, 1183: 81., 1192: 81.}
        for f in [*movie, 1518]:
            nodes = json.loads(subprocess.check_output(
                [suite.IR, "evaluate", package, "--frames", f"{f}:{f+1}"], env=env))["nodes"]
            if f == 1518:
                value = nodes[ids[b"phase"]]["properties"]["value"][0]
                assert float.fromhex(value) / 30 == pytest.approx(38.43333333333336)
                continue
            x, y = screen_path(nodes[ids[b"sum"]])
            assert np.interp(388.5, x, y) == pytest.approx(movie[f], abs=1), f
            if f in arrow:
                _, ys = screen_path(nodes[ids[b"right-displacement"]])
                assert np.ptp(ys) == pytest.approx(arrow[f], abs=1), f


def screen_path(node):
    assert node["visible"]
    xy = np.array([float.fromhex(v) for v in node["geometry"]["points"]]).reshape(-1, 2)
    world = np.array([float.fromhex(v) for v in node["world"]]).reshape(4, 4).T
    x, y = (xy @ world[:2, :2].T + world[:2, 3]).T
    return 960 + 135*x, 540 - 135*y
