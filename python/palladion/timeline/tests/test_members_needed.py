"""Whether a typeset is drawn by its glyphs is decided once per export, before any item
prepares, from what every item of the timeline names (`Item._members_needed`): an item
that prepares earlier sees the glyphs a later one needs, the first export is the second,
and an item that names nothing declares nothing."""

from __future__ import annotations

import palladion.timeline as TL
from palladion.mobject import VGroup
from palladion.mobject.typeset import using_measure_provider
from palladion.tex import MathTex
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline.animation import Animation


class Sees(Animation):
    """Records, at its prepare, whether its equation is declared."""

    def __init__(self, eq, **kw):
        super().__init__(eq, **kw)
        self.eq, self.saw = eq, []

    def _prepare(self) -> None:
        self.saw.append(self.eq._glyphs is not None)


class Needs(Animation):
    """Needs `what` drawn by its members (its subject `on`, else `what`)."""

    def __init__(self, what, on=None, **kw):
        super().__init__(what if on is None else on, **kw)
        self.what = what

    def _members_needed(self) -> list:
        return [self.what]


def test_an_item_that_prepares_first_sees_the_glyphs_a_later_one_needs() -> None:
    with using_measure_provider(FakeStructures()):
        eq = MathTex("a+b")
        s = TL.Scene(fps=30)
        s.add(eq)
        early = Sees(eq)
        s.timeline = TL.Sequential(early, Needs(eq))
        first = s.to_wire()
        assert early.saw == [True]
        assert s.to_wire() == first and early.saw == [True, True]


def test_a_typeset_reached_through_a_named_collection_is_declared() -> None:
    with using_measure_provider(FakeStructures()):
        eq = MathTex("a+b")
        early = Sees(eq)
        s = TL.Scene(fps=30)
        s.add(eq)
        s.timeline = TL.Sequential(early, Needs(VGroup(eq)))
        s.to_wire()
        assert early.saw == [True]


def test_an_item_that_names_nothing_declares_nothing() -> None:
    with using_measure_provider(FakeStructures()) as p:
        eq = MathTex("a+b")
        early = Sees(eq)
        s = TL.Scene(fps=30)
        s.add(eq)
        s.timeline = TL.Sequential(early)
        s.to_wire()
        assert early.saw == [False] and p.asked == []


def test_a_saved_view_of_a_collection_declares_what_its_handle_holds_now() -> None:
    """The walk reads each handle's members after declaring it: a view saved before an
    equation joined its collection reaches the equation."""
    with using_measure_provider(FakeStructures()):
        eq = MathTex("a+b")
        g = VGroup()
        view = g.live
        g.add(eq)
        early = Sees(eq)
        s = TL.Scene(fps=30)
        s.add(g)
        s.timeline = TL.Sequential(early, Needs(view, on=g))
        s.to_wire()
        assert early.saw == [True]
