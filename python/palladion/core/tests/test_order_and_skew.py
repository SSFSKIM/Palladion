"""What a node can hold besides Manim's four: a `skew`, with which its transform is any map that flattens nothing, and a
place in the drawing order beside a named node (`Node.beside`), as the frames show them through `pld-ir`."""

from __future__ import annotations

import json
import math
import os
import struct
import subprocess
from fractions import Fraction
from pathlib import Path as File

import numpy as np
import pytest

from palladion.core import Path, Scene
from palladion.core import nodes as N
from palladion.expr import time, where

ROOT = File(__file__).resolve().parents[4]
SQUARE = ([0, 1, 1, 1, 4], [[0, 0], [1, 0], [1, 1], [0, 1]])


def test_numeric_turn_matches_the_angle_expression_exactly():
    from palladion import expr
    from palladion.core.properties import linear_part

    for a in (0.48, -2.5, math.pi / 3, 1e300):
        m = linear_part((0, 0, 0, 1), a, (0, 0, 0), (1, 1, 1))
        c, s = float(expr.cos(a)), float(expr.sin(a))
        assert m == [[c, -s, 0], [s, c, 0], [0, 0, 1]]


@pytest.fixture
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


@pytest.fixture
def film(pld_ir, tmp_path):
    """Builds a scene (one frame's own wire with `at`, in seconds) and answers its draws at a frame, or its refusal."""

    def build(s: Scene, at=None):
        (tmp_path / "s.wire").write_bytes(s.to_wire() if at is None else s.to_wire(at=at))
        p = subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")],
                           capture_output=True, text=True)
        if p.returncode:
            return p.stdout + p.stderr
        dump = json.loads(subprocess.run([pld_ir, "dump", str(tmp_path / "s.pldn")], capture_output=True, text=True,
                                         check=True).stdout)
        names = {i + 1: n.get("key") for i, n in enumerate(dump["composition"]["nodes"])}

        def draws(frame: int) -> list[tuple[str, dict]]:
            out = subprocess.run([pld_ir, "snapshot", str(tmp_path / "s.pldn"), "--frame", str(frame)],
                                 capture_output=True, text=True, check=True).stdout
            [step] = _numbers(json.loads(out))["overlay"]["steps"]
            return [(names[d["entity"]], d) for d in step.get("draws", ())]

        return draws

    return build


def _numbers(x):
    """A snapshot's dump with its float32s (`f32:` and their bits in hex) as numbers."""
    if isinstance(x, dict):
        return {k: _numbers(v) for k, v in x.items()}
    if isinstance(x, list):
        return [_numbers(v) for v in x]
    return struct.unpack(">f", bytes.fromhex(x[4:]))[0] if isinstance(x, str) and x.startswith("f32:") else x


def square(key: str) -> Path:
    n = Path(*SQUARE, key=key)
    n.fill_opacity, n.stroke_opacity = 1, 0
    return n


def order(draws) -> str:
    return "".join(k for k, _ in draws)


# -- skew ------------------------------------------------------------------------------------------

def test_unset_it_is_nothing_and_is_not_written() -> None:
    n = square("a")
    assert n.skew == (0., 0., 0.) and n.paint_order == 0. and n.is_unturned()
    assert not {"skew", "paint_order"} & set(n.stated_properties())
    n.skew = (0.5, 0, 0)
    assert n.skew == (.5, 0., 0.) and not n.is_unturned()


def test_a_turn_a_skew_and_a_size_hold_every_map(film) -> None:
    """Random 2x2 maps, mirrored ones among them, taken apart into a turn, a skew and a size (a QR decomposition) and
    put together by the engine."""
    rng = np.random.default_rng(5)
    s, maps = Scene(fps=10), {}
    s.timeline = s.beat(1)
    for k in range(40):
        m = rng.uniform(-3, 3, (2, 2))
        turn, upper = np.linalg.qr(m)
        if np.linalg.det(turn) < 0:
            turn, upper = turn @ np.diag([1, -1]), np.diag([1, -1]) @ upper
        n = square(f"s{k}")
        n.angle = math.atan2(turn[1, 0], turn[0, 0])
        n.scale = (upper[0, 0], upper[1, 1], 1.)
        n.skew = (upper[0, 1] / upper[1, 1], 0., 0.)
        s.add(n)
        maps[f"s{k}"] = m
    draws = film(s)(0)
    assert len(draws) == 40
    for key, d in draws:
        a, b, c, e = d["transform"]["m"][:4]
        assert np.allclose([[a, c], [b, e]], maps[key], atol=1e-5), key


def test_a_skew_is_animated_and_read_as_any_property_is(film) -> None:
    s = Scene(fps=10)
    s.timeline = beat = s.beat(1)
    a, b = square("a"), square("b")
    s.add(a, b)
    a.tween("skew", to=(1., 0., 0.), during=beat)
    b.translation = (a.read("skew", 0), a.read_world(4), 0.)
    draws = film(s)
    for frame in (0, 5, 9):
        got = dict(draws(frame))
        assert got["a"]["transform"]["m"][2] == pytest.approx(frame / 10, abs=1e-6)
        assert got["b"]["transform"]["m"][4:] == pytest.approx([frame / 10, frame / 10], abs=1e-6)


# -- the drawing order -------------------------------------------------------------------------------

def film_of(*keys: str, instants: int = 0):
    s = Scene(fps=10)
    beats, steps = [s.beat(1) for _ in range(instants + 1)], [s.beat(0) for _ in range(instants)]
    s.timeline = s.seq(*(x for pair in zip(beats, steps) for x in pair), beats[-1])
    made = {k: square(k) for k in keys}
    return s, made, steps


def test_a_sword_is_drawn_behind_a_hand_and_before_its_thumb(film) -> None:
    """The sword is in one group and the hand in another; neither's parts change, whatever their z_index."""
    s, p, _ = film_of("p", "t", "s", "g", "x")  # palm, thumb, the sword's blade and guard, and what is over it all
    hand, sword = N.Group(p["p"], p["t"], key="hand"), N.Group(p["s"], p["g"], key="sword")
    s.add(sword, hand, p["x"])
    sword.z_index = 7
    assert order(film(s)(0)) == "ptxsg"
    sword.paint_order = sword.beside(p["t"], behind=True)
    assert order(film(s)(0)) == "psgtx"
    sword.paint_order = sword.beside(hand)
    assert order(film(s)(0)) == "ptsgx"
    assert sword.beside(p["t"], behind=True) == 1 and sword.beside(hand) == 2 and len(sword.order_by) == 2


def test_an_order_changes_at_an_instant_and_goes_back(film) -> None:
    s, p, (first, second, third) = film_of("a", "b", "c", instants=3)
    s.add(*p.values())
    a = p["a"]
    a.tween("paint_order", to=a.beside(p["b"]), during=first)
    a.tween("paint_order", to=a.beside(p["c"]), during=second)
    a.tween("paint_order", to=0, during=third)
    draws = film(s)
    assert [order(draws(f)) for f in (0, 9, 10, 19, 20, 29, 30, 39)] == ["abc", "abc", "bac", "bac", "bca", "bca", "abc", "abc"]
    for f in (5, 12, 25, 33):  # the frame alone, with what it needs of the scene
        assert order(film(s, at=Fraction(f, 10))(f)) == order(draws(f))


def test_several_beside_one_are_ordered_among_themselves(film) -> None:
    s, p, _ = film_of("n", "a", "b", "c", "d")
    s.add(*p.values())
    n = p["n"]
    for k, z, behind in (("a", 2, False), ("b", 1, False), ("c", 1, True), ("d", 3, True)):
        p[k].z_index, p[k].paint_order = z, p[k].beside(n, behind=behind)
    assert order(film(s)(0)) == "cdnba"  # the nearest in front is the lowest, the nearest behind the highest


def test_it_is_seen_as_what_it_stands_in_is_and_fades_with_its_own(film) -> None:
    s, p, (away,) = film_of("a", "b", "c", instants=1)
    picture, own = N.Group(p["a"], p["b"], key="picture"), N.Group(p["c"], key="own")
    s.add(own, picture)
    p["c"].paint_order = p["c"].beside(p["a"])
    p["a"].visible = False  # its place stands
    picture.opacity, own.opacity = .25, .5
    picture.tween("visible", to=0, during=away)
    draws = film(s)
    assert [(k, d["opacity"]) for k, d in draws(0)] == [("c", .5), ("b", .25)]
    assert draws(15) == []


def test_an_expression_picks_too(film) -> None:
    s, p, _ = film_of("a", "b", "c")
    s.add(*p.values())
    front = p["a"].beside(p["c"])
    p["a"].paint_order = where(time() < .45, 0., front)
    draws = film(s)
    assert [order(draws(f)) for f in (0, 4, 5, 9)] == ["abc", "abc", "bca", "bca"]


def test_a_copy_stands_beside_the_copy_of_what_was_copied_with_it(film) -> None:
    s, p, _ = film_of("a", "b", "c")
    pair = N.Group(p["a"], p["b"])
    p["a"].paint_order = p["a"].beside(p["b"])
    p["c"].paint_order = p["c"].beside(p["b"])
    twin, lone = pair.copy(), p["c"].copy()
    assert twin.children[0].order_by == ((twin.children[1], False),)
    assert p["a"].order_by == ((p["b"], False),) and lone.order_by == p["c"].order_by
    for n, key in ((twin.children[0], "A"), (twin.children[1], "B"), (lone, "C")):
        n.key = key
    s.add(pair, twin, p["c"], lone)
    assert order(film(s)(0)) == "bacCBA"


def test_what_cannot_be_is_refused_in_words(film) -> None:
    s, p, _ = film_of("a", "b", "c")
    a, b, c = p.values()
    group = N.Group(b, key="group")
    s.add(a, group)
    with pytest.raises(TypeError, match="drawn beside a Node, not str"):
        a.beside("b")
    a.paint_order = a.beside(c)
    with pytest.raises(Exception, match=r"a node .*a.* is drawn beside"):  # it is in no scene
        s.to_wire()
    s.add(c)
    b.paint_order = b.beside(group)
    assert "is ordered by Group[group]" in (said := film(s)) and "which holds it" in said, said
    b.order_by, b.paint_order = (), 0
    c.beside(a)
    assert "a circle, in which none has a place" in (said := film(s)), said
