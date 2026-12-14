"""Manim's `FadeTransform` and `FadeTransformPieces` against evaluation of the built
package (`morph_golden.py`; V5 M3): each member of the source and of a copy of the target
drawn by its own node, moved and faded (staggered under a lag), the target itself never
animated, on screen after it, and the source off."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.morph.fade import _draws, _family
from palladion.tex.matching import _distribute

from . import golden, morph_golden

CASES = golden.load("v5_transform_fade")


def _leaves(h) -> list:
    return h.family_members_with_points()


def _copied(b) -> list:
    """The keys of the copy of `b` the play animates, member by member with points."""
    return [f"play.target.{i}" for i in range(len(_leaves(b)))]


def _pieces(a, b) -> list:
    """What draws each member of Manim's play: the two families aligned (the target's by
    the copy's nodes), a faded copy not drawn."""
    xs, ys = list(a.submobjects), list(b.submobjects)
    copy = dict(zip([id(m) for m in _leaves(b)], _copied(b), strict=True))
    out = []
    for root, own, other in ((a, xs, ys), (b, ys, xs)):  # each family from its root (Manim's get_family)
        aligned = [(root, False), *_family(_distribute([(m, False) for m in own], max(0, len(other) - len(own))))]
        out += [None if faded else copy.get(id(h), h) for h, faded in aligned if _draws(h)]
    return out


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    play = case["steps"][-1]
    src, dst = play[3][1:], play[4][1:]
    if play[2] == "FadeTransform":
        def drawers(objs):
            return _leaves(objs[src]) + _copied(objs[dst])
    else:
        def drawers(objs):
            return _pieces(objs[src], objs[dst])
    ev, objs = morph_golden.compare(case, pld_ir, tmp_path, drawers=drawers, gone_after=[src],
                                    stays=[dst] if dst in case["add"] else [])
    for m in _leaves(objs[dst]):  # the target itself is never animated: as built, wherever it is drawn
        built = ev.points(m.node.key, 1 + case["frames"])
        for k in range(case["frames"]):
            np.testing.assert_allclose(ev.points(m.node.key, 1 + k), built, rtol=0, atol=golden.TOL)


def _drawn(ev, frame: int) -> list:
    """The keys of the scene's top-level nodes on screen at `frame`, in paint order."""
    import json
    import subprocess

    nodes = json.loads(subprocess.run([ev.pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                      check=True).stdout)["composition"]["nodes"]
    fr = ev.frames[frame]
    top = [n for n in nodes if n["parent"] == 0 and fr[str(n["id"])]["visible"]]
    top.sort(key=lambda n: golden.paint_key(fr[str(n["id"])]))
    return [n.get("key") for n in top]


def test_the_play_puts_the_source_and_then_the_target_on_top(pld_ir, tmp_path) -> None:
    """Manim's play adds the group of the source and the target's copy at the top, so the
    source leaves its place for the top and the copy paints above it; the clean-up puts
    the target itself on screen at the top."""
    from palladion import Circle, FadeTransform, Square, Triangle
    from palladion.timeline import Scene, Sequential, Wait

    a, over, b = Square(), Triangle(), Circle()
    for h, k in ((a, "a"), (over, "over"), (b, "b")):
        h.node.key = k
    scene = Scene(fps=30)
    scene.add(a, over)
    scene.timeline = Sequential(Wait(1 / 30), FadeTransform(a, b, run_time=0.5, key="f"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    ev.pld_ir = pld_ir
    assert _drawn(ev, 0) == ["a", "over"]
    for k in (1, 8, 15):
        assert _drawn(ev, k) == ["over", "a", "f.target.0"], k
    assert _drawn(ev, 16) == ["over", "b"]


def test_an_arc_or_pieces_that_do_not_zip_are_refused_and_their_neighbours_build(pld_ir, tmp_path) -> None:
    from palladion import Circle, FadeTransform, FadeTransformPieces, Square, VGroup
    from palladion.timeline import Scene, Sequential

    with pytest.raises(NotImplementedError, match="path_arc moves the points of a stretch along arcs"):
        FadeTransform(Square(), Circle(), path_arc=1.0)
    a = Square()
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(FadeTransform(a, Circle(), path_arc=0.0, key="f"))  # straight: Manim's default
    assert golden.Evaluated(pld_ir, scene, tmp_path, name="straight").visible("f.target.0", 15)
    a, b = VGroup(VGroup(Square(), Square()), Square()), VGroup(Circle(), Circle())
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(FadeTransformPieces(a, b))
    with pytest.raises(ValueError, match="Manim zips strictly"):
        scene.to_wire()
    a = VGroup(Square(), Square())
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(FadeTransformPieces(a, b, key="f"))  # pieces of one shape zip
    assert golden.Evaluated(pld_ir, scene, tmp_path, name="zip").visible("f.target.1", 15)


def test_a_member_with_points_and_members_under_a_lag_is_refused_and_without_one_builds(pld_ir, tmp_path) -> None:
    from palladion import Arrow, Circle, FadeTransform, Line
    from palladion.timeline import Scene, Sequential

    for lag, refused in ((0.3, True), (0.0, False)):
        a = Arrow()  # a line with its tip as a member
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(FadeTransform(a, Circle(), lag_ratio=lag, key="f"))
        if refused:
            with pytest.raises(NotImplementedError, match="has points of its own and members with points"):
                scene.to_wire()
        else:
            assert golden.Evaluated(pld_ir, scene, tmp_path, name="unlagged").visible("f.target.0", 15)
    scene = Scene(fps=30)
    a = Line()
    scene.add(a)
    scene.timeline = Sequential(FadeTransform(a, Circle(), lag_ratio=0.3, key="f"))
    assert golden.Evaluated(pld_ir, scene, tmp_path, name="line").visible("f.target.0", 15)


def test_a_target_moved_before_the_fade_is_refused_and_one_moved_back_builds(pld_ir, tmp_path) -> None:
    """The play fades in a copy of the target as authored (Manim copies it as it stands)."""
    from palladion import RIGHT, Circle, FadeTransform, Square
    from palladion.timeline import Scene, Sequential

    a, b = Square(), Circle()
    scene = Scene(fps=30)
    scene.add(a, b)
    scene.timeline = Sequential(b.animate.shift(RIGHT), FadeTransform(a, b))
    with pytest.raises(NotImplementedError, match="changes translation of the target before it"):
        scene.to_wire()
    a, b = Square(), Circle()
    scene = Scene(fps=30)
    scene.add(a, b)
    scene.timeline = Sequential(b.animate.shift(RIGHT), b.animate.shift(-RIGHT), FadeTransform(a, b, key="f"))
    assert golden.Evaluated(pld_ir, scene, tmp_path).visible("f.target.0", 75)


def _owned_target(back: bool):
    """A fade onto a circle drawn inside an owner moved right before it (and back)."""
    from palladion import RIGHT, Circle, FadeTransform, Square, Triangle
    from palladion.timeline import Scene, Sequential

    from .golden import Owned

    a, b = Square(), Circle()
    owner = Owned(b, Triangle().shift([0.0, 2.0, 0.0]))
    scene = Scene(fps=30)
    scene.add(a, owner)
    moves = [owner.animate(run_time=1 / 30).shift(RIGHT)]
    if back:
        moves.append(owner.animate(run_time=1 / 30).shift(-RIGHT))
    scene.timeline = Sequential(*moves, FadeTransform(a, b, key="f"))
    return scene


def test_an_owner_of_the_target_moved_before_the_fade_is_refused_and_one_moved_back_builds(pld_ir, tmp_path) -> None:
    """The owner's transform places the target too: a copy made as authored would stand
    where the owner was. Moved back (proved by `held`), the copy is where Manim's is."""
    with pytest.raises(NotImplementedError, match="changes translation of an owner the target is drawn inside before "
                                                  "it"):
        _owned_target(back=False).to_wire()
    assert golden.Evaluated(pld_ir, _owned_target(back=True), tmp_path).visible("f.target.0", 10)


def _lagged_fade(first: bool):
    """A FadeTransform in a LaggedStart beside a move, first or second."""
    from palladion import RIGHT, Circle, FadeTransform, LaggedStart, Square, Triangle
    from palladion.timeline import Scene, Sequential, Wait

    a, b, other = Square(), Circle(), Triangle()
    scene = Scene(fps=30)
    scene.add(a, other)
    fade, move = FadeTransform(a, b, key="f"), other.animate.shift(RIGHT)
    scene.timeline = Sequential(LaggedStart(*((fade, move) if first else (move, fade)), lag_ratio=0.5), Wait(1 / 30))
    return scene


def test_a_fade_delayed_in_a_lagged_group_is_refused_and_one_first_in_it_builds(pld_ir, tmp_path) -> None:
    """Before its window Manim's delayed member shows the target's copy unghosted, where
    the target stands, which the group's clip does not hold; a fade the group begins with
    builds, its copy drawn from the start."""
    with pytest.raises(NotImplementedError, match="begins after its lagged group does.*Put it first in the group"):
        _lagged_fade(first=False).to_wire()
    ev = golden.Evaluated(pld_ir, _lagged_fade(first=True), tmp_path)
    assert ev.visible("f.target.0", 10) and ev.visible("f.target.0", 25)


def _on_screen_target(cls_name: str, on_screen: bool):
    """A fade (`FadeTransform`, or `TransformMatchingShapes` of a group) onto a circle `b`,
    with a triangle `o` added after it (above it) where the circle is on screen first."""
    import palladion
    from palladion import Circle, Square, Triangle, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    a, b, o = Square(), Circle(), Triangle()
    b.node.key, o.node.key = "b", "o"
    if cls_name == "TransformMatchingShapes":
        a, b = VGroup(a), VGroup(b)
    scene = Scene(fps=30)
    scene.add(a, *([b, o] if on_screen else [o]))
    scene.timeline = Sequential(getattr(palladion, cls_name)(a, b, key="f"), Wait(1 / 30))
    return scene


@pytest.mark.parametrize("cls_name", ["FadeTransform", "TransformMatchingShapes"])
def test_a_target_already_on_screen_comes_to_the_top_at_the_clean_up(cls_name, pld_ir, tmp_path) -> None:
    """Manim's clean-up `scene.add(target)` re-adds a target already on screen at the top,
    above the triangle added after it."""
    ev = golden.Evaluated(pld_ir, _on_screen_target(cls_name, on_screen=True), tmp_path)
    ev.pld_ir = pld_ir
    assert _two(ev, 0) == ["b", "o"]
    assert _two(ev, 31) == ["o", "b"], _drawn(ev, 31)


@pytest.mark.parametrize("cls_name", ["FadeTransform", "TransformMatchingShapes"])
def test_a_target_off_screen_comes_on_at_the_top_at_the_clean_up(cls_name, pld_ir, tmp_path) -> None:
    """The control: a target off screen until the clean-up comes on at the top, above the
    triangle (the kernel's introduction at the end)."""
    ev = golden.Evaluated(pld_ir, _on_screen_target(cls_name, on_screen=False), tmp_path)
    ev.pld_ir = pld_ir
    assert _two(ev, 31) == ["o", "b"], _drawn(ev, 31)


def _two(ev, frame: int) -> list:
    """The circle's and the triangle's keys in paint order at `frame`."""
    return [k for k in _drawn(ev, frame) if k in ("b", "o")]


def _pieces_of(owned: bool):
    """`FadeTransformPieces` of a square in a rigid owner (or a VGroup) into a circle in one."""
    from palladion import Circle, FadeTransformPieces, Square, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    from .golden import Owned

    s = Square()
    s.node.key = "s"
    make = Owned if owned else VGroup
    a = make(s)
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(FadeTransformPieces(a, make(Circle()), key="f"), Wait(1 / 30))
    return scene


def test_pieces_of_a_rigid_owner_fade_once_as_a_groups_do(pld_ir, tmp_path) -> None:
    """A rigid owner's points are its members', which its node only carries: its member
    fades, not the owner too (which drew the square at 0.25 where Manim draws 0.5). The
    same play of a VGroup is the control."""
    owned = golden.Evaluated(pld_ir, _pieces_of(owned=True), tmp_path, name="owned")
    grouped = golden.Evaluated(pld_ir, _pieces_of(owned=False), tmp_path, name="grouped")
    for k in (4, 8, 12):
        assert abs(owned.style("s", k)[7] - grouped.style("s", k)[7]) <= golden.TOL, k


# -- a clean-up's target drawn inside an owner (V3's `places_at_end`) ------------------------
@pytest.fixture
def fake():
    """The typesetter's stand-in (test_owned.py's): an equation's glyphs without the daemon."""
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p


def _owned_play(cls_name: str, kind: str, on_screen: bool):
    """`cls_name` from a square onto a part drawn inside an owner: `kind` "part" (an
    equation's `eq[2]`, its glyph `y`), "glyph" (that glyph declared) or "axes" (the
    x axis's tip). The owner, keyed `own`, is on screen from the start where `on_screen`,
    with the square `a` before it and a triangle `o` added after it (above it). Every
    node that draws is keyed (`_painted`): the axes' `x.line`, `x.tick<i>`, `y.line`,
    `y.tip`, `y.tick<i>` and the target `y`; the equation's glyphs `x`, `p`, `y`."""
    import palladion
    from palladion import MathTex, Square, Triangle, VGroup
    from palladion.plot import Axes
    from palladion.timeline import Scene, Sequential, Wait

    if kind == "axes":
        owner = Axes(x_range=(-2, 2, 1), y_range=(-1, 1, 1), x_length=4, y_length=2)
        target = owner.x_axis.tip
        for k, axis in (("x", owner.x_axis), ("y", owner.y_axis)):
            axis.node.key, axis.tip.node.key = f"{k}.line", "y" if k == "x" else "y.tip"
            for i, tick in enumerate(axis.ticks):
                tick.node.key = f"{k}.tick{i}"
    else:
        owner = MathTex("x", "+", "y")
        glyphs = owner.declare_glyphs()
        glyphs[0].node.key, glyphs[1].node.key, glyphs[2].node.key = "x", "p", "y"
        target = owner[2] if kind == "part" else glyphs[2]
    owner.node.key = "own"
    a, o = Square().shift([-3.0, 0.0, 0.0]), Triangle()
    a.node.key, o.node.key = "a", "o"
    scene = Scene(fps=30)
    scene.add(a, *([owner, o] if on_screen else [o]))
    src = VGroup(a) if cls_name == "TransformMatchingShapes" else a
    scene.timeline = Sequential(Wait(1 / 30), getattr(palladion, cls_name)(src, target, key="f"), Wait(1 / 30))
    return scene


EVALUATED = [("FadeTransform", "axes"), ("TransformMatchingShapes", "axes")]
TYPESET = [("FadeTransform", "part"), ("FadeTransform", "glyph")]


# Manim 0.20.1's draw of the axes scene, every mobject with points of the scene's list in
# order (pinned venv): before the play, and after the clean-up with the axes on screen.
MANIM_AXES_BEFORE = ["a", "x.line", "y", "x.tick0", "x.tick1", "x.tick2", "y.line", "y.tip", "y.tick0", "o"]
MANIM_AXES_AFTER = ["x.tick0", "x.tick1", "x.tick2", "y.line", "y.tip", "y.tick0", "o", "y"]


def built(make):
    """`make()`, a build and its evaluation; a failure there fails the test outright, so
    a strict xfail (`raises=AssertionError`) accepts only its own assertion."""
    try:
        return make()
    except AssertionError as e:
        pytest.fail(f"the build failed: {e}")


@pytest.mark.xfail(strict=True, raises=AssertionError,
                   reason="open, V3's (who holds a target after a clean-up): the tip stays drawn in the axes, below "
                          "the triangle, the x axis's line still drawn, where Manim's scene.add draws the tip on top")
@pytest.mark.parametrize("cls_name, kind", EVALUATED, ids=[f"{c}-{k}" for c, k in EVALUATED])
def test_a_target_inside_an_owner_on_screen_comes_out_on_top_at_the_clean_up(cls_name, kind, fake, pld_ir,
                                                                             tmp_path) -> None:
    """Manim 0.20.1, this scene: the clean-up's `scene.add(tip)` first removes the tip,
    which restructures the axes (`restructure_mobjects`: each mobject whose family holds
    the tip gives way to its members, in its place), then adds the tip at the top. So
    after the play Manim draws the x axis's ticks, the y axis, the triangle, then the tip;
    the x axis's own line, whose mobject gave way, is no longer drawn
    (`MANIM_AXES_AFTER`). Before the play the draw is Manim's (checked outside the xfail)."""
    ev = built(lambda: golden.Evaluated(pld_ir, _owned_play(cls_name, kind, on_screen=True), tmp_path))
    if _painted(ev, 0) != MANIM_AXES_BEFORE:
        pytest.fail(f"before the play: {_painted(ev, 0)}")
    assert _painted(ev, len(ev.frames) - 1) == MANIM_AXES_AFTER


@pytest.mark.parametrize("cls_name, kind", EVALUATED, ids=[f"{c}-{k}" for c, k in EVALUATED])
def test_a_target_inside_an_owner_off_screen_is_introduced_alone_at_the_top(cls_name, kind, fake, pld_ir,
                                                                           tmp_path) -> None:
    """The owner off screen until the clean-up: Manim's `scene.add(tip)` draws the tip
    alone, above the triangle (Manim's draw after the play: the triangle, the tip). Here
    the clean-up brings the tip on (the kernel's `introduces_at_end`) and the axes as its
    frame, at the top: at the play's last frame and after it the draw is the triangle and
    the tip, the source and the copy gone, the tip at its scene points, where the copy the
    play faded in ends."""
    ev = golden.Evaluated(pld_ir, _owned_play(cls_name, kind, on_screen=False), tmp_path)
    end = len(ev.frames) - 1
    assert ev.spans["f"][1] == end - 1  # the play ends a frame before the last, its clean-up there
    copy = next(k for k in ev.ids if k.startswith("f.") and k.endswith("target.0"))
    assert _painted(ev, 0) == ["a", "o"]
    for k in (end - 1, end):
        assert _painted(ev, k) == ["o", "y"], k
    tip = _tip_points()
    np.testing.assert_allclose(ev.points("y", end), tip, rtol=0, atol=golden.TOL)
    np.testing.assert_allclose(ev.points(copy, end - 1), tip, rtol=0, atol=golden.TOL)


def _tip_points() -> np.ndarray:
    """The x axis's tip's points as Python builds them, in the scene (the axes unmoved)."""
    from palladion.plot import Axes

    owner = Axes(x_range=(-2, 2, 1), y_range=(-1, 1, 1), x_length=4, y_length=2)
    return np.asarray(owner.x_axis.tip.points, dtype=float)


def _effectively_visible(ev, nid: str, frame: int) -> bool:
    """Whether node `nid` and every node that holds it are visible at `frame`."""
    by_id = {str(n["id"]): n for n in ev.nodes}
    n = by_id[nid]
    while True:
        if not ev.frames[frame][str(n["id"])]["visible"]:
            return False
        if n["parent"] <= 0:
            return True
        n = ev.nodes[n["parent"]]


def _painted(ev, frame: int) -> list:
    """What draws at `frame`, flattened, in paint order: every leaf node visible with every
    node that holds it, siblings by `z_index`, `paint_rank` and then their order (AD5), an owner's
    members where the owner paints. Keys, or the type of an unkeyed node."""
    children: dict[int, list] = {}
    for i, n in enumerate(ev.nodes):
        children.setdefault(n["parent"], []).append(i)
    at = ev.frames[frame]
    out = []

    def walk(i: int) -> None:
        n = ev.nodes[i]
        if i and not at[str(n["id"])]["visible"]:
            return
        kids = children.get(i, [])
        if not kids:
            out.append(n.get("key", n["type_name"]))
        z = {k: golden.paint_key(at[str(ev.nodes[k]["id"])]) for k in kids}
        for k in sorted(kids, key=lambda k: (z[k], k)):
            walk(k)

    walk(0)
    return out


# An equation drawn by its glyphs is built by the daemon's typeset stage (`pld-ir` refuses
# it, K9.b): these cases read what the compile wrote, the wire, without building it.
def _wire(scene):
    from palladion.timeline.tests.wiremodel import Model

    return Model(scene.to_wire())


def _at_end(m, interval: int) -> bool:
    """Whether interval `interval` is pinned to start where the play `f` ends."""
    from palladion.ir import schema_fb as fb

    t, play = m.comp.Timing(), m.labels.index("f")
    for i in range(t.ConstraintsLength()):
        c = t.Constraints(i)
        a, b = c.A(), c.B()
        if (a.Kind(), a.Index(), b.Kind(), b.Index(), c.Lo(), c.Hi()) == (
                fb.TimeAnchorKind.IntervalEnd, play, fb.TimeAnchorKind.IntervalStart, interval, 0, 0):
            return True
    return False


@pytest.mark.parametrize("cls_name, kind", TYPESET, ids=[f"{c}-{k}" for c, k in TYPESET])
def test_an_equation_part_off_screen_is_introduced_alone_at_the_clean_up(cls_name, kind, fake) -> None:
    """The equation off screen: where the play ends, the clean-up brings its glyph `y` on
    (and the equation as its frame, above the triangle); its glyph `x` stays off."""
    from palladion.ir import schema_fb as fb

    m = _wire(_owned_play(cls_name, kind, on_screen=False))
    vis, z = fb.PropertyId.Visible, fb.PropertyId.PaintRank  # presence's rank (AD17 stage B')
    for key in ("y", "own"):
        n = m.node(key)
        clips = m.clips(n, vis)
        assert m.base[(n, vis)] == (0.0,) and [(c.start, c.end) for c in clips] == [((1.0,), (1.0,))], key
        assert _at_end(m, clips[0].interval), key
    x = m.node("x")
    assert m.base[(x, vis)] == (0.0,) and not m.clips(x, vis)
    # above the triangle once on: a rank step where the play ends, or none where its rank before
    # the timeline already puts it above (the model's order writer, C3 AD17 stage C)
    placed = m.clips(m.node("own"), z)
    assert len(placed) <= 1 and all(_at_end(m, c.interval) for c in placed)

    def last(key):  # the rank written last: the latest boundary's
        clips = m.clips(m.node(key), z)
        return (clips[-1].end if clips else m.base[(m.node(key), z)])[0]

    assert last("own") > last("o")


@pytest.mark.parametrize("cls_name, kind", TYPESET, ids=[f"{c}-{k}" for c, k in TYPESET])
def test_an_equation_part_off_screen_stands_where_the_whole_equation_draws_it(cls_name, kind, fake) -> None:
    """The clean-up brings on the part of an equation never on screen; Manim's equation is
    centred at construction, on screen or not, so the part stands where the equation on
    screen draws it (the kernel's owner hand-over, V3's #186). What places the glyph is the equation's translation and its own,
    compared on the wire with the same play onto the equation on screen."""
    from palladion.ir import schema_fb as fb

    def placed(on_screen: bool) -> tuple:
        m = built(lambda: _wire(_owned_play(cls_name, kind, on_screen=on_screen)))
        return tuple(m.base.get((m.node(k), fb.PropertyId.Translation)) for k in ("own", "y"))

    whole, alone = placed(True), placed(False)
    if whole[0] is None:
        pytest.fail("the equation on screen carries no translation: nothing to compare with")
    assert alone == whole


@pytest.mark.parametrize("cls_name, kind, refused", [
    ("TransformMatchingShapes", "part", r"has no shape key: .*reported none"),
    ("TransformMatchingShapes", "layout", r"has no shape key.*layout measurement of the finished container"),
    ("FadeTransform", "layout", r"layout measurement of the finished container .* \(a layout container: the build places its items\)"),
], ids=["TransformMatchingShapes-part", "TransformMatchingShapes-layout", "FadeTransform-layout"])
def test_a_target_whose_shape_or_box_python_does_not_hold_is_refused(cls_name, kind, refused, fake) -> None:
    """What these plays read of the target is not Python's until the build: a glyph's
    shape key (its outline signature, K3.g and K9), refused, and a laid-out item's points
    and box, the layout's solve, which the kernel's read asks V8's measurement for and
    refuses where the measure provider does not answer it (FakeStructures; the daemon's
    measure until K9 wires the layout request). With a measurement that answers what the
    build solves, the plays build (test_transform_owned_build.py); the same plays onto an
    equation part (`FadeTransform`) and an Axes member build (the tests above)."""
    import palladion
    from palladion import Circle, Square, VGroup
    from palladion.layout import Flex
    from palladion.timeline import Scene, Sequential

    if kind == "layout":
        target = Circle(radius=0.3)
        owner = Flex(Square(0.5), target, gap=0.25)
    else:
        owner = palladion.MathTex("x", "+", "y")
        target = owner[2]
    a = Square()
    scene = Scene(fps=30)
    scene.add(a, owner)
    with pytest.raises((NotImplementedError, TypeError), match=refused):
        src = VGroup(a) if cls_name == "TransformMatchingShapes" else a
        scene.timeline = Sequential(getattr(palladion, cls_name)(src, target))
        scene.to_wire()
