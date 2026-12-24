"""`NumberPlane` and `ComplexPlane` (C3 V7, M3; `plot/plane.py`): the lattice nodes beside
Manim's lines, the form the compile picks for each cause the module's docstring lists,
the reveal's switch, the transaction the choice runs in, and, built (`pld-ir`), what a
frame draws in each form, the box a read answers and avoidance. Manim's lines and boxes
themselves are the golden's (`test_goldens.py`, `v7_number_plane`)."""

from __future__ import annotations

import json
import os
import shutil
import struct
import subprocess
from pathlib import Path

import numpy as np
import pytest

import palladion as PAL
from palladion import timeline as TL
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject.embed import InWorld
from palladion.plot import LADDER, Axes, ComplexPlane, NumberPlane
from palladion.plot.scale import LogBase
from palladion.theme import constants as C
from palladion.timeline import compile as TC


def lattice_form(s: TL.Scene, p: NumberPlane) -> str | None:
    """Compiles `s`; None where `p` draws its lattice, else the cause of its fixed form."""
    s.to_wire()
    return p._lowered


def scene_with(p, *items, **kw) -> TL.Scene:
    s = TL.Scene(fps=10, **kw)
    s.add(p)
    if items:
        s.timeline = TL.Sequential(TL.Wait(0.1), *items)
    return s


# -- the lattice nodes ---------------------------------------------------------------------
def test_the_ladder_is_two_then_five() -> None:
    assert LADDER == (2, 5)
    p = NumberPlane()
    assert all(lat.node.ratios == (2, 5) for lat in p._lattices.values())


def test_a_default_plane_is_manims_22_lines_and_3_lattice_nodes() -> None:
    p = NumberPlane()
    kinds = [c.type_name for c in p.node.children]
    assert kinds.count("Line") == 22 and kinds.count("LatticeLines") == 3 and kinds.count("NumberLine") == 2
    # Manim's family: the lattice nodes are not members (a reveal's lag, a record).
    assert not any(getattr(m.node, "type_name", None) == "LatticeLines" for m in p.get_family())
    # Each beside its lines: the grid after them, each axis line before its axis.
    assert kinds[22:] == ["LatticeLines", "LatticeLines", "NumberLine", "LatticeLines", "NumberLine"]


@pytest.mark.parametrize("ranges, origin, first, last, dmin, dmax", [
    ({}, (0, 0), (-7, -3), (7, 3), (-64 / 9, -4), (64 / 9, 4)),
    ({"x_range": (2, 5, 1), "y_range": (-3, -1, 1)}, (2, -1), (0, -1), (2, 0), (0, -2), (3, 0)),
    ({"x_range": (0, 4, 1), "y_range": (-2, 0, 1)}, (0, 0), (0, -1), (3, 0), (0, -2), (4, 0)),
    ({"x_range": (1.5, 5.2, 1)}, (1.5, 0), (0, -3), (3, 3), (0, -4), (3.7, 4)),
    ({"y_range": (-2.25, 2.6, 1)}, (0, 0), (-7, -2), (7, 2), (-64 / 9, -2.25), (64 / 9, 2.6)),
    ({"x_range": (-4, 4, 2), "y_range": (-2, 2, 0.5), "x_length": 10, "y_length": 6}, (0, 0), (-1, -3), (1, 3),
     (-2, -4), (2, 4)),
])
def test_the_lattice_holds_manims_lines_about_where_the_axes_cross(ranges, origin, first, last, dmin, dmax) -> None:
    """The M3 design's table (3.5): the origin is where the axes cross, the span the arange
    counts, the domain the ranges in steps about the origin; it follows the view only when
    neither range is given. In scene units, the origin as Manim's lines stand (the axes
    centred on the middle of their ranges)."""
    p = NumberPlane(**ranges)
    g = p._lattices["grid"].node
    crossing = p.c2p(*(Axes._origin_shift([a.x_min, a.x_max]) for a in (p.x_axis, p.y_axis)))
    assert g.origin == pytest.approx(tuple(crossing[:2]), abs=1e-12)
    assert g.first == first and g.last == last
    assert g.domain_min == pytest.approx(dmin) and g.domain_max == pytest.approx(dmax)
    assert g.follows_view == (not ranges)
    # The lattice's line ends are Manim's lines' (its placement points).
    lat = p._lattices["grid"]
    assert np.allclose(lat._ends_now(), [e for m in p.background_lines for e in (m.get_start(), m.get_end())],
                       atol=1e-12)
    # The step is the axis's unit times its range step.
    assert g.step == pytest.approx((p.x_axis.get_unit_size() * p.x_axis.x_range[2],
                                    p.y_axis.get_unit_size() * p.y_axis.x_range[2]))


def test_a_lattice_node_takes_its_lines_stroke_at_the_hand_over() -> None:
    p = NumberPlane(x_range=(-3, 3, 1), y_range=(-2, 2, 1),
                    background_line_style={"stroke_color": "#FC6255", "stroke_width": 3, "stroke_opacity": 0.6},
                    axis_config={"stroke_width": 5})
    s = scene_with(p)
    s.to_wire()
    for part, src in (("grid", p.background_lines[0]), ("x_axis", p.x_axis), ("y_axis", p.y_axis)):
        lat = p._lattices[part].node
        for name in ("stroke_color", "stroke_width", "stroke_opacity"):
            assert lat.stored(name) == src.node.stored(name), (part, name)


# -- causes seen at construction: no lattice nodes at all ------------------------------------
@pytest.mark.parametrize("kw, cause", [
    ({"lines": "manim"}, 'lines="manim"'),
    ({"faded_line_ratio": 2}, "faded_line_ratio=2"),
    ({"x_range": (5, -5, -1)}, "does not ascend"),
    ({"x_range": (5, -5, 1)}, "does not ascend"),
    ({"y_axis_config": {"scaling": LogBase()}, "y_range": (0, 2, 1)}, "LogBase"),
    ({"x_axis_config": {"rotation": 0.3}}, "does not run along"),
])
def test_a_static_cause_builds_no_lattice(kw, cause) -> None:
    p = NumberPlane(**kw)
    assert cause in p._no_lattice
    assert p._lattices == {}
    assert not any(c.type_name == "LatticeLines" for c in p.node.children)
    s = scene_with(p)
    s.to_wire()  # Manim's fixed lines, nothing to choose


@pytest.mark.parametrize("kw", [{"faded_line_ratio": 2}, {"faded_line_ratio": 2, "lines": "manim"}])
def test_a_ranged_plane_whose_lines_are_all_faded_draws_its_fixed_form(kw, pld_ir_build) -> None:
    """Ranges of one step and a faded ratio of 2: every line is a faded one, and
    `background_lines` is empty. It builds and draws Manim's fixed lines: its faded lines
    and its two axes."""
    p = NumberPlane(x_range=(-1, 1, 1), y_range=(-1, 1, 1), **kw)
    assert len(p.background_lines) == 0 and p._lattices == {}
    assert pld_ir_build(scene_with(p)).returncode == 0
    drawn = _draws(pld_ir_build.snapshot_json(0))
    assert len(drawn) == len(p.faded_lines) + 2


def test_faded_ratio_zero_is_a_lattice() -> None:
    p = NumberPlane(faded_line_ratio=0)
    assert p._no_lattice is None and len(p.faded_lines) == 0


def test_lines_is_refused_outside_its_set() -> None:
    with pytest.raises(ValueError, match="lines is one of 'lattice', 'manim'"):
        NumberPlane(lines="fixed")


def test_plane_lines_is_refused_outside_its_set() -> None:
    with pytest.raises(ValueError, match=r"Scene\(plane_lines='fixed'\): plane_lines is one of 'lattice', 'manim'"):
        TL.Scene(plane_lines="fixed")


# -- the form the compile picks ------------------------------------------------------------
def test_a_still_plane_draws_its_lattice() -> None:
    p = NumberPlane()
    assert lattice_form(scene_with(p), p) is None


def _grid():
    """A ranged plane that warps by a map of each point (Manim smooths a warped plane's
    handles by default, which `ApplyPointwiseFunction` refuses, naming the rewrite)."""
    return NumberPlane(x_range=(-3, 3, 1), y_range=(-2, 2, 1), make_smooth_after_applying_functions=False)


KEPT = {
    "a whole-plane shift": lambda p: [p.animate(run_time=1).shift(C.RIGHT)],
    "a whole-plane scale and turn": lambda p: [p.animate(run_time=1).scale(2).rotate(0.3)],
    "a turn, then a stretch": lambda p: [p.rotate(0.3).stretch(2, 0).animate(run_time=1).stretch(2, 1)],
    "Create": lambda p: [PAL.Create(p, run_time=1)],
    "FadeOut of the plane": lambda p: [PAL.FadeOut(p, run_time=1)],
    "a camera move": None,
    "every grid line's colour, stated": "base",
    "a morph from the plane": lambda p: [PAL.ReplacementTransform(p, PAL.Square(), run_time=1)],
}


@pytest.mark.parametrize("name", list(KEPT))
def test_what_keeps_the_lattice(name) -> None:
    p = _grid()
    make = KEPT[name]
    if make is None:
        s = scene_with(p)
        s.timeline = TL.Sequential(s.camera.frame.animate(run_time=1).scale(0.5).shift(C.RIGHT))
    elif make == "base":
        p.background_lines.set_color("#FC6255")
        s = scene_with(p)
    else:
        s = scene_with(p, *make(p))
    assert lattice_form(s, p) is None


def _on_card():
    p = _grid()
    s = TL.Scene(fps=10)
    s.add(InWorld(p))
    return s, p


CAUSES = {
    'Scene(plane_lines="manim")': (lambda p: scene_with(p, plane_lines="manim"), 'plane_lines="manim"'),
    "an in-world card": (None, "in-world card"),
    "one line's points moved": (lambda p: (p.background_lines[3].shift(0.1 * C.UP), scene_with(p))[1],
                                "not where its lattice line is"),
    "a warp of the plane's lines": (lambda p: ([m.apply_function(lambda q: q + 0.1 * q * q)
                                                for m in p.family_members_with_points()], scene_with(p))[1],
                                    "not where its lattice line is"),
    "a warp clip": (lambda p: scene_with(p, PAL.ApplyPointwiseFunction(lambda q: q + 0.1 * q * q, p, run_time=1)),
                    "warp"),
    "one line's colour, stated": (lambda p: (p.background_lines[3].set_color("#FC6255"), scene_with(p))[1],
                                  "differs from line 0"),
    "one line's colour, animated": (lambda p: scene_with(p, p.background_lines[3].animate(run_time=1)
                                                         .set_color("#FC6255")), "differs from line 0"),
    "every grid line's colour, animated": (lambda p: scene_with(p, p.background_lines.animate(run_time=1)
                                                                .set_color("#FC6255")), "a clip on the lines'"),
    "an axis's stroke opacity, animated": (lambda p: scene_with(p, p.x_axis.animate(run_time=1)
                                                                .set_stroke(opacity=0.3)), "a clip on the lines'"),
    "one line moved by a clip": (lambda p: scene_with(p, p.background_lines[3].animate(run_time=1).shift(C.UP)),
                                 "translation is animated apart from the plane"),
    "the axes moved apart from the grid": (lambda p: scene_with(p, p.axes.animate(run_time=1).shift(C.UP)),
                                           "translation is animated apart from the plane"),
    "the grid faded apart from the axes": (lambda p: scene_with(p, PAL.FadeOut(p.background_lines, run_time=1)),
                                           "opacity is animated apart from the plane"),
    "one line's stroke scale, stated": (lambda p: (setattr(p.background_lines[1].node, "stroke_scale", 2.0),
                                                   scene_with(p))[1], "stroke_scale differs from line 0"),
    "a reveal of some lines": (lambda p: scene_with(p, PAL.Create(PAL.VGroup(*p.background_lines[:3]), run_time=1)),
                               "a reveal of some of its lines"),
    "a line taken out of background_lines": (lambda p: (p.background_lines.remove(p.background_lines[-1]),
                                                        scene_with(p))[1], "no longer the members"),
    "one line hidden": (lambda p: (setattr(p.background_lines[2], "visible", False), scene_with(p))[1],
                        "visibility differs"),
}


@pytest.mark.parametrize("name", list(CAUSES))
def test_each_cause_picks_the_fixed_form(name) -> None:
    make, says = CAUSES[name]
    if make is None:
        s, p = _on_card()
    else:
        p = _grid()
        s = make(p)
    cause = lattice_form(s, p)
    assert cause is not None and says in cause, cause


# -- the two forms in the package ------------------------------------------------------------
def _visible(wire: bytes) -> dict:
    """(type name, ordinal among that type) -> base Visible, for the plane's nodes."""
    comp = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0).Composition()
    seen: dict = {}
    out = {}
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        t = n.TypeName().decode() if n.TypeName() else ""
        k = seen[t] = seen.get(t, -1) + 1
        v = None
        for j in range(n.PropertiesLength()):
            prop = n.Properties(j)
            if prop.Id() == fb.PropertyId.Visible:
                v = _number(prop)
        out[(t, k)] = 1.0 if v is None else v
    return out


def _number(prop) -> float:
    """A property's constant value (its one component)."""
    assert prop.ValueType() == fb.Value.Constant
    tab = prop.Value()
    k = fb.Constant()
    k.Init(tab.Bytes, tab.Pos)
    return float(k.Values(0))


def test_the_lattice_form_hides_the_fixed_lines_and_the_fixed_form_the_lattice() -> None:
    p = _grid()
    lattice = _visible(scene_with(p).to_wire())
    assert all(lattice[("Line", k)] == 0.0 for k in range(len(p.background_lines)))
    assert lattice[("NumberLine", 0)] == lattice[("NumberLine", 1)] == 0.0
    assert all(lattice[("LatticeLines", k)] == 1.0 for k in range(3))
    q = _grid()
    fixed = _visible(scene_with(q, plane_lines="manim").to_wire())
    assert all(fixed[("Line", k)] == 1.0 for k in range(len(q.background_lines)))
    assert all(fixed[("LatticeLines", k)] == 0.0 for k in range(3))


# -- the transaction (V3's terms for `_settle_form`) -----------------------------------------
@pytest.mark.parametrize("cause", [False, True])
def test_two_compiles_give_equal_bytes(cause) -> None:
    p = _grid()
    items = [p.x_axis.animate(run_time=1).set_stroke(opacity=0.3)] if cause else []
    s = scene_with(p, *items)
    assert s.to_wire() == s.to_wire()


@pytest.mark.parametrize("cause", [False, True])
def test_a_compile_that_fails_after_the_choice_leaves_the_plane_as_authored(cause, monkeypatch) -> None:
    p = _grid()
    items = [p.x_axis.animate(run_time=1).set_stroke(opacity=0.3)] if cause else []
    s = scene_with(p, *items)
    good = s.to_wire()
    authored = [(n, n.stored("visible")) for n in p.node.children]
    real = TC.Compiler._check_conditioning
    calls = []

    def fail_once(self):
        if not calls:
            calls.append(1)
            raise RuntimeError("the compile fails after the plane chose")
        return real(self)

    monkeypatch.setattr(TC.Compiler, "_check_conditioning", fail_once)
    with pytest.raises(RuntimeError, match="after the plane chose"):
        s.to_wire()
    assert all(n.stored("visible") is v for n, v in authored)
    assert s.to_wire() == good


# -- the reveal ----------------------------------------------------------------------------
def test_a_reveal_shows_the_fixed_lines_over_its_span_and_the_lattice_after() -> None:
    p = _grid()
    s = TL.Scene(fps=10)
    s.timeline = TL.Sequential(PAL.Create(p, run_time=1), TL.Wait(0.5))
    assert lattice_form(s, p) is None
    for lat in p._lattices.values():
        assert len(lat.node.clips("visible")) == 0  # rolled back with the compile
    # The switch's changes: keyed on the last line of each set.
    for lat in p._lattices.values():
        changes = lat._twins[-1]._reveal(None, lambda a: a)
        targets = [(c.node, c.prop) for c in changes if c.prop == "visible"]
        assert targets == [(t.node, "visible") for t in lat._twins] + [(lat.node, "visible")]
    assert all(c.prop != "visible" for c in p.background_lines[0]._reveal(None, lambda a: a))


# -- ComplexPlane --------------------------------------------------------------------------
def test_complex_plane_converts_complex_numbers_as_manim() -> None:
    """The pinned Manim's: ComplexPlane().n2p(1+2j) is (1, 2, 0) and p2n((1, -1, 0)) is 1-1j;
    with x_range=(-3, 3, 1), y_range=(-2, 2, 1), x_length=9, n2p(-2+0.5j) is (-3, 0.5, 0) and
    p2n((1.5, 1, 0)) is 1+1j."""
    p = ComplexPlane()
    assert np.allclose(p.n2p(1 + 2j), (1, 2, 0)) and p.p2n((1, -1, 0)) == pytest.approx(1 - 1j)
    q = ComplexPlane(x_range=(-3, 3, 1), y_range=(-2, 2, 1), x_length=9)
    assert np.allclose(q.n2p(-2 + 0.5j), (-3, 0.5, 0)) and q.p2n((1.5, 1, 0)) == pytest.approx(1 + 1j)
    assert q._lattices  # a ComplexPlane is a NumberPlane's lattice too


# -- built: what a frame draws, a box read, avoidance (pld-ir) --------------------------------
def _draws(snap) -> list:
    return [d for step in snap["overlay"]["steps"] for d in step["draws"]]


def _f32(v: str) -> float:
    return struct.unpack(">f", bytes.fromhex(v.split(":")[1]))[0]


def test_pld_ir_evaluate_marks_a_lattice_nodes_path_as_its_read_path(pld_ir_build) -> None:
    """`pld-ir evaluate` prints a LatticeLines node's read path (level 0's lines), marked
    "lattice": true, and no other node's geometry so."""
    assert pld_ir_build(scene_with(NumberPlane())).returncode == 0
    geometries = [n["geometry"] for n in pld_ir_build.evaluate_json(0)["nodes"].values()]
    marked = [g for g in geometries if g.get("lattice")]
    assert len(marked) == 3 and all(g["kind"] == "Path" and g["verbs"] for g in marked)
    assert len(geometries) > 3


def test_a_frame_draws_one_form_only(pld_ir_build) -> None:
    """The lattice form's frame holds the lattice's draws (at 1x: the grid's main level, a
    direction each, and each axis line) and the axes' furniture; the hidden fixed lines draw
    nothing. The fixed form's holds Manim's 22 lines and 2 axis lines, and no lattice draw."""
    p = NumberPlane()
    assert pld_ir_build(scene_with(p)).returncode == 0
    lattice = _draws(pld_ir_build.snapshot_json(0))
    assert len(lattice) == 4 and all(d["geometry"]["type"] == "InlinePath" for d in lattice)
    q = NumberPlane()
    assert pld_ir_build(scene_with(q, plane_lines="manim")).returncode == 0
    fixed = _draws(pld_ir_build.snapshot_json(0))
    assert len(fixed) == 24 and all(d["geometry"]["type"] == "PathGeometry" for d in fixed)


@pytest.mark.parametrize("lines", ["lattice", "manim"])
def test_a_box_read_of_the_plane_is_manims_box(pld_ir_build, lines) -> None:
    """A dot placed at a read of the plane's box (its right edge, its top) is where Manim's
    box puts it, in either form: x 64/9 and y 4 for a plane with no ranges."""
    p = NumberPlane()
    d = PAL.Dot()
    d.node.translation = (p.node.read_box("anchor", 3), p.node.read_box("anchor", 4), 0.0)
    s = TL.Scene(fps=10, plane_lines=lines)
    s.add(p, d)
    assert pld_ir_build(s).returncode == 0
    draws = _draws(pld_ir_build.snapshot_json(0))
    dot = draws[-1]
    assert _f32(dot["transform"]["m"][4]) == pytest.approx(64 / 9, abs=1e-5)
    assert _f32(dot["transform"]["m"][5]) == pytest.approx(4.0, abs=1e-5)


def _avoiding(s, obstacles) -> PAL.Dot:
    """A dot that avoids `obstacles`: first choice on the plane's lines, second above them."""
    label = PAL.Dot()
    s.add(label)
    label.node.set_avoid([(0.0, 0.0), (0.0, 5.0)], [o.node for o in obstacles], clearance=0.1)
    return label


@pytest.fixture
def daemon(monkeypatch):
    """pld-ir, with a runtime directory of this test's own for the run's daemon (avoidance is
    the layout stage's, which `pld-ir build` does not run)."""
    from palladion.glyphs.tests.test_reveal_built import _needed

    pld_ir, _ = _needed()
    rt = Path("/tmp") / f"pldrt-plane-avoid-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield pld_ir
    from palladion.client import Client

    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _run(s, out: Path, name: str, capsys) -> tuple[int, str]:
    from palladion import runner

    status = runner.run(s, ["--build", "--out", str(out)], script=out.parent / f"{name}.py")
    captured = capsys.readouterr()
    return status, captured.out + captured.err


# V8's tests. A plane with no ranges follows the view without a camera move, so its lattice
# is refused as an obstacle with no camera call; under a moved camera (#253 places an avoider
# under the view group) a ranged plane's lattice is refused too.
def test_a_fixed_plane_among_the_obstacles_avoids_its_fixed_lines(daemon, tmp_path, capsys) -> None:
    """The fixed form, its lattice nodes hidden at base, is an obstacle by its fixed lines:
    the avoider leaves the first candidate (on the grid) for the second (clear of it)."""
    from palladion import runner

    p = NumberPlane()
    s = TL.Scene(fps=10, plane_lines="manim")
    s.add(p)
    _avoiding(s, [p])
    s.timeline = TL.Sequential(TL.Wait(0.2))
    status, said = _run(s, tmp_path / "fixed", "fixed", capsys)
    assert status == runner.EXIT_OK, said
    assert p._lowered is not None and p._lattices  # the fixed form, with hidden lattice nodes
    snap = json.loads(subprocess.run([daemon, "snapshot", str(tmp_path / "fixed" / "fixed.pldn"), "--frame", "0"],
                                     capture_output=True, text=True, check=True).stdout)
    dot = _draws(snap)[-1]
    assert _f32(dot["transform"]["m"][4]) == 0.0 and _f32(dot["transform"]["m"][5]) == pytest.approx(5.0)


def test_a_lattice_plane_among_the_obstacles_is_refused_and_its_remedy_builds(daemon, tmp_path, capsys) -> None:
    """The lattice form is refused, the sentence naming the listed obstacle; taking it off
    the obstacles, as the remedy says, builds."""
    from palladion import runner

    def build(with_plane: bool, name: str):
        p = NumberPlane()
        other = PAL.Square().shift(4 * C.LEFT)
        s = TL.Scene(fps=10)
        s.add(p, other)
        _avoiding(s, [p, other] if with_plane else [other])
        s.timeline = TL.Sequential(TL.Wait(0.2))
        return _run(s, tmp_path / name, name, capsys)

    status, said = build(True, "listed")
    assert status != runner.EXIT_OK
    assert "LAYOUT_UNSUPPORTED" in said and "take NumberPlane (node " in said, said
    assert ") off the avoider's obstacles" in said, said
    status, said = build(False, "taken_off")
    assert status == runner.EXIT_OK, said


@pytest.mark.parametrize("camera", ["the camera moves", "the frame is set once"])  # CAMERA's, below
def test_a_plane_among_the_obstacles_under_a_moved_camera_is_refused_and_its_remedy_builds(
        camera, daemon, tmp_path, capsys) -> None:
    """A ranged plane, whose lattice follows no view of its own, among an avoider's
    obstacles in a scene whose camera moves or is set: its lines are drawn for the view, so
    the footprint is refused, naming the listed plane; taking it off the obstacles, as the
    remedy says, builds."""
    from palladion import runner

    def build(with_plane: bool, name: str):
        p = NumberPlane(x_range=(-5, 5, 1), y_range=(-3, 3, 1))
        other = PAL.Square().shift(4 * C.LEFT)
        s = TL.Scene(fps=10)
        s.add(p, other)
        _avoiding(s, [p, other] if with_plane else [other])
        _, play = CAMERA[camera](s)
        s.timeline = TL.Sequential(TL.Wait(0.1), *([play] if play else []), TL.Wait(0.1))
        return _run(s, tmp_path / name, name, capsys)

    status, said = build(True, "listed")
    assert status != runner.EXIT_OK
    assert "LAYOUT_UNSUPPORTED" in said and "take NumberPlane (node " in said, said
    assert ") off the avoider's obstacles" in said, said
    status, said = build(False, "taken_off")
    assert status == runner.EXIT_OK, said


def test_a_morph_from_a_lattice_plane_draws_as_from_the_fixed_one(pld_ir_build) -> None:
    """A morph takes the fixed lines' points and paint, which both forms hold: halfway
    through `ReplacementTransform(plane, square)` the frame is the same in either form."""
    def mid(lines: str):
        p = _grid()
        s = TL.Scene(fps=10, plane_lines=lines)
        s.add(p)
        s.timeline = TL.Sequential(PAL.ReplacementTransform(p, PAL.Square(), run_time=1))
        r = pld_ir_build(s)
        assert r.returncode == 0, r.stderr
        return p._lowered, _draws(pld_ir_build.snapshot_json(5))

    (lattice_cause, lattice), (fixed_cause, fixed) = mid("lattice"), mid("manim")
    assert lattice_cause is None and fixed_cause is not None
    assert lattice and lattice == fixed



# The plane moves (or fades) and, in the same play, one line alone on another property. The
# same property in one play is not a scene: two absolute clips on one node overlap
# (PROPERTY_CONFLICT). A turn writes the line's translation as well as its angle (its pivot),
# so the cause it meets names translation.
SPAN_CASES = {
    "the line fades as the plane moves": (lambda p: p.animate(run_time=1).shift(C.RIGHT),
                                          lambda line: PAL.FadeOut(line, run_time=1), "opacity"),
    "the line turns as the plane fades": (lambda p: PAL.FadeOut(p, run_time=1),
                                          lambda line: line.animate(run_time=1).rotate(0.3, about_point=C.ORIGIN),
                                          "translation"),
}


@pytest.mark.parametrize("name", list(SPAN_CASES))
def test_a_line_animated_beside_the_plane_in_one_play_is_the_fixed_form(name, pld_ir_build) -> None:
    """The match is per property, over the same span: a line's clips on each of its transform,
    opacity and stroke scale have the spans of its lattice node's clips on that property,
    which only the plane's own animations write. Built, a frame inside the play draws what
    the same scene draws with plane_lines="manim"."""
    whole, one, prop = SPAN_CASES[name]

    def built(lines: str):
        p = _grid()
        s = TL.Scene(fps=10, plane_lines=lines)
        s.add(p)
        s.timeline = TL.Sequential(TL.Parallel(whole(p), one(p.background_lines[3])), TL.Wait(0.2))
        r = pld_ir_build(s)
        assert r.returncode == 0, r.stderr
        return p._lowered, _draws(pld_ir_build.snapshot_json(5))

    (cause, drawn), (_, fixed) = built("lattice"), built("manim")
    assert cause == f"a line's {prop} is animated apart from the plane", cause
    assert drawn == fixed


# -- a plane with no ranges: placed, it is Manim's; unplaced under a camera call with a cause, refused
def _num(v) -> float:
    return _f32(v) if isinstance(v, str) else float(v)


def _segments(snap) -> list:
    """Each draw's (segments in frame units, stroke width, alpha): a lattice draw's inline
    points through its transform, in float64; None for a draw by resource."""
    out = []
    for d in _draws(snap):
        g = d["geometry"]
        if g["type"] != "InlinePath":
            out.append(None)
            continue
        a, b, c, e_, e, f = (_num(v) for v in d["transform"]["m"])
        pts = [(_num(q["x"]), _num(q["y"])) for q in g["value"]["points"]]
        fr = [(a * x + c * y + e, b * x + e_ * y + f) for x, y in pts]
        out.append(([(fr[k], fr[k + 1]) for k in range(0, len(fr), 2)], _num(d["stroke"]["width"]),
                    _num(d["paint"]["value"]["color"]["w"]) * _num(d.get("opacity", 1))))
    return out


def _manims_lines(p) -> list:
    """The plane's fixed lines (Manim's: the golden holds them) as (ends, which) in scene units."""
    lines = [(m, "grid") for m in p.background_lines] + [(p.x_axis, "x_axis"), (p.y_axis, "y_axis")]
    return [((tuple(m.get_start()[:2]), tuple(m.get_end()[:2])), which) for m, which in lines]


def _same_segment(s, t, tol=1e-5) -> bool:
    return any(np.allclose(np.array(s), np.array(u), atol=tol) for u in (t, t[::-1]))


CAUSE = lambda p: p.x_axis.animate(run_time=1).set_stroke(opacity=0.3)  # noqa: E731
CAMERA = {
    "the camera moves": lambda s: (None, s.camera.frame.animate(run_time=1).scale(2)),
    "the frame is set once": lambda s: (s.camera.frame.scale(2), None),
}


def _camera_scene(p, camera: str, *, cause=True, lines="lattice") -> TL.Scene:
    s = TL.Scene(fps=10, plane_lines=lines)
    s.add(p)
    _, play = CAMERA[camera](s)
    s.timeline = TL.Sequential(TL.Wait(0.1), *([CAUSE(p)] if cause else []), *([play] if play else []), TL.Wait(0.1))
    return s


@pytest.mark.parametrize("camera", list(CAMERA))
def test_an_unplaced_plane_with_no_ranges_a_cause_and_a_camera_call_is_refused(camera, pld_ir_build) -> None:
    """Refused at the first compile of a fresh scene, and alike for a second fresh scene
    (the camera's marks exist before the plane settles its form); the remedy, as worded,
    builds."""
    from palladion.ir.diagnostics import DiagnosticError

    for _ in range(2):
        p = NumberPlane()
        with pytest.raises(DiagnosticError, match="PLANE_LINES_END_IN_VIEW") as e:
            _camera_scene(p, camera).to_wire()
        msg = str(e.value)
        assert ("NumberPlane: a plane with no ranges runs on without end under the camera, but here it draws as "
                "Manim's fixed lines (a clip on the lines' stroke_opacity") in msg
        assert "so its lines can end inside the view: give the plane x_range and y_range." in msg
    p = NumberPlane(x_range=(-8, 8, 1), y_range=(-5, 5, 1))  # the remedy: give the plane x_range and y_range
    assert pld_ir_build(_camera_scene(p, camera)).returncode == 0


# a cause seen at construction, for a plane with no ranges; and the remedy, as worded (the
# ranges any; LogBase's an ascending range of its axis's logarithm, as Manim's takes it)
STATIC_CAUSES = {
    "faded_line_ratio=2": ({"faded_line_ratio": 2}, {}),
    "its y axis's scaling is LogBase, not linear": ({"y_axis_config": {"scaling": LogBase()}},
                                                     {"y_range": (0, 2, 1)}),
    "an axis does not run along the plane's x or y direction": ({"x_axis_config": {"rotation": 0.3}}, {}),
}


@pytest.mark.parametrize("cause", list(STATIC_CAUSES))
@pytest.mark.parametrize("camera", list(CAMERA))
def test_a_cause_seen_at_construction_with_a_camera_call_is_refused(cause, camera, pld_ir_build) -> None:
    """The same refusal for a plane that never held a lattice: unplaced, no ranges, a camera
    call; the message names the cause, and the remedy, as worded, builds."""
    from palladion.ir.diagnostics import DiagnosticError

    kw, ranges = STATIC_CAUSES[cause]
    p = NumberPlane(**kw)
    assert p._no_lattice == cause
    with pytest.raises(DiagnosticError, match="PLANE_LINES_END_IN_VIEW") as e:
        _camera_scene(p, camera, cause=False).to_wire()
    assert f"but here it draws as Manim's fixed lines ({cause}), which have ends" in str(e.value)
    assert "so its lines can end inside the view: give the plane x_range and y_range." in str(e.value)
    # the remedy: give the plane x_range and y_range
    p = NumberPlane(**{"x_range": (-8, 8, 1), "y_range": (-5, 5, 1), **ranges, **kw})
    assert pld_ir_build(_camera_scene(p, camera, cause=False)).returncode == 0


@pytest.mark.parametrize("cause", list(STATIC_CAUSES))
def test_a_cause_seen_at_construction_is_never_refused_placed_or_with_manims_lines(cause, pld_ir_build) -> None:
    """Placed (moved by itself, or by an animation), or under `Scene(plane_lines="manim")`, or
    with no camera call: it builds; and `NumberPlane(lines="manim")` builds under a camera."""
    kw, _ = STATIC_CAUSES[cause]
    camera = "the camera moves"
    assert pld_ir_build(_camera_scene(NumberPlane(**kw).shift(0.5 * C.RIGHT), camera, cause=False)).returncode == 0
    p = NumberPlane(**kw)
    s = TL.Scene(fps=10)
    s.add(p)
    s.timeline = TL.Sequential(p.animate(run_time=1).shift(C.RIGHT), s.camera.frame.animate(run_time=1).scale(2))
    assert pld_ir_build(s).returncode == 0
    assert pld_ir_build(_camera_scene(NumberPlane(**kw), camera, cause=False, lines="manim")).returncode == 0
    s = TL.Scene(fps=10)
    s.add(NumberPlane(**kw))
    s.timeline = TL.Wait(0.2)
    assert pld_ir_build(s).returncode == 0
    assert pld_ir_build(_camera_scene(NumberPlane(lines="manim"), camera, cause=False)).returncode == 0


def test_an_unplaced_plane_with_a_cause_and_no_camera_call_draws_the_fixed_lines(pld_ir_build) -> None:
    def drawn(lines):
        p = NumberPlane()
        s = TL.Scene(fps=10, plane_lines=lines)
        s.add(p)
        s.timeline = TL.Sequential(CAUSE(p), TL.Wait(0.2))
        assert pld_ir_build(s).returncode == 0
        return p._lowered, _draws(pld_ir_build.snapshot_json(11))

    (cause, got), (_, fixed) = drawn("lattice"), drawn("manim")
    assert cause is not None and "stroke_opacity" in cause
    assert got == fixed


@pytest.mark.parametrize("camera", list(CAMERA))
def test_a_translated_scene_with_a_camera_call_is_never_refused(camera, pld_ir_build) -> None:
    assert pld_ir_build(_camera_scene(NumberPlane(), camera, lines="manim")).returncode == 0


@pytest.mark.parametrize("camera", list(CAMERA))
def test_a_placed_plane_with_a_cause_and_a_camera_call_builds(camera, pld_ir_build) -> None:
    p = NumberPlane().shift(0.5 * C.RIGHT)
    assert pld_ir_build(_camera_scene(p, camera)).returncode == 0
    assert p._lowered is not None


def test_a_placed_plane_with_no_ranges_draws_manims_lines_at_their_weight(pld_ir_build) -> None:
    """NumberPlane().scale(0.5).to_corner(UL): the lattice bounded by Manim's default ranges
    draws Manim's 22 lines and 2 axis lines (the golden's "NumberPlane in a corner"), each
    as often as Manim has it, at the width and alpha the fixed form draws them."""
    def built(lines):
        p = NumberPlane().scale(0.5).to_corner(C.UL)
        assert pld_ir_build(scene_with(p, plane_lines=lines)).returncode == 0
        return p, pld_ir_build.snapshot_json(0)

    p, snap = built("lattice")
    assert p._lowered is None
    draws = _segments(snap)
    assert all(d is not None for d in draws) and len(draws) == 4
    drawn = [(seg, w, a) for segs, w, a in draws for seg in segs]
    want = _manims_lines(p)
    assert len(drawn) == len(want) == 24
    for ends, _ in want:  # as often as Manim has it (a grid line under each axis line: twice)
        assert sum(_same_segment(seg, ends) for seg, _, _ in drawn) == sum(_same_segment(e, ends) for e, _ in want), \
            ends
    q, fixed = built("manim")
    weights = {(round(_num(d["stroke"]["width"]), 7), round(_num(d["paint"]["value"]["color"]["w"]), 7))
               for d in _draws(fixed)}
    assert {(round(w, 7), round(a, 7)) for _, w, a in drawn} <= weights


@pytest.mark.parametrize("factor", [0.5, 2.0])
def test_a_scaled_plane_under_a_still_camera_draws_at_full_weight_with_no_finer_level(factor, pld_ir_build) -> None:
    """The plane's own scale is not the view's magnification: a plane scaled by 0.5 or 2,
    and the camera never moved, draws its main level only, at the fixed form's weight."""
    def built(lines):
        p = NumberPlane().scale(factor)
        assert pld_ir_build(scene_with(p, plane_lines=lines)).returncode == 0
        return p, pld_ir_build.snapshot_json(0)

    p, snap = built("lattice")
    draws = _segments(snap)
    assert len(draws) == 4  # the grid's two directions at the main level, and the two axis lines
    _, fixed = built("manim")
    weights = {(round(_num(d["stroke"]["width"]), 7), round(_num(d["paint"]["value"]["color"]["w"]), 7))
               for d in _draws(fixed)}
    assert {(round(w, 7), round(a, 7)) for _, w, a in draws} <= weights
    for segs, _, _ in draws:  # every line one of Manim's, on its line
        for seg in segs:
            assert any(np.allclose([seg[0][0], seg[1][0]], [e[0][0], e[1][0]], atol=1e-5)
                       or np.allclose([seg[0][1], seg[1][1]], [e[0][1], e[1][1]], atol=1e-5)
                       for e, _ in _manims_lines(p))


def test_a_placed_plane_under_a_zoom_out_draws_only_inside_manims_box(pld_ir_build) -> None:
    """Under a camera zoomed out to half, the placed plane draws Manim's lines and nothing
    beyond its box (the ladder weighs its unit lines, as any ranged plane's)."""
    p = NumberPlane().scale(0.5).to_corner(C.UL)
    s = scene_with(p)
    s.timeline = TL.Sequential(s.camera.frame.animate(run_time=1).scale(2), TL.Wait(0.1))
    assert pld_ir_build(s).returncode == 0
    lo, hi = p.get_corner(C.DL)[:2] / 2, p.get_corner(C.UR)[:2] / 2  # the box, in frame units at 0.5x
    want = [((e[0][0] / 2, e[0][1] / 2), (e[1][0] / 2, e[1][1] / 2)) for e, _ in _manims_lines(p)]
    segs = [seg for d in _segments(pld_ir_build.snapshot_json(12)) for seg in d[0]]
    assert segs
    for seg in segs:
        assert all(lo[k] - 1e-5 <= pt[k] <= hi[k] + 1e-5 for pt in seg for k in (0, 1)), seg
        assert any(_same_segment(seg, w) for w in want), seg


def test_a_plane_moved_by_an_animation_shows_its_boxs_edge(pld_ir_build) -> None:
    """A plane with no ranges moved right by an animation (no camera call) is placed: as in
    Manim, its lines stop at its box's left edge, now inside the frame."""
    p = NumberPlane()
    s = scene_with(p, p.animate(run_time=1).shift(3 * C.RIGHT))
    assert pld_ir_build(s).returncode == 0
    segs = [seg for d in _segments(pld_ir_build.snapshot_json(12)) for seg in d[0]]
    left = min(min(a[0], b[0]) for a, b in segs)
    assert left == pytest.approx(-64 / 9 + 3, abs=1e-5)


@pytest.mark.parametrize("after", ["FadeOut", "ReplacementTransform", "Uncreate", "a line alone"])
def test_a_drawn_plane_can_leave_again(after, pld_ir_build) -> None:
    """`Create` changes the plane's two forms over by the visibility of its lines, and a later
    animation that takes the plane away writes who is on screen: each line comes on with the plane."""
    import palladion as P

    s, plane = P.Scene(fps=10), NumberPlane(x_range=(-3, 3, 1), y_range=(-2, 2, 1))
    s.play(P.Create(plane))
    s.play({"FadeOut": lambda: P.FadeOut(plane), "Uncreate": lambda: P.Uncreate(plane),
            "ReplacementTransform": lambda: P.ReplacementTransform(plane, plane.copy().shift(P.UP)),
            "a line alone": lambda: P.FadeOut(plane.background_lines[0])}[after]())
    s.wait(.5)
    r = pld_ir_build(s)
    assert r.returncode == 0, r.stderr
