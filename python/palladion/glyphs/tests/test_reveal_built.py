"""A glyph's reveal as the engine evaluates it (C3 V6 on AD8, #134): `Write` of a
two-glyph equation built by the daemon (which typesets it and binds each declared glyph
to its item) and evaluated by `pld-ir evaluate`, at a frame where the first glyph is
part way through its border and the second has not begun. The first glyph's evaluated
outline is partial, ending at Manim's proportion of its curves (the `v6_glyph_reveal`
golden's), stroked and not yet filled; the second draws no curve.

Needs the typesetting tool (the glyphs are declared from the library's structure), a
built palladiond and pld-ir; skips without them, and fails under
PALLADION_REQUIRE_PLD_IR=1. By the same means: where a letter is that a text's own line turns (`turn_to`)."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import runner
from palladion.animation.tests import golden
from palladion.client import default_daemon
from palladion.glyphs.structure import TypesetToolProvider, typeset_tool
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.typeset import using_measure_provider
from palladion.timeline import Scene, Sequential

ROOT = Path(__file__).resolve().parents[4]
CASE = next(c for c in golden.load("v6_glyph_reveal") if c["name"].startswith("Write an equation filled red"))
FRAME = 4  # progress 4/30: the first glyph at 0.16 of its own (its border), the second not begun
CURVES = {fb.PathVerb.LineTo: 1, fb.PathVerb.QuadTo: 2, fb.PathVerb.CubicTo: 3}
ARITY = {fb.PathVerb.MoveTo: 1, fb.PathVerb.Close: 0, **CURVES}


def _needed() -> tuple[str, str]:
    pld_ir = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    missing = [what for what, there in (("pld-ir", os.path.isfile(pld_ir)), ("palladiond", default_daemon().exists()),
                                        ("pld-measure", typeset_tool() is not None)) if not there]
    if missing:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(f"PALLADION_REQUIRE_PLD_IR=1 and no {', '.join(missing)}: build the release preset")
        pytest.skip(f"no {', '.join(missing)} built")
    return pld_ir, typeset_tool()


@pytest.fixture
def built(monkeypatch):
    """`(pld-ir, typesetting tool)`, with a runtime directory for the run's daemon."""
    tools = _needed()
    rt = Path("/tmp") / f"pldrt-glyph-reveal-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield tools
    from palladion.client import Client

    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _curves(outline) -> list:
    """Each curve of a PathData as its control points, its start point first."""
    pts = outline.PointsAsNumpy().reshape(-1, 2)
    out, at, start = [], 0, None
    for v in outline.VerbsAsNumpy():
        n = ARITY[int(v)]
        if int(v) in CURVES:
            out.append([start, *map(tuple, pts[at:at + n])])
        if n:
            start = tuple(pts[at + n - 1])
        at += n
    return out


def _point_at(curve: list, t: float) -> tuple:
    """De Casteljau at `t` on a line, quadratic or cubic."""
    while len(curve) > 1:
        curve = [((1 - t) * a[0] + t * b[0], (1 - t) * a[1] + t * b[1]) for a, b in zip(curve, curve[1:])]
    return curve[0]


def _prop(node: dict, name: str) -> float:
    return float.fromhex(node["properties"][name][0])


def test_write_draws_the_first_glyphs_border_to_manims_proportion_and_nothing_of_the_second(tmp_path, built) -> None:
    pld_ir, tool = built
    with using_measure_provider(TypesetToolProvider(tool)):
        objs = golden.PROGRAMS.run(CASE["steps"], golden.Namespace(), golden.Color, lambda step, v: None)
        anim, eq = objs["w"], objs[CASE["subject"]]
        s = Scene(fps=CASE["fps"])
        s.add(eq)
        s.timeline = Sequential(anim)
        eq._resolve_for_view()  # its glyphs declared, to key their nodes
        glyphs = eq.family_members_with_points()
        for i, g in enumerate(glyphs):
            g.node.key = f"glyph{i}"
        out = tmp_path / "out"
        assert runner.run(s, ["--build", "--out", str(out)], script=tmp_path / "glyph_reveal.py") == runner.EXIT_OK
    assert len(glyphs) == len(CASE["units"]) == 2
    package = out / "glyph_reveal.pldn"
    dump = json.loads(subprocess.run([pld_ir, "dump", str(package)], capture_output=True, text=True,
                                     check=True).stdout)
    ev = subprocess.run([pld_ir, "evaluate", str(package)], capture_output=True, text=True)
    assert ev.returncode == 0, ev.stderr
    frames = [json.loads(line)["nodes"] for line in ev.stdout.splitlines()]
    resources = {h.hex(): data for h, data in container.read(package.read_bytes()).resources}
    by_key = {n.get("key"): str(n["id"]) for n in dump["composition"]["nodes"]}
    first, second = by_key["glyph0"], by_key["glyph1"]

    end = float(golden.decode(CASE["bounds"])[FRAME, 0, 1])
    assert 0.0 < end < 1.0 and golden.decode(CASE["bounds"])[FRAME, 1, 1] == 0.0
    whole = frames[-1][first]["geometry"]
    assert whole["kind"] == "PathResource", whole  # the finished reveal draws the outline itself
    curves = _curves(fb.PathData.GetRootAs(resources[whole["resource"]], 0))
    k, t = divmod(end * len(curves), 1.0)
    want = _point_at(curves[int(k)], t) if t else curves[int(k) - 1][-1]

    a = frames[FRAME][first]
    assert (_prop(a, "trim_start"), _prop(a, "trim_end")) == pytest.approx((0.0, end), abs=1e-12)
    drawn = a["geometry"]
    assert drawn["kind"] == "Path", drawn["kind"]
    points = [float.fromhex(v) for v in drawn["points"]]
    assert abs(points[-2] - want[0]) < 1e-9 and abs(points[-1] - want[1]) < 1e-9, (points[-2:], want, len(curves))
    style = golden.decode(CASE["style"])[FRAME, 0]
    assert a["visible"] and float.fromhex(a["opacity"]) == 1.0, (a["visible"], a["opacity"])  # as inherited
    assert _prop(a, "fill_opacity") == 0.0 == style[3]
    assert _prop(a, "stroke_opacity") == pytest.approx(style[7], abs=1e-12) and style[7] > 0
    assert _prop(a, "stroke_width") / STROKE_WIDTH_UNIT == pytest.approx(style[8], abs=1e-12) and style[8] > 0

    b = frames[FRAME][second]
    assert _prop(b, "trim_end") == 0.0
    nothing = b["geometry"]
    assert nothing["kind"] in ("None", "Path"), nothing["kind"]
    if nothing["kind"] == "Path":  # an empty range: no segment of any extent (every point at the start)
        xy = [float.fromhex(v) for v in nothing["points"]]
        assert all(abs(xy[i] - xy[i % 2]) < 1e-12 for i in range(len(xy))), nothing


def test_a_letter_turned_by_itself_stays_where_it_is_and_reads_there(tmp_path, built) -> None:
    pld_ir, tool = built
    import palladion as P

    with using_measure_provider(TypesetToolProvider(tool)):
        s = Scene(fps=10)
        text = P.Text("needle").shift(P.UP)
        letter, at = text[1], text[1].get_center()
        letter.node.key = "letter"
        s.add(text)
        for angle in (.7, 3, 0):
            s.play(letter.animate.turn_to(angle))
        np.testing.assert_allclose(letter.get_center(), at, atol=1e-9)
        assert runner.run(s, ["--build", "--out", str(tmp_path / "out")], script=tmp_path / "letter.py") == runner.EXIT_OK
    package = tmp_path / "out" / "letter.pldn"
    dump = json.loads(subprocess.run([pld_ir, "dump", str(package)], capture_output=True, text=True, check=True).stdout)
    ev = subprocess.run([pld_ir, "evaluate", str(package)], capture_output=True, text=True, check=True)
    frames = [json.loads(line)["nodes"] for line in ev.stdout.splitlines()]
    resources = {h.hex(): data for h, data in container.read(package.read_bytes()).resources}
    node = next(str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key") == "letter")
    middles, turns = [], []
    for frame in frames:
        outline = fb.PathData.GetRootAs(resources[frame[node]["geometry"]["resource"]], 0).PointsAsNumpy().reshape(-1, 2)
        world = np.array([float.fromhex(v) for v in frame[node]["world"]]).reshape(4, 4).T
        middles.append(world[:2, :2] @ (outline.min(axis=0) + outline.max(axis=0)) / 2 + world[:2, 3])
        turns.append(np.arctan2(world[1, 0], world[0, 0]))
    assert max(turns) > 2.9
    np.testing.assert_allclose(middles, [middles[0]] * len(middles), atol=1e-3)  # by its outline's control points, not its ink
