"""What a drawing has as one view of a head, beside itself: made from the finished head, thrown away with it, and never written into the drawing (`rig.view`)."""

from __future__ import annotations

import hashlib
import math

import numpy as np
import pytest

import palladion as P
from palladion.core import LinearPath
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.ir import schema_fb as fb
from palladion.rig.parts import all_along
from palladion.rig.reads import now

from .as_it_was import NEAR, sums
from .test_builds import HAIR, SWAY, flat, painted
from .test_figure import values
from .test_meets import outline, within
from .test_turnaround import skull, view

# -- one drawing -----------------------------------------------------------------------------------------------------------------------------------------------------------

#: Heads of one drawing, as an author makes them, in a text of its own: a package says at which line each thing was made.
ONE = '''
import math
import numpy as np
import palladion as P

EYES = {"right": ((-.35, .1), (.36, .3)), "left": ((.35, .1), (.36, .3))}
BROWS = {s: [(k * x, y) for x, y in ((-.62, .36), (-.48, .46), (-.32, .5), (-.22, .48), (-.14, .44))] for s, k in (("right", 1), ("left", -1))}
skull = lambda **kw: P.Ellipse(width=2, height=2.6, fill_color="#eab38a", fill_opacity=1, stroke_width=0, **kw)
cap = lambda: P.Polygon(*((r * w * math.cos(a), r * h * math.sin(a), 0) for r, w, h, s in ((1, 1.2, 1.5, 1), (1, .84, .96, -1)) for a in np.linspace(.1, math.pi - .1, 24)[::s]), fill_color="#5a3020", fill_opacity=1, stroke_width=0)
lined = lambda: P.VMobject(fill_color="#eab38a", fill_opacity=1, stroke_width=3).set_points_smoothly([(math.cos(a) * (1.12 if abs(a) < .2 else 1), 1.3 * math.sin(a), 0) for a in np.linspace(0, 2 * math.pi, 41)])
front = lambda *more, art=skull, **kw: P.Face(art(), *more, eyes=EYES, brows=BROWS, mouth=[(-.2, -.45), (0, -.48), (.2, -.45)], view=0, **kw)
side = lambda: P.Face(lined(), eyes={"right": ((.72, .1), (.09, .3))}, brows={"right": [(.56, .36), (.62, .46), (.70, .5), (.76, .48), (.80, .44)]}, mouth=[(.62, -.45), (.70, -.48), (.80, -.46)], view=1.57)
coat = lambda: P.Polygon((-.3, -.7, 0), (-.3, -1.6, 0), (-1.6, -2, 0), (-1.6, -2.8, 0), (1.6, -2.8, 0), (1.6, -2, 0), (.3, -1.6, 0), (.3, -.7, 0), fill_color="#c08058", fill_opacity=1, stroke_width=0)


def quarter():
    return P.Face(skull(), eyes={s: ((x + .3, y), (w * .9, h)) for s, ((x, y), (w, h)) in EYES.items()}, brows={s: [(x + .3, y) for x, y in b] for s, b in BROWS.items()}, mouth=[(.1, -.45), (.3, -.48), (.48, -.45)], view=.4)


HEADS = {"front": front, "quarter": quarter, "side": side, "hair": lambda: front().add(cap(), over=1.3, loose=P.Spring(2.4, .3)), "coat": lambda: front(coat(), collar=(0, -1.45)),
         "alight": lambda: front().set_light(P.Lamp((3, 2)), P.Lamp(direction=(-1, 1, .5), strength=.4)),
         "behind": lambda: P.Face(skull(), round=((0, 0), 2, 2.6), view=3.14)}


def film(kind, of_views):
    f, s = HEADS[kind](), P.Scene(fps=20)
    h = P.Head(f, mirrored=False) if of_views else f
    s.add(h)
    s.play(h.animate(run_time=.3).set("happy", turn=h.get_pose()["face", ("number", "turn")] + .2, mouth={"oh": .6}))
    return s, h
'''

#: Of each what it had before a drawing was anything beside itself (46bbd6e9cd; as many bytes as f89c9b0649 gave a `Face`), as a `Face` and as a `Head` of that alone: how many bytes, a digest of what
#: draws it, and all numbers of that (`said`, `as_it_was.sums`).
WAS = {
    ("front", False): (123640, "69a67bed84b2983f55e800f82b9ea29e", (18318, (77.96966, -102.35747, -22.37507, 51.16741, 38.67609, -6.24179))),
    ("front", True): (128504, "80aff368084208b2ef7f55fcc4f215fb", (18318, (77.96966, -102.35747, -22.37507, 51.16741, 38.67609, -6.24179))),
    ("quarter", False): (124472, "69a67bed84b2983f55e800f82b9ea29e", (18363, (100.80211, -7.99014, 73.53975, -27.87606, -12.88353, -139.62697))),
    ("quarter", True): (129464, "80aff368084208b2ef7f55fcc4f215fb", (18363, (100.95802, -7.99055, 73.54016, -27.87565, -12.72844, -139.47188))),
    ("side", False): (83640, "a831a4bb78dfe5d786897d7f8e1391b5", (11583, (0.33084, 61.39767, -99.87575, -29.82275, -37.25252, 12.1225))),
    ("side", True): (88120, "a82cb4bb71be91b18ed3aae42c685800", (11583, (0.33084, 61.39767, -99.87575, -29.82275, -37.25252, 12.1225))),
    ("hair", False): (163832, "d51773ddfa75c45d29f4e23120c011aa", (22575, (65.70204, -67.37183, 6.57443, 5.11075, -8.61444, 90.74813))),
    ("hair", True): (169592, "508f020c82dccfaeb0bbe1d58b36a689", (22575, (65.70204, -67.37183, 6.57443, 5.11075, -8.61444, 90.74813))),
    ("coat", False): (159160, "b0841ebcbd07f7c49963477168cabc01", (25110, (86.76823, -22.78627, -46.06915, 156.62183, 78.91462, -43.34842))),
    ("coat", True): (163576, "e62109d31f3f44ef65e72125979a14d7", (25110, (86.76823, -22.78627, -46.06915, 156.62183, 78.91462, -43.34842))),
    ("alight", False): (2040684, "69a67bed84b2983f55e800f82b9ea29e", (18318, (77.96966, -102.35747, -22.37507, 51.16741, 38.67609, -6.24179))),
    ("alight", True): (2045548, "80aff368084208b2ef7f55fcc4f215fb", (18318, (77.96966, -102.35747, -22.37507, 51.16741, 38.67609, -6.24179))),
    ("behind", False): (11128, "0aac85809855dd7e3ab60132e1349849", (777, (31.75244, -1.35343, 0.74856, 36.77379, -4.78719, 28.26533))),
    ("behind", True): (12536, "ddb5263e68370ffc937de5deb18595d2", (777, (31.75244, -1.35343, 0.74856, 36.77379, -4.78719, 28.26533)))}


def film(kind: str, of_views: bool) -> tuple:
    names = {"__name__": "film"}
    exec(compile(ONE, "film.py", "exec"), names)
    return names["film"](kind, of_views)


def said(top) -> tuple[str, list]:
    """What draws it: a digest of the kinds of its nodes and of their verbs and pieces, and the numbers."""
    out, stack, numbers = hashlib.md5(), [top.node], []
    while stack:
        n = stack.pop()
        stack += n.children
        out.update(f"{type(n).__name__} {len(n.children)} {getattr(n, 'blend', None)!r} {getattr(n, 'isolate', None)!r}".encode())
        if terms := n.__dict__.get("terms"):
            out.update(np.asarray(n.verbs, np.uint8).tobytes() + np.asarray(n.pieces, np.uint32).tobytes())
            for m, by in terms:
                numbers += [np.asarray(m, float), np.asarray(now([1.0 * v for v in by], "a head"), float)]
    return out.hexdigest(), numbers


def told(top) -> str:
    """That as one digest, its numbers to a millionth, to lay beside another of the same machine."""
    what, numbers = said(top)
    return hashlib.md5(what.encode() + b"".join((np.round(v, 6) + 0.0).tobytes() for v in numbers)).hexdigest()


@pytest.mark.parametrize("of_views", [False, True])
@pytest.mark.parametrize("kind", ["front", "quarter", "side", "hair", "coat", "alight", "behind"])
def test_one_drawing_is_drawn_as_it_was(kind, of_views) -> None:
    s, h = film(kind, of_views)
    package, (size, says, (many, all_of)) = s.to_wire(), WAS[kind, of_views]
    what, numbers = said(h)
    assert (what, sums(numbers)) == (says, (many, pytest.approx(all_of, abs=NEAR))), (what, sums(numbers))
    assert len(package) == pytest.approx(size, rel=.005, abs=256)  # numbers that are alike are written once, and how many are is another on another machine


# -- whatever it was in before ---------------------------------------------------------------------------------------------------------------------------------------------


def tuft(x: float, y: float = 1.35, **kw):
    """A lock of its own, whose root is on the head."""
    return P.Polygon((x - .16, y - .3, 0), (x + .16, y - .3, 0), (x + .3, y + .5, 0), **{"fill_color": "#5a3020", "fill_opacity": 1, "stroke_width": 0} | kw)


def dots(*at) -> P.VGroup:
    return P.VGroup(*(P.Circle(.07, fill_color="#c06040", fill_opacity=1, stroke_width=0).move_to((x, y, 0)) for x, y in at))


#: Fronts that have all that a view is besides its drawing: a line that the lips of a profile cut, a lock that goes where the next has none, parts that go to their like.
FRONTS = {"plain": lambda: view(0),
          "lined": lambda: view(0, P.Ellipse(width=1.9, height=2.5, fill_color="#eab38a", fill_opacity=1, stroke_width=4)),
          "locks and dots": lambda: view(0, dots((-.5, -.3), (.5, -.3))).add(HAIR["cap"](), tuft(-.5), tuft(.4), over=1.3, loose=SWAY)}
SIDES = {.6: lambda: view(.6).add(HAIR["cap"](), over=1.3, loose=SWAY), 1.57: lambda: view(1.57).add(HAIR["cap"](), over=1.3, loose=SWAY)}
#: What becomes of a front before it is put into a head.
WAYS = {"a copy": lambda f: f.copy(),
        "a copy of one that is in a head": lambda f: P.Head(f, view(.6)).views[0].copy(),
        "out of one that ends before open lips": lambda f: P.Head(f, SIDES[1.57]()).views[0].copy(),
        "out of a head that acts": lambda f: P.Head(f, SIDES[.6](), SIDES[1.57]()).set("laughing", turn=.25).views[0].copy(),
        "out of the copy of a head": lambda f: P.Head(f, SIDES[1.57]()).copy().views[0].copy(),
        "out of two heads": lambda f: P.Head(P.Head(f, view(.6)).views[0].copy(), SIDES[1.57]()).views[0].copy()}


def nodes(top) -> list:
    out, stack = [], [top.node]
    while stack:
        out.append(n := stack.pop())
        stack += n.children
    return out


def fits(top) -> None:
    """Every matrix of an outline has a row for each of its points."""
    for n in (n for n in nodes(top) if isinstance(n, LinearPath)):
        points = sum({fb.PathVerb.MoveTo: 1, fb.PathVerb.CubicTo: 3}.get(v, 0) for v in n.verbs)
        assert {len(m) for m, _ in n.terms} == {points}


@pytest.mark.parametrize("way", WAYS)
@pytest.mark.parametrize("kind", FRONTS)
def test_a_view_that_comes_out_of_a_head_is_as_it_was_drawn(kind, way) -> None:
    new, again = FRONTS[kind](), WAYS[way](FRONTS[kind]())
    for f in (new, again):
        f.set("laughing" if way == "out of a head that acts" else "calm")._settle()
    assert told(again) == told(new) and len(again.trackers) == len(new.trackers) and again._as is None
    assert [n.base("visible") is True for n in nodes(again)] == [n.base("visible") is True for n in nodes(new)]  # a lock that went is there again
    assert (again._skin._clip is None) == (new._skin._clip is None)
    s = P.Scene()
    s.add(again)
    s.play(again.animate(run_time=.2).set("happy", turn=.2))
    s.to_wire()


def test_what_a_head_does_not_show_of_a_view_is_painted_with_the_rest() -> None:
    """A face seen from the side alone has a line along its upper lip, which in a head that of the skin is there for."""
    h = P.Head(view(0), view(1.57)).set_color("#3060c0")
    assert h.views[1]["upper lip's edge"].visible is False
    alone = h.views[1].copy()
    assert alone["upper lip's edge"].visible is True
    for of in ("fill_color", "fill_opacity"):
        assert alone["upper lip's edge"].node.base(of) == alone["upper lip"].node.base(of)


@pytest.mark.parametrize("mirrored", [True, False])
@pytest.mark.parametrize("way", WAYS)
@pytest.mark.parametrize("kind", ["plain", "locks and dots"])
def test_a_head_is_one_whatever_its_views_were_in_before(kind, way, mirrored) -> None:
    made = lambda front: P.Head(front, SIDES[.6](), SIDES[1.57](), mirrored=mirrored).set("laughing", turn=.4)  # noqa: E731
    new, again = made(FRONTS[kind]()), made(WAYS[way](FRONTS[kind]()))
    for h in (new, again):
        h._settle()
        fits(h)
    if way == "out of a head that acts":  # it is copied as it stands there, and does what the new head does from then on
        again.set("laughing", turn=.4)._settle()
    assert told(again) == told(new)


@pytest.mark.parametrize("first", [True, False])
def test_copies_of_one_front_in_two_heads_have_each_their_own_outlines(first) -> None:
    """One of the heads has a profile on one side of it, and one on both: the front ends before open lips there on one side, and here on two."""
    f = FRONTS["lined"]()
    fronts = f.copy(), f.copy()
    heads = {mirrored: P.Head(front, SIDES[1.57](), mirrored=mirrored).set("laughing", turn=.7) for front, mirrored in zip(fronts, (first, not first))}
    for mirrored, h in heads.items():
        h._settle()
        fits(h)
        assert len(h.views[0]._as.endings) == 1 + mirrored
        new = P.Head(FRONTS["lined"](), SIDES[1.57](), mirrored=mirrored).set("laughing", turn=.7)
        new._settle()
        assert told(h) == told(new)
    twin = heads[True].copy()
    fits(twin)
    assert told(twin) == told(heads[True]) and all(v._as.head() is twin and v._as.face is v for v in twin.views)


# -- on the way to the next ------------------------------------------------------------------------------------------------------------------------------------------------


def lies(path) -> np.ndarray:
    """Places all along a path as its terms draw it, in its own coordinates."""
    n = path.node
    return all_along(n.verbs, sum(np.asarray(m, float) @ now([1.0 * v for v in by], "a head").reshape(-1, 2) for m, by in n.terms))


def flat_(p: np.ndarray) -> bool:
    """Whether nothing is in it: it is a line, or a point."""
    return bool(np.linalg.svd(p - p.mean(0), compute_uv=False)[1] < 1e-6 * math.sqrt(len(p)))


@pytest.mark.parametrize("bare", [(), (0,), (1,), (0, 1)])
def test_what_one_view_alone_has_is_gone_where_the_next_comes_with_a_skin_or_without(bare) -> None:
    """The eye and the brow on the far side, which a view from the side doesn't show. `bare`: which of the two is of features alone."""
    views = [view(.6), view(1.25)]
    for k in bare:
        views[k].remove(*views[k]._skin)
    h = P.Head(*views, mirrored=False).set("happy")
    (at, i, j), = h._met
    h.set(turn=at)._settle()
    a, b = h.views[i], h.views[j]
    for part in ("eye white", "eye iris", "brow"):
        assert flat_(lies(a[f"left {part}"])), part
        assert not flat_(lies(a[f"right {part}"])) and not flat_(lies(b[f"right {part}"]))
    h.set(turn=.6)._settle()
    assert not flat_(lies(a["left eye white"]))


@pytest.mark.parametrize("has", [0, 1])
def test_a_mouth_that_one_view_alone_has_is_shut_where_the_next_comes(has) -> None:
    views = [view(a) for a in (0, .6)]
    for v in views:
        v.remove(*v._skin)
    from .test_head import PLACES

    dumb = P.Face(eyes=PLACES["eyes"], brows=PLACES["brows"], round=((0, 0), 2, 2.6), view=(0, .6)[1 - has])
    views[1 - has] = dumb
    h = P.Head(*views, mirrored=False).set(mouth={"oh": 1})
    (at, i, j), = h._met
    h.set(turn=at)._settle()
    assert flat_(lies(h.views[has]["mouth inside"]))


def read(path) -> np.ndarray:
    return all_along([v for _ in range(len(path._pts) // 4) for v in (fb.PathVerb.MoveTo, fb.PathVerb.CubicTo)], path._bent.posed(path)[:, :2])


def off(places: np.ndarray, line: np.ndarray) -> float:
    """How far the farthest of the places is from a line through places."""
    a, way = line[:-1], np.diff(line, axis=0)
    along = np.clip(((places[:, None] - a) * way).sum(2) / np.maximum((way ** 2).sum(1), 1e-18), 0, 1)
    return float(np.linalg.norm(places[:, None] - a - along[..., None] * way, axis=2).min(1).max())


@pytest.mark.parametrize("face", ["calm", "laughing"])
def test_a_script_reads_what_is_drawn(face) -> None:
    """At a change and before it: a part that goes to its like in the next view, an ear that goes behind the cheek, a lock that goes back to its root, eyes and lips."""
    ears = lambda *x: [P.Ellipse(width=.4, height=.6, fill_color="#eab38a", fill_opacity=1, stroke_width=0).move_to((a, 0, 0)) for a in x]  # noqa: E731
    front = view(0, *ears(-1, 1), skull(), dots((-.5, -.3), (.5, -.3))).add(HAIR["cap"](), tuft(-.5), tuft(.4), over=1.3, loose=SWAY)
    quarter = view(.6, *ears(-.85), skull(), dots((-.1, -.35), (.72, -.35))).add(HAIR["cap"](), tuft(-.3), over=1.3, loose=SWAY)
    h = P.Head(front, quarter, SIDES[1.57]()).set(face)
    seen = 0
    for at, i, j in h._met:
        for turn in (at - .15, at, at + .05):
            h.set(turn=turn)._settle()
            for v in (h.views[i], h.views[j]):
                for path in (p for p in v.get_family() if p.node is not None and getattr(p, "_bent", None) is not None):
                    drawn, has = lies(path), read(path)
                    size = float(np.ptp(outline(path), axis=0).max())
                    if size < .8:  # of what is larger a curve is drawn in many pieces, and has four points to be read by
                        seen += 1
                        middle = lambda p: (p.min(0) + p.max(0)) / 2  # noqa: E731
                        assert np.abs(middle(drawn) - middle(has)).max() < 2e-3 and off(has, drawn) < .01, (turn, path)  # of a head 2 wide
    assert seen > 300
    a, b = P.Head(view(0, dots((-.5, -.3), (.5, -.3))), view(.6, dots((-.1, -.35), (.72, -.35)))).set(turn=.3).views[:2]
    one, other = (np.array([d.get_center()[:2] for d in v._skin[1]]) for v in (a, b))
    assert np.allclose(one, other, atol=2e-3)  # each dot is where the other's like is


def test_a_head_is_as_wide_and_stands_where_its_views_do() -> None:
    """Its mirrored views too, and the line round a skin that open lips cut, which is far out while they are closed."""
    lined = P.Ellipse(width=2.1, height=2.7, fill_color="#eab38a", fill_opacity=1, stroke_width=4)
    h = P.Head(view(.6, lined), view(1.57))
    assert len(h.views) == 4 and sum(p[4] == "along the lips" for v in h.views for p in v._as.pieces["mouth"]) == 2
    for face in ("calm", "laughing"):
        h.set(face)
        assert abs(h.get_center()[0]) < .1 and h.width < 2.6
        for v in h.views:
            assert abs(v.get_center()[0]) < .5 and v.width < 2.6


def test_a_slow_turn_that_begins_in_a_change_goes_as_one_that_comes_to_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """The view that shows is held until the head is well past the middle, and the first frame is one of the head's frames as the others are."""
    def shown(waits: int) -> list:
        h, s = P.Head(view(0), view(.6), mirrored=False), P.Scene(fps=20)
        for o in h:
            o.node.key = f"view {h.views.index(o[0])}"
        s.add(h.set(turn=.299))
        if waits:
            s.wait(waits / 20)
        s.play(h.animate(run_time=.1, rate_func=P.linear).set(turn=.301))
        s.wait(.3)
        number = lambda v: float.fromhex(v) if isinstance(v, str) else float(v)  # noqa: E731
        much = lambda p: number(p.get("layer_opacity", [1])[0]) * bool(number(p.get("visible", [1])[0]))  # noqa: E731
        return [tuple(much(f[f"view {k}"]["properties"]) for k in (0, 1)) for f in values(s, tmp_path, pld_ir)]

    at_once, later = shown(0), shown(5)
    assert set(at_once) == set(later) == {(1, 0)}


@pytest.mark.parametrize("pose", [{}, {"nod": .3}, {"nod": -.3, "tilt": .25}])
def test_what_both_views_draw_by_itself_is_one_where_they_change_however_the_head_is_held(pose) -> None:
    made = lambda turn, at, locks: view(turn, dots(*at)).add(HAIR["cap"](), *map(tuft, locks), over=1.3, loose=SWAY)  # noqa: E731
    h = P.Head(made(0, ((-.5, -.3), (.5, -.3)), (-.5, .4)), made(.6, ((-.1, -.35), (.72, -.35)), (-.2, .6)), mirrored=False)
    h.set(turn=h._met[0][0], **pose)._settle()
    for of in (lambda v: v._skin[1], lambda v: v._front[1:]):
        for one, other in zip(*(of(v) for v in h.views), strict=True):
            assert max(off(lies(one), lies(other)), off(lies(other), lies(one))) < .01


@pytest.mark.parametrize("pose", [{}, {"face": "laughing"}, {"face": "laughing", "nod": .25, "tilt": .2}])
@pytest.mark.parametrize("turns", [(.4, 1.0), (.8, 1.57), (1.57, 2.36), (2.36, math.pi)])
def test_what_is_small_and_lies_far_from_where_it_is_drawn_is_one_where_two_views_change(turns, pose) -> None:
    """A ring under an ear, the petals of a flower behind it, each of which stays that petal, and a dot on the cheek, where the skin goes far and the jaw turns."""
    def made(turn: float) -> P.Face:
        ear, cheek = -.95 * math.cos(turn), .95 * math.sin(turn - .6)
        ball = lambda x, y, r, colour: P.Circle(r, fill_color=colour, fill_opacity=1, stroke_width=0).move_to((x, y, 0))  # noqa: E731
        petals = [ball(ear + .09 * math.cos(a), .42 + .09 * math.sin(a), .05, "#e8e0f0") for a in (0, 2.1, 4.2)]
        ear_ = P.Ellipse(width=.3, height=.5, fill_color="#eab38a", fill_opacity=1, stroke_width=0).move_to((ear, 0, 0))
        return view(turn, ear_, ball(ear, -.36, .05, "#f2b63c"), *petals, *([ball(cheek, -.3, .06, "#c04040")] if max(turns) < 1.6 else []))

    h = P.Head(*map(made, turns), mirrored=False)
    face = pose.get("face", "calm")
    h.set(face, turn=h._met[0][0], **{k: v for k, v in pose.items() if k != "face"})._settle()
    a, b = ([p for p in v._skin[1:] if np.ptp(outline(p), axis=0).max() < .3] for v in h.views)
    assert len(a) >= 4 and len(a) == len(b)
    for one, other in zip(a, b, strict=True):
        assert max(off(lies(one), lies(other)), off(lies(other), lies(one))) < .01


#: A lock that hangs before a head drawn from one side alone, by what it is drawn as and whether other hair is there.
LOCKS = {"drawn": lambda: [tuft(.55)], "drawn, of a line": lambda: [tuft(.55, fill_opacity=0, stroke_width=4, stroke_color="#5a3020")],
         "painted": lambda: [painted(tuft(.55), size=(1.2, 1.2), at=(.6, 1.4))],
         "painted thin": lambda: [P.ImageMobject(np.full((12, 20, 4), (90, 48, 32, 95), np.uint8), height=.6).move_to((.55, 1.5, 0))], "a strand": lambda: [flat([(.5, 1.1), (.503, 1.1), (.703, 1.9), (.7, 1.9)], "#5a3020")],
         "two": lambda: [tuft(-.5), tuft(.55)], "beside the head": lambda: [flat([(1.0, .2), (1.35, .3), (1.3, -.9), (1.05, -.5)], "#5a3020")]}


def hair(v) -> list:
    return [p for p in v._front.get_family() if getattr(p, "_bent", None) is not None]


@pytest.mark.parametrize("pose", [{}, {"nod": .3}, {"nod": -.3, "tilt": .25}])
@pytest.mark.parametrize("on", [0, 1])
@pytest.mark.parametrize("lock", LOCKS)
def test_a_lock_that_one_view_alone_has_is_within_the_head_where_the_next_comes(lock, on, pose) -> None:
    """The next has no hair at all, so what stood out would be off the head at once, however that is held."""
    made = lambda k, *hair: view((0, .6)[k]).add(*hair, over=1.25, loose=SWAY) if hair else view((0, .6)[k])  # noqa: E731
    h = P.Head(*(made(k, *LOCKS[lock]()) if k == on else made(k) for k in (0, 1)), mirrored=False)
    (at, *_), = h._met
    v, other = h.views[on], h.views[1 - on]
    for turn in (at, at + .02 * (1, -1)[on]):
        h.set(turn=turn, **pose)._settle()
        for path in hair(v):
            if now([path.node.base("visible")], "a lock")[0]:
                assert np.mean(within(lies(path), lies(other._skin[0]))) > .9, turn
    h.set(turn=(0, .6)[on], nod=0, tilt=0)._settle()
    for path, drawn in zip(hair(v), hair(made(on, *LOCKS[lock]())), strict=True):
        assert np.allclose(lies(path).max(0), lies(drawn).max(0), atol=1e-6) and now([path.node.base("visible")], "a lock")[0]
