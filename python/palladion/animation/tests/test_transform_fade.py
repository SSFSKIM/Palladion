"""Manim's `FadeTransform` and `FadeTransformPieces` against evaluation of the built
package (`morph_golden.py`; V5 M3): each member of the source and of a copy of the target
drawn by its own node, moved and faded (staggered under a lag), the target itself never
animated, on screen after it, and the source off."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.morph.fade import _family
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
    for own, other in ((xs, ys), (ys, xs)):
        aligned = _family(_distribute([(m, False) for m in own], max(0, len(other) - len(own))))
        out += [None if faded else copy.get(id(h), h) for h, faded in aligned if h._has_own_points()]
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
    top.sort(key=lambda n: float.fromhex(fr[str(n["id"])]["properties"]["z_index"][0]))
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
