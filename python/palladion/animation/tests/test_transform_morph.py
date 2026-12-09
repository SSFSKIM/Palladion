"""Manim's `ReplacementTransform` of single paths against evaluation of the built package
(`golden.py`; V5's morph pilot): the morph node draws the source while the play runs,
in its paint slot, and the target is on screen in that slot after it."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.morph.transform import _kernel_replaces

from . import golden

CASES = golden.load("v5_transform_morph")

# V3's kernel puts a handle in another's paint slot at an animation's start (`replaces`);
# until it does, a morph is refused at the hand-over.
needs_replaces = pytest.mark.xfail(not _kernel_replaces(), strict=True, raises=NotImplementedError,
                                   reason="the kernel's `Animation.replaces` (V3): a morph node in its source's "
                                          "paint slot at the start")


@needs_replaces
@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": ["play.morph"]})


def _drawn(ev, dump: dict, frame: int) -> list:
    """The keys of the scene's top-level nodes on screen at `frame`, in paint order."""
    nodes = dump["composition"]["nodes"]
    fr = ev.frames[frame]
    top = [n for n in nodes if n["parent"] == 0 and fr[str(n["id"])]["visible"]]
    top.sort(key=lambda n: float.fromhex(fr[str(n["id"])]["properties"]["z_index"][0]))
    return [n.get("key") for n in top]


@needs_replaces
def test_the_morph_draws_in_the_sources_paint_slot_and_leaves_it_to_the_target(pld_ir, tmp_path) -> None:
    import json
    import subprocess

    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.timeline import Scene, Sequential, Wait

    under, a, over, b = Square(), Square(1.0), Triangle(), Circle()
    for h, k in ((under, "under"), (a, "a"), (over, "over"), (b, "b")):
        h.node.key = k
    scene = Scene(fps=30)
    scene.add(under, a, over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    assert _drawn(ev, dump, 0) == ["under", "a", "over"]
    for k in (1, 15, 30):
        assert _drawn(ev, dump, k) == ["under", "m.morph", "over"], k
    assert _drawn(ev, dump, 31) == ["under", "b", "over"]


@needs_replaces
def test_a_source_moved_earlier_is_morphed_from_where_it_then_stands(pld_ir, tmp_path) -> None:
    """The bake samples the source at the morph's start: a square moved there on the
    timeline morphs as Manim's square moved before the play."""
    from palladion import ReplacementTransform
    from palladion.timeline import Scene, Sequential, Wait

    case = next(c for c in CASES if c["name"] == "into a target elsewhere with another fill and stroke")
    steps = [s for s in case["steps"] if s[:3] != ["do", "a", "shift"]]
    assert len(steps) == len(case["steps"]) - 1
    objs = golden.PROGRAMS.run(steps, golden.Namespace(), golden.Color, lambda step, v: None)
    a, b = objs["a"], objs["b"]
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(a.animate(run_time=10 / 30).shift((-1.5, 0.5, 0.0)),
                                ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    expected = golden.decode(case["points"][0])
    for k in range(case["frames"]):
        np.testing.assert_allclose(ev.points("m.morph", 10 + k), expected[k], rtol=0, atol=golden.TOL,
                                   err_msg=f"frame {k}")


@needs_replaces
def test_an_arc_about_in_is_the_arc_about_out_reversed(pld_ir, tmp_path) -> None:
    import copy

    case = copy.deepcopy(next(c for c in CASES if c["name"] == "along an arc clockwise, of more than half a turn"))
    *_, kwargs = case["steps"][-1]
    assert kwargs == {"path_arc": -2.5}
    kwargs.update(path_arc=2.5, path_arc_axis=[0.0, 0.0, -1.0])
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": ["play.morph"]})


def test_a_family_is_refused_until_family_alignment() -> None:
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Scene, Sequential

    a = VGroup(Square(), Circle())
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(ReplacementTransform(a, Circle()))
    with pytest.raises(NotImplementedError, match="family alignment"):
        scene.to_wire()


def test_a_path_func_an_arc_out_of_the_plane_or_a_remover_is_refused() -> None:
    from palladion import RIGHT, ReplacementTransform, Square

    with pytest.raises(NotImplementedError, match="path_arc"):
        ReplacementTransform(Square(), Square(), path_func=lambda a, b, t: a)
    with pytest.raises(NotImplementedError, match="leaves the plane"):
        ReplacementTransform(Square(), Square(), path_arc=1.0, path_arc_axis=RIGHT)
    with pytest.raises(ValueError, match="remover"):
        ReplacementTransform(Square(), Square(), remover=True)
