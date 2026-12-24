"""Moves of one object that overlap in time (`timeline/moves.py`).

Each figure is a tree of triangles moved by random animations that overlap, some of no length: shifts, sizes, turns,
moves to a place, beside one and along a path, wholes whose members start one after another, accents and entrances. Where
every corner is at every frame is worked out apart from the SDK, with matrices: the moves that last in the order they start
(a part's before that of what holds it), then those that don't, each a map of the pose that those before it give at that
frame. A read after the play is held against the last frame, and a figure that goes by a value which stands still against
the same one of numbers."""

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


RETURNS = ("accent", "entrance")


class Oracle:
    """`moves`: dicts of `parts`, `start` (when it finds its object; an instant is over as another starts there, and none
    of one frame finds what another does: `found`), `begin`, `end`, `kind`, `value`, `about`, `lag`."""

    def __init__(self, points):
        self.points, self.moves, self.base = points, [], {k: np.eye(3) for k in points}

    def order(self):
        def when(m):
            return m["kind"] in RETURNS, m["begin"], m["begin"] < m["end"]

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

    @staticmethod
    def share(m, part, frame):
        p = min(max((frame - m["begin"]) / (m["end"] - m["begin"]), 0.), 1.) if m["begin"] < m["end"] else 1.
        if m["kind"] == "accent":
            return _smooth(2 * p if p < .5 else 2 - 2 * p)
        if m["lag"]:
            p = p * ((len(m["parts"]) - 1) * m["lag"] + 1) - m["parts"].index(part) * m["lag"]
        return _smooth(p)

    def after(self, part, m, earlier, pose, frame, before):
        start, seen, kind, value = m["start"], m["found"], m["kind"], m["value"]
        share = self.share(m, part, frame)
        if kind in ("shift", "entrance"):
            return _map(place=np.array(value) * (share if kind == "shift" else share - 1)) @ pose
        found = {k: self.points[k] @ w[:2, :2].T + w[:2, 2] for k in m["parts"]
                 for w in [self.pose(k, self.order(), start, seen)]}
        whole, had = ([j for j in js if set(m["parts"]) <= set(j["parts"])] for js in (earlier, self.order()))

        def way(k, at):
            return self.pose(k, whole, at, before) @ np.linalg.inv(self.pose(k, had, start, seen))

        def box(at):
            """The box of what it found, and where the middle of that is, once the whole has gone on until `at`."""
            if len(found) > 1 and any(j["lag"] for j in whole + had):  # each member by itself
                low, high = _box(np.concatenate([p + way(k, at)[:2, 2] for k, p in found.items()]))
                return low, high, (low + high) / 2
            goes, points = way(part, at), np.concatenate([*found.values()])
            return *_box(points @ goes[:2, :2].T + goes[:2, 2]), (goes @ [*np.mean(_box(points), 0), 1])[:2]

        now, (low, high, end) = box(frame)[2], box(m["end"])  # its box is the one it has where it gets there
        if kind in ("scale", "accent", "turn", "width", "stretch", "lean"):
            by = value / (high - low)[0] if kind == "width" else value
            by = by if np.ndim(by) else by * np.eye(2)
            linear = _turn(value * share) if kind == "turn" else np.eye(2) + share * (by - np.eye(2))
            about = m["about"] or now + ((low + high) / 2 - end if kind == "width" else 0)
            return _map(linear, about - linear @ about) @ pose

        def placed(pose, now):
            if kind == "along":
                goal, share_ = np.array(value[0]) + share * (np.array(value[1]) - value[0]), 1
            else:
                goal, share_ = np.array(value) + (0 if kind == "to" else (high - low) / 2 * [1, 0] + [.25, 0]), share
            return _map(place=share_ * (goal - (low + high) / 2 + end - now)) @ pose

        if frame <= m["end"] or all(j["end"] <= m["end"] for j in earlier):
            return placed(pose, now)
        out, then = pose.copy(), self.pose(part, earlier, m["end"], before)
        out[:2, 2] += placed(then, end)[:2, 2] - then[:2, 2]  # what an earlier one has left, on top of where this one ended
        return out


def _figure(rng, scene, by=None):
    """`by`: a value of 1 that one property of each part goes by."""
    objects, points = {}, {}
    for k in "abc":
        at = np.array([rng.uniform(-3, 3), rng.uniform(-2, 2)])
        objects[k], points[k] = _part(k, at), CORNERS + at
        if by is not None:
            goes = rng.choice(["place", "turn", "size", None])
            if goes == "place":
                objects[k].move_to((at[0] * by, at[1] * by, 0.))
            elif goes is not None:
                getattr(objects[k], "rotate" if goes == "turn" else "scale")(.7 * by)
    pair = P.VGroup(objects["a"], objects["b"])
    whole = P.VGroup(pair, objects["c"])
    scene.add(whole)
    return Oracle(points), [(objects["a"], "a"), (objects["b"], "b"), (pair, "ab"), (whole, "abc")]


def _move(rng, oracle, targets, first, length, kinds, **when):
    h, parts = rng.choice(targets)
    kind = rng.choice(kinds)
    lag = rng.choice([.5, 1.]) if kind == "lagged" and len(parts) > 1 else 0
    kind = "shift" if kind == "lagged" else kind
    value = {"scale": rng.choice([.5, 1.5, 2.]), "turn": rng.choice([np.pi / 2, 1., -2.]), "accent": 1.2, "width": 3.}.get(
        kind, (rng.uniform(-3, 3), rng.uniform(-2, 2)))
    if kind == "along":
        value = value, (rng.uniform(-3, 3), rng.uniform(-2, 2))
    by, axis = rng.choice([.5, 1.5, -1.]), rng.choice([0, 1])
    if kind == "stretch":
        value = np.diag([by, 1.] if axis == 0 else [1., by])
    elif kind == "lean":
        value = np.array([[1., by], [.3, 1.]])
    about = rng.choice([None, (1., .5)]) if kind in ("scale", "turn") else (1., .5) if kind == "lean" else None
    oracle.moves.append({"parts": parts, "kind": kind, "value": value, "about": about, "lag": lag, **{
        "start": first, "found": first - .5 * (not length), "begin": first, "end": first + length, **when}})
    point = {} if about is None else {"about_point": np.array([*about, 0.])}
    timed = {"run_time": length / FPS}
    chain = h.animate(**timed, **({"lag_ratio": lag} if lag else {}))
    return {"shift": lambda: chain.shift([*value, 0]), "scale": lambda: chain.scale(value, **point),
            "turn": lambda: P.Rotate(h, value, **timed, **point), "width": lambda: chain.set_width(value),
            "stretch": lambda: chain.stretch(by, axis), "lean": lambda: chain.apply_matrix(value, **point),
            "to": lambda: chain.move_to([*value, 0]), "beside": lambda: chain.next_to([*value, 0], P.RIGHT),
            "along": lambda: P.MoveAlongPath(h, P.Line(*([*v, 0] for v in value)), rate_func=P.smooth, **timed),
            "accent": lambda: P.Indicate(h, **timed),
            "entrance": lambda: P.FadeIn(h, shift=np.array([*value, 0.]), rate_func=P.smooth, **timed)}[kind]()


KINDS = ["shift", "scale", "turn", "to", "beside"]
ALL = [*KINDS, "stretch", "lean", "width", "along", "lagged", "accent"]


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


def _read(h):
    """The corners of `h` after the plays so far; None where the read is refused as not known."""
    try:
        return np.array(h.get_vertices())[:, :2]
    except DiagnosticError as e:
        assert e.code == "PLAY_READ_UNKNOWN"
        return None


@pytest.mark.parametrize("seed", range(24))
def test_moves_of_every_kind_and_a_read_after_them(pld_ir, tmp_path, seed):
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    oracle, targets = _figure(rng, s)
    together, lengths = seed % 2 == 0, [10] if seed % 4 == 0 else [5, 8, 10]
    items = []
    for i in range(3):
        late = 0 if together else rng.choice([0, 3, 5])
        # two that paint one object at once are refused for that
        kinds = [*ALL, "entrance"] if i == 0 else [k for k in ALL if k != "accent" or all(m["kind"] != k for m in oracle.moves)]
        item = _move(rng, oracle, targets, late, rng.choice(lengths), kinds)
        items.append(P.Sequential(P.Wait(late / FPS), item) if late else item)
    s.play(P.Parallel(*items))
    read = {parts: _read(h) for h, parts in targets[:2]}
    if together and len(lengths) == 1:
        assert all(r is not None for r in read.values())
    s.wait(.1)
    try:
        corners, last = _drawn(pld_ir.exe, s, tmp_path), max(m["end"] for m in oracle.moves)
    except DiagnosticError as e:
        assert "each by a way of its own" in str(e) and any(m["lag"] for m in oracle.moves)
        return
    for k in "abc":
        for frame in range(last + 1):
            np.testing.assert_allclose(corners(k, frame), oracle.corners(k, frame), atol=1e-6, err_msg=f"{k} {frame}")
        if read.get(k) is not None:
            np.testing.assert_allclose(read[k], corners(k, last), atol=1e-6)


def test_a_figure_of_values_moves_as_one_of_their_numbers_or_is_refused(pld_ir, tmp_path):
    def film(seed, live):
        rng, s = random.Random(seed), P.Scene(fps=FPS)
        oracle, targets = _figure(rng, s, P.ValueTracker(1.).value if live else 1.)
        items = []
        for _ in range(2):
            late = rng.choice([0, 0, 4])
            item = _move(rng, oracle, targets, late, rng.choice([6, 10]), [k for k in ALL if k != "accent" or not items])
            items.append(P.Sequential(P.Wait(late / FPS), item) if late else item)
        s.play(P.Parallel(*items))
        read = {parts: _read(h) for h, parts in targets[:2]}
        s.wait(.1)
        (folder := tmp_path / f"{seed}-{live}").mkdir()
        return _drawn(pld_ir.exe, s, folder), read, max(m["end"] for m in oracle.moves)

    taken = 0
    for seed in range(24):
        numbers, _, last = film(seed, False)
        plain_reads.HOOK[0] = None
        try:
            values, read, _ = film(seed, True)
        except DiagnosticError as e:
            assert e.code == "PROPERTY_CONFLICT" and "follows a value" in str(e)
            continue
        taken += 1
        for k in "abc":
            for frame in range(last + 1):
                np.testing.assert_allclose(values(k, frame), numbers(k, frame), atol=1e-6, err_msg=f"{seed} {k} {frame}")
            if read.get(k) is not None:
                np.testing.assert_allclose(read[k], values(k, last), atol=1e-6)
    assert taken > 9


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


def test_a_place_by_a_box_that_turns_in_space_inside_a_turned_figure_is_refused():
    s, a = P.Scene(fps=FPS), _part("a")
    s.add(Figure(a, _part("b", (3, 1))).rotate(.5))
    s.play(P.Rotate(a, 1., axis=P.RIGHT), a.animate.next_to(P.LEFT, P.LEFT))
    with pytest.raises(DiagnosticError, match="how large it will be there is known only as the film plays"):
        s.to_wire()


def test_an_object_that_is_flat_as_another_move_starts_is_refused():
    s, a = P.Scene(fps=FPS), P.Square(key="a")
    s.add(a)
    s.play(a.animate.flip(), P.Sequential(P.Wait(.5), P.Rotate(a, 1.)))
    with pytest.raises(DiagnosticError, match="Rotate starts on the frame where an earlier animation has its object flat"):
        s.to_wire()


def test_members_that_a_whole_turns_one_after_another_have_no_known_middle():
    s, a, b = P.Scene(fps=FPS), _part("a"), _part("b", (3, 1))
    both = P.VGroup(a, b)
    s.add(both)
    s.play(both.animate(lag_ratio=1).scale(2), both.animate.move_to(P.ORIGIN))
    with pytest.raises(DiagnosticError, match="each by a way of its own.*Play them in a Sequential"):
        s.to_wire()


@pytest.mark.parametrize("lag", [.3, .4, .5, .7])
def test_a_part_that_starts_on_the_frame_of_its_whole_is_taken_first(pld_ir, tmp_path, lag):
    s, a, b, x = P.Scene(fps=30), P.Square(key="a"), P.Square(key="b").shift(P.RIGHT * 3), P.Square(key="x")
    s.add(a, b, x)
    s.play(P.LaggedStart(x.animate.shift(P.UP), a.animate.shift(P.UP), lag_ratio=lag),
           P.Sequential(P.Wait(lag), P.VGroup(a, b).animate.scale(2)))
    s.wait(.1)
    np.testing.assert_allclose(_middles(pld_ir, s, tmp_path)[-1], (-1.5, 2), atol=1e-6)
