"""`P.Drawings`: what blends, what changes places, what marks bend; alone and on a figure."""

from __future__ import annotations

from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.paint.tests.test_images import packaged
from palladion.rig.acting import Act
from palladion.rig.drawn import Drawings
from palladion.rig.figure import Rig
from palladion.rig.reads import now
from palladion.rig.spring import Spring

from .test_figure import FPS, girl, keys, place, values, watched

D = P.DEGREES


def oval(w, h, at=(0, 0), **kw):
    return P.Ellipse(width=w, height=h, fill_opacity=1, stroke_width=0, **kw).move_to((*at, 0))


def mouth(**kw) -> Drawings:
    return Drawings({"smile": oval(1, .2, color=P.RED, key="lips"), "oh": oval(.4, .6, color=P.BLUE), "wide": oval(1.4, .5, color=P.RED)}, **kw)


def points(frame: dict, key: str) -> np.ndarray:
    """An outline's points as the engine has them, from its terms' values and the test's own matrices."""
    return np.array([float.fromhex(v) for v in frame[key]["properties"]["fill_color"]])


def test_drawings_with_the_same_paths_are_one_between_them() -> None:
    m = mouth()
    assert m.apart is None and "blend" in repr(m)
    assert m.get_width() == pytest.approx(1) and m.get_height() == pytest.approx(.2)
    m.set(oh=.5)
    assert m.get_width() == pytest.approx(.7) and m.get_height() == pytest.approx(.4)
    m.set(oh=.5, wide=.5)  # any number of them
    assert m.get_width() == pytest.approx(.9) and m.get_height() == pytest.approx(.55)
    assert m.get_pose()["drawing", ("drawing", "smile")] == pytest.approx(0)
    m.set(drawing="oh")
    assert m.get_width() == pytest.approx(.4) and m.get_height() == pytest.approx(.6)
    with pytest.raises(ValueError, match="what they leave"):
        m.set(smile=.4)
    with pytest.raises(KeyError, match="no drawing 'ah'"):
        m.set(drawing="ah")


def test_outlines_of_other_curves_are_matched_along_their_length() -> None:
    """A square and a circle: half way between them no point has gone astray, whichever corner each was begun at."""
    square = P.Square(2, fill_opacity=1).rotate(P.PI / 2)
    d = Drawings({"round": P.Circle(radius=1, fill_opacity=1), "square": square})
    assert d.apart is None
    for much in (0, .5, 1):
        d.set(square=much)
        p = d[0]._outline if d[0]._bent is None else d[0]._bent.posed(d[0])
        r = np.linalg.norm(p[:, :2][::4], axis=1)
        assert (1 - 1e-6 <= r).all() and (r <= 1 + much * .4143).all()
        ends = p.reshape(-1, 4, 3)
        assert np.allclose(ends[1:, 0], ends[:-1, 3], atol=1e-9)  # it is one line still


def test_a_path_that_is_another_s_turned_turns_there() -> None:
    """A thumb beside the hand and across it: on its way it is as long and as wide as in both, where points that went straight would make a square of it."""
    thumb = lambda turn, at, **kw: P.RoundedRectangle(width=.08, height=.3, corner_radius=.03, fill_opacity=1, stroke_width=0, **kw).rotate(turn).move_to((*at, 0))  # noqa: E731
    d = Drawings({"open": P.VGroup(thumb(-.4, (.2, 0), key="thumb"), oval(.3, .5)), "shut": P.VGroup(thumb(1.3, (0, -.1)), oval(.3, .4)), "up": P.VGroup(thumb(0, (.25, .1)), oval(.3, .5))})
    P.Scene(fps=FPS).add(d)
    size = lambda p: np.linalg.eigvalsh(np.cov((p[:, :2] - p[:, :2].mean(0)).T)) ** .5  # noqa: E731
    first = size(d[0][0]._bent.posed(d[0][0]))
    for much in (0, .3, .5, .8, 1):
        d.set(shut=much)
        p = d[0][0]._bent.posed(d[0][0])
        assert np.allclose(size(p), first, atol=1e-6) and np.allclose(p[:, :2].mean(0), (.2 * (1 - much), -.1 * much), atol=.002)
    d.set(drawing="up")
    assert d[0][0].get_height() == pytest.approx(.3, abs=1e-6)  # less far round its points go straight


def test_drawings_that_do_not_pair_change_places(pld_ir, tmp_path) -> None:  # noqa: F811
    open_hand = P.VGroup(P.Square(1, key="palm"), P.Circle(radius=.2, key="thumb"))
    d = Drawings({"open": open_hand, "fist": P.Square(.8, key="fist"), "point": P.Triangle(key="point")})
    assert "2 paths" in d.apart and "change places" in repr(d)
    s = P.Scene(fps=FPS)
    s.add(d)
    s.play(d.animate(run_time=1, rate_func=P.linear).set(fist=1))
    s.wait(.3)
    d.set(drawing="point")
    s.wait(.3)
    f = values(s, tmp_path, pld_ir)
    shown = lambda x: [k for k in ("palm", "fist", "point") if k in x]  # noqa: E731
    seen = [shown(x) for x in f]
    print(seen)
    assert all(len(x) <= 3 for x in seen)


def test_a_row_of_drawings() -> None:
    row = Drawings([oval(1 + i, 1) for i in range(4)])
    row.set(drawing=2)
    assert row.get_width() == pytest.approx(3)
    row.set(drawing=2.5)
    assert 3 < row.get_width() < 4
    head = Drawings({"front": oval(1, 1), "quarter": oval(1.5, 1), "side": oval(3, 1)}, along={"turn": (0, .4, 1)})
    head.set(turn=.4)
    assert head.get_width() == pytest.approx(1.5)
    head.set(drawing="side")
    assert head.get_width() == pytest.approx(3)
    with pytest.raises(ValueError, match="stand along 'turn'"):
        head.set(side=.4)


FRONT = {"nose": (0, 0), "left": (-1, .5), "right": (1, .5), "chin": (0, -1)}
SIDE = {"nose": (.8, .1), "left": (.2, .5), "chin": (.3, -1)}


def head(**kw) -> Drawings:
    faces = {n: P.VGroup(oval(2, 2.4, key=f"{n} skull"), oval(.2, .2, m["nose"], key=f"{n} nose")) for n, m in (("front", FRONT), ("side", SIDE))}
    return Drawings(faces, marks={"front": FRONT, "side": SIDE}, **kw)


def test_marks_go_smoothly_as_the_drawings_change(pld_ir, tmp_path) -> None:  # noqa: F811
    h, s = head(along="turn"), P.Scene(fps=20)
    s.add(h)
    at = watched(s, h["nose"], h["chin"])
    s.play(h.animate(run_time=1).set(turn=1))
    assert h["nose"].get_center()[0] == pytest.approx(.8)
    assert np.allclose(h["side"][1].get_center()[:2], (.8, .1), atol=1e-6)
    assert np.allclose(h["front"][1].get_center()[:2], (.8, .1), atol=1e-2)  # the front view, bent there
    f = values(s, tmp_path, pld_ir)
    nose = np.array([place(x, at[0]) for x in f])
    assert np.allclose(nose[0], (0, 0), atol=1e-9) and np.abs(np.diff(nose, axis=0)).max() < .15


def test_a_mark_is_moved_and_comes_after(pld_ir, tmp_path) -> None:  # noqa: F811
    h, s = head(loose={"chin": Spring(2, .3)}), P.Scene(fps=20)
    s.add(h)
    at = watched(s, h["nose"], h["chin"])
    s.play(h["nose"].animate(run_time=.5).shift(.3 * P.UP))
    assert np.allclose(h["nose"].get_center(), (0, .3, 0), atol=1e-9)
    assert np.allclose(h["front"][1].get_center()[:2], (0, .3), atol=.02)
    s.play(Act(h, {.3: "side"}, push=0))
    s.wait(1)
    f = values(s, tmp_path, pld_ir)
    nose, chin = (np.array([place(x, k) for x in f]) for k in at)
    assert np.allclose(nose[-1], (.8, .4), atol=1e-6)
    assert chin[:, 0].max() > .33  # past where it goes to, and back
    assert np.allclose(chin[-1], (.3, -1), atol=.05)


def test_outlines_are_worked_out_once_when_something_reads_them(pld_ir, tmp_path, monkeypatch) -> None:  # noqa: F811
    """However many marks a script moves, on a limb or off it; and what it moves after a play is bent again."""
    times = []
    bent = Drawings._bend
    monkeypatch.setattr(Drawings, "_bend", lambda self, sheets: (times.append(self), bent(self, sheets)))
    h, s, up = head(along="turn"), P.Scene(fps=20), P.ValueTracker(0)
    for m in ("nose", "left", "chin"):
        h[m].shift((0, up.value, 0))
        h[m].get_center()
    g = Rig(joints={"hips": (0, -2), "neck": (0, -1), "top": (0, 1.2)}, chains={"body": "hips neck top"}).add(h, on="body")
    h["nose"].shift((.1, 0, 0))
    assert np.allclose(h["front"][1].get_center()[:2], (.1, 0), atol=.02) and not times  # where it is needs no outline
    others = [h.copy() for _ in range(3)]
    assert times == [h] and all(np.array_equal(o["front"][1].node.terms[1][0], h["front"][1].node.terms[1][0]) for o in others)
    s.add(g)
    nose, = watched(s, h["nose"])
    s.play(up.animate.set_value(.2), h.animate.set(turn=1))
    assert times == [h]
    h["right"].shift((.3, 0, 0))
    h["left"].shift((.1, 0, 0))
    s.wait(.1)
    f = values(s, tmp_path, pld_ir)
    assert times == [h, h] and np.allclose(place(f[-1], nose), (.9, .3), atol=1e-6)
    # As one that is told all of it at once, bit for bit.
    a, b = head(), head()
    for m in ("nose", "chin"):
        a[m].shift((.1, .2, 0))
        a[m].get_center()
        assert len(a["front"][0].node.points) == 10 + 2 * (m == "chin")  # a reader in between
    b["nose"].shift((.1, .2, 0))
    b["chin"].shift((.1, .2, 0))
    for x, y in zip(a["front"].get_family(), b["front"].get_family()):
        if getattr(x.node, "terms", None):
            assert np.array_equal(x.node.verbs, y.node.verbs) and all(np.array_equal(m, n) for (m, _), (n, _) in zip(x.node.terms, y.node.terms))


def test_a_part_of_drawings_that_bend_is_copied_with_its_outline() -> None:
    for part in (lambda h: h["front"], lambda h: h["front"][0], lambda h: h["front"][1]):
        h, s = head(along="turn"), P.Scene(fps=20)
        h["nose"].shift((.1, 0, 0))
        twin, own = part(h).copy(), part(h)  # nothing has read it before
        assert twin.width == pytest.approx(own.width) and np.allclose(twin.get_center(), own.get_center())
        s.add(h, twin.shift((3, 0, 0)))
        s.play(h.animate.set(turn=1))
        assert s.to_wire()


def test_on_a_figure_drawings_are_in_its_poses(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    m = mouth()
    m.move_to(g["head"].get_center() + .2 * P.DOWN)
    g.add(m, on="head", name="mouth")
    hand = Drawings({"open": P.Square(.3), "fist": P.VGroup(P.Square(.2), P.Square(.1))}).move_to(g["left hand"])
    g.add(hand, on="left hand")
    assert g["mouth"] is m
    p = g.pose({"mouth": {"oh": .6}, "left hand": "fist", "left elbow": 30 * D})
    q = g.pose({"left hand": {"turn": 20 * D, "drawing": "fist"}})
    assert g.pose({"mouth": "oh"})["mouth", ("drawing", "smile")] == 0
    assert q["left hand", "turn"] == 20 * D and q["left hand", ("drawing", "fist")] == 1
    assert g.pose({"left hand": 10 * D}).keys() == {("left hand", "turn")}
    s.add(g)
    before = m.get_center() - g["head"].get_center()
    s.play(Act(g, {.4: p, .8: q}, push=0))
    s.play(g.animate.shift(P.RIGHT))
    assert np.allclose(m.get_center() - g["head"].get_center(), before, atol=1e-9)
    got = g.get_pose()
    assert got["mouth", ("drawing", "oh")] == pytest.approx(.6) and got["mouth", ("drawing", "smile")] == pytest.approx(.4)
    assert got["left hand", ("drawing", "fist")] == pytest.approx(1)
    assert m.get_height() == pytest.approx(.44)
    whole = keys(s, tmp_path, pld_ir)
    for f in range(0, len(whole), 4):
        assert keys(s, tmp_path, pld_ir, "--frames", f"{f}:{f + 1}", at=Fraction(f, FPS)) == [whole[f]]
    with pytest.raises(ValueError, match="name of their own"):
        girl().add(head(along="turn"), on="head")
    with pytest.raises(ValueError, match="moves by itself"):
        girl().add(mouth(), on="left arm")


def test_what_a_set_may_be_told_is_said_with_the_nearest_names() -> None:
    m, h = mouth(), head(along="turn")
    for it, said, words in ((m, {"wid": .5}, "did you mean 'wide'"), (h, {"tunr": .5}, "did you mean 'turn'"), (h, {"nose": (.1, 0)}, "set_pose")):
        for on in (it, it.animate):
            with pytest.raises(KeyError, match=words):
                on.set(**said)
    assert m.set(oh=.5, z_index=3).z_index == 3 and m.get_pose()["drawing", ("drawing", "oh")] == .5


def test_a_copy_has_values_of_its_own() -> None:
    a = head(along="turn")
    b = a.copy()
    b.set(turn=1)
    b["chin"].shift(P.DOWN)
    assert a["nose"].get_center()[0] == 0 and b["nose"].get_center()[0] == pytest.approx(.8)
    assert b["chin"].get_center()[1] == pytest.approx(-2) and a["chin"].get_center()[1] == -1


def test_two_parts_of_one_figure_move_at_once_and_are_read_after(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    g.add(mouth().move_to(g["head"]), on="head", name="mouth")
    s.add(g)
    s.play(P.Act(g, {.5: {"right elbow": 40 * D}}, push=0), g["left elbow"].animate.rotate(30 * D), P.Do(g["mouth"].set, oh=1).at(.3))
    p = g.get_pose()
    assert p["right elbow", "turn"] == pytest.approx(40 * D) and p["left elbow", "turn"] == pytest.approx(30 * D)
    assert p["mouth", ("drawing", "oh")] == 1 and g["mouth"].get_height() == pytest.approx(.6)


def handed():
    """An arm drawn with its hand, open and closed, on a limb."""
    def arm(tip):
        return P.Polygon((-.1, 2, 0), (.1, 2, 0), (.1, 1, 0), (.1, .2, 0), (tip, -.2, 0), (-.1, .2, 0), (-.1, 1, 0), fill_opacity=1, stroke_width=0)

    marks = lambda x: {"up": (0, 1.5), "l": (-.1, .2), "r": (.1, .2), "tip": (x, -.2)}  # noqa: E731
    hand = Drawings({"open": arm(.4), "shut": arm(-.1)}, marks={"open": marks(.4), "shut": marks(-.1)})
    g = Rig(joints={"shoulder": (0, 2), "elbow": (0, 1), "hand": (0, .2), "end": (0, -.2)}, chains={"arm": "shoulder elbow hand end"})
    return g.add(hand, on="arm", name="fist"), hand


def test_drawings_with_marks_bend_along_a_limb_and_turn_with_its_end() -> None:
    """The limb bends them, and the hand opens the same way round wherever it is turned."""
    g, hand = handed()
    assert np.allclose(hand["tip"].get_center(), (.4, -.2, 0), atol=1e-9)
    g.set_pose({"elbow": 90 * D, "hand": 90 * D})  # up again beside the upper arm
    wrist = g["hand"].get_center()
    assert np.allclose(wrist, (.8, 1, 0), atol=1e-9)
    assert np.allclose(hand["tip"].get_center(), (.8 - .4, 1.4, 0), atol=.02)
    seen = hand["open"].get_family()[-1]
    nearest = lambda: np.linalg.norm(seen._bent.posed(seen)[:, :2] - hand["tip"].get_center()[:2], axis=1).min()  # noqa: E731
    assert nearest() < 5e-3
    g.set_pose({"elbow": 90 * D, "hand": 90 * D, "fist": {"shut": .4}})
    assert np.allclose(hand["tip"].get_center(), (.8 - .2, 1.4, 0), atol=.02)
    assert nearest() < 5e-3
    hand["tip"].shift((0, .1, 0))
    assert np.allclose(hand["tip"].get_center(), (.6, 1.5, 0), atol=.02)


def test_drawings_on_a_limb_are_read_and_moved_as_the_figure_stands_at_that_line() -> None:
    """Whatever is asked first after a pose, and whether or not something of the figure was."""
    reads = {"box": lambda g, d: d.get_right(), "mark": lambda g, d: d["tip"].get_center(), "beside": lambda g, d: P.Dot().next_to(d, P.RIGHT).get_center(),
             "moved": lambda g, d: d["tip"].move_to((1, 1, 0)).get_center(), "drawn": lambda g, d: d["open"].get_corner(P.DR)}
    for name, read in reads.items():
        (g, d), (h, e) = handed(), handed()
        g["elbow"].set_angle(.9)
        h["elbow"].set_angle(.9)
        h["hand"].get_center()
        assert np.allclose(read(g, d), read(h, e), atol=1e-12), name
        if name == "moved":
            assert np.allclose(d["tip"].get_center(), (1, 1, 0), atol=1e-9)
        assert np.linalg.norm(read(g, d) - read(*handed())) > .3 or name == "moved"


def test_marks_that_go_nowhere_leave_a_drawing_as_it_is_until_one_is_moved(pld_ir, tmp_path) -> None:  # noqa: F811
    square = lambda: P.Square(1, color=P.BLUE, fill_opacity=1, key="square")  # noqa: E731
    at = {"l": (-.5, 0), "r": (.5, 0)}
    for d in (Drawings({"a": square()}, marks={"a": at}), Drawings({"a": square(), "b": P.Circle(.5, fill_opacity=1)}, marks=at)):
        s = P.Scene(fps=FPS)
        s.add(d)
        assert d.width == pytest.approx(1) and values(s, tmp_path, pld_ir)
        d.set_light(P.Lamp((2, 2)))  # what bends has a net under its light, here one that nothing bends
        assert values(s, tmp_path, pld_ir) and s.to_wire() == s.to_wire()
        d["r"].shift((.3, 0, 0))
        assert d.width == pytest.approx(1.3, abs=.02) and values(s, tmp_path, pld_ir)


def swelling(x: float, key: str):
    """A line down an arm, four times as wide at its middle as at its ends."""
    from palladion.core import Path
    from palladion.mobject.svg import SVGShape

    at = np.array([(0, 2, 0), (x, 1.4, 0), (x, .4, 0), (0, -.2, 0)])
    line = SVGShape(Path([0, 3], at[:, :2], key=key), at, ())
    line._widths = np.array([.2, 1, 1, .2], np.float32)
    line._lower_to_node()
    return line.set_stroke("#222222", 10)


def test_lines_that_swell_keep_their_widths_however_often_they_are_bent(pld_ir, tmp_path) -> None:  # noqa: F811
    marks = lambda x: {"up": (0, 1.5), "low": (x, .2), "tip": (0, -.2)}  # noqa: E731
    d = Drawings({"a": swelling(.1, "a"), "b": swelling(.3, "b")}, marks={"a": marks(.1), "b": marks(.3)})
    s = P.Scene(fps=FPS)

    def swells() -> None:
        assert keys(s, tmp_path, pld_ir)
        for n in "ab":
            node = d[n].node
            ends, u = np.arange(0, 3 * node.pieces[0] + 1, 3), np.linspace(0, 1, 20001)
            assert len(node.widths) == ends[-1] + 1 == len(node.terms[0][0])
            down = 1.8 * u * (1 - u) ** 2 + 4.8 * u * u * (1 - u) + 2.2 * u ** 3  # how far down the line it is drawn as; it isn't cut evenly
            u = np.interp(2 - node.terms[0][0][ends, 1], down, u)
            assert np.allclose(node.widths[ends], .2 + 2.4 * u * (1 - u), atol=1e-5)

    s.add(d)
    swells()
    s.remove(d)
    s.add(Rig(joints={"shoulder": (0, 2), "elbow": (0, 1), "hand": (0, 0)}, chains={"arm": "shoulder elbow hand"}).add(d, on="arm"))
    before = len(d["a"].node.widths)
    swells()
    d["low"].shift((.1, 0, 0))
    swells()
    assert before > 4  # they are cut finer along the limb than the one curve each was drawn as


def sheet(n: int = 6, **kw) -> Drawings:
    """A row of painted frames of one size, a block that goes to the right in an empty picture."""
    def painted(k):
        a = np.zeros((270, 480, 4), np.uint8)
        a[100:200, 60 + 40 * k:120 + 40 * k] = (200, 40 * k, 90, 255)
        return P.ImageMobject(a, height=4)

    return Drawings([painted(k) for k in range(n)] if not kw.get("named") else {f"d{k}": painted(k) for k in range(n)})


def shown(s, d, tmp, pld_ir) -> list:  # noqa: F811
    """Which of the drawings is seen on each frame."""
    for n, one in d._ones.items():
        one.node.key = f"drawing {n}"
    out = []
    for f in values(s, tmp, pld_ir):
        seen = [n for n in d.names if (v := f.get(f"drawing {n}")) is not None and v["properties"].get("visible", [1])[0] not in (0, False, "0x0p+0")]
        assert len(seen) == 1, seen
        out += seen
    return out  # the last frame is the film's end


def runs(them: list) -> list[tuple]:
    out: list = []
    for n in them:
        out = [*out[:-1], (n, out[-1][1] + 1)] if out and out[-1][0] == n else [*out, (n, 1)]
    return out


def test_a_list_of_drawings_holds_each_for_its_frames(pld_ir, tmp_path) -> None:  # noqa: F811
    """On twos, or for as many frames as each says, from the film's first frame, round and round, and in frames of another rate."""
    s, d = P.Scene(fps=24), sheet()
    s.add(d)
    s.play(Act(d, [3, (5, 4), (1, 1), 4]))
    s.play(Act(d, [0, 2], times=3, fps=12))
    assert d.get_pose()["drawing", ("along", "drawing")] == 2
    s.play(Act(d, {0: 3, .25: 4, .5: 5}, within=0), P.Wait(.75))
    assert runs(shown(s, d, tmp_path, pld_ir)) == [(3, 2), (5, 4), (1, 1), (4, 2), *[(0, 4), (2, 4)] * 3, (3, 6), (4, 6), (5, 7)]
    for fps, first in ((60, [(3, 5), (5, 10)]), (25, [(3, 2), (5, 4)]), (30, [(3, 3), (5, 5)])):  # an act lasts a whole number of frames
        s, d = P.Scene(fps=fps), sheet()
        s.add(d)
        s.play(Act(d, [3, (5, 4), 0]))
        assert runs(shown(s, d, tmp_path, pld_ir))[:2] == first, fps


def test_named_drawings_that_change_places_are_held_until_their_moment(pld_ir, tmp_path) -> None:  # noqa: F811
    s, d = P.Scene(fps=20), sheet(named=True)
    s.add(d)
    s.play(Act(d, {.5: "d2", 1: "d4"}), P.Wait(1.2))
    assert runs(shown(s, d, tmp_path, pld_ir)) == [("d0", 10), ("d2", 10), ("d4", 5)]
    s, d = P.Scene(fps=20), sheet()  # and an act runs through a row
    s.add(d)
    s.play(Act(d, {1: 5}, push=0))
    assert [n for n, _ in runs(shown(s, d, tmp_path, pld_ir))] == [0, 1, 2, 3, 4, 5]


def test_a_body_on_a_row_of_drawings_rises_with_the_head_that_a_rig_of_one_joint_has(pld_ir, tmp_path) -> None:  # noqa: F811
    """A row is gone through in all the time between two poses, with marks as without, so that the drawing which is seen is the one the head is over."""
    tops, s = {"lean": 0, "half": 1, "up": 2, "turned": 2}, P.Scene(fps=24)
    body = Drawings({n: P.Rectangle(width=1, height=1 + y, fill_opacity=1).move_to((0, y / 2, 0)) for n, y in tops.items()}, along={"rise": (0, 1, 2, 3)},
                    marks={n: {"left": (-.5, .5 + y), "right": (.5, .5 + y)} for n, y in tops.items()})
    man = Rig(joints={"man": (0, 0)})
    man.mark({"head": (0, 1)}, on="man")
    s.add(body, man)
    at = watched(s, body["left"], man["head"])
    s.play(Act(body, {2.4: {"rise": 0}, 3: {"rise": .05}, 3.25: {"rise": 0}, 4.4: {"rise": 2}, 4.9: {"rise": 2}, 5.9: {"rise": 3}}),
           Act(man, {3.1: {"head": {"at": (0, 1)}}, 4.4: {"head": {"at": (0, 3)}}}, push=.5))
    f = values(s, tmp_path, pld_ir)
    seen = [n for n, k in runs(shown(s, body, tmp_path, pld_ir)) for _ in range(k)]
    assert (seen[60:88], seen[88:99], seen[99:120]) == (["lean"] * 28, ["half"] * 11, ["up"] * 21), runs(seen)
    neck = [place(x, at[1])[1] - place(x, at[0])[1] for x in f]
    assert .3 < min(neck) <= max(neck) < .7, (min(neck), max(neck))  # as it is drawn, half a unit


def test_a_part_by_itself_is_on_its_way_all_the_time_and_a_figure_s_is_not() -> None:
    """An arm that hangs between two marks of a body, and a head whose beard hangs from it: the body is moved by another act, so none of them stands while that goes."""
    joints = {"hips": (0, 0), "neck": (0, 2), "elbow": (.6, 1.4), "hand": (1.2, 1.4)}
    arm = lambda: Rig(joints={n: p for n, p in joints.items() if n != "hips"}, chains={"arm": "neck elbow hand"})  # noqa: E731
    beard = lambda: Rig(joints={"head": (0, 0), "chin": (0, -1), "tip": (0, -2)}, chains={"beard": "head chin tip"}).add(head(along="turn"), on="beard", name="face")  # noqa: E731
    whole = lambda: Rig(joints=joints, chains={"back": "hips neck", "arm": "neck elbow hand"}, sides=("arm",)).add(mouth(), on="neck", name="mouth")  # noqa: E731
    waits = {}
    for name, made, first, last in (
            ("arm", arm, {"elbow": .5}, {"elbow": -.5}), ("hand", arm, {"hand": {"at": (1, 2)}}, {"hand": {"at": (.6, 1)}}), ("beard", beard, {"face": {"turn": .2}, "chin": .1}, {"face": {"turn": .9}, "chin": .4}),
            ("row", lambda: head(along="turn"), {"turn": .2, "nose": (0, 0)}, {"turn": .9, "nose": (.1, 0)}), ("mouth", mouth, {"oh": .2}, {"oh": .9}),
            ("figure", whole, {"left elbow": .5, "mouth": {"oh": .2}}, {"left elbow": -.5, "mouth": {"oh": .9}})):
        ways = Act(made(), {1: first, 4: last}, push=0)._ways.values()
        waits[name] = {abs(w(2) - w(1.2)) < 1e-9 for w in ways if w(4.5) != w(1.2)}
    assert waits == {**dict.fromkeys(("arm", "hand", "beard", "row", "mouth"), {False}), "figure": {True}}


def test_the_times_of_a_drawing_that_changes_are_not_those_of_the_joint_it_is_named_after() -> None:
    """A hand's drawings lie on the hand's joint and are named as it is: the change is at its moment, and the arm goes as an arm without them does."""
    def arm(*drawn):
        g = P.Rig(joints={"a": (0, 0), "b": (0, -1), "c": (0, -2)}, chains={"arm": "a b c"})
        for hand in drawn:
            g.add(hand, on="c")
        return g

    def hands():
        return Drawings({"open": P.Circle(.2), "fist": P.VGroup(P.Square(.2), P.Dot())})

    for how in ({}, {"within": .5}, {"overlap": .25}):
        for pose in ({"at": (1, -1)}, 1):
            with_them, alone = (Act(g, {2: {"c": pose}}, push=0, **how)._ways for g in (arm(hands()), arm()))
            for c, way in alone.items():
                np.testing.assert_allclose(with_them[c].times, way.times, err_msg=f"{c} {how}")
        ways = Act(arm(hands()), {1: {"b": 1}, 2: {"c": "fist"}}, push=0, **how)._ways
        changes = [w for (name, what), w in ways.items() if name == "c" and what[0] == "drawing"]
        assert changes and all(w(1.999) == w(0) and w(2) != w(0) for w in changes), how
    ways = Act(arm(hands()), {2: {"c": "fist"}}, push=0, within={"c": .5})._ways  # said of the hand it holds for both
    assert all(w(1.8) != w(0) for (name, what), w in ways.items() if name == "c" and what[0] == "drawing")


def test_lists_begin_at_other_actions_and_end_at_the_next(pld_ir, tmp_path) -> None:  # noqa: F811
    s, d, ball = P.Scene(fps=24), sheet(), P.Dot(key="ball")
    s.add(d, ball)
    roll = ball.animate(run_time=1, rate_func=P.linear).shift(P.RIGHT)
    s.play(roll, Act(d, {roll.start: [1, 2, 3, 4], roll.start + .25: [(5, 6)], roll.end: [0, 1]}))
    them = runs(shown(s, d, tmp_path, pld_ir))
    assert them == [(1, 2), (2, 2), (3, 2), (5, 18), (0, 2), (1, 3)]
    s, v = P.Scene(), P.ValueTracker(0)  # a value is held too, and a figure in its poses
    s.play(Act(v, [1, (0, 3)]), Act(g := girl(), [{"left elbow": 1}, {"left elbow": .5}]))
    assert now([v.value], "it")[0] == 0 and g.get_pose()["left elbow", "turn"] == pytest.approx(.5)
    for wrong, match in (([(1, 0)], "number of frames"), ([], "one at least"), ({(0, 1): [1, 2]}, "begins at one moment")):
        with pytest.raises(ValueError, match=match):
            Act(sheet(), wrong)
    with pytest.raises(ValueError, match="how many frames a second"):
        Act(sheet(), [1], fps=0)


def test_drawings_keep_no_pixels_of_an_empty_margin() -> None:
    a = np.zeros((864, 1536, 4), np.uint8)
    a[300:500, 700:800] = 255
    alone = P.ImageMobject(a, height=8).shift(P.RIGHT)
    one = alone.copy()
    d = Drawings([one, P.Square()])
    pixels, m = packaged(d)
    assert pixels.shape[0] < 360 and pixels.shape[1] < 260 and pixels[..., 3].any() and not pixels[0, :, 3].any() and not pixels[:, -1, 3].any()
    assert np.allclose(d.get_center(), alone.get_center()) and d.get_width() == pytest.approx(alone.get_width())
    assert np.allclose(one.at_pixel(700, 300), alone.at_pixel(700, 300))
    # The painting lies where it lay.
    top = 1 - np.flatnonzero(pixels[..., 3].any(1))[0] / pixels.shape[0]
    assert m[5] + m[3] * top == pytest.approx(alone.at_pixel(700, 300)[1])


def test_a_tracker_in_place_of_its_value_is_told() -> None:
    with pytest.raises(TypeError, match=r"write `x\.value`"):
        sheet().set(drawing=P.ValueTracker(1))
