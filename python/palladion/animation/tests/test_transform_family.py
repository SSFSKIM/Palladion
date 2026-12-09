"""Manim's `ReplacementTransform` of families against evaluation of the built package
(`morph_golden.py`; V5 M3): Manim's family alignment decides which member morphs into
which, null and repeated members included, and the build aligns each pair's points."""

from __future__ import annotations

import pytest

from . import golden, morph_golden

CASES = golden.load("v5_transform_family")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    morph_golden.compare(case, pld_ir, tmp_path, gone=["a"])


def _slots(pld_ir, tmp_path):
    """Paint order of `under`, a family morphing into three, `over`: a function of the frame."""
    import json
    import subprocess

    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    under, over = Square(), Triangle()
    a0, a1, b0, b1, b2 = Square(1.0), Circle(), Triangle(), Circle(0.3), Square(0.4)
    for h, k in ((under, "under"), (over, "over"), (a0, "a0"), (a1, "a1"), (b0, "b0"), (b1, "b1"), (b2, "b2")):
        h.node.key = k
    scene = Scene(fps=30)
    scene.add(under, VGroup(a0, a1), over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(VGroup(a0, a1), VGroup(b0, b1, b2), key="m"),
                                Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    nodes = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                      check=True).stdout)["composition"]["nodes"]

    def drawn(frame: int) -> list:
        fr = ev.frames[frame]
        top = [n for n in nodes if n["parent"] == 0 and fr[str(n["id"])]["visible"]]
        top.sort(key=lambda n: float.fromhex(fr[str(n["id"])]["properties"]["z_index"][0]))
        return [n.get("key") for n in top]

    return drawn


def test_the_family_morph_draws_in_the_sources_slot(pld_ir, tmp_path) -> None:
    drawn = _slots(pld_ir, tmp_path)
    assert drawn(0) == ["under", "a0", "a1", "over"]
    for k in (1, 15, 30):
        assert drawn(k) == ["under", "m.morph", "over"], k
    assert set(drawn(31)) == {"under", "b0", "b1", "b2", "over"}


@pytest.mark.xfail(strict=True, raises=AssertionError,
                   reason="V3's `paint_order` (timeline/presence.py) inserts each target taking one source's slot "
                          "right after the source, so a family's members land reversed (b2, b1, b0); patch "
                          "v3-paint-order-family-target.patch")
def test_the_target_family_takes_the_slot_in_its_own_order(pld_ir, tmp_path) -> None:
    drawn = _slots(pld_ir, tmp_path)
    assert drawn(31) == ["under", "b0", "b1", "b2", "over"]


def test_a_faded_copy_whose_fill_and_stroke_keep_no_one_ratio_is_refused() -> None:
    """Manim's repeat starts at opacity 0 in fill and stroke alike; the morph node's one
    opacity can take both there only where they keep one ratio between the two ends."""
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Scene, Sequential

    a = VGroup(Square(fill_opacity=0.5))
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(ReplacementTransform(a, VGroup(Circle(fill_opacity=1.0), Circle(fill_opacity=1.0))))
    with pytest.raises(NotImplementedError, match=r"fill 0\.5 to 1\.0, stroke 1\.0 to 1\.0.*keep no one ratio"):
        scene.to_wire()


def test_a_faded_copys_paint_changed_before_the_morph_is_refused() -> None:
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Scene, Sequential

    s = Square()
    a = VGroup(s)
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(s.animate.set_stroke(opacity=0.5),
                                ReplacementTransform(a, VGroup(Circle(), Circle())))
    with pytest.raises(NotImplementedError, match="changes the stroke_opacity of .*faded copy"):
        scene.to_wire()


def test_a_point_whose_owner_is_turned_before_the_morph_is_refused() -> None:
    from palladion import Arrow, Line, ReplacementTransform, Rotate
    from palladion.timeline import Scene, Sequential

    line = Line()
    scene = Scene(fps=30)
    scene.add(line)
    scene.timeline = Sequential(Rotate(line, 0.5), ReplacementTransform(line, Arrow()))
    with pytest.raises(NotImplementedError, match="Rotate turns .*middle of its box"):
        scene.to_wire()
