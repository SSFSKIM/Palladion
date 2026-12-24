"""Moves of one object that overlap in time (`timeline/moves.py`).

Each figure is a tree of triangles moved by random animations that overlap, some of no length: shifts, sizes, turns,
moves to a place and beside one. Where every corner is at every frame is worked out apart from the SDK, with matrices: the moves in the order
they start (a part's before that of what holds it), each a map of the pose that those before it give at that frame."""

from __future__ import annotations

import random

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.mobject.owner import Owner
from palladion.timeline.animation import Animation, Change
from palladion.core.nodes import Group as CoreGroup

FPS = 10
CORNERS = np.array([[0, 0], [2, 0], [.5, 1.2]])


class Figure(Owner):
    """Objects that one transform carries, as one figure."""

    def __init__(self, *members):
        super().__init__(CoreGroup(), *members)


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


def _part(key, at=(0, 0)):
    return P.Polygon(*[[*c, 0] for c in CORNERS], key=key, color=P.RED, fill_opacity=1).shift([*at, 0])


def _drawn(pld_ir, s, tmp_path):
    ev = Evaluated(pld_ir, s, tmp_path)

    def corners(key, frame):
        points = ev.points(key, frame)
        return points[::4][:, :2]  # Manim's layout: four points a curve, from corner to corner

    return corners


# -- the oracle --------------------------------------------------------------------------------------------------
def _smooth(p):
    s = 1 / (1 + np.exp(5.))
    return min(max((1 / (1 + np.exp(-10 * (min(max(p, 0.), 1.) - .5))) - s) / (1 - 2 * s), 0), 1)


def _map(linear=np.eye(2), place=(0, 0)):
    out = np.eye(3)
    out[:2, :2], out[:2, 2] = linear, place
    return out


def _turn(a):
    return np.array([[np.cos(a), -np.sin(a)], [np.sin(a), np.cos(a)]])


def _box(points):
    return points.min(0), points.max(0)


class Oracle:
    """`moves`: dicts of `parts`, `start` (when it finds its object; an instant is over as another starts there, and none
    of one frame finds what another does: `found`), `begin`, `end`, `kind`, `value`, `about`."""

    def __init__(self, points):
        self.points, self.moves, self.base = points, [], {k: np.eye(3) for k in points}

    def order(self):
        def when(m):
            return m["begin"], m["begin"] < m["end"]

        left, out = sorted(self.moves, key=when), []
        while left:
            tied = [m for m in left if when(m) == when(left[0])]
            out.append(next(m for m in tied if not any(set(x["parts"]) < set(m["parts"]) for x in tied)))
            left.remove(out[-1])
        return out

    def corners(self, part, frame):
        pose = self.pose(part, self.order(), frame)
        return self.points[part] @ pose[:2, :2].T + pose[:2, 2]

    def pose(self, part, moves, frame, before=np.inf):
        out = self.base[part]
        for i, m in enumerate(moves):
            if part in m["parts"] and frame >= m["start"] and m["found"] < before:
                out = self.after(part, m, [j for j in moves[:i] if part in j["parts"]], out, frame, before)
        return out

    def after(self, part, m, earlier, pose, frame, before):
        start, seen = m["start"], m["found"]
        share = _smooth((frame - m["begin"]) / (m["end"] - m["begin"])) if m["begin"] < m["end"] else 1.
        found = np.concatenate([self.points[k] @ w[:2, :2].T + w[:2, 2] for k in m["parts"]
                                for w in [self.pose(k, self.order(), start, seen)]])
        middle = [*np.mean(_box(found), 0), 1]
        whole = [j for j in earlier if set(m["parts"]) <= set(j["parts"])]
        was = np.linalg.inv(self.pose(part, whole, start, seen))

        def carried(at):
            return self.pose(part, whole, at, before) @ was

        kind, value = m["kind"], m["value"]
        if kind == "shift":
            return _map(place=np.array(value) * share) @ pose
        if kind in ("scale", "turn"):
            linear = np.eye(2) * (1 + share * (value - 1)) if kind == "scale" else _turn(value * share)
            about = (carried(frame) @ middle)[:2] if m["about"] is None else np.array(m["about"])
            return _map(linear, about - linear @ about) @ pose
        ends = carried(m["end"])  # its box is the one it has where it gets there
        low, high = _box(found @ ends[:2, :2].T + ends[:2, 2])
        towards = np.array(m["value"]) + (0 if kind == "to" else (high - low) / 2 * [1, 0] + [.25, 0]) - (
            (low + high) / 2 - (ends @ middle)[:2])
        if frame <= m["end"] or all(j["end"] <= m["end"] for j in earlier):
            return _map(place=share * (towards - (carried(frame) @ middle)[:2])) @ pose
        out, then = pose.copy(), self.pose(part, earlier, m["end"], before)
        out[:2, 2] += towards - (ends @ middle)[:2]  # what an earlier one has left, on top of where this one ended
        assert np.allclose(then[:2, :2] - then[:2, :2], 0)
        return out


def _figure(rng, scene):
    objects, points = {}, {}
    for k in "abc":
        at = np.array([rng.uniform(-3, 3), rng.uniform(-2, 2)])
        objects[k], points[k] = _part(k, at), CORNERS + at
    pair = P.VGroup(objects["a"], objects["b"])
    whole = P.VGroup(pair, objects["c"])
    scene.add(whole)
    return Oracle(points), [(objects["a"], "a"), (objects["b"], "b"), (pair, "ab"), (whole, "abc")]


def _move(rng, oracle, targets, first, length, kinds, **when):
    h, parts = rng.choice(targets)
    kind = rng.choice(kinds)
    value = {"scale": rng.choice([.5, 1.5, 2.]), "turn": rng.choice([np.pi / 2, 1., -2.])}.get(
        kind, (rng.uniform(-3, 3), rng.uniform(-2, 2)))
    about = rng.choice([None, (1., .5)]) if kind in ("scale", "turn") else None
    oracle.moves.append({"parts": parts, "kind": kind, "value": value, "about": about, **{
        "start": first, "found": first - .5 * (not length), "begin": first, "end": first + length, **when}})
    point = {} if about is None else {"about_point": np.array([*about, 0.])}
    if kind == "turn":
        return P.Rotate(h, value, run_time=length / FPS, **point)
    chain = h.animate(run_time=length / FPS)
    return {"shift": lambda: chain.shift([*value, 0]), "scale": lambda: chain.scale(value, **point),
            "to": lambda: chain.move_to([*value, 0]), "beside": lambda: chain.next_to([*value, 0], P.RIGHT)}[kind]()


KINDS = ["shift", "scale", "turn", "to", "beside"]


@pytest.mark.parametrize("seed", range(24))
def test_moves_that_overlap_are_taken_one_on_another(pld_ir, tmp_path, seed):
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    oracle, targets = _figure(rng, s)
    plays, first = [], 0
    for _ in range(2):  # the second from where the first left it
        now = Oracle(oracle.points)
        now.base = {k: oracle.pose(k, oracle.order(), np.inf) for k in "abc"} if plays else now.base
        items = []
        for _ in range(4):
            late = rng.choice([0, 3, 5])
            item = _move(rng, now, targets, first + late, rng.choice([5, 10] if seed < 12 else [0, 0, 5, 10]), KINDS)
            items.append(P.Sequential(P.Wait(late / FPS), item) if late else item)
        s.play(P.Parallel(*items))
        plays.append((now, first, first := max(m["end"] for m in now.moves)))
        oracle = now
    corners = _drawn(pld_ir.exe, s, tmp_path)
    for now, start, end in plays:
        for frame in range(start, end):
            for k in "abc":
                np.testing.assert_allclose(corners(k, frame), now.corners(k, frame), atol=1e-6, err_msg=f"{k} {frame}")


@pytest.mark.parametrize("seed", range(4))
def test_members_of_one_group_that_overlap_are_taken_so_too(pld_ir, tmp_path, seed):
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    oracle, targets = _figure(rng, s)
    lag, items = [0, .3, .6, .5][seed], []
    for i in range(3):
        items.append(_move(rng, oracle, targets, 0, 10, KINDS, begin=i * lag * 10, end=i * lag * 10 + 10))
    s.play(P.LaggedStart(*items, lag_ratio=lag))
    corners = _drawn(pld_ir.exe, s, tmp_path)
    for frame in range(0, round(20 * lag + 10), 2):
        for k in "abc":
            np.testing.assert_allclose(corners(k, frame), oracle.corners(k, frame), atol=1e-6, err_msg=f"{k} {frame}")


# -- what another animation says of its own moves (`Change.adds`, `Change.stops`) -------------------------------------
class Way(Animation):
    """Goes `by` while another move of its object may be on, and stops that of `stops`."""

    def __init__(self, mobject, by, stops=None, back=False, **kw):
        super().__init__(mobject, **kw)
        self.by, self.stops, self.back = by, stops, back

    def changes(self):


        def value(p, cur):
            r = self.rate_func(p)
            return tuple(c + ((r - 1 if self.back else r)) * d for c, d in zip(cur, self.by, strict=True))

        return [Change(self.mobject.node, "translation", value, adds=True, stops=self.stops)]


def _middles(pld_ir, s, tmp_path, key="a"):
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    return [np.mean(_box(ev.points(key, f)[:, :2]), 0) for f in range(len(ev.frames))]


def test_a_displacement_comes_on_top_from_where_it_starts(pld_ir, tmp_path):
    s, a = P.Scene(fps=FPS), P.Square(key="a")
    s.add(a)
    s.play(a.animate(run_time=1, rate_func=P.linear).shift(P.UP),
           P.Sequential(P.Wait(.5), Way(a, P.RIGHT, back=True, run_time=.5, rate_func=P.linear)))
    s.wait(.1)
    at = _middles(pld_ir, s, tmp_path)
    np.testing.assert_allclose(at[4], (0, .4), atol=1e-6)  # before its start it adds nothing
    np.testing.assert_allclose(at[5], (-1, .5), atol=1e-6)  # then it comes back from where it says
    np.testing.assert_allclose(at[-1], (0, 1), atol=1e-6)


def test_a_move_that_is_stopped_stays_as_far_as_it_had_come(pld_ir, tmp_path):
    s, a = P.Scene(fps=FPS), P.Square(key="a")
    s.add(a)
    walk = a.animate(run_time=1, rate_func=P.linear).shift(P.UP)
    s.play(walk, P.Sequential(P.Wait(.5), Way(a, P.RIGHT, stops=walk, run_time=.5, rate_func=P.linear)))
    s.wait(.1)
    at = _middles(pld_ir, s, tmp_path)
    np.testing.assert_allclose(at[4], (0, .4), atol=1e-6)
    np.testing.assert_allclose(at[8], (.6, .5), atol=1e-6)
    np.testing.assert_allclose(at[-1], (1, .5), atol=1e-6)


# -- cases by hand ----------------------------------------------------------------------------------------------------
def test_a_figure_walks_and_is_squashed_while_its_arm_turns(pld_ir, tmp_path):
    s, body, arm = P.Scene(fps=FPS), _part("body"), _part("arm", (1, 1))
    figure = P.VGroup(body, arm)
    s.add(figure)
    s.play(figure.animate.shift(P.RIGHT * 3), P.Rotate(arm, 1.), figure.animate.scale(.5))
    corners = _drawn(pld_ir.exe, s, tmp_path)
    middle = np.mean(_box(np.concatenate([CORNERS, CORNERS + [1, 1]])), 0)
    own = np.mean(_box(CORNERS + [1, 1]), 0)
    for frame in range(10):
        r = _smooth(frame / 10)
        turned = (CORNERS + [1, 1] - own) @ _turn(r).T + own
        want = middle + [3 * r, 0] + (1 - r / 2) * (turned - middle)
        np.testing.assert_allclose(corners("arm", frame), want, atol=1e-6)


def test_a_read_after_moves_that_overlap_is_the_last_frame(pld_ir, tmp_path):
    s, a, b = P.Scene(fps=FPS), _part("a"), _part("b", (3, 1))
    both = P.VGroup(a, b)
    s.add(both)
    s.play(both.animate.shift(P.UP), P.Rotate(a, 2.), both.animate.next_to(P.LEFT, P.LEFT), a.animate.scale(2), P.Indicate(b))
    got = {k: np.array(m.get_vertices())[:, :2] for k, m in (("a", a), ("b", b))}
    s.wait(.1)
    corners = _drawn(pld_ir.exe, s, tmp_path)
    for k in "ab":
        np.testing.assert_allclose(got[k][:3], corners(k, 10)[:3], atol=1e-6)


@pytest.mark.parametrize("first", [True, False], ids=["written first", "written after"])
def test_what_starts_beside_an_entrance_from_a_side_swells_about_the_middle_as_it_comes_in(pld_ir, tmp_path, first):
    """While an earlier move goes on: the entrance is already at the start of its way on the frame both start."""
    s = P.Scene(fps=10)
    a = P.Square(key="a")
    s.add(a)
    both = [P.FadeIn(a, shift=P.UP, run_time=.2).at(.9), P.Indicate(a, run_time=.9).at(.9)]
    s.play(a.animate(run_time=.7, rate_func=P.linear).shift(P.UP).at(.6), *(both if first else both[::-1]))
    middle = np.array(_middles(pld_ir, s, tmp_path))[:, 1]
    np.testing.assert_allclose(middle[9:14], [3 / 7 - 1, 4 / 7 - .5, 5 / 7, 6 / 7, 1], atol=1e-6)


def test_a_place_by_a_box_that_turns_in_space_inside_a_turned_figure_is_refused():
    s, a = P.Scene(fps=FPS), _part("a")
    s.add(Figure(a, _part("b", (3, 1))).rotate(.5))
    s.play(P.Rotate(a, 1., axis=P.RIGHT), a.animate.next_to(P.LEFT, P.LEFT))
    with pytest.raises(DiagnosticError, match="how large it will be there is known only as the film plays"):
        s.to_wire()
