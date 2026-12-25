"""The place beside a named object, `x.set_order(in_front_of=y)` and `x.set_order(behind=y)` (rule 5 of the core's design
page, 2026-12-23), as an author sees it: what the engine draws at a frame, from the back to the front."""

import contextlib
import json
import math
import os
import random
import shutil
import struct
import subprocess
import warnings
from fractions import Fraction
from pathlib import Path

import pytest

import palladion as P
from palladion import runner
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import _needed
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.typeset import using_measure_provider


def shape(key, **kw):
    return P.Square(key=key, fill_opacity=1, stroke_width=0, **kw)


def shapes(keys):
    return [shape(k) for k in keys]


def stage(*its):
    s = P.Scene(fps=10)
    s.add(*its)
    return s


class Drawn:
    """What the engine draws of a scene, or of one moment's own package (`at`, in seconds)."""

    def __init__(self, exe, out, scene, at=None, texts=False):
        self.exe, self.package = exe, out / "film.pldn"
        if texts:  # what is typeset is built by the daemon
            assert runner.run(scene, ["--build", "--out", str(out)], script=out / "film.py") == runner.EXIT_OK
        else:
            (out / "film.wire").write_bytes(scene.to_wire() if at is None else scene.to_wire(at=at))
            built = self._tool("build", out / "film.wire", "-o", self.package, check=False)
            assert built.returncode == 0, built.stdout + built.stderr
        self.nodes = json.loads(self._tool("dump", self.package).stdout)["composition"]["nodes"]

    def _tool(self, *args, check=True):
        return subprocess.run([self.exe, *map(str, args)], capture_output=True, text=True, check=check)

    def at(self, frame):
        """`(name, opacity)` of each draw, the opacity with that of all pictures it is in."""
        [step] = _numbers(json.loads(self._tool("snapshot", self.package, "--frame", frame).stdout))["overlay"]["steps"]
        out = [(self.name(d["entity"] - 1), d["opacity"]) for d in step.get("draws", ())]
        for g in step.get("groups", ()):
            out = [(k, a * g["opacity"]) if g["first"] <= i < g["last"] else (k, a) for i, (k, a) in enumerate(out)]
        return out

    def far(self, frame) -> str:
        """As `self(frame)`, of the one layer that stands at a distance."""
        [layer] = json.loads(self._tool("snapshot", self.package, "--frame", frame).stdout)["world"]["layers"]
        return self._keys((self.name(d["entity"] - 1), 1) for d in layer["draws"])

    def __call__(self, frame) -> str:
        """The keys, from the back to the front, one for what is drawn on end; of a part without one, its owner's."""
        return self._keys(self.at(frame))

    def _keys(self, draws) -> str:
        out = []
        for k, _ in draws:
            out += [k] if out[-1:] != [k] else []
        return " ".join(out)

    def name(self, k):
        while "key" not in (n := self.nodes[k]) and k:
            k = n["parent"]
        name, *of = n.get("key", "?").split(".")
        return name + of[-1] if of and name.startswith("pair") else name  # a piece of what several things become


def _numbers(x):
    """A snapshot's dump with its float32s (`f32:` and their bits in hex) as numbers."""
    if isinstance(x, dict):
        return {k: _numbers(v) for k, v in x.items()}
    if isinstance(x, list):
        return [_numbers(v) for v in x]
    return struct.unpack(">f", bytes.fromhex(x[4:]))[0] if isinstance(x, str) and x.startswith("f32:") else x


@pytest.fixture
def film(pld_ir, tmp_path):
    return lambda scene, **kw: Drawn(pld_ir, tmp_path, scene, **kw)


@pytest.fixture
def letters(monkeypatch):
    """What typesets, with a runtime directory for this test's daemon."""
    _, tool = _needed()
    rt = Path("/tmp") / f"pldrt-named-order-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    with using_measure_provider(TypesetToolProvider(tool)):
        yield
    from palladion.client import Client

    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


# -- when it is said --------------------------------------------------------------------------------------
def test_an_arm_goes_round_a_friends_back(film):
    """The arm of one figure, a layer, goes behind the other figure and lies over the wall."""
    wall, body, arm, friend = shapes(["wall", "body", "arm", "friend"])
    s = stage(wall, P.Layer(body, arm, key="figure"), friend)
    s.play(arm.animate.shift(P.RIGHT), P.Do(friend.set_order, behind=body))
    s.play(P.Do(arm.set_order, behind=friend), P.Wait(1))
    s.play(P.Do(arm.set_order, in_front_of=friend), P.Wait(1))
    s.play(P.Do(friend.set_order), P.Wait(1))
    draws = film(s)
    assert [draws(f) for f in (5, 15, 25, 35)] == [
        "wall friend body arm", "wall arm friend body", "wall friend arm body", "wall body friend arm"]


def test_a_cup_lies_over_the_palm_and_under_the_fingers(film):
    palm, fingers, cup, sleeve, saucer = shapes(["palm", "fingers", "cup", "sleeve", "saucer"])
    s = stage(P.Layer(cup, saucer, key="set"), P.Layer(palm, fingers, sleeve, key="girl"))
    cup.set_order(in_front_of=palm)
    s.wait(.3)
    assert film(s)(0) == "saucer palm cup fingers sleeve"


def test_it_holds_from_where_it_is_said_until_something_else_is(film):
    a, b, c = shapes("abc")
    s = stage(a, b, c)
    a.set_order(in_front_of=b)
    s.wait(.2)  # 0
    a.set_order(in_front_of=c)
    s.wait(.2)  # 2
    a.set_order()
    s.wait(.2)  # 4
    s.play(a.animate(run_time=.4).shift(P.UP).set_order(behind=c))  # 6
    a.set_order("back")
    s.wait(.2)  # 10
    a.set_order(in_front_of=c)
    s.bring_to_front(b)
    s.wait(.2)  # 12
    s.bring_to_back(a)
    s.wait(.2)  # 14
    draws = film(s)
    assert [draws(f) for f in range(0, 16, 2)] == ["b a c", "b c a", "a b c", "b a c", "b a c", "a b c", "c a b", "a c b"]
    for f in (1, 7, 13):  # one frame alone
        assert film(s, at=Fraction(f, 10))(f) == draws(f)


def test_other_words_leave_it(film):
    """A `z_index` and the foreground are of its own place, and coming on again is no word about the order."""
    a, b, c = shapes("abc")
    s = stage(a, b, c)
    a.set_order(in_front_of=b)
    s.wait(.1)
    a.set_z_index(5)
    s.wait(.1)
    s.add(a)
    s.wait(.1)
    s.add_foreground_mobjects(b)
    s.wait(.1)
    a.set_order()
    s.wait(.1)
    draws = film(s)
    assert [draws(f) for f in range(5)] == ["b a c"] * 3 + ["c b a", "c b a"]


def test_a_scene_without_a_moment_has_the_order_too(film):
    a, b, c = shapes("abc")
    s = stage(a, b, c)
    a.set_order(in_front_of=b)
    assert film(s)(0) == "b a c"
    a.set_order("front")
    assert film(s)(0) == "b c a"


def test_at_a_spoken_word(film, tmp_path):
    from palladion_materializer.blobstore.local import BlobStore

    a, b, c = shapes("abc")
    s = stage(a, b, c)
    s.rehearse, s.blob_store = True, BlobStore(tmp_path / "blobs")
    voice = s.narrate("voice", "one two three four five six")
    s.play(voice, P.Do(a.set_order, in_front_of=b).at(voice.cue("three")), a.animate(run_time=0).set_order().at(voice.cue("five")))
    s.wait(.1)
    draws = film(s)
    frames = [draws(f) for f in range(12)]
    changes = [k for k in range(1, 12) if frames[k] != frames[k - 1]]
    assert len(changes) in (1, 2) and frames[0] == "a b c" and frames[changes[0]] == "b a c"


def test_what_comes_on_later_is_ordered_then(film):
    a, b, c, d = shapes("abcd")
    s = stage(a, c)
    a.set_order(in_front_of=b)
    d.set_order(behind=a)
    s.wait(.2)
    s.play(P.FadeIn(b))
    s.play(P.FadeIn(d))
    s.wait(.1)
    draws = film(s)
    assert [draws(f) for f in (0, 5, 15)] == ["a c", "c b a", "c b d a"]


# -- what is one thing ------------------------------------------------------------------------------------
WHOLES = {
    "an arrow": (lambda: P.Arrow(P.LEFT, P.RIGHT, key="arrow"), "arrow"),
    "an arrow with two tips": (lambda: P.DoubleArrow(P.LEFT, P.RIGHT, key="arrow"), "arrow"),
    "axes": (lambda: P.Axes(x_range=(0, 2), y_range=(0, 2), x_length=2, y_length=2, key="axes"), "x_axis y_axis"),
    "a number line": (lambda: P.NumberLine((0, 3), key="line"), "line"),
    "a layer": (lambda: P.Layer(shape("one"), shape("two")), "one two"),
    "a layout": (lambda: P.Flex(shape("one"), shape("two")), "one two"),
    "a group": (lambda: P.VGroup(shape("one"), shape("two")), "one two"),
}
LETTERS = {
    "a text on a backing": (lambda: P.Text("text", key="text").add_background_rectangle(), "text"),
    "an equation": (lambda: P.MathTex("x", "+", "1", key="eq"), "eq"),
    "a brace with its label": (lambda: P.BraceLabel(P.Square(), "x", key="brace"), "brace"),
    "a dot with a label": (lambda: P.LabeledDot("x", key="dot"), "dot"),
    "a chart": (lambda: P.BarChart([1, 2], key="chart"), "x_axis y_axis chart"),
    "a table": (lambda: P.Table([["a", "b"]], key="table"), "table"),
}


def is_one(make, drawn, film, **kw):
    """As what is ordered, and as what another is ordered by."""
    a, b, c = shapes("abc")
    s = stage(a, whole := make(), b, c)
    b.set_order(behind=whole)
    a.set_order(in_front_of=whole)
    s.wait(.1)
    whole.set_order(in_front_of=c)
    s.wait(.1)
    draws = film(s, **kw)
    assert [draws(0), draws(1)] == [f"b {drawn} a c", f"c b {drawn} a"]


@pytest.mark.parametrize("which", WHOLES)
def test_a_thing_of_several_pieces_is_one(which, film):
    is_one(*WHOLES[which], film)


def test_a_thing_with_letters_is_one(letters, film):
    for which in LETTERS:
        is_one(*LETTERS[which], film, texts=True)


def test_a_part_of_what_is_drawn_as_one(letters, film):
    eq, ax = P.MathTex("x", "+", "1", key="eq"), P.Axes(x_range=(0, 2), y_range=(0, 2), x_length=2, y_length=2, key="axes")
    a, b = shapes("ab")
    s = stage(a, eq, b)
    a.set_order(in_front_of=eq[0])
    eq[2].set_order(in_front_of=b)
    s.wait(.1)
    assert film(s, texts=True)(0) == "eq a eq b eq"
    s = stage(a := shape("a"), ax)
    a.set_order(behind=ax.y_axis)
    s.wait(.1)
    assert film(s)(0) == "x_axis a y_axis"


def test_of_a_group_it_is_the_highest_or_the_lowest_at_that_moment(film):
    a, b, c, d = shapes("abcd")
    group = P.VGroup(b, c)
    s = stage(b, c, d, a)
    a.set_order(in_front_of=group)
    s.wait(.1)
    c.set_order("back")
    s.wait(.1)  # it stays with c
    a.set_order(in_front_of=group)
    s.wait(.1)
    a.set_order(behind=group)
    group.add(d)
    d.set_order("back")
    s.wait(.1)  # d is no member at the line that names the group
    draws = film(s)
    assert [draws(f) for f in range(4)] == ["b c a d", "c a b d", "c b a d", "d a c b"]


def test_a_tip_put_on_later_is_a_part_of_the_line(film):
    line, (a, b) = P.Line(P.LEFT, P.RIGHT, key="line"), shapes("ab")
    s = stage(line, a, b)
    line.set_order(in_front_of=a)
    s.wait(.1)
    line.add_tip()
    s.wait(.1)
    draws = film(s)
    assert draws(0) == "a line b"
    assert draws(1).split()[0] == "a" and draws(1).split()[-1] == "b" and len(draws.at(1)) == 4


# -- what happens to them ---------------------------------------------------------------------------------
@pytest.mark.parametrize("make", [P.ReplacementTransform, P.Transform, P.FadeTransform, P.TransformMatchingShapes])
@pytest.mark.parametrize("which", "xy")
def test_what_takes_its_place_takes_its_part(make, which, film):
    x, y, c, new = shapes(["x", "y", "c", "new"])
    s = stage(x, y, c)
    x.set_order(in_front_of=y)
    s.play(make(x if which == "x" else y, new.shift(P.RIGHT), key="to"))
    s.play(P.FadeIn(shape("late")))
    s.wait(.1)
    draws = film(s)
    left = "to" if make is P.Transform else "new"
    for f in (5, 25):
        got = [left if k in ("to", "Morph", "Square") else k for k in draws(f).split()]
        got = [k for i, k in enumerate(got) if k != "late" and got[i - 1:i] != [k]]
        kept = {"x": f"y {left} c", "y": f"{left} x c"}[which]
        assert " ".join(got) in (kept, {"x": f"y x {left} c", "y": f"y {left} x c"}[which] if f == 5 else kept), f


def test_what_is_said_while_one_becomes_another_is_said_of_what_is_seen(film):
    for which in (0, 1):
        x, new, y, z = shapes(["x", "new", "y", "z"])
        named, s = (x, new)[which], stage(x, y, z)
        s.play(P.ReplacementTransform(x, new, key="to", run_time=.6), P.Do(named.set_order, in_front_of=y).at(.3))
        s.wait(.1)
        draws = film(s)
        assert [draws(f) for f in (1, 4, 6)] == ["to y z", "y to z", "y new z"]


def test_what_replaces_it_keeps_a_word_of_its_own(film):
    a, b, c, new = shapes(["a", "b", "c", "new"])
    s = stage(a, b, c)
    a.set_order(in_front_of=b)
    new.set_order(in_front_of=c)
    s.play(P.ReplacementTransform(a, new, key="to"))
    s.wait(.1)
    draws = film(s)
    assert [draws(5), draws(10)] == ["b to c", "b c new"]


@pytest.mark.parametrize("late", [False, True])
def test_a_copy_of_both_is_ordered_by_the_copy_and_one_of_x_alone_by_y(late, film):
    a, b, c = shapes("abc")
    s = stage(both := P.VGroup(a, b), c)
    if late:
        s.wait(.1)
    a.set_order(in_front_of=b)
    s.wait(.1)
    twins, lone = both.copy(), a.copy()
    for m, k in zip((*twins, lone), ("a2", "b2", "a3")):
        m.node.key = k
    s.add(twins, lone)
    s.wait(.1)
    assert film(s)(1 + late) == "b a a3 c b2 a2"


def test_a_copy_after_a_replacement_too(film):
    a, b, c, new = shapes(["a", "b", "c", "new"])
    s = stage(a, b, c)
    a.set_order(in_front_of=b)
    s.play(P.ReplacementTransform(b, new))
    twins = P.VGroup(a, new).copy()
    twins[0].node.key, twins[1].node.key = "a2", "new2"
    s.add(twins)
    s.wait(.1)
    assert film(s)(10) == "new a c new2 a2"


def test_it_is_in_the_picture_that_y_is_in(film):
    """Where the layer that holds `y` fades, moves, and goes, `x` fades and goes with it, and does not move."""
    x, y, z, c = shapes("xyzc")
    s = stage(x, layer := P.Layer(y, z, key="layer"), c)
    x.set_order(in_front_of=y)
    s.play(layer.animate.shift(P.RIGHT))
    s.play(P.FadeOut(layer, rate_func=P.linear))
    s.wait(.1)
    s.play(P.FadeIn(layer, rate_func=P.linear))
    s.wait(.1)
    draws = film(s)
    assert [draws(f) for f in (0, 15, 20, 25, 31)] == ["y x z c", "y x z c", "c", "y x z c", "y x z c"]
    assert {k: round(o, 3) for k, o in draws.at(15)} == {"y": .5, "x": .5, "z": .5, "c": 1}


def test_what_y_leaves_keeps_its_place(film):
    a, b, c = shapes("abc")
    s = stage(a, b, c)
    a.set_order(in_front_of=b)
    s.play(P.FadeOut(b))
    s.wait(.1)
    s.play(P.FadeIn(b))
    s.remove(a)
    s.wait(.1)
    s.play(P.FadeIn(a))
    draws = film(s)
    assert [draws(f) for f in (5, 10, 15, 21, 25)] == ["b a c", "a c", "b a c", "b c", "b a c"]


def test_two_change_places_and_change_back(film):
    """At no one moment is there a circle, though each lies over the other at some."""
    a, b, c = shapes("abc")
    s = stage(a, c, b)
    a.set_order(in_front_of=b)
    s.wait(.1)
    s.play(P.Do(a.set_order), P.Do(b.set_order, in_front_of=a))
    s.wait(.1)
    s.play(P.Do(b.set_order), P.Do(a.set_order, in_front_of=b))
    s.wait(.1)
    draws = film(s)
    assert [draws(f) for f in range(3)] == ["c b a", "a b c", "c b a"]


def change_places(s, a, b):
    a.set_order(in_front_of=b)
    s.wait(.2)
    s.play(P.Do(a.set_order), P.Do(b.set_order, in_front_of=a))
    s.wait(.2)


@pytest.mark.parametrize("moves", [False, True])
def test_beside_what_is_held_in_the_frame(moves, film):
    """What is held lies over the picture, and what is beside it does too; the camera moves the one and not the other."""
    a, b, c = shapes("abc")
    b.fix_in_frame()
    s = stage(a, b, c)
    if moves:
        s.play(s.camera.frame.animate.shift(P.RIGHT))
    change_places(s, a, b)
    draws = film(s)
    assert [draws(10 * moves), draws(10 * moves + 3)] == ["c b a", "a b c"]


@pytest.mark.parametrize("make", [P.VGroup, P.Layer])
def test_among_what_stands_at_one_distance(make, film):
    a, b, c, d = shapes("abcd")
    s = stage(group := make(a, b, d), c)
    group.at_distance(20)
    change_places(s, a, b)
    draws = film(s)
    assert [draws.far(0), draws.far(3)] == ["b a d", "a b d"] and draws(0) == "c"


@pytest.mark.parametrize("late", [False, True])
def test_not_beside_what_stands_at_another_distance(late):
    a, b = shapes("ab")
    s = stage(a, b)
    b.at_distance(20)
    change_places(s, a, b) if late else a.set_order(in_front_of=b)
    with pytest.raises(DiagnosticError, match="is drawn in front of Square '.'.*the nearer covers the farther") as e:
        s.to_wire()
    assert __file__ in str(e.value)


# -- what cannot be ---------------------------------------------------------------------------------------
def test_what_cannot_be_is_refused_at_its_line(film):
    def refused(say, match, *more):
        a, b, c, d = shapes("abcd")
        s = stage(layer := P.Layer(a, b, key="layer"), c, d)
        s.wait(.1)
        say(s, a, b, c, d, layer)
        s.wait(.1)
        with pytest.raises(DiagnosticError, match=match) as e:
            s.to_wire()
        assert e.value.code == "ORDER_INVALID" and __file__ in str(e.value), str(e.value)
        for word in more:
            assert word in str(e.value)

    refused(lambda s, a, b, c, d, layer: c.set_order(in_front_of=c), "y is x itself")
    refused(lambda s, a, b, c, d, layer: a.set_order(in_front_of=layer), "x is a part of y", 'set_order("front")')
    refused(lambda s, a, b, c, d, layer: layer.set_order(behind=a), "is a part of x")
    refused(lambda s, a, b, c, d, layer: (c.set_order(in_front_of=d), d.set_order(in_front_of=c)), "a circle", "'c' lies in front of Square 'd'")
    refused(lambda s, a, b, c, d, layer: (c.set_order(in_front_of=a), layer.set_order(behind=c)), "a circle")

    def clipped():
        a, c = shape("a"), shape("c")
        return stage(P.Layer(a, key="layer").set_clip(P.Circle()), c), a, c

    s, a, c = clipped()
    a.set_order(in_front_of=c)
    s.wait(.1)
    with pytest.raises(DiagnosticError, match="which has a clip"):
        s.to_wire()
    s, a, c = clipped()
    c.set_order(behind=a)  # and is cut with it
    s.wait(.1)
    assert film(s)(0).endswith("c a")


def test_solids_and_values_have_no_such_place():
    ball, disc = P.Sphere(), shape("disc")
    for say in (lambda: ball.set_order(behind=disc), lambda: disc.set_order(behind=ball)):
        with pytest.raises(NotImplementedError, match="nearer the camera"):
            say()
    for wrong in (3, P.ValueTracker(1)):
        with pytest.raises(TypeError, match="names (the|an) object"):
            disc.set_order(in_front_of=wrong)
    with pytest.raises(TypeError, match="one place"):
        disc.set_order("front", behind=shape("a"))
    with pytest.raises(ValueError, match='takes "front" or "back", or an object'):
        disc.set_order("top")


def test_one_that_never_comes_is_said():
    from palladion.timeline.presence import OffScreenWarning

    a, b = shapes("ab")
    s = stage(a)
    a.set_order(in_front_of=b)
    s.wait(.1)
    with pytest.warns(OffScreenWarning, match="names <Square key='b'>, which is not on screen"):
        s.to_wire()


def test_where_none_is_said_nothing_is_written():
    from palladion.mobject import named_order

    def wire(*says):
        a, b = shapes("ab")
        s = stage(a, P.Layer(b))
        for say in says:
            say(a, b)
        s.wait(.1)
        return s.to_wire()

    before = wire()
    assert wire(lambda a, b: a.set_order(in_front_of=b)) != before and named_order.SAID[0]
    assert wire(lambda a, b: a.set_order(in_front_of=b), lambda a, b: a.set_order()) == before == wire()


# -- against an oracle ----------------------------------------------------------------------------------
class Refused(Exception):
    pass


class Picture:
    """The rules on lists of names. `kids`: what each group draws, from the back to the front, `""` the scene. A pair that
    becomes another by one morph is drawn in one group till that ends."""

    def __init__(self, kids, z, there):
        self.kids, self.z = {k: list(v) for k, v in kids.items()}, z
        self.home = {n: k for k, ns in kids.items() for n in ns}
        self.there, self.over = set(there), {}  # what lay over each when it left
        self.role = {}  # what each counts as, by what it took the place of
        self.said = {}  # x -> (each thing that y names, as the names of what draws it; whether behind), as said
        self.turn = {}  # x -> when that was, counted
        self.its = {}  # x -> the names of the one of them it is by, once that has begun
        self.by = {}  # x -> (one name, whether behind), as it is
        self.was = {}  # the same as the moment before left it
        self.far = {}  # x -> how it stands before the camera: a distance, "fixed", or None for flat
        self.apart = False  # whether a morph was asked for that may be refused, for drawing in one place what lies in several

    # where things lie: the path from the scene down, each step `(side, z_index, place)`
    def path(self, n) -> list:
        if n in self.by:
            y, behind = self.by[n]
            return [*self.path(y), (-1 if behind else 1, self.height(n), self.own(n))]
        return self.own(n)

    def own(self, n) -> list:
        up = self.home[n]
        return [*(self.path(up) if up else ()), (0, self.height(n), self.kids[up].index(n))]

    def height(self, n):
        return self.z.get(n, 0) + (1000 if self.far.get(n) == "fixed" else 0)

    def leaves(self):
        return [n for n in self.home if n not in self.kids]

    def picture(self) -> list:
        shown = [n for n in self.leaves() if self.shown(n)]
        return sorted(shown, key=lambda n: [*self.path(n), (0, 0, 0)])

    def shown(self, n) -> bool:
        return self.on(n) and self.stands(n)

    def on(self, n):
        return self.home[n] != "" or n in self.there

    def stands(self, n) -> bool:
        """Whether the pictures that `n` is drawn in are there: those round it, and those round what it lies beside."""
        up = self.home[n]
        return (not up or self.on(up) and self.stands(up)) and (n not in self.by or self.stands(self.by[n][0]))

    def pictures(self, n) -> list:
        """The layers whose pictures `n` is drawn in."""
        if n in self.by:
            return self.pictures(self.by[n][0])
        return [self.home[n], *self.pictures(self.home[n])] if self.home[n] else []

    def fades(self, n) -> set:
        """What fades with `n`: it and its own layers, and the layers it is drawn in, with theirs."""
        out, left = set(), [n, *self.pictures(n)]
        while left:
            out.add(m := left.pop())
            left += [self.home[m]] if self.home[m] else []
        return out

    def top(self, n, by=None):
        """The one of the scene's own in whose place `n`, one of them too, is drawn."""
        by = self.by if by is None else by
        while True:
            while self.home[n]:
                n = by[n][0] if n in by else self.home[n]
            if n not in by:
                return n
            n = by[n][0]

    # what happens
    def leave(self, xs):
        xs = [x for x in xs if x in self.there]
        self.over.update({x: self._over(x) for x in xs})
        self.there -= set(xs)

    def _over(self, x):
        own = [(self.z.get(x, 0), self.kids[""].index(x))]
        return set().union(*(self.role.get(y, {y}) for y in self.there if y != x and self.top(y) != x and [
            (self.z.get(t := self.top(y), 0), self.kids[""].index(t))] > own))

    def comes(self, x):
        row = self.kids[""]
        tops = [self.top(y) for y in self.there if y != x and self.role.get(y, {y}) & self.over.get(x, set())]
        if x in row:
            row.remove(x)
        self.home[x] = ""
        under = [row.index(t) for t in tops if t != x and self.z.get(t, 0) == self.z.get(x, 0)]
        row.insert(min(under, default=len(row)), x)
        self.there.add(x)

    def replaces(self, new, old):
        self.over[old] = self._over(old)
        self._comes_over([new], old, self.z.get(old, 0))
        self.there.discard(old)
        self._takes({old: [new]})

    def _comes_over(self, new, old, z=None):
        """`new` come on directly over `old`, and count as it."""
        row = self.kids[""]
        at = row.index(old) + 1
        for n in new:
            if n in row:
                at -= row.index(n) < at
                row.remove(n)
        row[at:at] = new
        for n in new:
            self.role[n], self.home[n] = self.role.get(old, {old}) | {n}, ""
            self.z[n] = self.z.get(n, 0) if z is None else z
            self.there.add(n)

    def _takes(self, into, stays=False, only=None):
        """`into`: what takes the place of each; `stays`: which is there still. `only`: whose words these take over."""
        for x in sorted(self.said, key=lambda x: -self.turn[x]):  # of two words the last
            things, behind = self.said[x]
            new = into.get(x, []) if only is None or x in only else []
            has = [[y for y in t] for t in ([self.its[x]] if x in self.its else things)]
            left = [t for t in has if not any(b in new for y in t for b in into.get(y, ()))]
            if left:
                if x in self.its and any(y in into for y in self.its[x]):
                    its = self.its[x]
                    self.its[x] = list(dict.fromkeys([*(y for y in its if stays or y not in into), *(b for y in its for b in into.get(y, ()))]))
                    self.by.pop(x, None)
                for n in new:
                    if n not in self.said:
                        self.said[n], self.turn[n] = ((things if x in self.its else left), behind), self.turn[x]
                        if x in self.its:
                            self.its[n] = list(self.its[x])
        if not stays:
            for x, (things, behind) in self.said.items():
                self.said[x] = [[b for y in t for b in into.get(y, [y])] for t in things], behind
            for old in into:
                self.unsaid(old)

    def pair_begins(self, group, new, old):
        """A morph draws `new`, in one group, in the place of the first of `old` that has one of its own."""
        row = self.kids[""]
        own = [x for x in old if x not in self.was]
        at = sorted(row.index(x) for x in own)
        self.apart = self.apart or len({self.z.get(x, 0) for x in own}) > 1 or len(own) > 1 and any(
            q in self.there and self.top(q, self.was) == q and self.z.get(q, 0) == self.z.get(own[0], 0) for q in row[at[0] + 1:at[1]])
        first = (own or old)[0]
        self._comes_over([group], first, self.z.get(first, 0))
        self.there -= set(old)
        self.kids[group] = list(new)
        for n, x in zip(new, old):
            self.home[n], self.z[n] = group, self.z.get(x, 0)
        self._takes({x: [n] for x, n in zip(old, new)})

    def pair_ends(self, group, new, old):
        self._comes_over(new, group)
        self.z.update((n, self.z[group]) for n in new if n not in self.was)
        self.there.discard(group)
        self.kids[""].remove(group)
        del self.kids[group], self.home[group]

    def _highest(self, old):
        own = [x for x in old if x not in self.was]
        return max(own or old, key=lambda x: (self.z.get(x, 0), self.kids[""].index(x)))

    def cross_begins(self, group, new, old):
        """A crossfade: `new` lie over the highest of `old`, which are there till it ends."""
        over = self._highest(old)
        self._comes_over(new, over, self.z.get(over, 0))
        self._takes({x: list(new) for x in old}, stays=True)

    def cross_ends(self, group, new, old):
        over = self._highest(old)
        self._comes_over(new, over)
        self.z.update((n, self.z.get(over, 0)) for n in new if n not in self.was)
        self.there -= set(old)
        self._takes({x: list(new) for x in old}, only=())

    def stand(self, x, how):
        self.far[x] = how

    def moved(self, x, how):
        self.unsaid(x)
        row = self.kids[self.home[x]]
        row.remove(x)
        row.insert(len(row) if how == "front" else 0, x)

    def ordered(self, x, ys, behind):
        self.unsaid(x)
        self.said[x], self.turn[x] = ([[y] for y in ys], behind), max(self.turn.values(), default=0) + 1

    def unsaid(self, x):
        for d in self.said, self.its, self.by:
            d.pop(x, None)

    def begin(self):
        """Once all of a moment has happened: what is said and has not begun does, where both are there."""
        waits = [x for x in self.said if x not in self.its and self.present(x)]
        for x in sorted(waits, key=lambda x: len(self.said[x][0]) > 1):
            things = [t for t in self.said[x][0] if any(self.present(y) for y in t)]
            if things:
                end = self.end([self.end(t, x) for t in things], x)
                self.its[x] = next(t for t in things if end in t)
                self.lies(x)
        changed = True
        while changed:
            changed = any([self.lies(x) for x in self.said if x in self.its and (x not in self.by or len(self.its[x]) > 1)])
        self.was = dict(self.by)

    def end(self, ys, x):
        """Of `ys`, the one that is drawn last, or first for one that lies behind them."""
        ys = [y for y in ys if self.present(y)] or ys
        ys = [y for y in ys if not any(self.inside(y, g) for g in ys)]
        return (min if self.said[x][1] else max)(ys, key=lambda y: [*self.path(y), (0, 0, 0)])

    def lies(self, x) -> bool:
        y = self.end(self.its[x], x)
        if self.by.get(x, ("",))[0] == y:
            return False
        if self.leads(y, x) or self.within(x, y):
            raise Refused(x, y)
        self.by[x] = y, self.said[x][1]
        return True

    def layers(self) -> list:
        """What stands in the world, from back to front. Refused where one that lies beside another by name does not stand as
        that does."""
        def off(n):
            v = self.far.get(n)
            return None if v == "fixed" else v

        for x, (y, _) in self.by.items():
            if self.shown(x) and self.shown(y) and off(x) != off(y):
                raise Refused(x, y)
        whose = {n: next((a for a in self.round(n) if off(a) is not None), None) for n in self.leaves()}
        now = [n for n in self.picture() if whose[n] is not None]
        return sorted(now, key=lambda n: -off(whose[n]))

    def round(self, n) -> list:
        return [n, *(self.round(self.home[n]) if self.home[n] else ())]

    def present(self, n) -> bool:
        return self.on(n) if not self.home[n] else self.present(self.home[n])

    def inside(self, n, group) -> bool:
        """Whether `n` is drawn among the parts of `group`."""
        way, to = self.path(n), self.path(group)
        return len(way) > len(to) and way[:len(to)] == to and way[len(to)][0] == 0

    def within(self, n, group) -> bool:
        return bool(self.home[n]) and (self.home[n] == group or self.within(self.home[n], group))

    def leads(self, a, b) -> bool:
        return a == b or bool(self.home[a]) and self.leads(self.home[a], b) or a in self.by and self.leads(self.by[a][0], b)


GROUPS = {"L": "pqr", "M": "sN", "N": "uv"}


def objects():
    """Five shapes, a layer of three and one of a shape and a layer of two, by name; `B` and `R` are only names for two."""
    its = {k: shape(k) for k in "abcdepqrsuv"}
    for k in "NLM":
        its[k] = P.Layer(*(its[m] for m in GROUPS[k]), key=k)
    return its


@pytest.mark.parametrize("seed", range(150))
def test_random_films_against_the_rules(seed, film):
    rng = random.Random(seed)
    its, tops = objects(), list("abcdeLM")
    rng.shuffle(tops)
    first = tops[:rng.randint(4, 7)]
    z = {k: rng.choice((0, 0, 0, 1, -1)) for k in "abcdepquv"}
    for k, v in z.items():
        if v:
            its[k].set_z_index(v)
    now = Picture({"": first, **GROUPS}, z, first)
    now.home.update((k, "") for k in tops)
    s = P.Scene(fps=10)
    named = [k for k in its]  # what the script may name: what was replaced is gone
    events, items, busy, frame, fading = [], [], {}, 0, []  # `fading`: (what, from, to, its opacity there and then)

    def said(n, at, before=False):
        x = rng.choice(named)
        what = rng.choice(("ordered",) * 5 + ("unsaid", "moved"))
        kw, ys = {}, rng.sample([k for k in named if k != x], rng.choice((1, 1, 1, 2)))
        if what == "ordered":
            behind = rng.random() < .5
            kw = {"behind" if behind else "in_front_of": its[ys[0]] if len(ys) == 1 else P.VGroup(*(its[y] for y in ys))}
            event = what, x, ys, behind
        elif what == "moved" and now.home[x] == "" and (before or x not in here or busy.get(x, -1) >= at):
            return
        else:
            event = (what, x, rng.choice(("front", "back"))) if what == "moved" else (what, x)
        words = event[2:] if what == "moved" else ()
        events.append((at, 1, n, *event))
        if before:
            its[x].set_order(*words, **kw)
        elif rng.random() < .5:
            items.append(its[x].animate(run_time=0).set_order(*words, **kw).at(at / 10))
        else:
            items.append(P.Do(its[x].set_order, *words, **kw).at(at / 10))

    here, unseen = set(first), set()  # the frames at which something begins to fade in, which is not drawn yet
    for n in range(rng.randint(0, 3)):
        said(n, 0, before=True)
    s.add(*(its[k] for k in first))
    for n in range(10, 10 + rng.randint(3, 14)):
        frame += rng.choice((0, 1, 1, 2)) or not frame
        x = rng.choice([k for k in named if now.home[k] == ""])
        if rng.random() < .6 or busy.get(x, -1) >= frame:
            said(n, frame)
            continue
        long = rng.randint(1, 3)
        two = [k for k in named if k in here and k not in GROUPS and now.home[k] == "" and busy.get(k, -1) < frame]
        if len(two) > 1 and rng.random() < .4:  # two of them become two others together
            old, new, cross = rng.sample(two, 2), [f"pair{n}0", f"pair{n}1"], rng.random() < .5
            for k, m in zip(old, new):
                its[m], busy[m], now.home[m] = shape(m), frame + long, ""
                named[named.index(k)] = m
            here = here - set(old) | set(new)
            items.append((P.FadeTransform if cross else rng.choice((P.ReplacementTransform, P.TransformMatchingShapes)))(
                P.VGroup(*(its[k] for k in old)), P.VGroup(*(its[k] for k in new)), run_time=long / 10, key=f"pair{n}", rate_func=P.linear).at(frame / 10))
            kind = "cross" if cross else "pair"
            events += [(frame, 1, n, f"{kind}_begins", f"group{n}", new, old), (frame + long, 1, -1, f"{kind}_ends", f"group{n}", new, old)]
            if cross:
                unseen.add(frame)
                fading += [(k, frame, long, *(((1, 0) if k in old else (0, 1)))) for k in (*old, *new)]
            continue
        busy[x] = frame + long
        if x not in here:
            here.add(x)
            fades = rng.random() < .5
            if fades:
                unseen.add(frame)
                fading.append((x, frame, long, 0, 1))
            items.append((P.FadeIn(its[x], run_time=long / 10, rate_func=P.linear) if fades else P.Add(its[x])).at(frame / 10))
            events.append((frame, 1, n, "comes", x))
        elif x in GROUPS or rng.random() < .5:
            here.discard(x)
            items.append(P.FadeOut(its[x], run_time=long / 10, rate_func=P.linear).at(frame / 10))
            fading.append((x, frame, long, 1, 0))
            events.append((frame + long, 0, n, "leaves", x))
        else:
            new = f"{x[0]}{n}"
            its[new] = shape(new)
            here = here - {x} | {new}
            named[named.index(x)] = new
            now.home[new] = ""
            busy[new] = busy[x]
            items.append(P.ReplacementTransform(its[x], its[new], run_time=long / 10, key=new).at(frame / 10))
            events.append((frame, 1, n, "replaces", new, x))
    end = max(e[0] for e in events) + 3 if events else 3
    s.timeline = P.Parallel(P.Wait(end / 10), *items)
    events.sort(key=lambda e: e[:3])
    script = f"{first} {z} {events}"
    left, want = list(events), []
    try:
        for f in range(end):
            now.leave([e[4] for e in left if e[0] == f and e[3] == "leaves"])
            for ends in (True, False):
                for e in [e for e in left if e[0] == f and e[3] != "leaves" and e[3].endswith("_ends") is ends]:
                    getattr(now, e[3])(*e[4:])
                now.begin()
            left = [e for e in left if e[0] > f]
            alpha = {x: a + (b - a) * (f - start) / long for x, start, long, a, b in fading if start <= f < start + long}
            want.append([(x, round(math.prod(alpha.get(n, 1) for n in now.fades(x)), 4)) for x in now.picture()])
    except Refused:
        with pytest.raises(DiagnosticError, match="ORDER_INVALID") if not now.apart else contextlib.suppress(DiagnosticError, NotImplementedError):
            s.to_wire()
        return
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        try:
            got = film(s)
        except NotImplementedError:
            assert now.apart, script
            return
    for f in (frames := [f for f in range(end) if f not in unseen]):
        assert [(k, round(o, 4)) for k, o in got.at(f)] == want[f], f"{f}: {got(f)}, not {' '.join(k for k, _ in want[f])}; {script}"
    f = rng.choice(frames)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        assert [(k, round(o, 4)) for k, o in film(s, at=Fraction(f, 10)).at(f)] == want[f], f"{f} alone {script}"
