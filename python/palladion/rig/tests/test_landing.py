"""What hangs loose lands on something and lies there (`palladion.rig.landing`): it rests and stands, goes into nothing and through nothing, hangs from where it lies,
passes before what it is before, and does all of that alike at any number of frames a second and however the figure is built."""

from __future__ import annotations

import math
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import landing as L
from palladion.rig.contact import _off, _ways, beside, capsules
from palladion.rig.contact import Capsule, at_first, firsts, nearest
from palladion.rig.reads import as_it_begins

from .test_figure import keys, place, values, watched

D = P.DEGREES


class M:
    """What the steps are worked out with, in numbers."""

    where = staticmethod(lambda c, a, b: a if c else b)
    sqrt, sin, cos, exp, tanh, floor, arctan2 = math.sqrt, math.sin, math.cos, math.exp, math.tanh, math.floor, math.atan2
    minimum, maximum = staticmethod(min), staticmethod(max)
    clip = staticmethod(lambda v, a, b: min(max(v, a), b))
    eq = staticmethod(lambda a, b: a == b)
    sign = staticmethod(lambda v: (v > 0) - (v < 0))

    @staticmethod
    def loop(count, init, body):
        state = tuple(init)
        for k in range(count):
            state = tuple(body(k, *state))
        return state


def ease(t, begins, lasts):
    u = min(max((t - begins) / lasts, 0), 1)
    return u * u * (3 - 2 * u)


still = lambda t: 0.0  # noqa: E731
FLOOR = lambda t: (-50.0, -10.0, 50.0, -10.0, 0.0, 10.0, 10.0, -1)  # noqa: E731


def film(bones, how, root, *more, things=(), turns=lambda t: {}, posed=still, seconds=4.0, fps=24, rub=1.5, limp=1.0, thick=0.0, size=lambda t: 1.0, shapes=None, **how_) -> np.ndarray:
    """Where the joints of a chain are on each frame. `things`: each at a time the two ends of a capsule, its turn, how thick it is there and whose it is, below 0 no figure's, and whether it is
    seen; `turns`: by how much the pose turns which bone; `shapes`: how long it has one, and where; `size`: of the figure."""
    n, dt, things = len(bones), 1 / fps, (*more, *things) or (lambda t: (1e3, 0.0, 1e3, 0.0, 0.0, 1.0, 1.0, 9),)
    of = lambda t: [None if shapes is None else shapes(t).get(i, (1.0, 0.0, 0.0, 0.0)) for i in range(n)]  # noqa: E731

    def joints(state, t):
        out, before = [np.array(root(t))], posed(t)
        for (a, b), turn, shape in zip(bones, state[:7 * n:7], of(t)):
            long, dx, dy, by = shape or (1.0, 0.0, 0.0, 0.0)
            c, s, k, q = math.cos(turn), math.sin(turn), math.cos(before + by), math.sin(before + by)
            out.append(out[-1] + size(t) * np.array((long * (c * a - s * b) + k * dx - q * dy, long * (s * a + c * b) + q * dx + k * dy)))
            before = turn
        return np.array(out)

    state = [0.0] * 7 * n + [-1.0, 0.0, 0.0, 0.0] * n + [0.0]
    for i, (x, y) in enumerate(joints(state, 0)[:-1]):
        state[7 * i + 3:7 * i + 5] = float(x), float(y)
    out = [joints(state, 0)]
    for k in range(1, round(seconds * fps) + 1):
        was, now = (k - 1) * dt, k * dt
        hangs = L.Hangs(tuple(zip(root(was), root(now))), (posed(was), posed(now)), [(turns(was).get(i, 0.0), turns(now).get(i, 0.0)) for i in range(n)], (posed(was), posed(now)),
                        [None if a is None else list(zip(a, b)) for a, b in zip(of(was), of(now))])
        ons = [L.On(a[:5], b[:5], b[5:7], [thick] * n, steep=-1 if b[7] == -1 else L.STEEP, seen=(*b, True)[8], of=b[7], limb=b[7] >= 0) for a, b in ((thing(was), thing(now)) for thing in things)]
        state = L.step(bones, how, hangs, (size(now), 0.0, 0.0, size(now)), 0.0, ons, state, dt, now, rub=rub, limp=limp, m=M, **how_)
        out.append(joints(state, now))
    return np.array(out)


SCARF = dict(bones=[(0.0, -.36)] * 6, how=P.Spring(1.45, .3, air=1.2, inertia=1.1, weight=.25), root=lambda t: (.1, 2.84), thick=.065)
HEAD, CHEST = (lambda t: (.02, 3.44, .02, 3.66, 0.0, .56, .56, 0)), (lambda t: (0.0, 2.15, 0.0, 1.55, 0.0, .61, .61, 0))


def throw(up=185, until=.8):
    """The scarf thrown up before the face and over the crown, and let go."""
    return dict(posed=lambda t: up * D * (ease(t, .15, .2) - ease(t, until, .1)))


def through(joints: np.ndarray, thing, thick=0.0) -> float:
    """How deep the deepest bone is in a thing."""
    a, b = np.array(thing[:2]), np.array(thing[2:4])
    q = (joints[:-1, None] + np.linspace(0, 1, 13)[:, None] * (joints[1:] - joints[:-1])[:, None]).reshape(-1, 2)
    d = b - a
    f = np.clip((q - a) @ d / max(d @ d, 1e-12), 0, 1)
    return float((thing[5] + f * (thing[6] - thing[5]) + thick - np.hypot(*(q - a - f[:, None] * d).T)).max())


def test_a_scarf_thrown_over_a_head_stays_there():
    a = film(**SCARF, **throw(), seconds=12)[:, 1:]
    b = film(SCARF["bones"], SCARF["how"], SCARF["root"], HEAD, CHEST, thick=.065, **throw(), seconds=12)
    over = b[-1, :, 1].max()
    assert 4.1 < over < 4.45 and a[-1, :, 1].max() < 3  # on the crown; without a head it is down again
    assert not np.abs(np.diff(b[5 * 24:], axis=0)).any()  # it stands: not one bit stirs, and nothing creeps
    crown = int(b[-1, :, 1].argmax())
    # What is over the edge hangs straight down, and all of it went the way that it was thrown.
    ways = np.diff(b[-1, crown:], axis=0)
    assert crown < 6 and (ways[:, 1] <= .02).all()


def rope(fps=24, **more):
    return film([(0.0, -.35)] * 8, P.Spring(1.3, .2, weight=1.0), lambda t: (-1 + 1.6 * ease(t, 1.6, 1), 3.4 - 1.6 * ease(t, .2, .7)), FLOOR, **{"seconds": 9.0, "fps": fps} | more)


def test_a_rope_comes_down_on_the_floor_is_carried_aside_and_lies():
    a = rope()
    assert a[:, 1:, 1].min() > -.02  # not into it
    assert (a[-1, -3:, 1] < .01).all() and a[-1, :4, 1].min() > .5  # its end lies, and hangs from the hand
    assert np.abs(a[-1] - a[-73]).max() < 2e-3
    assert np.allclose(np.hypot(*np.diff(a, axis=1).transpose(2, 0, 1)), .35)


def test_it_lands_alike_at_any_number_of_frames():
    a = {fps: rope(fps)[::fps // 6] for fps in (24, 30, 60)}
    assert max(np.abs(a[24] - a[fps]).max() for fps in (30, 60)) < .06
    a = {fps: film(SCARF["bones"], SCARF["how"], SCARF["root"], HEAD, CHEST, thick=.065, **throw(), fps=fps)[::fps // 6] for fps in (24, 30, 60)}
    assert max(np.abs(a[24] - a[fps]).max() for fps in (30, 60)) < .25


def test_what_strikes_it_doesnt_pass_through():
    """An arm comes up under a braid held out at 12 units a second, twice its own thickness each frame, and takes it along."""
    y = lambda t: .2 + 1.9 * ease(t, 1, .16) - 1.9 * ease(t, 2.6, .3)  # noqa: E731
    arm = lambda t: (-.2, y(t), .3, y(t), 0.0, .12, .12, 0)  # noqa: E731
    a = film([(.3, 0.0)] * 8, P.Spring(1.3, .3, weight=0.0), lambda t: (-1.2, 2.0), arm, seconds=3)
    for k in range(24, 62):
        assert through(a[k], arm(k / 24)) < .04
    over = a[round(2.5 * 24)]
    assert np.interp(0, over[:, 0], over[:, 1]) > 2.1 and np.abs(a).max() < 6


@pytest.mark.parametrize("lean", (.5, -.5))
def test_a_head_that_leans_takes_it_along_until_it_slides_off(lean):
    """It is held where it lies: it goes with a head that leans a little, and falls when that goes on."""
    def head(t, far):
        a = far * ease(t, 5, 1.0)
        p = lambda x, y: (.02 + math.cos(a) * (x - .02) - math.sin(a) * (y - 2.9), 2.9 + math.sin(a) * (x - .02) + math.cos(a) * (y - 2.9))  # noqa: E731
        return (*p(.02, 3.44), *p(.02, 3.66), a, .56, .56, 0)
    few = film(SCARF["bones"], SCARF["how"], SCARF["root"], lambda t: head(t, .3 * lean), CHEST, thick=.065, **throw(), seconds=9)
    assert few[-1, :, 1].max() > 4.1 and not np.abs(np.diff(few[-24:], axis=0)).max() > 1e-3
    far = film(SCARF["bones"], SCARF["how"], SCARF["root"], lambda t: head(t, 3.4 * lean), CHEST, thick=.065, **throw(), seconds=9)
    assert far[-1, :, 1].max() < 3.7


def test_a_rope_that_is_taken_up_hangs_and_swings_to_rest():
    root = lambda t: (-1 + 3 * ease(t, 1.5, 1), 1.8 + 1.8 * ease(t, 1.5, 1))  # noqa: E731
    a = film([(0.0, -.27)] * 6 + [(.27, 0.0)] * 6, P.Spring(1.1, .2, weight=1.0), root, FLOOR, seconds=9)
    assert np.abs(np.diff(a, axis=0)).max() < .6 and np.abs(a[-1, :, 0] - 2).max() < .06  # nothing whips, and it hangs down


def test_what_a_pose_has_goes_as_posed_and_isnt_flung():
    """The scarf is turned right round before the face: it passes before the head as if that weren't there."""
    round_ = lambda t: 300 * D * ease(t, .2, 1.2)  # noqa: E731
    a, b = (film(**SCARF, things=things, posed=round_, seconds=1.4)[6:] for things in ((HEAD, CHEST), ()))
    assert np.abs(a - b).max() < .05 and np.abs(np.diff(a, axis=0)).max() < 1


def test_without_rubbing_it_slides_down():
    hill = lambda t: (-2.0, 1.0, 2.0, 2.2, 0.0, .3, .3, -2)  # noqa: E731
    let_down = lambda t: (0.0, 3.6 - 1.5 * ease(t, .3, 1.0))  # noqa: E731
    a, b = (film([(0.0, -.3)] * 5, P.Spring(1.5, .3, weight=1.0), let_down, hill, rub=rub, seconds=5)[-1] for rub in (0.0, 1.5))
    assert a[-1, 0] < b[-1, 0] - .3 and through(a, hill(0)) < .02 and through(b, hill(0)) < .02


def test_what_comes_on_a_limb_end_on_slips_off_before_it():
    """A shoulder that rises under a lock's end goes up behind it; a table lifts it."""
    under = lambda of: lambda t: (-.6, y := .6 + .9 * ease(t, .5, .5), .6, y, 0.0, .3, .3, of)  # noqa: E731
    limb, thing, none = (film([(0.0, -.3)] * 6, P.Spring(1.6, .3, weight=.5), lambda t: (0.0, 3.0), *on, thick=.05, seconds=3)[-1] for on in ((under(0),), (under(-2),), ()))
    assert np.abs(limb - none).max() < 1e-6 and thing[-1, 1] > 1.8


def test_what_is_before_one_part_of_a_body_is_before_the_rest():
    """A scarf that hangs before the chest swings before an arm beside it, and is not caught by its shoulder."""
    arm = lambda t: (.45, 2.42, .6, 1.0, 0.0, .13, .1, 0)  # noqa: E731
    push = lambda t: {0: .7 * (ease(t, .3, .3) - ease(t, 1, .3))}  # noqa: E731
    by_itself, beside_it = (film(SCARF["bones"], SCARF["how"], SCARF["root"], *things, thick=.065, turns=push, seconds=4) for things in ((), (CHEST, arm)))
    assert np.abs(by_itself - beside_it).max() < 1e-9


ROPE = P.Spring(1.3, .2, weight=1.0)
FLAT = [(.3, 0.0)] * 5


def test_what_touches_something_as_the_film_begins_lies_on_it():
    a = film(FLAT, ROPE, lambda t: (0.0, .05), FLOOR, thick=.05, seconds=2)
    assert abs(a[:, :, 1] - .05).max() < 2e-3
    a = film(FLAT, ROPE, lambda t: (0.0, .35), lambda t: (.75, 0.0, .75, 0.0, 0.0, .3, .3, 0), thick=.05, seconds=3)  # on a ball
    assert a[-1, :, 1].max() > .34 and a[-1, -1, 1] < .1
    a = film(FLAT, ROPE, lambda t: (0.0, .0), lambda t: (.75, 0.0, .75, 0.0, 0.0, .3, .3, 0), thick=.05, seconds=3)  # before it, as drawn
    assert np.abs(a[-1, :, 0]).max() < .05


@pytest.mark.parametrize("size", (lambda t: 1 - 2 * t, lambda t: abs(1 - 2 * t), lambda t: max(1 - 2 * t, 0.0) + max(2 * t - 2, 0.0)))
def test_a_figure_that_shrinks_to_nothing_and_comes_back_has_its_rope_as_it_was(size):
    a = film([(.01, -.3)] * 5, ROPE, lambda t: (0.0, 4.0), FLOOR, thick=.05, seconds=6, size=lambda t: size(t) if t < 1.5 else size(1.5))
    end = abs(size(1.5))
    assert np.isfinite(a).all() and np.allclose(a[-1, :, 1], 4 - .3 * end * np.arange(6), atol=.02) and np.abs(a[-1, :, 0]).max() < .02


def test_what_isnt_seen_changes_nothing():
    """Of a head with two drawings, or a table that nobody has put there yet: the one that doesn't show neither holds nor keeps others from holding."""
    ball, hidden = (lambda t: (.75, 0.0, .75, 0.0, 0.0, .3, .3, 0)), (lambda t: (.75, .2, .75, .2, 0.0, .35, .35, 0, False))
    a, b = (film(FLAT, ROPE, lambda t: (0.0, .35), *things, thick=.05, seconds=3) for things in ((ball,), (ball, hidden)))
    assert np.abs(a - b).max() < 1e-9 and a[-1, :, 1].max() > .34
    swaps = tuple(lambda t, y=y, on=on: (.75, y, .75, y, 0.0, .3, .3, 0, (t < 2) == on) for y, on in ((0.0, True), (.01, False)))
    a = film(FLAT, ROPE, lambda t: (0.0, .35), *swaps, thick=.05, seconds=4)  # and lies on the other drawing when that shows, though it is a little thicker
    assert .35 < a[-1, :, 1].max() < .4


def test_it_lies_on_what_is_there_while_it_is_there():
    table = lambda begins, ends: lambda t: (-1.0, .7, 3.0, .7, 0.0, .3, .3, -2, begins <= t < ends)  # noqa: E731
    root = lambda t: (0.0, 2.1 - .9 * ease(t, .2, 1.0))  # noqa: E731
    lay = lambda b, e: film(FLAT, ROPE, root, table(b, e), thick=.05, seconds=4)  # noqa: E731
    stays, comes, goes, never = lay(0, 9), lay(.05, 9), lay(0, 2.5), lay(9, 10)
    assert np.abs(comes - stays).max() < 1e-9 and stays[-1, 1:, 1].min() > 1.03 and np.abs(never[-1, :, 0]).max() < .1
    assert np.abs(goes[:60] - stays[:60]).max() < 1e-9 and goes[-1, -1, 1] < -.2


def test_one_bone_slides_alike_to_either_side():
    a, b = (film([(.3, 0.0)], ROPE, lambda t: (0.0, .3), lambda t: (-2 + by * ease(t, 1, .5), -.05, 2 + by * ease(t, 1, .5), -.05, 0.0, .3, .3, -2), thick=.05, rub=0.0, seconds=3) for by in (-.2, .2))
    assert np.abs(a - b).max() < 1e-9 and np.abs(a[-1, :, 1] - .3).max() < 1e-3


def test_a_bone_lands_as_long_and_where_the_pose_has_it():
    """Let down on the floor, drawn out to twice its length and with a joint moved out of its place, it lies on the floor and doesn't go into it."""
    grows = lambda t: 1 + ease(t, 1, .5)  # noqa: E731
    long = film([(0.0, -.3)] * 6, ROPE, lambda t: (0.0, 2.0), FLOOR, thick=.05, seconds=5, shapes=lambda t: {i: (grows(t), 0.0, 0.0, 0.0) for i in range(6)})
    assert .04 < long[:, :, 1].min() < .06 and np.allclose(np.hypot(*np.diff(long[-1], axis=0).T), .6)
    moved = film([(0.0, -.3)] * 6, ROPE, lambda t: (0.0, 1.9), FLOOR, thick=.05, seconds=5, shapes=lambda t: {3: (1.0, .1 * ease(t, 1, .5), -.5 * ease(t, 1, .5), 0.0)})
    assert .03 < moved[:, :, 1].min() < .06 and np.abs(np.diff(moved[-24:], axis=0)).max() < 1e-3


def test_a_limb_that_turns_past_half_a_circle_takes_it_along():
    """Its angle goes over from one half of the circle to the other, and nothing else does."""
    def film_(wraps):
        def limb(t):
            a = math.pi - .05 + .1 * ease(t, 1, 1)
            return (1 + math.cos(a), 1 + math.sin(a), 1 - math.cos(a), 1 - math.sin(a), a - math.tau * (wraps and a > math.pi), .3, .3, 0)
        return film(FLAT, ROPE, lambda t: (0.0, 1.45), limb, thick=.05, seconds=3)
    a, b = film_(False), film_(True)
    assert np.abs(a - b).max() < 1e-9 and a[-1, -1, 1] > 1.2


def test_each_bone_swings_on_its_own_spring():
    """A stiff tip on a soft braid, away from anything."""
    soft, stiff = P.Spring(1.2, .3, weight=0.0), P.Spring(6.0, .8, weight=0.0)
    root = lambda t: (1.5 * ease(t, .2, .3), 3.0)  # noqa: E731
    bent = lambda springs: np.ptp([p[4] - p[3] for p in np.unwrap(np.arctan2(*np.diff(film([(0.0, -.3)] * 5, soft, root, FLOOR, seconds=2, springs=springs), axis=1).transpose(2, 0, 1)), axis=0)])  # noqa: E731
    every, tip = [(i, soft) for i in range(5)], [*((i, soft) for i in range(4)), (0, stiff)]
    assert bent(tip) < .5 * bent(every) and bent(None) == bent(every)


def test_what_ends_before_something_takes_the_rest_of_it_along():
    """A lock that hangs down before a shoulder, let down by most of its length: it goes on before that, and the rest of it doesn't stand on the shoulder's edge as a loop."""
    a = film([(0.0, -.3)] * 7, P.Spring(1.5, .3, weight=.5), lambda t: (.8, 1.6 - 1.1 * ease(t, .5, .4)), lambda t: (0.0, -1.2, 0.0, -2.0, 0.0, 1.2, 1.2, 0), thick=.08, rub=.4, seconds=3)
    way = np.unwrap(np.arctan2(*np.diff(a, axis=1).transpose(2, 0, 1)), axis=1)
    assert a[0, 5:, 1].max() < .1 < a[0, 4, 1] and np.ptp(way, axis=1).max() < 1.0 and np.ptp(way[-1]) < .1
    # And one whose end came down on the shoulder first: that slips before it, and what lay on the edge above it is let go and doesn't stand there as a hook.
    root, bones = (lambda t: (.8 + .2 * ease(t, 1, .4), 1.9 - 1.4 * ease(t, 1, .4))), [(0.0, -.27)] * 7
    a = film(bones, P.Spring(1.7, .3, air=.8, weight=.5), root, lambda t: (0.0, -2.75, 0.0, -1.05, 0.0, 1.27, 1.27, 0), thick=.08, rub=.8, folds=L.curls(bones, [.16] * 7), seconds=3)
    assert np.ptp(np.unwrap(np.arctan2(*np.diff(a[-1], axis=0).T))) < .6


def test_what_is_thick_bends_round_no_small_circle():
    """A rope let down in a heap: no two bones of it fold more than a circle of its own thickness lets them."""
    bones = [(0.0, -.2)] * 12
    folds = L.curls(bones, [.08] * 12)
    a = film(bones, ROPE, lambda t: (0.0, 2.45 - 2.0 * ease(t, .2, 1.0)), FLOOR, thick=.08, folds=folds, seconds=4)
    turned = np.abs((np.diff(np.unwrap(np.arctan2(*np.diff(a, axis=1).transpose(2, 0, 1))), axis=1) + math.pi) % math.tau - math.pi)
    assert .2 < folds[0] < 1.2 and turned.max() < folds[0] + .1 and turned[-1].max() > .5 * folds[0]


def test_what_touches_nothing_goes_by_its_springs_alone():
    """A chain that may land goes as one that can't, wherever what it could land on is."""
    sway = dict(root=lambda t: (.6 * math.sin(3 * t), 2.84), seconds=3)
    a, b = (film(SCARF["bones"], SCARF["how"], things=(lambda t: (x, 0.0, x + 1, 0.0, 0.0, 1.0, 1.0, 0),), **sway) for x in (30.0, -4000.0))
    assert np.abs(a - b).max() < 1e-9


# -- capsules -------------------------------------------------------------------------------------------------------------
def outline(shape) -> list:
    from palladion.light.form import flattened
    return [(flattened(np.asarray(shape.node.verbs), np.asarray(shape.node.points, float).reshape(-1, 2)), False)]


@pytest.mark.parametrize("shape, most", ((lambda: P.Circle(1.0), 1), (lambda: P.Ellipse(width=1.3, height=1.9), 2), (lambda: P.RoundedRectangle(width=3.0, height=.6, corner_radius=.3), 1),
                                         (lambda: P.Rectangle(width=2.0, height=1.0), 8), (lambda: P.Triangle().scale(1.2), 7)))
def test_a_few_capsules_follow_an_outline(shape, most):
    lines = outline(shape())
    ways = _ways(lines)
    ring = lines[0][0][0]
    edge = np.concatenate([a + np.linspace(0, 1, 40)[:, None] * (b - a) for a, b in zip(ring, np.roll(ring, -1, 0))])
    size = np.ptp(ring, 0).max()
    off = np.abs(_off(edge, ways))
    assert len(ways) <= most and np.quantile(off, .9) < .05 * size and off.max() < .12 * size


# -- on a figure ----------------------------------------------------------------------------------------------------------
JOINTS = {"hips": (0, 1.25), "chest": (0, 2.3), "neck": (0, 2.85), "head": (.02, 3.0), "right shoulder": (-.42, 2.42), "right elbow": (-.60, 1.75), "right hand": (-.60, 1.0),
          "left shoulder": (.42, 2.42), "left elbow": (.60, 1.75), "left hand": (.6, 1.0), "right hip": (-.25, 1.2), "right knee": (-.27, .7), "right foot": (-.28, .15),
          "left hip": (.25, 1.2), "left knee": (.27, .7), "left foot": (.28, .15), **{f"s{i}": (.1, 2.84 - .36 * i) for i in range(7)}}
CHAINS = {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot", "scarf": "neck s0 s1 s2 s3 s4 s5 s6"}


def picture(width, height, color):
    """An ellipse as a picture of one."""
    y, x = np.mgrid[-1:1:60j, -1:1:60j]
    a = np.zeros((60, 60, 4), np.uint8)
    a[..., :3] = color
    a[..., 3] = 255 * (x * x + y * y < 1)
    return P.ImageMobject(a).stretch_to_fit_width(width).stretch_to_fit_height(height)


def woman(paint="drawn", lands=True, **how):
    r = P.Rig(joints=JOINTS, chains=CHAINS, sides=("arm", "leg"), loose={"scarf": P.Spring(1.45, .3, air=1.2, inertia=1.1, weight=.25)})
    oval = (lambda w, h: P.Ellipse(width=w, height=h, fill_color="#6a4a72", fill_opacity=1, stroke_width=0)) if paint == "drawn" else lambda w, h: picture(w, h, (106, 74, 114))
    for side in ("right", "left"):
        r.add(P.Limb(width=(.22, .2, .2), color="#4a3a5a"), on=f"{side} leg")
    r.add(oval(1.3, 1.9).move_to((0, 1.85, 0)), on="body", name="coat")
    r.add(oval(1.15, 1.35).move_to((.02, 3.55, 0)), on="head", name="face")
    for side in ("right", "left"):
        r.add(P.Limb(width=(.26, .22, .2), color="#7a5a82"), on=f"{side} arm")
    r.add(P.Limb(width=.26, color="#d8b04a"), on="scarf", name="scarf drawing")
    return r.lands("scarf", **how) if lands else r


THROW = {0: {}, (.15, .35): {"s0": 185 * D}, (.8, .9): {"s0": 0}}
SEEN = [f"s{i}" for i in range(7)] + ["head"]


def thrown(it, tmp, pld_ir, on=None, fps=24, tail=2.5, act=THROW, also=()):  # noqa: F811
    """The film of a throw, in joints; `on`: what is on the stage for `it`."""
    s = P.Scene(fps=fps)
    s.add(*also, it if on is None else on)
    s.play(P.Act(it, act))
    s.wait(tail)
    seen = watched(s, *(it[n] for n in SEEN))
    return s, np.array([[place(g, k)[:2] for k in seen] for g in values(s, tmp, pld_ir)])


BUILT = {
    "as drawn": lambda: (r := woman(), r),
    "painted": lambda: (r := woman("painted"), r),
    "at another place and size": lambda: (r := woman(), r.scale(1.7).shift((2.0, -1.0, 0))),
    "looking the other way": lambda: (r := woman(), r.flip()),
    "a copy": lambda: (r := woman().copy(), r),
    "drawn on twos": lambda: (r := woman(), P.Layer(r, frames_held=2)),
    "in a group": lambda: (r := woman(), P.VGroup(r).shift((1.0, 0, 0))),
}


@pytest.mark.parametrize("built", BUILT)
def test_however_a_figure_is_built_the_scarf_stays_on_its_head(built, tmp_path, pld_ir):  # noqa: F811
    r, on = BUILT[built]()
    _, a = thrown(r, tmp_path, pld_ir, on)
    head, size = a[-1, -1], np.hypot(*(a[-1, 1] - a[-1, 0])) / .36
    high = (a[-1, :-1, 1] - head[1]) / size
    assert 1.15 < high.max() < 1.45 and np.abs(np.diff(a[-13:], axis=0)).max() < .002 * size


def test_whatever_part_of_a_film_is_built_it_lies_alike(tmp_path, pld_ir):  # noqa: F811
    s, _ = thrown(woman(), tmp_path, pld_ir)
    whole = keys(s, tmp_path, pld_ir)
    for f in (12, 40):
        assert keys(s, tmp_path, pld_ir, "--frames", f"{f}:{f + 1}", at=Fraction(f, 24)) == [whole[f]]


LAID = .926


def laid(width=.1, high=1.05):
    """A table from .2 to 2.0, .9 high, and a rope a little above it from 0 to 2.1. (It comes to lie at `LAID`: half of what is drawn on it is before the edge.)"""
    table = P.Rectangle(width=1.8, height=.3, fill_opacity=1, stroke_width=0).move_to((1.1, .75, 0))
    rope = P.Rig(joints={f"r{i}": (.3 * i, high) for i in range(8)}, chains={"rope": " ".join(f"r{i}" for i in range(8))}, loose={"rope": P.Spring(1.2, .3, weight=1.0)})
    return table, rope.add(P.Limb(width=width, color="#a08040"), on="rope") if width else rope


def roped(rope, tmp, pld_ir, *things, play=lambda s: s.wait(4), on=None, joints=8):  # noqa: F811
    s = P.Scene(fps=24)
    s.add(*things, rope if on is None else on)
    play(s)
    seen = watched(s, *(rope[f"r{i}"] for i in range(joints)))
    return np.array([[place(g, k)[:2] for k in seen] for g in values(s, tmp, pld_ir)])


def begins_touching(tmp, ir):
    table, rope = laid(high=LAID)
    a = roped(rope.lands("rope", on=table, ground=False), tmp, ir, table)
    assert abs(a[:, 2:6, 1] - LAID).max() < .005
    _, rope = laid(high=.05)
    assert abs(roped(rope.lands("rope", on=[], ground=0.0), tmp, ir)[..., 1] - .05).max() < .02
    rope = P.Rig(joints={f"r{i}": (0, 1.5 - .3 * i) for i in range(8)}, chains={"rope": " ".join(f"r{i}" for i in range(8))}, loose={"rope": P.Spring(1.2, .3, weight=1.0)}).add(P.Limb(width=.1), on="rope")
    a = roped(rope.lands("rope", on=[], ground=0.0), tmp, ir)  # the floor holds what was drawn beneath it too
    assert a[24:, :, 1].min() > .03 and a[-1, -1, 1] < .1


def shrinks_to_nothing(tmp, ir):
    """Turned over by its size, which is nought on the frame at half a second."""
    _, rope = laid()
    group = P.VGroup(rope.lands("rope", on=[], ground=-3.0))
    a = roped(rope, tmp, ir, on=group, play=lambda s: (s.play(group.animate.scale(-1), run_time=1, rate_func=P.linear), s.wait(3)))
    assert np.isfinite(a).all() and np.allclose(np.hypot(*np.diff(a[-1], axis=0).T), .3, atol=1e-3) and np.abs(np.diff(a[-1], axis=0)[:, 0]).max() < .02


def isnt_shown(tmp, ir):
    """Beside the table, of one group with it, something that never shows."""
    table, rope = laid()
    a = roped(rope.lands("rope", on=table, ground=0.0), tmp, ir, table)
    table, rope = laid()
    big = P.Circle(.6, fill_opacity=1).move_to((1.1, .9, 0))
    big.visible = False
    both = P.VGroup(table, big)
    assert np.abs(roped(rope.lands("rope", on=both, ground=0.0), tmp, ir, both) - a).max() < 1e-6


def isnt_there(tmp, ir):
    """It lies on a table while that is on the scene: from a second on, until two, never."""
    def lay(play, *things):
        table, rope = laid()
        rope.lands("rope", on=table, ground=0.0)
        return roped(rope, tmp, ir, *(table for _ in things), play=lambda s: play(s, table))
    taken = lay(lambda s, table: (s.wait(2), s.remove(table), s.wait(2)), 1)
    assert abs(taken[46, 2:6, 1] - LAID).max() < .005 and taken[-1, 7, 1] < .1
    never = lay(lambda s, table: s.wait(4))
    assert never[46, 6, 1] < .7
    late = lay(lambda s, table: (s.wait(1), s.add(table), s.wait(3)))
    assert np.abs(late[-1] - never[-1]).max() < .02  # it hangs before the table that comes


def has_one_bone(tmp, ir):
    table = P.Rectangle(width=1.8, height=.3, fill_opacity=1, stroke_width=0).move_to((.5, .75, 0))
    rope = P.Rig(joints={"r0": (0, 1.0), "r1": (.5, 1.0)}, chains={"rope": "r0 r1"}, loose={"rope": P.Spring(1.2, .3, weight=1.0)}).add(P.Limb(width=.1), on="rope")
    a = roped(rope.lands("rope", on=table, ground=False, rub=0.0), tmp, ir, table, joints=2, play=lambda s: s.play(table.animate.shift((-.2, 0, 0)), run_time=1) or s.wait(1))
    assert abs(a[-1, 1, 1] - LAID) < .01 and np.abs(np.diff(a[12:, 1], axis=0)).max() < 2e-3


def is_stretched(tmp, ir):
    """Drawn out to twice its length and with a joint moved, it lies on the floor and not in it."""
    _, rope = laid(high=1.5)
    rope.lands("rope", on=[], ground=0.0)
    a = roped(rope, tmp, ir, play=lambda s: (s.play(P.Act(rope, {0: {}, (.5, 1.2): {"rope": {"stretch": 2.0}, "r5": {"shift": (.1, -.3)}}})), s.wait(3)))
    assert .02 < a[..., 1].min() < .07 and np.abs(np.diff(a[-12:], axis=0)).max() < 1e-2 and np.allclose(np.hypot(*np.diff(a[-1], axis=0).T)[:4], .6, atol=1e-3)


def is_drawn_later(tmp, ir):
    """What is laid on the chain, and what it is to lie on, after `lands` and after its joints have been read: alike."""
    table, rope = laid(width=.3)
    a = roped(rope.lands("rope", on=table, ground=0.0), tmp, ir, table)
    table, rope = laid(width=0)
    rope.lands("rope", on=table, ground=0.0)["r7"].get_center()
    rope.add(P.Limb(width=.3, color="#a08040"), on="rope")
    assert np.abs(roped(rope, tmp, ir, table) - a).max() < 1e-9 and abs(a[-1, 3:6, 1] - LAID - .05).max() < .005


def has_a_joint_of_its_own_spring(tmp, ir):
    """A stiff tip on a soft braid keeps its spring where the braid lands: away from anything it goes as one that doesn't."""
    def bent(lands, **own):
        braid = P.Rig(joints={f"r{i}": (0, 3 - .3 * i) for i in range(8)}, chains={"rope": " ".join(f"r{i}" for i in range(8)), "tip": "r5 r6 r7"},
                      loose={"rope": P.Spring(1.2, .3, weight=0.0), **own})
        if lands:
            braid.lands("rope", on=[], ground=-50.0)
        a = roped(braid, tmp, ir, joints=8, play=lambda s: (s.play(braid.animate.shift((1.5, 0, 0)), run_time=.3), s.wait(1.5)))
        return a
    tip = P.Spring(7.0, .8, weight=0.0)
    a, b, c = bent(True, tip=tip), bent(False, tip=tip), bent(True)
    assert np.abs(a - b).max() < .5 * np.abs(a - c).max()


FOUND = (begins_touching, shrinks_to_nothing, isnt_shown, isnt_there, has_one_bone, is_stretched, is_drawn_later, has_a_joint_of_its_own_spring)


@pytest.mark.parametrize("what", FOUND, ids=lambda f: f.__name__)
def test_it_lands_when_it(what, tmp_path, pld_ir):  # noqa: F811
    what(tmp_path, pld_ir)


def test_it_lies_on_what_is_named(tmp_path, pld_ir):  # noqa: F811
    """A rope over a table that stays, and hangs over its edge."""
    table, rope = laid()
    rope.lands("rope", on=table, ground=0.0)
    a = roped(rope, tmp_path, pld_ir, table)[-1]
    assert abs(a[2:6, 1] - LAID).max() < .005 and a[7, 1] < .9


def test_it_says_what_cant_be():
    with pytest.raises(ValueError, match="hangs on no spring"):
        woman(lands=False).lands("body")
    with pytest.raises(ValueError, match="can't lie on itself"):
        woman(lands=False).lands("scarf", on=["head", "scarf"])
    with pytest.raises(ValueError, match="rub is 0 or more"):
        woman(lands=False).lands("scarf", rub=-1)
    s = P.Scene()
    s.add(woman(on=[], ground=False))
    s.wait(1)
    with pytest.raises(ValueError, match="nothing that 'scarf' could lie on"):
        s.to_wire()


def test_what_is_named_leaves_out_what_is_drawn_on_the_chain():
    r = woman(lands=False)
    P.Scene().add(r)
    face, all_of_it = (r._lain_on("scarf", on, .05) for on in (("face",), ("face", "scarf drawing", "s3")))
    assert face and len(all_of_it) == len(face)


def test_a_copy_lies_on_the_copy_of_what_was_copied_with_it():
    table, rope = laid()
    rope.lands("rope", on=table)
    alone, both = rope.copy(), P.VGroup(table, rope).copy()
    assert alone._lands["rope"][0][0].it is table and both[1]._lands["rope"][0][0].it is both[0]


def test_the_capsules_of_an_arm_go_with_it():
    r = woman(lands=False)
    P.Scene().add(r)
    before = capsules([h for h in r.get_family() if getattr(h, "_bent", None) is not None and "arm" in str(h._bent.how)])
    assert before and all(as_it_begins(c.ra) > .05 for c in before)


def test_first_values_worked_out_together_are_those_worked_out_one_by_one():
    r = woman(lands=False)
    P.Scene().add(r)
    values = [v for c in capsules(r.get_family()) for v in (*c.a, *c.b, c.ra, c.rb)]
    alone = [at_first(v) for v in values]
    with firsts():
        assert [at_first(v) for v in values] == alone
    assert len(alone) > 30 and None not in alone


# -- a bone kept to one side of a limb ------------------------------------------------------------------------------------
@pytest.mark.parametrize("side", (1, -1))
def test_a_bone_kept_beside_a_limb_clears_it_and_goes_no_farther(side):
    rng, n, worst = np.random.default_rng(3), 0, 0.0
    for _ in range(400):
        body = Capsule((x := rng.uniform(-.4, .4), y := rng.uniform(-1.4, -.6)), (x + rng.uniform(-.5, .5), y - rng.uniform(.2, .8)), *rng.uniform(.05, .25, 2))
        angle, long = -math.pi / 2 + rng.uniform(-.8, .8), rng.uniform(.5, 1.6)
        got = float(beside((0.0, 0.0), angle, long, body, side, .02, m=np))
        tip = lambda a: (long * math.cos(a), long * math.sin(a))  # noqa: E731
        assert side * (got - angle) >= -1e-12
        def clear(a):  # noqa: E306
            s, f = (float(v) for v in nearest((0.0, 0.0), tip(a), body.a, body.b, np))
            p, q = np.array(tip(a)) * s, np.array(body.a) + f * (np.array(body.b) - np.array(body.a))
            return np.hypot(*(p - q)) - body.ra - f * (body.rb - body.ra) - .02
        if got != angle:
            n += 1
            worst = max(worst, -clear(got) - .5 * abs(body.ra - body.rb))
    assert n > 50 and worst < .01
