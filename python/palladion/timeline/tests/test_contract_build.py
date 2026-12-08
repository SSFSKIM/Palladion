"""A scene written in Z4's classes builds (C3 V3's M2): paths of cubic curves with closed
subpaths, a translation that reads a runtime input, collections expanded to their
members, owners and a centred equation all reach a wire `pld-ir build` accepts."""

from __future__ import annotations

import json
import subprocess

import pytest

from palladion.animation import FadeIn
from palladion.layout import Flex
from palladion.mobject import InWorld, RecordedBoxes, VGroup, VMobject, point, using_measure_provider
from palladion.tex import MathTex
from palladion.text import Text
from palladion.theme import DOWN, ORIGIN, RIGHT, UP
from palladion.timeline import Scene, Sequential


@pytest.fixture(autouse=True)
def boxes():
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))) as p:
        yield p


def test_a_scene_of_contract_classes_builds(pld_ir) -> None:
    s = Scene(fps=30)
    slider = s.core.runtime_input("x", 0.0, min=-2, max=2)
    ring = VMobject(key="ring").set_points_smoothly([(1, 0, 0), (0, 1, 0), (-1, 0, 0), (0, -1, 0), (1, 0, 0)])
    bow = VMobject(key="bow", color="#FC6255")
    bow.start_new_path(ORIGIN).add_cubic_bezier_curve_to((0.4, 2.2, 0), (1.7, -1.6, 0), (2, 0.3, 0))
    bow.next_to(ring, RIGHT).shift(point([slider, 0, 0]))
    eq = MathTex("a+b", key="eq")
    eq.next_to(bow, UP)
    card = InWorld(Text("card", key="card_text"), key="card")
    row = Flex(Text("p"), Text("q"), gap=0.2, key="row").shift(DOWN * 2)
    s.add(ring, card, row)
    s.timeline = Sequential(FadeIn(VGroup(bow, eq), key="in"))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    dump = json.loads(subprocess.run([pld_ir.exe, "dump", str(pld_ir.tmp / "scene.pldn")], capture_output=True,
                                     text=True, check=True).stdout)
    assert dump["baked"]["solved"]
