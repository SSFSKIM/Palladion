"""Manim's `FadeTransform` and `FadeTransformPieces` against evaluation of the built
package (`morph_golden.py`; V5 M3): each member of the source and of the target drawn by
its own node, moved and faded, the target on screen after it and the source off."""

from __future__ import annotations

import pytest

from palladion.morph.fade import _family
from palladion.tex.matching import _distribute

from . import golden, morph_golden

CASES = golden.load("v5_transform_fade")


def _leaves(h) -> list:
    return h.family_members_with_points()


def _pieces(a, b) -> list:
    """What draws each member of Manim's play: the two families aligned, a faded copy not drawn."""
    xs, ys = list(a.submobjects), list(b.submobjects)
    out = []
    for own, other in ((xs, ys), (ys, xs)):
        aligned = _family(_distribute([(m, False) for m in own], max(0, len(other) - len(own))))
        out += [None if faded else h for h, faded in aligned if h._has_own_points()]
    return out


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    play = case["steps"][-1]
    src, dst = play[3][1:], play[4][1:]
    if play[2] == "FadeTransform":
        def drawers(objs):
            return _leaves(objs[src]) + _leaves(objs[dst])
    else:
        def drawers(objs):
            return _pieces(objs[src], objs[dst])
    morph_golden.compare(case, pld_ir, tmp_path, drawers=drawers, gone=[] if src == "a" else [])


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
    """Manim's play adds the group of the source and the target copy at the top, so the
    source leaves its place for the top and the target paints above it; the clean-up puts
    the target on screen at the top."""
    from palladion import Circle, FadeTransform, Square, Triangle
    from palladion.timeline import Scene, Sequential, Wait

    a, over, b = Square(), Triangle(), Circle()
    for h, k in ((a, "a"), (over, "over"), (b, "b")):
        h.node.key = k
    scene = Scene(fps=30)
    scene.add(a, over)
    scene.timeline = Sequential(Wait(1 / 30), FadeTransform(a, b, run_time=0.5), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    ev.pld_ir = pld_ir
    assert _drawn(ev, 0) == ["a", "over"]
    for k in (1, 8, 15):
        assert _drawn(ev, k) == ["over", "a", "b"], k
    assert _drawn(ev, 16) == ["over", "b"]


def test_an_arc_a_lag_or_pieces_that_do_not_zip_are_refused() -> None:
    from palladion import Circle, FadeTransform, FadeTransformPieces, Square, VGroup
    from palladion.timeline import Scene, Sequential

    with pytest.raises(NotImplementedError, match="path_arc moves the points of a stretch along arcs"):
        FadeTransform(Square(), Circle(), path_arc=1.0)
    with pytest.raises(NotImplementedError, match="lag_ratio staggers the members"):
        FadeTransform(Square(), Circle(), lag_ratio=0.2)
    a, b = VGroup(VGroup(Square(), Square()), Square()), VGroup(Circle(), Circle())
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(FadeTransformPieces(a, b))
    with pytest.raises(ValueError, match="Manim zips strictly"):
        scene.to_wire()
