"""S16 checks against CPU-decoded observations of the movie. No reference files needed."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

import numpy as np
import pytest

from palladion.ir import container, schema_fb as fb

HERE = Path(__file__).resolve().parent
RELEASE = HERE.parents[3] / "build/release"

# First frame of each play in the 1080p30 movie (zero-based). A play's first frame is
# Manim's alpha 0, so each Write shows its first stroke one frame later: the title at
# 10, gloss 0 at 191, name 1 at 342, the foreshadow at 1037. The movie has 1439 frames.
STARTS = [9, 81, 190, 273, 341, 419, 479, 527, 567, 597, 627, 677, 720, 756, 856, 932, 994, 1036]
# Movie frame 993 (the finished card) at 1080p, ink where any channel exceeds 50.
RINGS = [(439.5, 217.5), (530.5, 361.5), (496.5, 496.0), (455.5, 625.0), (386.5, 763.5)]  # centres
MINIS = [236, 418, 350, 267, 130]  # widths; every miniature is centred at x = 1547
TEXT = {"title": (1070, 65), "name0": (191, 44), "name1": (212, 50), "name2": (253, 49), "name3": (235, 49),
        "name4": (393, 38), "gloss0": (552, 38), "gloss1": (647, 35), "gloss2": (456, 29), "gloss3": (667, 37),
        "gloss4": (643, 38)}  # width, height


def test_cues_land_on_the_movies_play_boundaries():
    from perf.c11.library.recap.scene import timing

    clock = timing()
    assert clock["starts"] == STARTS
    assert clock["frames"] == 1439
    # A cue wait is a frozen frame, floored: row 3's last one is 0.0999 s, 2.997 frames,
    # drawn as 2. Plays whose cue has already passed follow with no wait.
    assert [round(w, 4) for w, _ in clock["plays"]][9:13] == [0.0, 0.0, 0.3278, 0.0999]


def test_two_versions_of_one_movie_are_not_two_origins_or_interchangeable_inputs(tmp_path):
    from perf.c11 import evidence, revision, suite
    first = revision._shot("recap")
    successor = revision._shot("recap_native")
    assert successor["project"] == first["project"] and successor["edit"] == first["edit"]
    assert successor["edit_sha256"] != first["edit_sha256"]
    assert "recap_native" not in suite.SHOTS and "recap_native" in revision.EDITS
    with pytest.raises(ValueError):
        suite.catalog(["recap", "recap_native"])
    plan = evidence.make_plan(revision.spec("palladion-l4-spot2", "recap_native", "master-1080p"))
    assert revision._check_plan(plan)["input_sha256"] == successor["edit_sha256"]
    path = suite.stage(successor, tmp_path)
    suite.edit(successor, path)
    assert "choosing the branch through that point" in path.read_text()
    assert "taking the branch through that point" in (HERE/"scene.py").read_text()


def test_clock_comparison_charges_a_revisit_once_but_reports_every_changed_position():
    from perf.c11 import cut_compare
    assert cut_compare.impact(list("abbcef"), list("abbadd")) == {
        "changed": 3, "changed_ranges": [[3, 6]], "shared_distinct": 2, "new_distinct": 1}
    with pytest.raises(ValueError):
        cut_compare.impact(list("abcd"), list("abc"))


def _snapshots(package, frames, ir, env, out):
    data = container.read(package.read_bytes())
    shot = fb.ScenePackage.GetRootAs(data.ir)
    comp = shot.Composition()
    resources = dict(data.resources)

    def owner(node):
        while not node.Key():
            node = comp.Nodes(node.Parent())
        return node.Key().decode()

    pictures = {}
    for frame in frames:
        snap = out / f"snapshot{frame}"
        subprocess.run([ir, "snapshot", package, "--frame", str(frame), "-o", snap], check=True, env=env)
        step = fb.FrameSnapshot.GetRootAs(snap.read_bytes()).Overlay().Steps(0)
        draws = {}
        for d in (step.Draws(i) for i in range(step.DrawsLength())):
            if d.Opacity() <= 0:
                continue
            geom, path, paint = d.Geometry(), fb.PathGeometry(), fb.SolidPaint()
            path.Init(geom.Bytes, geom.Pos)
            paint.Init(d.Paint().Bytes, d.Paint().Pos)
            points = fb.PathData.GetRootAs(resources[path.Path().BytesAsNumpy().tobytes()]).PointsAsNumpy()
            a, b, c, e, tx, ty = d.Transform().M()
            x, y = points[::2], points[1::2]
            # 1080p pixels: 135 per unit, origin at the centre, y down.
            px = np.stack([960 + 135 * (a * x + c * y + tx), 540 - 135 * (b * x + e * y + ty)])
            col = paint.Color()
            draws.setdefault(owner(comp.Nodes(shot.Entities(d.Entity()).Node())), []).append(
                (px, d.Stroke() is not None, tuple(255 * v() for v in (col.X, col.Y, col.Z, col.W))))
        pictures[frame] = draws
    return shot, pictures


def _box(draws):
    px = np.concatenate([p for p, _, _ in draws], axis=1)
    return px[0].min(), px[1].min(), px[0].max(), px[1].max()


@pytest.mark.parametrize("script", ["scene.py", "native/scene.py"])
def test_built_card_matches_the_movies_layout_colours_and_hold(script):
    ir = RELEASE / "cpp/ir/pld-ir"
    cli = RELEASE / "bin/palladion"
    daemon = RELEASE / "bin/palladiond"
    if not all(p.is_file() for p in (ir, cli, daemon)):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release binaries")
        pytest.skip("needs release pld-ir, palladion and palladiond")
    with TemporaryDirectory(dir="/tmp", prefix="s16-") as tmp:
        rt, out = Path(tmp) / "rt", Path(tmp) / "out"
        rt.mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
                   PALLADION_DAEMON=str(daemon))
        try:
            subprocess.run([sys.executable, "-B", HERE / script, "--build", "--out", out], check=True, env=env)
        finally:
            if any(rt.glob("palladiond-*.sock")):
                subprocess.run([cli, "daemon", "stop", "--wait", "30"], env=env, check=True, timeout=60)
        shot, pictures = _snapshots(out / "scene.pldn", (8, 993, 1005, 1438), ir, env, out)

    assert (shot.FrameRate().Num(), shot.FrameRate().Den()) == (30, 1)
    baked = shot.Baked()
    assert max(baked.Solved(i).End() for i in range(baked.SolvedLength())) == 1439
    if script == "native/scene.py":
        spans = {(baked.Solved(i).Start(), baked.Solved(i).End()) for i in range(baked.SolvedLength())}
        ends = [57, 129, 244, 303, 389, 473, 509, 556, 597, 627, 668, 718, 750, 804, 910, 962, 1036, 1114]
        assert set(zip(STARTS, ends, strict=True)) <= spans
    empty, card, pulse, last = (pictures[f] for f in (8, 993, 1005, 1438))
    assert not empty
    assert "next" not in card and "growth" not in card and {"next", "growth"} <= set(last)

    # The rows' stagger comes from each miniature's width at arrange time (it is moved
    # right only afterwards): every ring within 5 px of the movie's height and of its
    # offset from the first; the card as a whole sits up to 20 px left (the widest gloss).
    rings = [_box(card[f"ring{i}"]) for i in range(5)]
    centres = [((x0 + x1) / 2, (y0 + y1) / 2) for x0, y0, x1, y1 in rings]
    for (x, y), (rx, ry) in zip(centres, RINGS):
        assert y == pytest.approx(ry, abs=5)
        assert x - centres[0][0] == pytest.approx(rx - RINGS[0][0], abs=5)
        assert x == pytest.approx(rx, abs=20)
    for i, width in enumerate(MINIS):
        x0, _, x1, _ = _box(card[f"mini{i}"])
        assert (x0 + x1) / 2 == pytest.approx(1547, abs=2)
        assert x1 - x0 == pytest.approx(width, rel=0.03)
    # At the authored sizes: each line's ink within 10%, on average within 3%.
    ratios = []
    for key, (width, height) in TEXT.items():
        x0, y0, x1, y1 = _box(card[key])
        ratios += [(x1 - x0) / width, (y1 - y0) / height]
    assert all(0.9 < r < 1.1 for r in ratios)
    assert np.mean(ratios) == pytest.approx(1, abs=0.03)

    # Indicate, frame 1005 (11 of 42): Manim's there_and_back is smooth(22/42) = 0.56 of the
    # way from the role colour to INK, interpolated in sRGB code values.
    y_glyph = pulse["mini0"][0][2]
    assert y_glyph[:3] == pytest.approx((164.7, 218.5, 244.8), abs=0.5)
    # Manim's set_opacity(0.45) fills the hollow rings, DIM_C at 0.45 behind the numeral. Palladion's leaves
    # them hollow: the native cut asks for the fill; scene.py, whose source the recorded runs name, does not.
    fills = [paint for _, stroke, paint in last["ring0"] if not stroke]
    want = [(138, 148, 160, 0.45 * 255)] if script == "native/scene.py" else []
    assert len(fills) == len(want)
    for got, colour in zip(fills, want):
        assert got == pytest.approx(colour, abs=0.5)
