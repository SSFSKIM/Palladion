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

#: Of each what it has since a head of one drawing is a view as well (plan, D20), as a `Face` and as a `Head` of that alone: how many bytes, a digest of what draws it, and all numbers of that
#: (`said`, `as_it_was.sums`). A change that is not about heads leaves them; one that makes them better writes them anew, and says how large they get.
WAS = {
    ("front", False): (123512, "b84080ab2aec502854d25586492722f3", (18066, (12.948371, -103.414622, 49.626803, 29.738294, -25.026648, -12.201676))),
    ("front", True): (127992, "63c5ff76849ff5fc0d830dad73181ce5", (18066, (12.948371, -103.414622, 49.626803, 29.738294, -25.026648, -12.201676))),
    ("quarter", False): (128888, "a6a78336fe6ea5ecd20a6ea2be9cb220", (18522, (56.179404, -55.936186, -1.997548, -14.213921, -18.735944, 30.387256))),
    ("quarter", True): (133560, "04ddfefb895af70c86830ba59b73fccb", (18522, (56.335318, -55.858435, -1.92062, -14.291672, -18.736355, 30.542347))),
    ("side", False): (93432, "596e2e709e5341e6a9f71e05a1c2d357", (12441, (-10.336443, -178.99533, -4.095946, -63.930888, 77.656001, 0.720524))),
    ("side", True): (97656, "6c53d3b84dc1d6c0af6e6529f395a000", (12441, (-10.336443, -178.99533, -4.095946, -63.930888, 77.656001, 0.720524))),
    ("hair", False): (179704, "333c17d58d20b5ca1e2f7fdf5458f435", (25230, (99.354614, 30.267427, 19.559019, 58.278219, 63.132262, 111.853882))),
    ("hair", True): (185144, "554a2329afdf4ef354bbe5a22480cf62", (25230, (99.354614, 30.267427, 19.559019, 58.278219, 63.132262, 111.853882))),
    ("coat", False): (141176, "68c06e0db943f13431b958bdb2962ea6", (20700, (138.723942, 56.46067, 34.383759, 107.094799, 85.83737, -0.224365))),
    ("coat", True): (145272, "6301dbeb30a5f39723102258a1dd0368", (20700, (138.723942, 56.46067, 34.383759, 107.094799, 85.83737, -0.224365))),
    ("alight", False): (2059872, "b84080ab2aec502854d25586492722f3", (18066, (12.948371, -103.414622, 49.626803, 29.738294, -25.026648, -12.201676))),
    ("alight", True): (2064352, "63c5ff76849ff5fc0d830dad73181ce5", (18066, (12.948371, -103.414622, 49.626803, 29.738294, -25.026648, -12.201676))),
    ("behind", False): (9208, "4eba69f74c2261f2949cd7d7bef05cd4", (399, (-13.906972, 30.095834, -19.795076, -14.189457, 2.624974, -24.735738))),
    ("behind", True): (10616, "68b25657a1a251e2c173fd6d108833f2", (399, (-13.906972, 30.095834, -19.795076, -14.189457, 2.624974, -24.735738)))}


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


PI, COLOUR = math.pi, {"fill_color": "#5a3020", "fill_opacity": 1, "stroke_width": 0}


def cap() -> P.Polygon:
    """Hair close about a head: a little of it past the head's edge, and its own edge on the forehead."""
    return P.Polygon(*((x * math.cos(a), y * math.sin(a), 0) for x, y, way in ((1.03, 1.36, 1), (.84, .96, -1)) for a in np.linspace(.1, PI - .1, 24)[::way]), **COLOUR)


def widest(path, up: float, out: int, least: bool = False) -> float:
    """How far to the side `out` a path goes at a height, or begins there."""
    p = lies(path)
    x = out * p[(np.abs(p[:, 1] - up) < .06) & (out * p[:, 0] > .3), 0]
    return float(x.min() if least else x.max())


@pytest.mark.parametrize("by", [-.42, .3, .42])
def test_the_far_cheek_of_one_drawing_goes_in_with_its_turn(by) -> None:
    """It went out instead, by a fiftieth of the head's width, for the form was as deep at its edge as within it."""
    f = view(0)
    f.set(turn=by)._settle()
    skin, far = f._art[f._on_skin][0][0], int(math.copysign(1, by))
    assert all(widest(skin, y, way) == pytest.approx(math.sqrt(1 - (y / 1.3) ** 2) * math.cos(by), abs=.02) for y in (-.4, 0, .4) for way in (far, -far))


@pytest.mark.parametrize("by", [-.42, .42])
def test_a_wide_brow_ends_before_the_far_edge(by) -> None:
    brows = {s: [(k * x, y) for x, y in ((-.88, .30), (-.70, .44), (-.45, .5), (-.28, .48), (-.14, .44))] for s, k in (("right", 1), ("left", -1))}
    f = P.Face(skull(), eyes={"right": ((-.35, .1), (.36, .3)), "left": ((.35, .1), (.36, .3))}, brows=brows, mouth=[(-.2, -.45), (0, -.48), (.2, -.45)], view=0)
    f.set(turn=by)._settle()
    assert within(lies(f["left brow" if by > 0 else "right brow"]), lies(f._art[f._on_skin][0][0])).all()


@pytest.mark.parametrize("by", [-.42, .3, .42])
def test_a_head_goes_with_the_hair_over_its_edge(by) -> None:
    """Of the skull nothing comes out from under it on the one side, and nothing is seen between the two on the other."""
    f = view(0).add(hair := cap(), over=1.3)
    f.set(turn=by)._settle()
    skin, far = f._art[f._on_skin][0][0], int(math.copysign(1, by))
    assert all(widest(skin, y, far) > widest(hair, y, far, least=True) for y in np.linspace(.3, .7, 5))
    assert all(widest(skin, y, -far) < widest(hair, y, -far) for y in np.linspace(.5, .7, 5))


@pytest.mark.parametrize("by", [-.3, 0, .3])
def test_an_open_mouth_hangs_straight_down_in_three_quarters(by) -> None:
    """Its lower lip went in round the form as the chin under it does, and the tongue out over the jaw."""
    f = view(.7)
    f.set("laughing", turn=.7 + by)._settle()
    p = lies(f["mouth inside"])
    lips = p[p[:, 1] > np.percentile(p[:, 1], 90), 0]
    assert .3 < np.interp(p[p[:, 1].argmin(), 0], (lips.min(), lips.max()), (0, 1)) < .75


@pytest.mark.parametrize("locks", [None, (1.2, .2, 1.05, 1.4), (1.05, -.9, 1.2, 1.5)], ids=["bald", "with hair", "larger than the head"])
@pytest.mark.parametrize("over", [1, 1.05, 1.2])
def test_a_far_ear_goes_in_behind_the_cheek_however_far_out_it_is_laid(over, locks) -> None:
    """Drawn over the head it stood out where the next view has none, and as far out as hair it went back to a root of its own, across the face."""
    ear = lambda x, w, **kw: P.Ellipse(width=2 * w, height=3 * w, **kw).move_to((x, 0, 0))  # noqa: E731
    drawn = []
    for yaw, at in ((0, (-1.02, 1.02)), (.8, (-.62,)), (1.57, (-.1,))):
        f = view(yaw)
        if locks:
            far, low, *out = locks
            f.add(P.Polygon(*((x * math.cos(a), y * math.sin(a), 0) for (x, y), way in ((out, 1), ((.9, .9), -1)) for a in np.linspace(low, PI - low, 24)[::way]), **COLOUR), over=far)
        for x in at:
            f.add(ear(x, .16, fill_color="#eab38a", fill_opacity=1, stroke_width=0), ear(x, .1, stroke_color="#3a1c10", stroke_width=2, fill_opacity=0), over=over)
        drawn.append(f)
    h = P.Head(*drawn)
    met = min(m[0] for m in h._met if m[0] > 0)
    h.set(turn=met - 1e-3)._settle()
    front = h.views[0]
    of = {id(a[0]): lies(a[0]) for them in front._as.art.values() for a in them}
    skin = of[id(front._art[front._on_skin][0][0])]
    small = [p for p in of.values() if np.ptp(p[:, 1]) < .6]
    far = sorted(small, key=lambda p: -p[:, 0].mean())[:2]  # the ear and its ring
    out = skin[skin[:, 0] > .3]
    out = out[out[:, 1].argsort()]
    assert len(small) == 4 and all(np.abs(p[:, 0] - np.interp(p[:, 1], out[:, 1], out[:, 0])).max() < .03 and np.abs(p[:, 1]).max() < .3 for p in far)


def ears(*at) -> tuple:
    return tuple(P.Ellipse(width=.32, height=.48, fill_color="#eab38a", fill_opacity=1, stroke_width=0).move_to((x, 0, 0)) for x in at)


def where_they_change(h: P.Head, side: float) -> list[np.ndarray]:
    """Where what lies as far out as hair is just before the first view gives way to the next, or just after."""
    h.set(turn=min(m[0] for m in h._met if m[0] > 0) + math.copysign(1e-3, side))._settle()
    return [lies(a[0]) for how, them in h.views[0 if side < 0 else 1]._as.art.items() if how[0] > 1.1 for a in them]


@pytest.mark.parametrize("has", [lambda: ears(-1.02, 1.02), lambda: (cap(),), lambda: (cap(), *ears(-1.02, 1.02))], ids=["ears", "hair", "both"])
def test_what_is_as_far_out_as_hair_goes_where_the_next_view_has_none(has) -> None:
    """The far ear in behind the cheek, and the hair back to the head: such a head could not be made."""
    h = P.Head(view(0).add(*(drawn := has()), over=1.3), view(.8))
    there = where_they_change(h, -1)
    assert len(there) == len(drawn) and max(np.abs(p[:, 0]).max() for p in there) < 1.03
    if len(drawn) > 1:
        assert np.ptp(there[-1][:, 0]) < .05


@pytest.mark.parametrize("more", [lambda: (), lambda: (cap(),)], ids=["bald", "with hair"])
def test_ears_and_nothing_else_as_far_out_as_hair_are_ears(more) -> None:
    """The largest of them was taken for the hair that the others lie on, and one of them came to lie in the middle of the face."""
    h = P.Head(view(0).add(*ears(-1.02, 1.02), over=1.2), view(.8).add(*ears(-.62), over=1.2).add(*more(), over=1.3))
    near, far = where_they_change(h, -1)
    after = where_they_change(h, 1)[0]
    assert np.ptp(far[:, 0]) < .05 and np.abs(near.min(0) - after.min(0)).max() < .02 and np.abs(near.max(0) - after.max(0)).max() < .02 and near[:, 0].max() < -.5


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
    assert told(again) == told(new) and len(again.trackers) == len(new.trackers) and again._as.head is None
    assert [n.base("visible") is True for n in nodes(again)] == [n.base("visible") is True for n in nodes(new)]  # a lock that went is there again
    assert (again._skin._clip is None) == (new._skin._clip is None)
    s = P.Scene()
    s.add(again)
    s.play(again.animate(run_time=.2).set("happy", turn=.2))
    s.to_wire()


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
                        assert np.abs(middle(drawn) - middle(has)).max() < 3e-3 and off(has, drawn) < .01, (turn, path)  # of a head 2 wide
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
