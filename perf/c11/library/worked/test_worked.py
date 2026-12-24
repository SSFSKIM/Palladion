"""S08 checks against CPU-decoded observations of the movie. No reference files needed."""
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from typing import NamedTuple

import numpy as np
import pytest

from palladion.ir import container, schema_fb as fb

HERE = Path(__file__).resolve().parent
RELEASE = HERE.parents[3] / "build/release"
PX = 135  # 1080p pixels per unit

# First frame of each play in the 1080p30 movie (zero-based): Manim's alpha 0, where the
# decoded frame steps by a few codes and the next frame starts to change. The movie has
# 1800 frames.
MOVIE = {"expr_in": 9, "warn_in": 136, "warn_pulse": 175, "warn_out": 250, "out_in": 312, "in_in": 331,
         "step1_in": 360, "cos_in": 458, "inside_pulse": 595, "step1_out": 722, "step2_in": 734, "step2_out": 839,
         "circumscribe": 854, "tags_out": 937, "shrink": 952, "axes_in": 994, "f_in": 1036, "df_in": 1126,
         "env_in": 1377, "env_label_in": 1443, "env_label_pulse": 1611}
# Ink boxes (x0, y0, x1, y1) at 1080p where any channel exceeds 50, by region and hue where
# parts overlap, in movie frames 0, 249 (the warning), 721 (step one), 838 (step two), 973
# (halfway through the shrink), 1376 (both curves) and 1799 (the last).
INK = {
    0: {"card": (666, 23, 1253, 157)},
    249: {"expr": (686, 285, 1071, 376), "warn": (1344, 299, 1628, 361)},
    721: {"t_out": (843, 222, 954, 247), "expr": (686, 285, 1071, 376), "t_in": (960, 404, 1049, 429),
          "ans": (675, 514, 918, 605), "step1": (577, 672, 1180, 704)},
    838: {"ans": (675, 514, 1082, 605), "step2": (618, 675, 1139, 701)},
    973: {"expr": (432, 275, 765, 353), "ans": (423, 456, 774, 534)},
    1376: {"expr": (179, 264, 457, 330), "ans": (172, 398, 465, 463), "ax_f": (700, 274, 1653, 479),
           "f": (760, 297, 1581, 458), "ax_df": (699, 612, 1655, 1049), "df": (760, 646, 1582, 992)},
    1799: {"card": (666, 23, 1253, 157), "expr": (179, 264, 457, 330), "ans": (172, 398, 465, 463),
           "ax_f": (700, 274, 1653, 479), "f": (760, 297, 1581, 458), "env": (762, 626, 1581, 993),
           "env_label": (1668, 594, 1831, 633)},
}
# The inside x^2 of the question and of the answer before (594) and at the peak of their
# pulse (619).
PULSE = {594: {"expr.x2": (968, 285, 1040, 357), "ans.x2": (815, 514, 887, 586)},
         619: {"expr.x2": (954, 270, 1055, 371), "ans.x2": (800, 500, 901, 600)}}
# Mid-play ink: the green flash running round the answer from its top-right corner (860-898),
# the axes drawn part by part (1008: the x axes, some ticks and numbers; 1022: the y axes
# partly), and halfway through their draws the derivative (1189) and the dashed lines (1410:
# the first 12 of 24 dashes of each).
DRAWING = {
    860: {"circumscribe": (1072, 487, 1107, 492)}, 872: {"circumscribe": (674, 487, 1107, 492)},
    879: {"circumscribe": (648, 528, 865, 632)}, 886: {"circumscribe": (1054, 490, 1109, 632)},
    898: {"circumscribe": (1104, 490, 1109, 503)},
    1008: {"ax_f": (760, 364, 1653, 391), "ax_df": (762, 796, 1655, 1049)},
    1022: {"ax_f": (749, 274, 1653, 479), "ax_df": (748, 611, 1655, 1049)},
    1189: {"df": (762, 778, 1173, 894)}, 1410: {"env": (762, 719, 1161, 900)},
}
# The role colours of the curves and the inside, as paints (0-1).
OUTER, INNER, GOOD = (tuple(int(c[i:i + 2], 16) / 255 for i in (0, 2, 4)) for c in ("FFB74D", "4FC3F7", "7ED97E"))
FRAMES = sorted({*INK, *PULSE, *DRAWING, 208, 1660})


class Draw(NamedTuple):
    points: np.ndarray  # x, y, ... in the draw's own frame
    m: tuple  # its 2D affine transform (a, b, c, d, tx, ty)
    width: float | None  # a stroke's width in frame units, None for a fill
    rgb: tuple  # its paint, 0-1


def snapshots(frames, tmp):
    """Build the shot in `tmp` and read the overlay draws at each frame, with the package:
    {frame: {owner: [Draw]}}, where an owner is the keys of the draw's keyed ancestors and
    its own, outermost first, joined by "/"."""
    ir, cli, daemon = RELEASE / "cpp/ir/pld-ir", RELEASE / "bin/palladion", RELEASE / "bin/palladiond"
    rt, out = Path(tmp) / "rt", Path(tmp) / "out"
    rt.mkdir(mode=0o700)
    env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
               PALLADION_DAEMON=str(daemon))
    try:
        subprocess.run([sys.executable, "-B", HERE / "scene.py", "--build", "--out", out], check=True, env=env)
    finally:
        if any(rt.glob("palladiond-*.sock")):
            subprocess.run([cli, "daemon", "stop", "--wait", "30"], env=env, check=True, timeout=60)
    package = out / "scene.pldn"
    data = container.read(package.read_bytes())
    pkg = fb.ScenePackage.GetRootAs(data.ir)
    comp = pkg.Composition()
    resources = dict(data.resources)

    def owner(index):
        keys = []
        while index >= 0:
            node = comp.Nodes(index)
            if node.Key():
                keys.append(node.Key().decode())
            index = node.Parent()
        return "/".join(reversed(keys))

    frames_out = {}
    for frame in frames:
        snap = Path(tmp) / f"snapshot{frame}"
        subprocess.run([ir, "snapshot", package, "--frame", str(frame), "-o", snap], check=True, env=env)
        step = fb.FrameSnapshot.GetRootAs(snap.read_bytes()).Overlay().Steps(0)
        draws = {}
        for d in (step.Draws(i) for i in range(step.DrawsLength())):
            if d.Opacity() <= 0:
                continue
            geom = d.Geometry()
            if d.GeometryType() == fb.Geometry2D.PathGeometry:
                path = fb.PathGeometry()
                path.Init(geom.Bytes, geom.Pos)
                points = fb.PathData.GetRootAs(resources[path.Path().BytesAsNumpy().tobytes()]).PointsAsNumpy()
            else:  # evaluated for this frame: a partial reveal, a morph
                path = fb.InlinePath()
                path.Init(geom.Bytes, geom.Pos)
                points = on_curve([path.Verbs(i) for i in range(path.VerbsLength())],
                                  [(q.X(), q.Y()) for q in map(path.Points, range(path.PointsLength()))]).ravel()
            if not len(points):
                continue
            paint = fb.SolidPaint()
            paint.Init(d.Paint().Bytes, d.Paint().Pos)
            c = paint.Color()
            stroke = d.Stroke()
            draws.setdefault(owner(pkg.Entities(d.Entity()).Node()), []).append(
                Draw(points, tuple(d.Transform().M()), stroke.Width() if stroke else None, (c.X(), c.Y(), c.Z())))
        frames_out[frame] = draws
    return pkg, frames_out


@pytest.fixture(scope="module")
def shot():
    if not all(p.is_file() for p in (RELEASE / "cpp/ir/pld-ir", RELEASE / "bin/palladion", RELEASE / "bin/palladiond")):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release binaries")
        pytest.skip("needs release pld-ir, palladion and palladiond")
    with TemporaryDirectory(dir="/tmp", prefix="s08-") as tmp:
        yield snapshots(FRAMES, tmp)


def on_curve(verbs, points):
    """`points` with, in place of each cubic's two handles, seven points of the cubic."""
    out, at = [], 0
    for verb in verbs:
        if verb == fb.PathVerb.CubicTo:
            t = np.arange(1, 8)[:, None] / 8
            a, b, c, d = np.array([out[-1], *points[at:at + 3]])
            out.extend((1 - t)**3 * a + 3 * t * (1 - t)**2 * b + 3 * t * t * (1 - t) * c + t**3 * d)
            out.append(points[at + 2])
            at += 3
        else:
            n = {fb.PathVerb.QuadTo: 2, fb.PathVerb.Close: 0}.get(verb, 1)
            out.extend(points[at:at + n])
            at += n
    return np.array(out, dtype=float)


def _points(draws):
    """Scene points of the drawn paths, one row each."""
    out = []
    for d in draws:
        a, b, c, e, tx, ty = d.m
        x, y = d.points[::2], d.points[1::2]
        out.append(np.stack([a * x + c * y + tx, b * x + e * y + ty], axis=1))
    return np.concatenate(out)


def _box(draws):
    """1080p pixel box of the drawn paths, origin at the centre and y down. A stroke is
    widened by half its width across the path (butt ends), from its points' polyline."""
    boxes = []
    for d in draws:
        p = _points([d])
        if np.ptp(p, axis=0).max() < 1e-9:  # a part not yet drawn: one point, no ink
            continue
        if d.width:
            seg = np.diff(p, axis=0)
            n = np.hypot(seg[:, 0], seg[:, 1])
            keep = n > 1e-9
            if not keep.any():  # a stroke not yet drawn: no length, no ink
                continue
            normal = np.stack([-seg[keep, 1], seg[keep, 0]], axis=1) / n[keep, None] * d.width / 2
            ends = np.concatenate([p[:-1][keep], p[1:][keep]])
            normal = np.concatenate([normal, normal])
            p = np.concatenate([ends + normal, ends - normal])
        boxes.append((p[:, 0].min(), p[:, 1].min(), p[:, 0].max(), p[:, 1].max()))
    if not boxes:
        return None
    x0, y0, x1, y1 = np.array(boxes).T
    return 960 + PX * x0.min(), 540 - PX * y1.max(), 960 + PX * x1.max(), 540 - PX * y0.min()


def _group(draws, name, rgb=None):
    """The draws of keyed part `name` and its members ("env" is both envelope lines), only
    those painted `rgb` when given."""
    names = ("env_up", "env_down") if name == "env" else (name,)
    top = {k: k.split("/")[0] for k in draws}
    return [d for k, ds in draws.items() if any(top[k] == n or top[k].startswith(n + ".") for n in names)
            for d in ds if rgb is None or np.allclose(d.rgb, rgb, atol=2e-3)]


def test_each_play_starts_at_its_release_frame_and_the_hold_ends_the_beat(shot):
    pkg, _ = shot
    timing, baked = pkg.Composition().Timing(), pkg.Baked()
    labels = [(timing.Intervals(i).Label() or b"").decode() for i in range(timing.IntervalsLength())]
    starts = {k: baked.Solved(i).Start() for i, k in enumerate(labels) if k in MOVIE}
    assert (pkg.FrameRate().Num(), pkg.FrameRate().Den()) == (30, 1)
    assert max(baked.Solved(i).End() for i in range(baked.SolvedLength())) == 1800
    assert starts == MOVIE


def test_library_uses_the_frozen_unfiltered_movie():
    ref = json.loads((HERE / "source.json").read_bytes())
    census = HERE.parents[1] / "panel/population.jsonl"
    chapter, = (c for c in map(json.loads, census.read_bytes().splitlines()) if c["project"] == ref["project"])
    selected, = (s for s in chapter["shots"] if s["scene"] == ref["scene"])
    assert ref["movie_sha256"] == selected["movie_sha256"] and ref["script_sha256"] == chapter["script_sha256"]
    assert ref["frames"] == ref["reference_frames"] == selected["frames"] == 1800
    assert selected["plays"] == 21


@pytest.mark.parametrize("movie_frame", sorted(INK))
def test_layout_matches_the_movies_ink(shot, movie_frame):
    _, frames = shot
    for name, want in INK[movie_frame].items():
        got = _box(_group(frames[movie_frame], name))
        # Paths widened by their strokes, without antialiasing: within 2.5 px of the ink.
        assert got == pytest.approx(want, abs=2.5), name


def test_the_inside_pulses_to_one_point_four_about_its_centre(shot):
    _, frames = shot
    for name in ("expr", "ans"):
        rest, peak = (np.array(_box(_group(frames[f], name, INNER))) for f in sorted(PULSE))
        assert rest == pytest.approx(PULSE[594][f"{name}.x2"], abs=2.5), name
        assert peak == pytest.approx(PULSE[619][f"{name}.x2"], abs=2.5), name
        # The peak of there-and-back is at the play's middle, frame 24 of 48.
        assert (peak[2] - peak[0]) / (rest[2] - rest[0]) == pytest.approx(1.4, rel=1e-5), name
        assert (peak[:2] + peak[2:]) / 2 == pytest.approx((rest[:2] + rest[2:]) / 2, abs=1e-3), name


def test_curves_lie_on_their_functions_over_the_shared_axes(shot):
    """Each curve's points, read back through its own axes' ticks, satisfy its function over
    x from 0 to 4 in its role's colour; the dashed lines lie on y = +-2x, and the derivative
    swings out to them."""
    _, frames = shot
    draws = frames[1799]

    def ticks(axis):
        """Scene centres of a keyed axis's ticks, in order along it."""
        centres = np.array([_points(ds).mean(axis=0) for k, ds in draws.items() if k.startswith(axis + ".tick")])
        return centres[np.lexsort(centres.T)]

    def read(axes, top):
        """Data coordinates of scene points on these axes, whose y ticks run from -top to top."""
        xt, yt = ticks(f"{axes}/x_axis"), ticks(f"{axes}/y_axis")
        assert len(xt) == 4 and len(yt) == {1: 2, 8: 4}[top]  # the origin's ticks excluded
        assert np.ptp(xt[:, 1]) < 1e-6 and np.ptp(yt[:, 0]) < 1e-6  # one horizontal axis, one vertical
        dx = np.diff(xt[:, 0])
        assert dx == pytest.approx(dx[0], rel=1e-5)  # ticks at 1, 2, 3, 4
        x0, y0, yunit = xt[0, 0] - dx[0], xt[0, 1], (yt[-1, 1] - yt[0, 1]) / (2 * top)
        assert yt.mean(axis=0)[1] == pytest.approx(y0, abs=1e-5)  # y ticks symmetric about the x axis
        return lambda p: ((p[:, 0] - x0) / dx[0], (p[:, 1] - y0) / yunit)

    on_f, on_df = read("ax_f", 1), read("ax_df", 8)
    for curve, on, fn, top, rgb in (("f", on_f, lambda x: np.sin(x * x), 1, OUTER),
                                    ("df", on_df, lambda x: 2 * x * np.cos(x * x), 8, GOOD)):
        x, y = on(_points(draws[curve]))
        assert (x.min(), x.max()) == pytest.approx((0, 4), abs=1e-4), curve
        assert np.abs(y - fn(x)).max() < 0.005 * top, curve
        assert all(d.rgb == pytest.approx(rgb, abs=2e-3) for d in draws[curve]), curve
    swing = np.abs(y[x > 0.5]) / (2 * x[x > 0.5])
    assert 0.99 < swing.max() < 1.005  # the derivative's peaks ride along y = +-2x

    for k, sign in (("env_up", 1), ("env_down", -1)):
        ex, ey = on_df(_points(draws[k]))
        assert (ex.min(), ex.max()) == pytest.approx((0, 4), abs=1e-4)
        assert ey == pytest.approx(sign * 2 * ex, abs=1e-4)
        assert [d.rgb for d in draws[k]] == [pytest.approx(INNER, abs=2e-3)]  # one path, dashed by the engine


@pytest.mark.parametrize("movie_frame", sorted(DRAWING))
def test_partial_draws_follow_the_movie(shot, movie_frame):
    """Mid-play reveals: the flash's travel, Create's part-by-part order (lag ratio 1), its
    smooth reveal of a curve by its pieces, and the dashed lines drawn dash after dash."""
    _, frames = shot
    for name, want in DRAWING[movie_frame].items():
        # A pixel more than at rest: the movie's tips and stroke ends vary by one between frames.
        assert _box(_group(frames[movie_frame], name)) == pytest.approx(want, abs=3), name


def test_holds_change_nothing(shot):
    """The wait after the warning's pulse and the closing hold each show one picture."""
    _, frames = shot
    for a, b in ((208, 249), (1660, 1799)):
        assert frames[a].keys() == frames[b].keys()
        for k in frames[a]:
            assert len(frames[a][k]) == len(frames[b][k]), k
            for d, e in zip(frames[a][k], frames[b][k]):
                assert np.array_equal(d.points, e.points) and (d.m, d.width, d.rgb) == (e.m, e.width, e.rgb), k
