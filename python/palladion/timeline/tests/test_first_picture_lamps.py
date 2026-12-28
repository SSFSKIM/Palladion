"""The default lamps of a script's first picture (`to_wire(at=...)`) are its film's, whatever comes on later."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.core import Camera, Light
from palladion.core.lighting import KEY
from palladion.core.tests.test_default_lights import COUNT, wired
from palladion.ir import schema_fb as fb
from palladion.timeline import Animation


@pytest.mark.parametrize("late, lamps", [("a lamp", 1), ("the surface", COUNT + 1)])  # a formula has the lights of "clean", which are one more
def test_a_script_s_first_picture_is_lit_as_its_film_is(late, lamps, needs_solver):
    def scene():
        s = P.Scene()
        ball = P.ParametricSurface(lambda u, v: (u, v, u * v), key="ball")
        lamp = P.Mobject(Light(key="mine"))
        s.add(P.Mobject(Camera()), *([ball] if late == "a lamp" else []))
        s.play(P.Wait(1))
        s.play(P.Add(lamp if late == "a lamp" else ball))
        s.play(P.Wait(1))
        return s

    ours = [[n.Key() for n in wired(w) if n.Key().decode().startswith(KEY)] for w in (scene().to_wire(), scene().to_wire(at=0))]
    assert ours[0] == ours[1] and len(ours[0]) == lamps


class Reddens(Animation):
    def _write_clips(self, compiler, interval) -> None:
        compiler.tween(self.mobject.node, "color", to=(1.0, 0.0, 0.0), during=interval)


@pytest.mark.parametrize("colour_later", [False, True])
def test_a_fill_is_automatic_in_the_first_picture_where_it_is_in_the_film(colour_later, needs_solver):
    def scene():
        s = P.Scene()
        ball = P.ParametricSurface(lambda u, v: (u, v, u * v), key="ball")
        late = [P.ParametricSurface(lambda u, v, k=k: (u, v, k), key=f"late{k}") for k in range(20)] + [P.Square() for _ in range(9)]  # the drawings are left out
        fill = Light(kind="fill", key="fill")
        holder = P.Mobject(fill)
        s.add(P.Mobject(Camera()), ball, holder)
        s.play(P.Wait(1))
        s.play(*(P.Add(x) for x in late), Reddens(holder) if colour_later else P.Wait(1))
        return s

    def fill(wire):
        n, = [n for n in wired(wire) if n.Key() == b"fill"]
        t = fb.Light()
        t.Init(n.Kind().Bytes, n.Kind().Pos)
        return t.Automatic(), t.Area(), t.MeanColor() and t.MeanColor().X()

    whole, one = scene().to_wire(), scene().to_wire(at=0)
    assert len(one) < len(whole) and fill(one) == fill(whole)
    assert fill(whole)[0] != colour_later
