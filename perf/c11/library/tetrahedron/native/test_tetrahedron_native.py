"""Geometry and zero-based observations of S04_Tetrahedron (1080p30)."""
import json
import subprocess

import numpy as np
import pytest

from perf.c11 import suite


@pytest.mark.skipif(not all(p.exists() for p in suite.TOOLS), reason="release tools")
def test_release_number_and_orientation_share_the_movie_boundaries():
    from palladion.ir import container, schema_fb as fb

    shot, = suite.catalog(["tetrahedron_native"])["shots"]
    with suite.private_build(shot) as (root, script, env):
        _, keys = suite._build(shot, script, root/"first", env)
        package = root/"first/scene.pldn"
        comp = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir).Composition()
        ids = {n.Key(): str(n.Id()) for i in range(comp.NodesLength()) if (n := comp.Nodes(i)).Key()}

        def read(frame, key):
            data = subprocess.check_output([suite.IR, "evaluate", package, "--frames",
                                            f"{frame}:{frame+1}"], env=env)
            return float.fromhex(json.loads(data)["nodes"][ids[key]]["properties"]["value"][0])

        for frame, angle in [(55, 28.8), (321, 90.), (322, 90.8), (343, 90.8),
                             (410, 100.5), (500, 109.1), (588, 109.5)]:
            assert round(read(frame, b"angle"), 1) == angle, frame
        for frame, turn in [(343, 0), (587, 244), (588, 244), (762, 415),
                            (798, 450), (820, 471), (840, 490)]:
            assert read(frame, b"turn") == pytest.approx(turn), frame
        assert len(set(keys[861:])) == 1


def test_smallest_angle_through_both_relaxations():
    from perf.c11.library.tetrahedron.native import scene

    flat, free = scene.trajectories()
    # The square holds until the cut at 322. The two opposite pairs then
    # tip in different directions, before the label changes or spin begins.
    np.testing.assert_allclose(flat[:, :, 1], 0)
    assert np.sign(free[0, :, 1]).tolist() == [1, -1, 1, -1]
    for trajectory, start, travel, readings in [
        (flat, 54, 165, {54: 20., 55: 28.8, 90: 76.2, 120: 85.6, 219: 90.}),
        (free, 343, 244 + 10/11, {343: 90.8, 395: 97.2, 410: 100.5,
                                   440: 105.8, 500: 109.1, 588: 109.5}),
    ]:
        for frame, degrees in readings.items():
            t = min(1., (frame - start) / travel)
            row = t * (len(trajectory) - 1)
            i = min(int(row), len(trajectory) - 2)
            a, b = trajectory[i:i+2]
            assert round(scene.smallest_angle(a + (row-i)*(b-a)), 1) == degrees, frame


def test_held_square_has_four_meeting_arcs_over_lobes_behind_the_centre():
    from perf.c11.library.tetrahedron.native import scene

    flat, _ = scene.trajectories()
    view = scene.camera(flat[-1], 0., np.pi/2)
    _, lobes, atoms = scene.molecule(view, hydrogen=0., opacity=1.)
    arcs = list(scene.arcs(view, 1.))
    # Frame 219: a 115 px blue ring about the central disc, crossing
    # the long axes of the yellow ellipses in all four quadrants.
    centre = np.array(atoms[0][0].get_center())
    corners = [(877, 488), (877, 673), (692, 673), (692, 488)]
    for lobe, arc, following, expected in zip(lobes, arcs, arcs[1:]+arcs[:1], corners, strict=True):
        x, y, _ = lobe.get_center()
        assert (960+135*x, 540-135*y) == pytest.approx(expected, abs=1.)
        assert lobe.z_index < atoms[0][0].z_index < arc.z_index
        np.testing.assert_allclose(arc.get_end(), following.get_start(), atol=1e-9)
        radius = np.linalg.norm(np.asarray(arc.get_anchors() - centre, float), axis=1)
        np.testing.assert_allclose(135 * radius, 115, atol=.5)


@pytest.mark.parametrize("tick,centres", [
    # Hydrogen disc centres in pixels, in model order. Rear discs lose
    # some bright pixels to the bond that paints over them.
    (415, [(686, 501), (626, 675), (873, 408), (951, 738)]),  # frame 762
    (450, [(764, 508), (600, 699), (803, 402), (971, 712)]),  # 798
    (471, [(814, 508), (598, 715), (758, 402), (968, 696)]),  # 820, braking
    (490, [(831, 506), (602, 720), (743, 403), (964, 691)]),  # 840
])
def test_turn_and_braking_keep_perspective_and_depth_order(tick, centres):
    from perf.c11.library.tetrahedron.native import scene

    _, free = scene.trajectories()
    directions = scene.camera(free[-1], float(scene.yaw(tick)), .32)
    bonds, _, atoms = scene.molecule(directions, hydrogen=1., opacity=1.)
    carbon, *hydrogens = list(atoms)[1:]
    for atom, bond, expected in zip(hydrogens, bonds, centres, strict=True):
        body, glint = atom
        x, y, _ = body.get_center()
        assert (960+135*x, 540-135*y) == pytest.approx(expected, abs=2.)
        assert body.z_index == glint.z_index
        if body.width > 2 * .17 * 1.55:
            assert carbon[0].z_index < bond.z_index < body.z_index
        elif tick == 490 and atom is hydrogens[1]:
            # In the final pose the lower left disc is just behind the
            # centre. Its small depth bias puts it in front of the bond.
            assert bond.z_index < body.z_index < carbon[0].z_index
        else:
            assert body.z_index < bond.z_index < carbon[0].z_index
