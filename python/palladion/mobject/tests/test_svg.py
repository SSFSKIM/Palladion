"""`SVGMobject`: a file's parts as objects, found by what the file calls them."""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.ir import schema_fb as fb
from palladion.mobject.svg import SvgWarning, cubics

WALKER = Path(__file__).parent / "data" / "walker.svg"


@pytest.fixture
def fox():
    return P.SVGMobject(WALKER, height=4)


def svg(tmp_path, body: str) -> Path:
    path = tmp_path / "art.svg"
    path.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">{body}</svg>')
    return path


def test_an_outline_becomes_manims_curves() -> None:
    points = np.array([[0, 0], [3, 0], [3, 3], [9, 9], [10, 12], [13, 9]], float)
    got, breaks = cubics(np.array([0, 1, 1, 4, 0, 2]), points)
    assert breaks == (12,) and np.allclose(got[8:12], [[3, 3, 0], [2, 2, 0], [1, 1, 0], [0, 0, 0]])
    assert np.allclose(got[12:], [[9, 9, 0], [9 + 2 / 3, 11, 0], [11, 11, 0], [13, 9, 0]])


def test_parts_are_found_by_what_the_file_calls_them(fox) -> None:
    arm = fox["arm"]
    assert fox["left arm"] is arm and isinstance(arm, P.Layer) and arm["hand"] is fox["hand"]
    assert fox["upper"].node.parent is arm.node and fox["torso"].get_fill_color().radial is False
    fur = fox.select(".fur")
    assert isinstance(fur, P.VGroup) and fox["torso"] in list(fur) and len(fur) == 3
    assert list(fox.select("#arm circle")) == [fox["hand"][0]] and list(fox.select("g > g")) == [arm, fox["hand"]]
    assert list(fox.select("rect.main, #box")) == [fox["torso"], fox["box"]]
    with pytest.raises(KeyError, match="near it: 'smile'"):
        fox["smil"]
    with pytest.raises(KeyError, match="select"):
        fox["main"]
    with pytest.raises(KeyError):
        fox.select(".nothing")
    with pytest.raises(ValueError, match="selector"):
        fox.select("a:hover")
    assert fox[0] is fox["torso"] and fox["smile"] not in list(fox)
    tree = str(fox.parts())
    assert "g #arm layer 'left arm'" in tree and "path #smile  " not in tree and "hidden" in tree


def test_a_part_moves_with_what_holds_it_and_alone(fox) -> None:
    assert np.isclose(fox.height, 4) and np.allclose(fox.get_center(), 0, atol=1e-6)
    arm, hand = fox["arm"], fox["hand"]
    shoulder, at = arm["upper"].get_corner(P.UL), hand.get_center()
    fox.shift(P.RIGHT)
    assert np.allclose(hand.get_center(), at + P.RIGHT)
    arm.rotate(90 * P.DEGREES, about_point=shoulder + P.RIGHT)
    turned = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]]) @ (at - shoulder)
    assert np.allclose(hand.get_center(), shoulder + P.RIGHT + turned)
    torso = fox["torso"]
    place = torso.node.fill_paint.place
    torso.shift(P.UP)
    moved = np.array(torso.node.fill_paint.place) - np.array(place)
    assert np.allclose(moved[:4], 0) and np.hypot(*moved[4:]) > .1
    other = fox.copy()
    assert other["arm"] is not arm and np.allclose(other["hand"].get_center(), hand.get_center())
    assert other["torso"].node.fill_paint.node.parent is other["torso"].node


def test_what_is_drawn_beside_a_part_goes_with_it(fox) -> None:
    box = fox["box"]
    (shadow,) = box._beneath
    assert isinstance(shadow, N.WholePicture) and shadow.parent is box.node.parent
    children = box.node.parent.children
    assert children.index(shadow) == children.index(box.node) - 1
    other = fox.copy()["box"]
    (copied,) = other._beneath
    assert copied is not shadow and copied.fill_paint.node.source is other.node and copied in other.node.parent.children
    alone = box.copy()
    assert alone._beneath[0].fill_paint.node.source is alone.node


def test_a_film_of_its_parts(fox) -> None:
    scene = P.Scene()
    head, arm = fox["head"], fox["arm"]
    assert head.clip is not None and head.clip.node.group_part == fb.Part.Clip
    scene.play(P.FadeIn(fox))
    scene.play(P.Rotate(arm, 40 * P.DEGREES, about_point=arm["upper"].get_left()), fox.animate.shift(2 * P.RIGHT))
    scene.play(fox.select(".fur").animate.set_fill("#7a8ba8"), P.FadeOut(fox["mouth"]), P.FadeIn(fox["smile"]))
    scene.play(P.Transform(fox["upper"], P.Circle(.5)), head.clip.animate.scale(1.5))
    scene.play(P.FadeOut(fox["box"]), fox.animate.set_opacity(.5))
    assert scene.to_wire() and scene.to_wire(at=2.5)


def test_the_whole_file_painted_and_what_could_not_be_carried(tmp_path) -> None:
    flat = P.SVGMobject(WALKER, fill_color=P.BLUE, stroke_width=0)
    assert all(s.get_fill_color() == P.BLUE for s in flat)
    odd = svg(tmp_path, '<rect id="r" width="40" height="40"/><foreignObject width="9" height="9"/>')
    with pytest.warns(SvgWarning, match="foreignObject"):
        P.SVGMobject(odd)
    with pytest.raises(ValueError, match="foreignObject"):
        P.SVGMobject(odd, strict=True)
    with pytest.raises(FileNotFoundError, match="beside the script"):
        P.SVGMobject("no-such.svg")
