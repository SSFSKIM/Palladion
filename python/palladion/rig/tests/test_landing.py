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
from palladion.rig.contact import Capsule, nearest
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


def film(bones, how, root, *more, things=(), turns=lambda t: {}, posed=still, seconds=4.0, fps=24, rub=1.5, limp=1.0, thick=0.0) -> np.ndarray:
    """Where the joints of a chain are on each frame. `things`: each at a time the two ends of a capsule, its turn, how thick it is there and whose it is, below 0 no figure's; `turns`: by how much
    the pose turns which bone."""
    n, dt, things = len(bones), 1 / fps, (*more, *things) or (lambda t: (1e3, 0.0, 1e3, 0.0, 0.0, 1.0, 1.0, 9),)
    x, y = root(0)
    state, joints = [], lambda state, at: np.cumsum([at, *((math.cos(t) * a - math.sin(t) * b, math.sin(t) * a + math.cos(t) * b) for (a, b), t in zip(bones, state[:7 * n:7]))], 0)  # noqa: E731
    for a, b in bones:
        state += [0.0, 0.0, 0.0, x, y, 0.0, 0.0]
        x, y = x + a, y + b
    state += [-1.0, 0.0, 0.0, 0.0] * n + [0.0]
    out = [joints(state, root(0))]
    for k in range(1, round(seconds * fps) + 1):
        was, now = (k - 1) * dt, k * dt
        hangs = L.Hangs(tuple(zip(root(was), root(now))), (posed(was), posed(now)), [(turns(was).get(i, 0.0), turns(now).get(i, 0.0)) for i in range(n)], (posed(was), posed(now)))
        ons = [L.On(a[:5], b[:5], b[5:7], [thick] * n, of=b[7], limb=b[7] >= 0) for a, b in ((thing(was), thing(now)) for thing in things)]
        state = L.step(bones, how, hangs, (1.0, 0.0, 0.0, 1.0), 0.0, ons, state, dt, now, rub=rub, limp=limp, m=M)
        out.append(joints(state, root(now)))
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
    a = film([(0.0, -.27)] * 12, P.Spring(1.1, .2, weight=1.0), root, FLOOR, seconds=9)
    assert np.abs(np.diff(a, axis=0)).max() < .6 and np.abs(a[-1, :, 0] - 2).max() < .01  # nothing whips, and it hangs straight down


def test_what_a_pose_has_goes_as_posed_and_isnt_flung():
    """The scarf is turned right round before the face: it passes before the head as if that weren't there."""
    round_ = lambda t: 300 * D * ease(t, .2, 1.2)  # noqa: E731
    a, b = (film(**SCARF, things=things, posed=round_, seconds=1.4)[6:] for things in ((HEAD, CHEST), ()))
    assert np.abs(a - b).max() < .05 and np.abs(np.diff(a, axis=0)).max() < 1


def test_without_rubbing_it_slides_down():
    hill = lambda t: (-2.0, 1.0, 2.0, 2.2, 0.0, .3, .3, -1)  # noqa: E731
    let_down = lambda t: (0.0, 3.6 - 1.5 * ease(t, .3, 1.0))  # noqa: E731
    a, b = (film([(0.0, -.3)] * 5, P.Spring(1.5, .3, weight=1.0), let_down, hill, rub=rub, seconds=5)[-1] for rub in (0.0, 1.5))
    assert a[-1, 0] < b[-1, 0] - .3 and through(a, hill(0)) < .02 and through(b, hill(0)) < .02


def test_what_comes_on_a_limb_end_on_slips_off_before_it():
    """A shoulder that rises under a lock's end goes up behind it; a table lifts it."""
    under = lambda of: lambda t: (-.6, y := .6 + .9 * ease(t, .5, .5), .6, y, 0.0, .3, .3, of)  # noqa: E731
    limb, thing, none = (film([(0.0, -.3)] * 6, P.Spring(1.6, .3, weight=.5), lambda t: (0.0, 3.0), *on, thick=.05, seconds=3)[-1] for on in ((under(0),), (under(-1),), ()))
    assert np.abs(limb - none).max() < 1e-6 and thing[-1, 1] > 1.8


def test_what_is_before_one_part_of_a_body_is_before_the_rest():
    """A scarf that hangs before the chest swings before an arm beside it, and is not caught by its shoulder."""
    arm = lambda t: (.45, 2.42, .6, 1.0, 0.0, .13, .1, 0)  # noqa: E731
    push = lambda t: {0: .7 * (ease(t, .3, .3) - ease(t, 1, .3))}  # noqa: E731
    by_itself, beside_it = (film(SCARF["bones"], SCARF["how"], SCARF["root"], *things, thick=.065, turns=push, seconds=4) for things in ((), (CHEST, arm)))
    assert np.abs(by_itself - beside_it).max() < 1e-9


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


def test_it_lies_on_what_is_named(tmp_path, pld_ir):  # noqa: F811
    """A rope let down over a table that stays, and hangs over its edge."""
    table = P.Rectangle(width=2.0, height=.3, fill_opacity=1, stroke_width=0).move_to((1.2, .75, 0))
    rope = P.Rig(joints={f"r{i}": (.3 * i, 2.0) for i in range(8)}, chains={"rope": " ".join(f"r{i}" for i in range(8))}, loose={"rope": P.Spring(1.2, .3, weight=1.0)})
    rope.add(P.Limb(width=.1, color="#a08040"), on="rope")
    rope.lands("rope", on=table, ground=0.0)
    s = P.Scene(fps=24)
    s.add(table, rope)
    s.play(P.Act(rope, {0: {}, (.1, 1.2): {"r0": {"shift": (0, -.9)}}}))
    s.wait(4)
    seen = watched(s, *(rope[f"r{i}"] for i in range(8)))
    a = np.array([[place(g, k)[:2] for k in seen] for g in values(s, tmp_path, pld_ir)])[-1]
    over = [k for k in range(8) if .25 < a[k, 0] < 2.1]
    assert len(over) >= 3 and all(abs(a[k, 1] - .95) < .03 for k in over)


def test_it_says_what_cant_be():
    with pytest.raises(ValueError, match="hangs on no spring"):
        woman(lands=False).lands("body")
    with pytest.raises(ValueError, match="rub is 0 or more"):
        woman(lands=False).lands("scarf", rub=-1)
    s = P.Scene()
    s.add(woman(on=[], ground=False))
    s.wait(1)
    with pytest.raises(ValueError, match="nothing that 'scarf' could lie on"):
        s.to_wire()


def test_the_capsules_of_an_arm_go_with_it():
    r = woman(lands=False)
    before = capsules([h for h in r.get_family() if getattr(h, "_bent", None) is not None and "arm" in str(h._bent.how)])
    assert before and all(as_it_begins(c.ra) > .05 for c in before)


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
