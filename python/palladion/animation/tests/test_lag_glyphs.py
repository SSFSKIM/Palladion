"""A lag over a family that holds a text or an equation (C3 V5).

Manim CE 0.20.1 staggers `family_members_with_points()` (`Animation.get_all_families_zipped`,
animation.py:284; `Transform`'s, transform.py:239; `interpolate_mobject`, animation.py:349-351),
and a `Text` or `MathTex` has no points of its own there (mobject.py:2492 filters
`get_family`, mobject.py:2487-2490): its letters or glyphs are the members. This build walks
one whose glyphs are not declared as one member, so a lagged animation that does not declare
them is refused (`reveal.refuse_lagged_glyphs`). The structures are composed
(`text.tests.conftest.letters`, `tex.tests.conftest.fake_structure`): one glyph per letter or
character, none for a space.
"""

from __future__ import annotations

import pytest

import palladion as P
from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait


class _Composed:
    """Letters for a text, the fake structure for an equation."""

    def __init__(self):
        from palladion.tex.tests.conftest import FakeStructures
        from palladion.text.tests.conftest import Letters

        self.text, self.tex = Letters(), FakeStructures()

    def _of(self, request):
        return self.text if request.kind == "text" else self.tex

    def structure(self, request):
        return self._of(request).structure(request)

    def ink_box(self, request):
        return self._of(request).ink_box(request)


@pytest.fixture(autouse=True)
def composed():
    with using_measure_provider(_Composed()) as p:
        yield p


def _typeset(kind: str, source: str = "ab"):
    return P.Text(source, font_size=30) if kind == "text" else P.MathTex(source)


def _build(make, on: bool, kind: str, source: str = "ab", lag: float = 0.5):
    t = _typeset(kind, source)
    s = P.Square(side_length=0.5).next_to(t, P.RIGHT)
    g = P.VGroup(t, s)
    anim = make(g, t, s, lag)
    scene = Scene(fps=30)
    if on:
        scene.add(g)
    scene.timeline = Sequential(Wait(1 / 30), anim, Wait(1 / 30))
    scene.to_wire()
    return t, g


# Each animation whose release counterpart staggers its subject's family members with points,
# with the release's line that does: (name, make(g, t, s, lag), on screen before, CE line).
LAGGED = [
    ("FadeIn", lambda g, t, s, lag: P.FadeIn(g, lag_ratio=lag), False,
     "fading.py:34 _Fade(Transform) -> transform.py:239"),
    ("FadeOut", lambda g, t, s, lag: P.FadeOut(g, lag_ratio=lag), True,
     "fading.py:34 _Fade(Transform) -> transform.py:239"),
    ("Wiggle", lambda g, t, s, lag: P.Wiggle(g, lag_ratio=lag), True,
     "indication.py:553 interpolate_submobject, via animation.py:349-351"),
    ("SpinInFromNothing", lambda g, t, s, lag: P.SpinInFromNothing(g, lag_ratio=lag), False,
     "growing.py:214 SpinInFromNothing(GrowFromCenter) -> growing.py:49 GrowFromPoint(Transform) -> transform.py:239"),
    ("CyclicReplace", lambda g, t, s, lag: P.CyclicReplace(t, s, lag_ratio=lag), True,
     "transform.py:703 CyclicReplace(Transform) -> transform.py:239"),
    ("Swap", lambda g, t, s, lag: P.Swap(t, s, lag_ratio=lag), True,
     "transform.py:749 Swap(CyclicReplace) -> transform.py:239"),
    ("ApplyWave", lambda g, t, s, lag: P.ApplyWave(g, lag_ratio=lag), True,
     "indication.py:358 ApplyWave(Homotopy) -> movement.py:97 interpolate_submobject, via animation.py:349-351"),
    ("Homotopy", lambda g, t, s, lag: P.Homotopy(lambda x, y, z, u: (x + 0.1 * u, y, z), g, lag_ratio=lag), True,
     "movement.py:31 Homotopy(Animation) -> movement.py:97 interpolate_submobject, via animation.py:349-351"),
    ("ApplyPointwiseFunction",
     lambda g, t, s, lag: P.ApplyPointwiseFunction(lambda p: p + P.UP * 0.1, g, lag_ratio=lag), True,
     "transform.py:502 ApplyPointwiseFunction(ApplyMethod) -> transform.py:453 ApplyMethod(Transform) -> "
     "transform.py:239"),
]


@pytest.mark.parametrize("kind", ["text", "tex"])
@pytest.mark.parametrize("name, make, on, ce", LAGGED, ids=[c[0] for c in LAGGED])
def test_a_lag_over_a_typeset_of_several_glyphs_is_refused_by_name(name, make, on, ce, kind) -> None:
    """The release staggers each glyph (`ce`), this build the typeset as one member."""
    with pytest.raises(NotImplementedError) as e:
        _build(make, on, kind)
    msg = str(e.value)
    assert msg.startswith(f"{name}(lag_ratio=0.5) staggers the drawn members of ")
    assert ("each of the 2 letters of <Text>" if kind == "text" else "each of the 2 glyphs of <MathTex>") in msg
    assert msg.endswith("Write it with lag_ratio=0: every member then moves at once, where Manim staggers them")


@pytest.mark.parametrize("kind", ["text", "tex"])
@pytest.mark.parametrize("name, make, on, ce", LAGGED, ids=[c[0] for c in LAGGED])
def test_the_remedy_builds_as_worded(name, make, on, ce, kind) -> None:
    """lag_ratio=0: the release's `get_sub_alpha` gives every member the animation's own
    progress (animation.py:409-413), as this build's unlagged form does."""
    _build(make, on, kind, lag=0)


@pytest.mark.parametrize("kind", ["text", "tex"])
@pytest.mark.parametrize("name, make, on, ce", LAGGED, ids=[c[0] for c in LAGGED])
def test_a_typeset_of_one_glyph_is_one_member_on_both_sides_and_builds(name, make, on, ce, kind) -> None:
    """One glyph with ink is one member in the release (mobject.py:2492: the typeset has no
    points, its one glyph path has) and here (the typeset's ink box): the lag is the same."""
    _build(make, on, kind, source="a")


def test_a_space_is_no_glyph_so_a_text_of_one_letter_and_spaces_builds() -> None:
    """The release makes no member for a space (text_mobject.py:527-529: without
    `disable_ligatures` the members are the glyph paths Pango drew, and a space draws none)."""
    _build(LAGGED[0][1], False, "text", source=" a ")
    with pytest.raises(NotImplementedError, match="each of the 2 letters of <Text>"):
        _build(LAGGED[0][1], False, "text", source="a b")


@pytest.mark.parametrize("kind", ["text", "tex"])
def test_a_typeset_whose_glyphs_are_declared_is_walked_by_its_glyphs_and_admitted(kind) -> None:
    """Declared (here by indexing it, which declares, as `Write` does at the hand-over), a
    typeset has no points of its own and its glyphs are the members, in its family's order:
    the count and order the release's `family_members_with_points` gives, as the golden
    `v5_typeset_reveals` shows for a text ("Write a text of 21 letters: 2 s, lag 4/21") and an
    equation ("Create an equation: one glyph after another"), each glyph matched by the order
    of its centre (`test_typeset_reveals._compare`). The lag is not refused."""
    from palladion.glyphs.parts import TypesetGlyph

    def make(g, t, s, lag):
        t[0]
        return P.FadeIn(g, lag_ratio=lag)

    t, g = _build(make, False, kind)
    members = g.family_members_with_points()
    assert [type(m) for m in members[:2]] == [type(t[0])] * 2 and all(isinstance(m, TypesetGlyph) for m in members[:2])
    assert len(members) == 3 and members[0].get_center()[0] < members[1].get_center()[0]
