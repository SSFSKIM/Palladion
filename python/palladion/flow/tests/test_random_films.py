"""Films at random of a line and what flows on it, against a reckoning of their own: frame by frame, by how large the line is drawn, how fast
they are said to go, and when none leaves."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.flow.tests.test_flow import ball, each

FPS = 60


def curve(rng, solid: bool):
    kind = rng.integers(5 if solid else 4)
    if kind == 0:
        a, b = rng.uniform(-3, 3, (2, 2))
        return P.Line((*a, 0), (*(b + [0, 1]), 0))
    if kind == 1:
        return P.Circle(rng.uniform(.8, 2)).shift(P.RIGHT * rng.uniform(-1, 1))
    if kind == 2:
        return P.VMobject().set_points_as_corners([(*p, 0) for p in rng.uniform(-3, 3, (4, 2))])
    if kind == 3:
        return P.CubicBezier(*[(*p, 0) for p in rng.uniform(-3, 3, (4, 2))])
    return P.Curve3D(lambda t: (np.cos(t), np.sin(t), t / 4), (0, 7))


class Pair:
    """A line, what flows on it in one group, and what is to be of them: the reckoning."""

    def __init__(self, group, full: bool, offset: float, since: int = 0, of=None):
        self.group, self.full, self.offset, self.since, self.of = group, full, offset, since, of
        self.first = since if of is None else of.first  # the frame at which the first of them came on
        self.shut: list = []  # (from which frame none leaves, or they leave again)
        self.wire, self.flow = group


def edited(m, rng, *, flat: bool):
    """Some edit of `m`, an object or what records its changes."""
    k = rng.integers(6)
    if k == 0:
        return m.shift((*rng.uniform(-1, 1, 2), 0))
    if k == 1:
        return m.scale(rng.uniform(.6, 1.5))
    if k == 2:
        return m.rotate(rng.uniform(-1, 1))
    if k == 3:
        return m.move_to((*rng.uniform(-1, 1, 2), 0))
    if k == 4:
        return m.to_edge([P.DOWN, P.UP, P.LEFT][rng.integers(3)])
    return m.next_to((*rng.uniform(-1, 1, 2), 0), P.RIGHT)


def made(seed: int):
    rng = np.random.default_rng(seed)
    solid = bool(rng.integers(2))
    wire, full = curve(rng, solid), bool(rng.integers(3))
    offset = rng.choice([0.0, .3, -.2])
    s, frame, reads = P.Scene(), 0, []
    played = bool(rng.integers(2))
    if played:  # and the flow is made after a play
        s.add(wire)
        edited(wire, rng, flat=not solid)
        s.play(edited(wire.animate(run_time=.2), rng, flat=not solid))
        frame = 12
    many = {"count": int(rng.integers(2, 7))} if rng.integers(2) else {"gap": float(rng.uniform(.7, 2))}
    thing = ball(.08) if solid else P.Triangle().scale(.1)
    flow = P.Flow(thing, along=wire, speed=float(rng.uniform(-2, 2.5)), full=full, grow=0, offset=offset, **many)
    pairs = [Pair(P.Group(wire, flow), full, offset, frame)]
    pairs[0].made = float(np.linalg.norm(wire.at(share=.41).place - wire.at(share=.13).place))
    if not played and rng.integers(2):
        edited(pairs[0].group, rng, flat=not solid)
    s.add(pairs[0].group)
    for _ in range(int(rng.integers(3, 8))):
        p = pairs[rng.integers(len(pairs))]
        k = rng.integers(8)
        if k == 0:
            s.wait(.2)
            frame += 12
        elif k in (1, 2):
            edited(p.group, rng, flat=not solid)
        elif k == 3:
            s.play(edited(p.group.animate(run_time=.3), rng, flat=not solid))
            frame += 18
        elif k == 4:
            s.play(edited(p.wire.animate(run_time=.2), rng, flat=not solid))
            frame += 12
        elif k == 5:
            speed = float(rng.uniform(-2, 2.5))
            if rng.integers(2):
                p.flow.speed = speed
            else:
                s.play(p.flow.animate(run_time=.2).set(speed=speed))
                frame += 12
        elif k == 6:
            closed = len(p.shut) % 2
            (p.flow.start if closed else p.flow.stop)()
            p.shut.append(frame)
        elif len(pairs) < 3:
            twin = p.group.copy()
            s.add(twin)
            pairs.append(Pair(twin, full, offset, frame, p))
            pairs[-1].shut, pairs[-1].made = list(p.shut), p.made
        for q in pairs:
            reads.append((frame, [np.asarray(x.get_center(), float) for x in (q.wire, q.flow, q.group)], q))
        s.wait(.1)
        frame += 6
        reads[:] = [(f if f != frame - 6 else frame - 5, *more) for f, *more in reads]
    s.wait(.2)
    return s, pairs, reads


def reckoned(p: Pair, got: dict, k: int, flow, was=None) -> tuple:
    """How far each has gone, whether it is seen, whether it is near an end, and its share of the line, at each frame."""
    course = flow._course
    t, placed = course.tracks[0].first, course.placed
    size = np.linalg.norm(got[f"b{k}"] - got[f"a{k}"], axis=1) / p.made
    rate = got[f"v{k}"] / np.maximum(size, .25)
    gone = np.r_[0.0, np.cumsum((rate[1:] + rate[:-1]) / 2 / FPS)]
    if p.of is not None:  # up to the line at which it was copied it is where that is which it is of
        gone = np.r_[was[:p.since], gone[p.since:] - gone[p.since] + was[p.since]]
    elif not p.full:
        gone = gone - gone[p.since]
    period, first = placed.period[0], p.since if p.of is None else p.first
    raw = placed.begins + (-1.0 if course.back else 1.0) * gone[:, None]
    turns = np.floor(raw / period + 1e-12)
    far = raw - turns * period

    def on(at: int, near: float):  # whether the one that is there now was under way at that frame
        x = raw[at] - turns * period
        return (x > near) & (x < t.length - near)

    seen, frame = far <= t.length, np.arange(len(gone))[:, None]
    if not p.full:
        seen &= ~on(first, 1e-6)
    for a, b in zip(p.shut[::2], [*p.shut[1::2], None], strict=False):
        left = (frame >= a) & ~on(a, -1e-6 if p.full else 1e-6)
        seen &= ~(left if b is None else left & ((frame < b) | on(b, 1e-6)))
    near = np.minimum(far, np.abs(t.length - far))
    return gone, seen, near < 2.6 / FPS * 4, far / t.length


def looked(seed: int, film) -> None:
    s, pairs, reads = made(seed)
    asked = {}
    for k, p in enumerate(pairs):
        n = len(p.flow)
        asked |= {f"{name}{k}": v for name, v in each(p.flow, "in the scene", "shown", "share").items()}
        spots = [p.wire.live.at(distance=p.flow[i].distance) for i in range(n)]
        asked |= {f"on{k}": [list(q.place) for q in spots], f"left{k}": [list(q.left) for q in spots], f"v{k}": p.flow.speed,
                  f"a{k}": list(p.wire.live.at(share=.13).place), f"b{k}": list(p.wire.live.at(share=.41).place),
                  f"wire{k}": list(p.wire.live.get_center()), f"flow{k}": list(p.flow.live.get_center()), f"both{k}": list(p.group.live.get_center())}
        asked[f"size{k}"] = p.flow.live.node.read_world(0), p.flow.live.node.read_world(1), p.flow.live.node.read_world(2)
    got = film(s, **asked)
    done = {}
    for k, p in enumerate(pairs):
        size = np.linalg.norm(got[f"size{k}"], axis=1)
        at = got[f"on{k}"] + p.offset * size[:, None, None] * got[f"left{k}"]
        off = np.linalg.norm(got[f"scene{k}"] - got[f"on{k}"], axis=2)
        near = 5e-3 if type(p.wire) in (P.VMobject, P.CubicBezier) else 2e-4  # both cut a sharp turn by less than two samples lie apart
        assert off[p.since:] == pytest.approx(np.broadcast_to(abs(p.offset) * size[:, None], off.shape)[p.since:], abs=near), k
        if type(p.wire) in (P.Line, P.Circle):
            assert got[f"scene{k}"][p.since:] == pytest.approx(at[p.since:], abs=5e-3), k
        done[id(p)], seen, edge, share = reckoned(p, got, k, p.flow, done.get(id(p.of)))
        there = slice(p.since + 1, None)
        assert np.where(edge, seen, got[f"shown{k}"] > .5)[there].tolist() == seen[there].tolist(), k
        share = 1 - share if p.flow._course.back else share
        both = (seen & ~edge)[there]
        assert got[f"share{k}"][there][both] == pytest.approx(share[there][both], abs=1e-4), k
    for frame, said, p in reads:
        k = pairs.index(p)
        if frame < p.since + 1:
            continue
        for name, v in zip(("wire", "flow", "both"), said, strict=True):
            assert got[f"{name}{k}"][frame] == pytest.approx(v, abs=1e-5), (name, k, frame)


@pytest.mark.parametrize("seed", range(24))
def test_a_film_at_random_is_as_it_is_reckoned(seed, film) -> None:
    looked(seed, film)
