"""An introducer of a handle new to Manim's scene family is Manim's `scene.add` of it
(`Animation._setup_scene`), which moves the members already on screen to the end of the list
with it: drawn on top, in the handle's family order. One already in the family moves nothing.
Read on the tree's arm (`TREE`), which draws every scene the scene-list model stops on (the
owner's det S02: `Add(sp)` of a new group holding the turn arc on screen, which stayed under
the new parallelogram's fill)."""

from __future__ import annotations

from palladion import mobject as M
from palladion import timeline as TL
from palladion.timeline.listpresence import TREE

from .test_composition import Show, subject, z_writes
from .wiremodel import Model


def _rank_after(model, key: str) -> float:
    base, steps = z_writes(model, key)
    return steps[-1] if steps else base


def test_a_new_group_holding_an_object_on_screen_lifts_it_with_the_group() -> None:
    x, y, z = subject("x"), subject("y"), subject("z")
    s = TL.Scene(fps=30)
    s.add(x, y)  # x below y
    s.timeline = TL.Sequential(TL.Wait(1), Show(M.Group(z, x)), TL.Wait(1))
    model = Model(s._to_wire(TREE))
    assert z_writes(model, "x")[1], "x is placed again"
    assert _rank_after(model, "y") < _rank_after(model, "z") < _rank_after(model, "x")  # the group's order, on top


def test_a_group_already_in_the_family_moves_nothing() -> None:
    x, y, z = subject("x"), subject("y"), subject("z")
    g = M.Group(x, y)
    s = TL.Scene(fps=30)
    s.add(g, z)  # x, y below z
    s.timeline = TL.Sequential(TL.Wait(1), Show(g), TL.Wait(1))
    model = Model(s._to_wire(TREE))
    assert z_writes(model, "x") == (z_writes(model, "x")[0], []) and z_writes(model, "y")[1] == []
    assert _rank_after(model, "x") < _rank_after(model, "z")


def test_a_group_introduced_earlier_is_in_the_family() -> None:
    x, y, z = subject("x"), subject("y"), subject("z")
    g = M.Group(z, x)
    s = TL.Scene(fps=30)
    s.add(x, y)
    from .test_composition import Hide

    s.timeline = TL.Sequential(TL.Wait(1), Show(g), TL.Wait(1), Show(g), TL.Wait(1), Hide(g), Show(y), Show(g),
                               TL.Wait(1))
    model = Model(s._to_wire(TREE))
    _, xs = z_writes(model, "x")
    assert len(xs) == 2, xs  # the first Show(g) and the one after its removal; not the second
