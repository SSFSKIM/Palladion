"""Random chains and groups of live places, against the rule computed on numbers.

`Thing` and `move` are the rule written a second time, on points. An object with a driver keeps
following it through every move. A coordinate that follows another object is moved by that object
alone. An object's own centre is its pivot, and a placement replaces what it names, in the order
written. A group has the one pivot its box gave when the move began.

A turn and a size that follow a value go on following it, about whatever point the script gave them:
a move turns and sizes the thing as it is at each instant, and only a width that is set ends its size's
driver. How far its box reaches is what the move found."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.core import Group
from palladion.layout.measure import LayoutBox, RecordedLayout
from palladion.mobject import Owner, using_measure_provider

from .test_moved_bindings import center

QUARTER = np.pi / 2


class Thing:
    """`at(t)` is the centre as a function of the tracker, and so are its `angle` and its `size`. `follows[i]` holds what
    coordinate `i` is taken from: `(another thing, its coordinate)`."""

    def __init__(self, key, shape, at, follows=((), ()), size=1., angle=0.):
        self.key, self.shape, self.at = key, shape, at
        self.size, self.angle = (v if callable(v) else (lambda t, v=v: v) for v in (size, angle))
        self.follows = [set(f) for f in follows]

    def half(self, t) -> float:
        """Half the width, and half the height, of the box of the square."""
        a = self.angle(t)
        return self.size(t) / 2 * (abs(np.cos(a)) + abs(np.sin(a)))

    def corner(self, t) -> np.ndarray:
        """Where its first corner is."""
        c, s = np.cos(self.angle(t)), np.sin(self.angle(t))
        return self.at(t) + self.size(t) / 2 * np.array([c - s, s + c])

    def moves_with(self, i, things, both=(True, True)) -> bool:
        """Whether what coordinate `i` is taken from goes with `things`, of which a move changes `both` coordinates or one."""
        return any(both[j] and any(o is x for x in things) or o.moves_with(j, things, both) for o, j in self.follows[i])


def edits_of(rng, names):
    out = []
    for _ in range(rng.integers(1, 4)):
        name = str(rng.choice(names))
        v, k, q = np.round(rng.uniform(-2, 2, 2), 2), float(np.round(rng.uniform(.5, 1.6), 2)), int(rng.integers(1, 4))
        out.append((name, *{"shift": (v,), "scale": (k,), "scale_about": (k, v), "rotate": (q,), "rotate_about": (q, v),
                            "move_to": (v,), "set_x": (v[0],), "set_y": (v[1],), "next_to": (v,), "set_width": (k,)}[name]))
    return out


GROUP = ["shift", "scale", "scale_about", "rotate", "rotate_about", "move_to"]
ONE = [*GROUP, "set_x", "set_y", "next_to"]
SIZED = [*ONE, "set_width"]


def authored(builder, edits):
    for name, *args in edits:
        about = {"about_point": np.array([*args[1], 0.])} if name.endswith("about") else {}
        verb = name.removesuffix("_about")
        if name == "next_to":
            builder = builder.next_to(P.Dot([*args[0], 0.]), P.UP, buff=0)
        elif name in ("shift", "move_to"):
            builder = getattr(builder, verb)(np.array([*args[0], 0.]))
        else:
            builder = getattr(builder, verb)(args[0] * (QUARTER if verb == "rotate" else 1), **about)
    return builder


def moved(p, half, centre, edit):
    """The point `p` of an object of the box `centre`, `half`, after one edit."""
    name, a, *about = edit
    if name == "shift":
        return p + a
    if name == "move_to":
        return p + a - centre
    if name == "next_to":
        return p + a + (0, .08 + half[1]) - centre
    if name in ("set_x", "set_y"):
        i = "xy".index(name[-1])
        return p + (a - centre[i]) * np.eye(2)[i]
    about = about[0] if about else centre
    if name == "set_width":
        return p
    if name.startswith("scale"):
        return about + a * (p - about)
    for _ in range(a):
        p = about + np.array([about[1] - p[1], p[0] - about[0]])
    return p


def places(edit) -> tuple:
    return {"move_to": (0, 1), "next_to": (0, 1), "set_x": (0,), "set_y": (1,)}.get(edit[0], ())


def turned(x, edits) -> None:
    quarters = sum(e[1] for e in edits if e[0].startswith("rotate"))
    x.angle = lambda t, angle=x.angle: angle(t) + quarters * QUARTER


def move_one(x, edits, now):
    at, follows, size, half = x.at, x.follows, x.size, x.half(now)
    factors, known = [], None  # of its size, and the size where a width was set
    for e in edits:
        k = e[1] if e[0].startswith("scale") else e[1] / (2 * half) if e[0] == "set_width" else 1.
        known = k * size(now) if e[0] == "set_width" and known is None else known and k * known
        half, size = half * k, lambda t, size=size, k=k: k * size(t)
        factors.append(k)

    def after(t, start=x.half(now)):
        p, half = at(t), start
        for e, k in zip(edits, factors):
            p = moved(p, (half, half), p, e)
            half *= k
        return p

    for e in edits:
        follows = [set() if i in places(e) else f for i, f in enumerate(follows)]
        if e[0].startswith("rotate") and e[1] % 2 and (e[0] == "rotate_about"):
            follows = follows[::-1]
    x.at, x.follows, x.size = after, follows, size if known is None else lambda t: known
    turned(x, edits)


def move_group(things, edits, t):
    half, steps = np.array([x.half(t) for x in things])[:, None], []
    both = [any(e[0] != "shift" or e[1][j] for e in edits) for j in range(2)]  # a shift along one axis leaves the other
    held = [[x.moves_with(i, things, both) for i in range(2)] for x in things]
    for x, h in zip(things, held):
        def after(t, at=x.at, h=h):
            p = q = at(t)
            for s in steps:
                q = moved(q, *s)
            return np.where(h, p, q)

        if not any(h) and sum(e[1] for e in edits if e[0].startswith("rotate")) % 2:
            x.follows = x.follows[::-1]
        x.at = after
    for e in edits:  # each by the box of where the ones before it have left the things
        points = np.array([x.at(t) for x in things])
        lo, hi = (points - half).min(0), (points + half).max(0)
        steps.append(((hi - lo) / 2, (lo + hi) / 2, e))
        half = half * (e[1] if e[0].startswith("scale") else 1)
    for x in things:
        x.size = lambda t, size=x.size: size(t) * np.prod([e[1] for e in edits if e[0].startswith("scale")])
        turned(x, edits)


def turn_and_size(rng, x, t, log) -> None:
    """A turn and a size of `x` by the value `t`, about its middle or a point: before the film."""
    a, b = np.round(rng.uniform(-1, 1, 2), 2)
    k, m = np.round(rng.uniform(.8, 1.2), 2), np.round(rng.uniform(-.15, .2), 2)
    for what in rng.permutation(["turn", "size", "turn"])[:rng.integers(1, 4)]:
        p = np.round(rng.uniform(-1, 1, 2), 2) if rng.random() < .5 and not any(x.follows) else None
        about = {} if p is None else {"about_point": np.array([*p, 0.])}
        log(x.key, what, (a, b) if what == "turn" else (k, m), p)
        at, angle, size = x.at, x.angle, x.size
        if what == "turn":
            x.shape.rotate(a + b * t.value, **about)
            x.angle = lambda t, angle=angle: angle(t) + a + b * t
            if p is not None:
                x.at = lambda t, at=at, p=p: p + np.array([[np.cos(a + b * t), -np.sin(a + b * t)],
                                                           [np.sin(a + b * t), np.cos(a + b * t)]]) @ (at(t) - p)
        else:
            x.shape.scale(k + m * t.value, **about)
            x.size = lambda t, size=size: size(t) * (k + m * t)
            if p is not None:
                x.at = lambda t, at=at, p=p: p + (k + m * t) * (at(t) - p)


def film(seed, owned=False, row=False, plays=6, log=lambda *x: None, turns=False):
    """A scene, and where the rule puts each thing at the end of each play."""
    rng = np.random.default_rng(seed)
    t, s, things = P.ValueTracker(1.), P.Scene(fps=10), []
    s.add(t)

    def vector(most):
        return np.round(rng.uniform(-most, most, 2), 2)

    for k in range(3):
        a, b = vector(2), vector(1) * (k != 2)  # the last has no driver
        shape = P.Square(1., key=f"s{k}")
        if owned and k == 0:
            shape.shift((float(a[0]) + b[0] * t.value, float(a[1]) + b[1] * t.value, 0.))
            g = Group()
            g.translation, g.angle, g.scale = (1., -1., 0.), QUARTER, (2., 2., 1.)
            s.add(Owner(g, shape))
            things.append(Thing("s0", shape, lambda t, a=a, b=b: np.array(
                [1 - 2 * (a + b * t)[1], -1 + 2 * (a + b * t)[0]]), size=2., angle=QUARTER))
            continue
        shape.shift((float(a[0]) + b[0] * t.value, float(a[1]) + b[1] * t.value, 0.) if b.any() else [*a, 0.])
        things.append(Thing(f"s{k}", shape, lambda t, a=a, b=b: a + b * t))
    if row:
        one, two = P.Square(1., key="one"), P.Square(1., key="two")
        s.add(P.Flex(one, two, gap=.5))
        things += [Thing("one", one, lambda t: np.array([-.75, 0.])), Thing("two", two, lambda t: np.array([.75, 0.]))]
    for k in range(3):
        of, off, free, slope = things[rng.integers(0, len(things))], vector(1), vector(2), vector(1)
        axes = [(0, 1), (0,), (1,)][rng.integers(0, 3)]
        live, shape = of.shape.live.get_center(), P.Square(1., key=f"f{k}")
        shape.shift((*(live[i] + off[i] if i in axes else free[i] + slope[i] * t.value for i in range(2)), 0.))
        log(f"f{k}", of.key, axes)
        things.append(Thing(f"f{k}", shape, lambda t, of=of, off=off, axes=axes, free=free, slope=slope: np.where(
            [i in axes for i in range(2)], of.at(t) + off, free + slope * t),
            [{(of, i)} if i in axes else set() for i in range(2)]))
    if turns:
        for x in things:
            if x.shape.node.parent is None and rng.random() < .7:
                turn_and_size(rng, x, t, log)
    s.add(*(x.shape for x in things if x.shape.node.parent is None))
    s.wait(.1)
    now, frame, said = 1., 1, [(0, {x.key: (x.at(1.), x.corner(1.)) for x in things})]
    for _ in range(plays):
        run = float(rng.choice([0, .2, .5]))
        if rng.random() < .5:
            x, edits = things[rng.integers(0, len(things))], edits_of(rng, SIZED if turns else ONE)
            if any(e[0] == "set_width" for e in edits):  # with a turn in one chain it is refused
                edits = [e for e in edits if not e[0].startswith("rotate")]
            log(run, x.key, edits)
            s.play(authored(x.shape.animate(run_time=run), edits))
            move_one(x, edits, now)
        else:
            some = [things[i] for i in rng.permutation(len(things))[:rng.integers(1, len(things) + 1)]]
            edits = edits_of(rng, GROUP)
            if any(len({x.moves_with(i, some) for i in range(2)}) == 2 for x in some):  # a turn of these is refused
                edits = [e for e in edits if not e[0].startswith("rotate")] or [("shift", vector(1))]
            log(run, [x.key for x in some], edits)
            s.play(authored(P.VGroup(*(x.shape for x in some)).animate(run_time=run), edits))
            move_group(some, edits, now)
        now, frame = float(np.round(rng.uniform(-1, 3), 2)), frame + round(run * 10) + 3
        s.play(t.animate(run_time=.2).set_value(now))
        s.wait(.1)
        said.append((frame - 1, {x.key: (x.at(now), x.corner(now)) for x in things}))
    s.wait(.2)
    return s, said


class _Row(RecordedLayout):
    """The row of two squares, as the daemon measures it for a scene."""

    def layout_boxes(self, request):
        return [LayoutBox(x - w, -.5, x + w, .5, x, 0., -.5) for x, w in ((0., 1.25), (-.75, .5), (.75, .5))]


def agree(ev, said):
    for frame, at in said:
        for key, (want, corner) in at.items():
            np.testing.assert_allclose(center(ev, key, frame)[:2], want, atol=1e-5, err_msg=f"{key} at {frame}")
            np.testing.assert_allclose(ev.points(key, frame)[0, :2], corner, atol=1e-5, err_msg=f"{key}'s corner at {frame}")


@pytest.mark.parametrize("seed", [*range(40), 997, 1635, 1895, 1980])  # (three with a follower of what an earlier play took off)
def test_random_moves_of_live_places_follow_the_rule(pld_ir, seed):
    s, said = film(seed, owned=bool(seed % 2))
    agree(Evaluated(pld_ir.exe, s, pld_ir.tmp), said)


@pytest.mark.parametrize("seed", [*range(200, 260), 943])
def test_random_moves_of_what_a_value_turns_and_sizes_follow_the_rule(pld_ir, seed):
    s, said = film(seed, owned=bool(seed % 2), turns=True)
    agree(Evaluated(pld_ir.exe, s, pld_ir.tmp), said)


@pytest.mark.parametrize("seed", [*range(100, 112), 159, 162])
def test_random_moves_of_a_rows_items_follow_the_rule(pld_ir, release, seed):  # noqa: F811
    with using_measure_provider(_Row()):
        s, said = film(seed, row=True)
    agree(_run(s, pld_ir.tmp, pld_ir.exe), said)
