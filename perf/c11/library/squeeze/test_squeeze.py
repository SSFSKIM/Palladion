"""S06_Squeeze: checks against the 1080p30 base movie, no reference files needed."""
from collections import namedtuple
import os
import subprocess
import sys

import numpy as np
import pytest

from perf.c11 import suite


@pytest.fixture(scope="module")
def film():
    from perf.c11.library.squeeze.scene import simulate
    return simulate()


def test_box_clock_and_compression(film):
    # A paused updater starts every play and live wait, but *not* frame 1672:
    # that keyframe is the encoder's intra period within a long wait.
    same = [i for i in range(120, 1895) if film[i].poses == film[i-1].poses]
    assert same == [143, 180, 210, 287, 323, 384, 474, 557, 593, 629, 693, 729,
                    777, 829, 865, 906, 942, 1008, 1179, 1215, 1320, 1356, 1398, 1422, 1712, 1748]
    assert (film[384].volume, film[429].volume, film[474].volume) == pytest.approx((2, 1.5, 1))
    assert all(film[i].volume > film[i + 1].volume for i in range(384, 474))
    # The gas freezes through the closing fade.
    assert film[1910].poses == film[1894].poses


def test_equilibrium_and_net_reaction(film):
    # Every step retains the same atoms. In particular compressing alone does
    # not change the counts, just the concentrations and the quotient.
    for i in range(119, 1928):
        s = film[i]
        assert 2*s.dimer + s.monomer == 24
        assert len(s.poses) == s.dimer + s.monomer
    for i, expected in [(369, (8, 8, .04, .04, .04)), (500, (8, 8, .08, .08, .08)),
                        (1009, (8, 8, .08, .08, .08)), (1010, (9, 6, .06, .09, .04))]:
        s = film[i]
        assert (s.dimer, s.monomer, s.no2, s.n2o4, s.q) == pytest.approx(expected)
    # A swap has *two* rings; at the first NO2 contact after the association cue
    # there is only one. Starts from white ring pixels in the decoded gas window.
    assert {i: len(s.flashes) for i, s in enumerate(film) if s.flashes and not film[i-1].flashes} == {
        357: 2, 555: 2, 774: 2, 983: 2, 1010: 1, 1195: 2, 1415: 2, 1646: 2, 1860: 2}


def test_seed_and_motion(film):
    # Midpoints of pairs of blue nitrogen dots (in the dimer the two
    # nitrogen atoms straddle the centre). An integrator that loses a step,
    # draws RNG values in the wrong order or clips to the old wall misses them.
    for i, xy in [(119, (220.5, 414.5)), (119, (609, 521)), (250, (321, 770.5)),
                  (384, (290.5, 420)), (500, (833.5, 453.5)), (680, (713.5, 510)),
                  (950, (608, 611)), (1015, (591, 544.5)), (1800, (771.5, 378))]:
        points = np.array([(960 + 135*x, 540 - 135*y) for big, x, y, angle in film[i].poses.values() if big])
        assert np.linalg.norm(points-xy, axis=1).min() < 2, (i, xy)


def staged_shot():
    """The suite's squeeze shot (scene.py and checkpoints.json), once the release tools exist."""
    if not all(p.is_file() for p in suite.TOOLS):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release binaries")
        pytest.skip("needs release pld-ir, palladion and palladiond")
    shot, = suite.catalog(["squeeze"])["shots"]
    return shot


Draw = namedtuple("Draw", "pixels color opacity")


@pytest.fixture(scope="module")
def package():
    """An isolated CPU-only scene build; collect paths after evaluating the timeline."""
    from palladion.ir import container, schema_fb as fb

    with suite.private_build(staged_shot()) as (root, script, env):
        out = root/"out"
        subprocess.run([sys.executable, "-B", script, "--build", "--no-cache", "--out", out],
                       env=env, check=True)
        path = out/"scene.pldn"
        data = container.read(path.read_bytes())
        pkg = fb.ScenePackage.GetRootAs(data.ir)
        comp = pkg.Composition()
        resources = dict(data.resources)

        def owner(node):
            names = []
            while node >= 0:
                obj = comp.Nodes(node)
                if obj.Key():
                    names.append(obj.Key().decode())
                node = obj.Parent()
            return "/".join(reversed(names))

        def snapshot(frame):
            target = root/"snapshot"
            subprocess.run([suite.IR, "snapshot", path, "--frame", str(frame), "-o", target], env=env, check=True)
            step = fb.FrameSnapshot.GetRootAs(target.read_bytes()).Overlay().Steps(0)
            draws = {}
            for d in map(step.Draws, range(step.DrawsLength())):
                if d.Opacity() <= 0:
                    continue
                geom = d.Geometry()
                if d.GeometryType() == fb.Geometry2D.PathGeometry:
                    g = fb.PathGeometry()
                    g.Init(geom.Bytes, geom.Pos)
                    points = fb.PathData.GetRootAs(resources[g.Path().BytesAsNumpy().tobytes()]).PointsAsNumpy()
                else:
                    g = fb.InlinePath()
                    g.Init(geom.Bytes, geom.Pos)
                    points = np.array([(q.X(), q.Y()) for q in map(g.Points, range(g.PointsLength()))]).ravel()
                a, b, c, e, tx, ty = d.Transform().M()
                x, y = points[::2], points[1::2]
                pixels = np.array([960+135*(a*x+c*y+tx), 540-135*(b*x+e*y+ty)])
                paint = fb.SolidPaint()
                paint.Init(d.Paint().Bytes, d.Paint().Pos)
                rgba = paint.Color()
                draws.setdefault(owner(pkg.Entities(d.Entity()).Node()), []).append(
                    Draw(pixels, (rgba.X(), rgba.Y(), rgba.Z()), d.Opacity()))
            return draws
        yield pkg, snapshot


def box(draws, name):
    x, y = np.hstack([d.pixels for k, parts in draws.items() if k.startswith(name) for d in parts])
    return x.min(), y.min(), x.max(), y.max()


def test_cues_and_duration(package):
    pkg, _ = package
    timing, baked = pkg.Composition().Timing(), pkg.Baked()
    assert (pkg.FrameRate().Num(), pkg.FrameRate().Den()) == (30, 1)
    assert max(baked.Solved(i).End() for i in range(baked.SolvedLength())) == 1933
    labels = [(timing.Intervals(i).Label() or b"").decode() for i in range(timing.IntervalsLength())]
    spans = {k: (baked.Solved(i).Start(), baked.Solved(i).End()) for i, k in enumerate(labels)}
    # Ends as well as starts: a stretched animation eats into a narration wait.
    for label, start, stop in [
        ("park", 0, 42), ("walls", 83, 119), ("tint", 119, 143), ("counts", 180, 210), ("rows", 287, 323),
        ("dark", 557, 593), ("unchanged", 593, 629), ("doubled", 693, 729), ("calc", 729, 777),
        ("factors", 829, 865), ("result", 906, 942), ("settles", 1179, 1215), ("rule", 1320, 1356),
        ("example", 1398, 1422), ("cancel", 1712, 1748), ("clear", 1895, 1928), ("hold", 1928, 1933),
    ]:
        assert spans[label] == (start, stop), label


def test_release_layout_and_dot_lag(package):
    # 1080p ink extents (max RGB > 50), compared to paths without stroke expansion.
    _, snapshot = package
    for frame, regions in {
        0: {"equation": (681, 118, 1238, 178), "parked": (120, 71, 368, 185),
            "principle": (648, 816, 1271, 871), "explanation": (296, 912, 1623, 960)},
        369: {"equation": (250, 60, 751, 115), "strip": (27, 246, 1055, 291),
              "label": (778, 210, 1054, 235), "tally": (349, 884, 733, 922),
              "volume": (431, 956, 651, 989), "values": (1339, 217, 1727, 444)},
        429: {"strip": (284, 246, 1055, 291)},
        958: {"strip": (540, 246, 1055, 291), "math": (1216, 549, 1824, 732)},
        1800: {"rules": (1147, 494, 1892, 788)},
        1932: {"small": (1102, 844, 1842, 1063)},
    }.items():
        draws = snapshot(frame)
        for name, ref in regions.items():
            assert box(draws, name) == pytest.approx(ref, abs=4), (frame, name)
        if frame == 1932:
            assert all(key.startswith("small") for key in draws)
    # Q moves one frame after the tally in the movie: the mark updates
    # before its tracker; the post-compression Q is twice K.
    for frame, cx in [(429, 1537.3), (1010, 1580.2), (1011, 1509.8)]:
        x0, _, x1, _ = box(snapshot(frame), "small.dot")
        assert (x0+x1)/2 == pytest.approx(cx, abs=1.5)


def test_plunger_redraws_before_the_walls_move(package):
    # The plunger's redraw runs before the updater that moves the walls, so
    # during the push it trails the walls and strip by one frame (14.4 px at
    # 429). The play's closing update puts it at 1 L by 474. Sub-pixel edges
    # of the decoded plunger; the shaft ends at its left edge.
    _, snapshot = package
    for frame, (left, right) in [(429, (249.05, 270.59)), (474, (519.89, 541.49))]:
        draws = snapshot(frame)
        x0, _, x1, _ = box(draws, "plunger")
        assert (x0, x1) == pytest.approx((left, right), abs=.25), frame
        assert box(draws, "shaft")[2] == pytest.approx(left, abs=.25), frame


def test_reaction_rings_are_white(package):
    # A swap at 357 draws two rings, the lone association at 1010 one.
    _, snapshot = package
    for frame, count in [(357, 2), (1010, 1)]:
        rings = [d for k, parts in snapshot(frame).items() if k.startswith("ring") for d in parts]
        assert len(rings) == count, frame
        for ring in rings:
            assert ring.color == pytest.approx((1., 1., 1.)) and 0 < ring.opacity <= 1, frame


@pytest.fixture(scope="module")
def revision_keys():
    """Frame keys of the base package and of the suite's staged FLASH_LIFE revision."""
    shot = staged_shot()
    with suite.private_build(shot) as (root, script, env):
        _, base = suite._build(shot, script, root/"base", env)
        suite.edit(shot, script)
        _, revised = suite._build(shot, script, root/"revised", env)
    return base, revised


def test_flash_revision_changes_exactly_the_frames_with_a_flash(film, revision_keys, monkeypatch):
    from perf.c11.library.squeeze import scene

    old, new = suite.SHOTS["squeeze"][-2:]
    assert old == f"FLASH_LIFE = {scene.FLASH_LIFE}"
    monkeypatch.setattr(scene, "FLASH_LIFE", float(new.split("=")[1]))
    longer = scene.simulate()
    lit = {i for i, (a, b) in enumerate(zip(film, longer, strict=True)) if a.flashes or b.flashes}
    base, revised = revision_keys
    changed = {i for i, (a, b) in enumerate(zip(base, revised, strict=True)) if a != b}
    # Where neither build has a flash, a ring reads exactly the empty row, not
    # residue interpolated from a neighbouring frame's flash.
    assert len(lit) == 215
    assert sorted(changed - lit) == [] and sorted(lit - changed) == []


def test_particle_bake_carries_rotation_and_visibility(film):
    from perf.c11.library.squeeze.scene import tracks

    # Independent geometry: the first frame has a bent molecule with
    # nitrogen near (87,707), *not* centred in the bounding box.
    all_tracks = list(tracks(film))
    assert len(all_tracks) == 16 + 8*3 + 1
    positions = []
    for index, big, first, poses in all_tracks:
        assert len(poses) == sum(index in s.poses for s in film)
        if first == 119 and not big:
            x, y, a = poses[0]
            positions.append((960+135*(x-.028*np.sin(a)), 540-135*(y+.028*np.cos(a))))
    assert np.linalg.norm(np.array(positions)-(87,707), axis=1).min() < 2


def test_checkpoints_cannot_replace_a_changed_simulation(monkeypatch):
    from perf.c11.library.squeeze import scene
    monkeypatch.setattr(scene, "SPEED", .73)
    with pytest.raises(ValueError, match="checkpoint"):
        scene.simulate()
