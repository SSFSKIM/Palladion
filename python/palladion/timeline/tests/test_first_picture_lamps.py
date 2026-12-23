"""The default lamps of a script's first picture (`to_wire(at=...)`) are its film's, whatever comes on later."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.core import Camera, Light
from palladion.core.lighting import KEY
from palladion.core.tests.test_default_lights import wired


@pytest.mark.parametrize("late, lamps", [("a lamp", 0), ("the surface", 4)])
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
