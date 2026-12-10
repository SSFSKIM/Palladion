"""`Transform(a, b)` (C3 AD15; V5): a source that stands for its result. Each refusal
the first cut makes beside the form it names, applied as worded and building
(`test_transform_refusals.py`'s form); the chain's frames against Manim are
`test_transform_chain.py`'s."""

from __future__ import annotations

import pytest

from palladion.timeline import Scene, Sequential

from . import golden


def _scene(*items, adds=()) -> Scene:
    scene = Scene(fps=30)
    scene.add(*adds)
    scene.timeline = Sequential(*items)
    return scene


class _Built:
    """Builds and evaluates a scene of the items given (`golden.Evaluated`)."""

    def __init__(self, pld_ir: str, tmp_path):
        self.pld_ir, self.tmp, self.n = pld_ir, tmp_path, 0

    def __call__(self, *items, adds=()):
        self.n += 1
        ev = golden.Evaluated(self.pld_ir, _scene(*items, adds=adds), self.tmp, name=f"scene{self.n}")
        assert ev.frames, "nothing evaluated"
        return ev


@pytest.fixture
def built(pld_ir, tmp_path):
    return _Built(pld_ir, tmp_path)


# -- a family that holds one drawable twice ----------------------------------------------

def test_a_family_holding_one_drawable_twice_is_refused_and_a_copy_in_the_second_place_builds(built) -> None:
    """Manim's family counts `x` once, so its zip of the aligned families raises
    (`zip() argument 3 is longer than arguments 1-2`); expanded twice here, `x` would morph
    twice, drawn by two pairs. The message names the copy as the form to write."""
    from palladion import Circle, RegularPolygon, ReplacementTransform, Square, Star, Triangle, VGroup

    x, c = Square(), Circle()
    twice = VGroup(x, VGroup(x, c))
    rt = ReplacementTransform(twice, VGroup(Triangle(), Star(), RegularPolygon(5)))
    with pytest.raises(ValueError, match=r"twice .*put a copy of it in the second place \(`\.copy\(\)`\)"):
        _scene(rt, adds=[twice]).to_wire()

    x, c = Square(), Circle()
    once = VGroup(x, VGroup(x.copy(), c))
    ev = built(ReplacementTransform(once, VGroup(Triangle(), Star(), RegularPolygon(5)), key="m"), adds=[once])
    assert "m.morph.0" in ev.ids


def test_a_group_of_one_drawable_given_twice_is_one_member_and_builds(built) -> None:
    """`VGroup(x, x)` holds `x` once, as Manim's does (`add` skips a member it has), so
    its family is one drawable and morphs as one."""
    from palladion import ReplacementTransform, Square, Triangle, VGroup

    x = Square()
    g = VGroup(x, x)
    assert len(g) == 1
    ev = built(ReplacementTransform(g, Triangle(), key="m"), adds=[g])
    assert "m.morph" in ev.ids
