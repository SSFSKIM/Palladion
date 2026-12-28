"""Where a head changes from one drawn view to the next: the two are one shape there, and the one goes over into the other."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.face import Run
from palladion.rig.meets import looks
from palladion.rig.reads import now, place_of
from palladion.rig.turnaround import LASTS, OVER

from .evaluation import iter_values
from .test_turnaround import NECK, view

COLOURS = dict(fill_opacity=1, stroke_width=0)


def ring(at, wide, high, *bumps, **kw):
    """A round thing with bumps, each at an angle, so far out and so wide."""
    a = np.linspace(0, 2 * math.pi, 48, endpoint=False)
    r = 1 + sum(out * np.exp(-((a - b + math.pi) % (2 * math.pi) - math.pi) ** 2 / (2 * w * w)) for b, out, w in bumps)
    p = np.c_[at[0] + wide * r * np.cos(a), at[1] + high * r * np.sin(a), 0 * a]
    return P.VMobject(**(COLOURS | kw)).set_points_smoothly([*p, p[0]])


def seen(yaw: float, face, hair, **kw) -> P.Face:
    f = view(yaw, **kw)
    f.remove(*f._skin)
    f.add(face)
    return f.add(hair, over=1.3, loose=P.Spring(2.4, .3), lined=False) if hair is not None else f


def head(hair: bool = True, nape=None, **kw) -> P.Head:
    """From the front, with ears, from three quarters and from the side, where a nose stands out; the locks are others in each. `nape`: hangs behind the first."""
    skin, brown = "#eab38a", "#5a3020"
    locks = ((.5, .12, .1), (1.2, .1, .1), (2.0, .14, .1), (2.8, .1, .1)), ((.4, .12, .12), (1.1, .14, .1), (1.9, .1, .1), (2.7, .14, .1)), ((.7, .1, .1), (1.4, .13, .1), (2.2, .12, .1), (3.0, .12, .1))
    bumps = ((0, .18, .12), (math.pi, .18, .12)), ((-.1, .05, .1), (3.0, .1, .12)), ((-.05, .25, .09), (.35, -.05, .1))
    faces = [ring((x, 0), wide, 1.3, *b, fill_color=skin) for x, wide, b in zip((0, .02, -.02), (1, .97, .95), bumps)]
    hairs = [ring((0, .45), 1.15 - .05 * k, 1.15, *l, fill_color=brown) if hair else None for k, l in enumerate(locks)]
    views = [seen(*v) for v in zip((0, .6, 1.57), faces, hairs)]
    if nape is not None:
        views[0].add(nape, over=1.3, behind=True, loose=P.Spring(2.4, .3))
    return P.Head(*views, **kw)


def number(v) -> float:
    return float.fromhex(v) if isinstance(v, str) else float(v)


def outline(m) -> np.ndarray:
    return m.get_all_points()[:, :2]


def apart(a: np.ndarray, b: np.ndarray) -> float:
    """How far the outline of one is from that of the other, in the mean."""
    d = np.linalg.norm(a[:, None] - b[None], axis=2)
    return float(max(d.min(1).mean(), d.min(0).mean()))


@pytest.fixture(scope="module")
def changed():
    return head()


@pytest.mark.parametrize("pose", [{}, {"nod": .25}, {"nod": -.2, "tilt": .15}])
def test_two_views_have_one_outline_where_they_change_however_the_head_is_turned(changed, pose) -> None:
    for at, i, j in changed._met:
        a, b = changed.views[i], changed.views[j]
        for turn in (at - .9 * OVER, at, at + .9 * OVER):
            changed.set(turn=turn, **{"nod": 0, "tilt": 0, **pose})
            for part in ("_skin", "_front"):
                far = apart(outline(getattr(a, part)), outline(getattr(b, part)))
                assert far < .032, (at, turn, part, far)  # of a head 2 wide
    changed.set(turn=.6, nod=0, tilt=0)
    drawn = seen(.6, ring((.02, 0), .97, 1.3, (-.1, .05, .1), (3.0, .1, .12)), None)
    own = next(v for v, s in zip(changed.views, changed._sides) if s.at == pytest.approx(.6))
    assert np.allclose(outline(own._skin), outline(drawn._skin), atol=1e-6)  # and seen from its own side it is as it was drawn


@pytest.mark.parametrize("face", ["calm", "laughing", "angry"])
def test_the_features_go_into_one_another(changed, face) -> None:
    """An eye, a brow and a mouth are one shape in both where they change, whatever they do; of a mouth that is seen whole and from the side the half that both show."""
    changed.set(face, look=(.4, .1), nod=.1)
    for at, i, j in changed._met:
        changed.set(turn=at + .5 * OVER)
        (a, s), (b, t) = ((changed.views[k], changed._sides[k]) for k in (i, j))
        for part in ("right eye white", "left eye lashes", "right eye iris", "left brow", "mouth inside", "upper lip"):
            try:
                p, q = a[s.own(part)], b[t.own(part)]
            except KeyError:
                continue
            p, q = p.get_all_points()[:, :2], q.get_all_points()[:, :2]
            if a.features.aside or b.features.aside:
                assert apart(p, q) < .02, (at, part)
            else:
                assert np.allclose(np.sort(p, axis=0), np.sort(q, axis=0), atol=1e-6), (at, part)
    changed.set("calm", nod=0, look=(0, 0))


def within(points: np.ndarray, line: np.ndarray) -> np.ndarray:
    """Which places lie in a closed line."""
    (x, y), a, b = points.T[..., None], line, np.roll(line, -1, axis=0)
    over = (a[:, 1] > y) != (b[:, 1] > y)
    return (over & (x < a[:, 0] + (y - a[:, 1]) / np.where(over, b[:, 1] - a[:, 1], 1) * (b[:, 0] - a[:, 0]))).sum(1) % 2 == 1


def test_what_a_view_from_the_side_does_not_show_is_gone_where_it_comes(changed) -> None:
    """The skin before open lips, that is cut away in that one, and the eye and the brow on the far side."""
    changed.set("laughing", turn=0)
    met = 0
    for at, *both in changed._met:
        a, b = sorted((changed.views[k] for k in both), key=lambda v: v.features.aside is not None)
        if b.features.aside is None:
            continue
        met += 1
        changed.set(turn=at)
        near = [p[np.abs(p).max(1) < 2.5] for v in (a, b) for p in [outline(v._skin._clip)]]  # the lips' end of the opening
        assert apart(*near) < .06, at
        there = next(n for k, n in enumerate(a._as.beside) if a._as.next(k).face is b)
        far = next(side for side in ("left", "right") if there.called(f"{side} eye") not in b._in_sight)
        for part in ("eye white", "eye iris", "brow"):
            p = outline(a[f"{far} {part}"])
            assert np.linalg.svd(p - p.mean(0))[1][1] < 1e-6, (at, part)  # a line, with nothing in it
    assert met == 2
    changed.set("calm", turn=0)


def test_hair_behind_a_view_is_behind_the_next_where_that_has_none() -> None:
    h = head(nape=ring((0, -.7), .95, .8, fill_color="#5a3020"))
    for at, i, j in (m for m in h._met if 0 in m[1:]):
        h.set(turn=at)
        nape, next_ = outline(h.views[0]._behind), h.views[i + j]
        shown = within(nape, outline(next_._skin)) | within(nape, outline(next_._front))
        assert np.mean(shown) > .95, at


def test_a_head_that_stands_shows_one_view(changed) -> None:
    ones = [next(o for o in changed if o[0] is v) for v in changed.views]
    for turn in np.linspace(-1.7, 1.7, 341):
        changed.set(turn=turn)._settle()
        there = [(k, float(much)) for k, o in enumerate(ones) for on, much in [now([o.node.base("visible"), o.node.base("layer_opacity")], "it")] if on]
        near = np.argsort([abs(s.at - turn) for s in changed._sides])
        assert len(there) == 1 and there[0][1] == 1 and (there[0][0] == near[0] or min(abs(turn - at) for at, *_ in changed._met) < 1e-6), turn


@pytest.mark.memory
@pytest.mark.parametrize("fps", [24, 60])
def test_the_one_goes_over_into_the_other_and_nothing_is_ever_seen_through(fps, pld_ir, tmp_path) -> None:  # noqa: F811
    """Slowly, at once, to and fro, and with a stop in the middle of a change."""
    h, s = head(hair=False), P.Scene(fps=fps)
    (at, i, j), = [m for m in h._met if .2 < m[0] < .5]
    for k in (i, j):
        next(o for o in h if o[0] is h.views[k]).node.key = f"view {k}"
    h.set(turn=at - .2)
    s.add(h)
    told, past = {}, [0]

    def goes(name, to, seconds):
        s.play(h.animate(run_time=seconds, rate_func=P.linear).set(turn=to)) if to is not None else s.wait(seconds)
        past.append(past[-1] + round(seconds * fps))
        told[name] = slice(*past[-2:])

    goes("slowly", at + .2, 2)
    goes("back into it", at + .3 * OVER, 1)
    goes("on to the middle", at, .5)
    goes("stands", None, .5)
    goes("sways", at + .1 * OVER, .25), goes("sways back", at - .1 * OVER, .25), goes("sways on", at, .25)
    goes("on", at - .2, .5)
    goes("at once", at + .2, 2 / fps)
    goes("stands there", None, .5)
    goes("in a turn", at - .4, .5)
    number = lambda v: float.fromhex(v) if isinstance(v, str) else float(v)  # noqa: E731
    much = lambda p: number(p.get("layer_opacity", [1])[0]) * bool(number(p.get("visible", [1])[0]))  # noqa: E731
    frames = [tuple(much(f[f"view {k}"]["properties"]) for k in (i, j)) for f in iter_values(s, tmp_path, pld_ir)]
    assert all(sum(f) == pytest.approx(1) for f in frames)  # and they are added, in a layer of their own
    over = [n for n, f in enumerate(frames[told["slowly"]]) if min(f) > 0]
    assert LASTS * fps * .6 < len(over) <= LASTS * fps + 1 and np.ptp(over) == len(over) - 1
    assert frames[told["slowly"]][0] == (1, 0) and frames[told["slowly"]][-1] == (0, 1)
    for name in ("on to the middle", "stands", "sways", "sways back", "sways on"):
        assert set(frames[told[name]]) == {(0, 1)}, name  # the one it came from
    assert set(frames[told["stands there"]]) == {(0, 1)} and (1, 0) in frames[told["on"]]
    assert set(frames[told["in a turn"]]) == {(0, 1), (1, 0)}  # nobody sees both in a head that moves


def test_a_head_of_shapes_without_hair_or_of_features_alone_changes_too() -> None:
    bald = head(hair=False)
    at, i, j = next(m for m in bald._met if m[0] > .5)
    bald.set(turn=at)
    assert apart(outline(bald.views[i]._skin), outline(bald.views[j]._skin)) < .03
    views = [view(a) for a in (0, .6)]
    for v in views:
        v.remove(*v._skin)
    h = P.Head(*views).set(turn=.3)
    assert np.allclose(h.views[0]["right eye white"].get_center(), h.views[1]["right eye white"].get_center(), atol=1e-6)


def test_views_too_far_apart_to_say_what_is_the_same_change_at_once() -> None:
    h = P.Head(view(0), P.Face(ring((0, 0), 1, 1.3), round=((0, 0), 2, 2.6), view=3.14, neck=NECK))
    assert h._met == [] and [len(v._as.beside) for v in h.views] == [0, 0]


def test_what_is_attached_to_a_place_on_it_goes_on_through_a_change(changed) -> None:
    for at, *_ in changed._met:
        for name in ("right eye", "mouth", "chin"):
            changed.set(turn=at - 1e-6)
            before = changed[name].get_center()
            changed.set(turn=at + 1e-6)
            assert np.allclose(before, changed[name].get_center(), atol=2e-3), (at, name)


@pytest.mark.parametrize("face", ["calm", "laughing", "surprised", "angry"])
def test_a_shadow_knows_where_a_feature_comes_to_at_a_change(changed, face) -> None:
    changed.set(face, look=(0, 0), nod=0, tilt=0)
    for at, *both in changed._met:
        changed.set(turn=at)
        for k in both:
            v = changed.views[k]
            for part in ("mouth", "left brow", "right eye"):
                if part not in v._as.pieces:
                    continue
                rings = [np.r_[ring, ring[:1]] for _, ring in v._by_itself((part, 0))]
                on = [outline(h) for h, _, _, _, name in v._as.pieces[part] if h in v._drawn_on and h.visible is not False]
                M, t = place_of(v)
                on = (np.concatenate(on) - t) @ np.linalg.inv(M).T
                assert any(within(1e-6 + on.mean(0) + .97 * (on - on.mean(0)), ring).all() for ring in rings), (at, part)
    changed.set("calm")


def test_half_a_mouth_is_the_near_half_of_a_whole_one() -> None:
    whole = Run.of(43, None)
    for half, near in (Run.of(22, "right"), range(0, 10)), (Run.of(22, "left"), range(9, 19)):
        to, mine = whole.on(half, False)
        kept = [k for k in range(19) if mine[k] == k]
        assert kept == list(near) and sorted(to[k] for k in near) == list(range(10))
        back, _ = half.on(whole, False)
        assert all(back[to[k]] == k for k in near)
    to, mine = whole.on(whole, True)  # in a mirror picture its left is the other's right
    assert to[0] == 18 and to[18] == 0 and to[9] == 9 and to[21] == 39 and all(mine[:42] == np.arange(42))


def test_a_copy_goes_its_own_way(changed) -> None:
    changed.set(turn=0)
    twin = changed.copy().set(turn=1.05)
    assert all(v._as.next(k).face in twin.views and v._as.face is v for v in twin.views for k in range(len(v._as.beside)))
    alone = head().set(turn=1.05)
    for a, b in zip(twin.views, alone.views):
        assert np.allclose(outline(a), outline(b), atol=1e-6)


def test_parts_of_a_colour_that_changes_are_told_by_what_it_is() -> None:
    """Two that change at every frame are no one grey: what follows the same is alike, and the blue beside the red is not."""
    v, s = P.ValueTracker(.1), P.Scene(fps=10)
    v.add_updater(lambda m, dt: m.increment_value(dt))
    s.add(v)
    s.wait(.3)
    follows = lambda *rgb: P.Circle(.2, fill_color=rgb, fill_opacity=1, stroke_width=0)  # noqa: E731
    x = v.node.read("value", 0)
    a, b, c = (looks(follows(*rgb)) for rgb in ((x, .2, .2), (x, .2, .2), (.2, .2, x + .6)))
    assert a == b and np.abs(np.subtract(a, c)).max() > .3


def test_a_part_goes_to_the_one_of_its_own_colour_though_another_is_nearer() -> None:
    """A cap that the next view has a little lower: its band lies where that one's crown is, which is nearly as dark, and is the band all the same."""
    from palladion.rig.bend import Marks
    from palladion.rig.meets import Lies
    from palladion.rig.parts import outline_of
    from palladion.rig.twins import pairs

    class Shape:
        def __init__(self, h):
            self.verbs, self.points = outline_of(h)

    def cap(down: float) -> list:
        them = [P.Ellipse(2, 2, fill_color="#334", fill_opacity=1, stroke_width=0)]
        them += [P.Ellipse(.8, high, fill_color=c, fill_opacity=1, stroke_width=0).shift((0, y - down, 0)) for y, high, c in ((1, .5, "#1d2a50"), (.62, .12, "#1d2a50"), (.76, .14, "#184654"))]
        still = Lies(Marks({"a": (0, 0)}), np.zeros((1, 2)), np.eye(2), np.zeros(2))
        return [(still, h, Shape(h)) for h in them]

    assert {k: m for k, (_, _, m) in pairs(cap(0), cap(.22), .16).items()} == {1: 1, 2: 2, 3: 3}
    assert not pairs(cap(0), cap(.6), .16).keys() & {3}


def test_a_face_is_painted_in_colours_that_follow_a_value() -> None:
    """Its own lines and eyes, and a brow that is a drawing of the author's."""
    t = P.ValueTracker(0.0)
    colour = P.interpolate_color("#000000", "#ffffff", t.value)
    brow = lambda k: P.Polygon(*((k * x, y, 0) for x, y in ((-.62, .36), (-.32, .5), (-.14, .44), (-.32, .42))), fill_color=colour, stroke_color=colour, stroke_width=2, fill_opacity=1)  # noqa: E731
    f = P.Face(P.Ellipse(2, 2.6, fill_color=colour, fill_opacity=1, stroke_width=0), eyes={"right": ((-.35, .1), (.36, .3)), "left": ((.35, .1), (.36, .3))}, brows={"right": brow(1), "left": brow(-1)},
               mouth=[(-.2, -.45), (0, -.48), (.2, -.45)], ink={"line": colour, "iris": colour})
    side = P.Face(P.Ellipse(1.8, 2.6, fill_color=colour, fill_opacity=1, stroke_width=0), eyes={"right": ((.6, .1), (.1, .3))}, brows={"right": brow(-1)}, mouth=[(.5, -.45), (.6, -.48), (.7, -.46)],
                  view=1.57, ink={"line": colour, "iris": colour})
    head = P.Head(f, side)
    for v in (0.0, 1.0):
        t.set_value(v)
        for name in ("right eye iris", "right eye lashes", "right brow"):
            assert np.allclose(now(list(head.views[0][name].node.base("fill_color")), name), v), name
