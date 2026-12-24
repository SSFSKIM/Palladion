"""A part that waits (`Node.waits`, what an imported picture hides) comes on when something brings it on by itself."""

from __future__ import annotations

import pytest

import palladion as P


def picture():
    a, b = P.Square(key="a", fill_opacity=1, stroke_width=0), P.Square(key="b", fill_opacity=1, stroke_width=0)
    b.node.visible, b.node.waits, b._visible = 0.0, True, False
    layer = P.Layer(P.Layer(a, b, key="in"), key="out")
    return layer, a, b


def drawn(pld_ir, script, *frames) -> list[int]:
    scene = P.Scene(fps=10)
    script(scene, *picture())
    assert scene.to_wire(at=.1) and scene.to_wire(at=2.5)
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    return [len(pld_ir.entities(f)) for f in frames]


def alone(s, layer, a, b):
    s.play(P.FadeIn(layer))
    s.play(P.FadeIn(b))
    s.wait()


def added(s, layer, a, b):
    s.add(layer)
    s.wait()
    s.play(P.FadeIn(b))
    s.play(P.FadeOut(a))


def never(s, layer, a, b):
    s.add(layer)
    s.wait(3)


def again(s, layer, a, b):  # what was once shown comes back with its owner
    s.play(P.FadeIn(layer), P.FadeIn(b))
    s.play(P.FadeOut(layer))
    s.play(P.FadeIn(layer))


def holder(s, layer, a, b):  # what holds it brings the rest
    s.play(P.FadeIn(layer[0]))
    s.wait(2)


def first(s, layer, a, b):  # its owner is a frame round it
    s.play(P.FadeIn(b))
    s.wait(2)


def by_script(s, layer, a, b):
    s.add(layer, b)
    s.wait(3)


def shown(s, layer, a, b):
    b.visible = True
    s.play(P.FadeIn(layer))
    s.wait(2)


@pytest.mark.parametrize("script, want", [(alone, [1, 2, 2]), (added, [1, 2, 2]), (never, [1, 1, 1]), (again, [2, 2, 2]),
                                          (holder, [1, 1, 1]), (first, [1, 1, 1]), (by_script, [2, 2, 2]), (shown, [2, 2, 2])])
def test_what_waits_is_shown_by_what_names_it(pld_ir, script, want) -> None:
    assert drawn(pld_ir, script, 5, 15, 25) == want


def group():
    layer, a, b = picture()
    c = P.Square(key="c", fill_opacity=1, stroke_width=0)
    layer[0].remove(b)
    b.node.visible, b.node.waits, b._visible = 1.0, False, None
    mouths = P.Layer(b, c, key="mouths")
    mouths.node.visible, mouths.node.waits, mouths._visible = 0.0, True, False
    layer[0].add(mouths)
    return layer, mouths, b


def test_a_shown_part_of_a_hidden_group_comes_back_with_its_owner_and_the_rest_does_not(pld_ir) -> None:
    scene = P.Scene(fps=10)
    layer, mouths, b = group()
    scene.play(P.FadeIn(layer))
    scene.play(P.FadeIn(b))
    scene.play(P.FadeOut(layer))
    scene.play(P.FadeIn(layer))
    scene.play(P.FadeIn(mouths))
    scene.wait()
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    assert [len(pld_ir.entities(f)) for f in (5, 15, 35, 55)] == [1, 2, 2, 3]
