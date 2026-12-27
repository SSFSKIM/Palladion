"""Moves of one object that overlap in time (`timeline/moves.py`).

Each figure is a tree of triangles moved by random animations that overlap, some of no length: shifts, sizes and turns
about the middle, a point or an edge, moves to a place, beside one and along a path, some of which size or turn too, wholes
whose members start one after another, accents and entrances. Where every corner is at every frame is worked out apart from
the SDK, on the points (`Script`). A read after the play is held against the last frame."""

from __future__ import annotations

import json
import random
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion import runner
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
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


# -- the oracle: the rule on points ------------------------------------------------------------------------------
def _smooth(p):
    s = 1 / (1 + np.exp(5.))
    return min(max((1 / (1 + np.exp(-10 * (min(max(p, 0.), 1.) - .5))) - s) / (1 - 2 * s), 0), 1)


RATES = {"smooth": _smooth, "linear": lambda p: p, "back": lambda p: _smooth(2 * p if p < .5 else 2 - 2 * p)}


def _affine(linear=np.eye(2), about=(0, 0), way=(0, 0)):
    """`x -> linear (x - about) + about + way`."""
    out = np.eye(3)
    out[:2, :2], out[:2, 2] = linear, np.asarray(about) - linear @ np.asarray(about) + way
    return out


def _to(m, points):
    return np.asarray(points) @ m[:2, :2].T + m[:2, 2]


def _turn(a):
    return np.array([[np.cos(a), -np.sin(a)], [np.sin(a), np.cos(a)]])


def _box(points):
    return points.min(0), points.max(0)


def _anchor(points, edge):
    """The middle of the box of `points`, or of its side or corner towards `edge`."""
    low, high = _box(points)
    return (low + high) / 2 + np.asarray(edge) * (high - low) / 2


class ByItsOwnWay(Exception):
    """Members of a whole have each gone a way of their own: nothing says how the whole has."""


class Script:
    """Where every object's points are, by the rule in the words the authors have it in. Moves count in the order they
    start; each acts on the points as the earlier ones have them at that moment, and a move to a place puts the middle or a
    side of its object there. What still runs from before then goes on turning and sizing about the middle where its object
    now stands, and takes that the rest of its way. What leaves its object as it was comes on top of all that, and is seen by
    nothing else.

    A move: `parts`; `kind` "way" (by `value`), "map" (`value(share)` a matrix, about the middle, the point `about` or the
    side `edge`), "place" (the middle or `edge` to `value`, with `size` and `turn` on the way), "along" (the middle on a line
    of two points) or "width"; `start`, the frame that finds the object; `begin` and `end`; `rate`; `lag`; `back`, whether it
    leaves its object as it was; `from_end`, for a way that ends where the object was."""

    def __init__(self, points):
        self.points, self.moves, self.worked_out = points, [], {}

    def _once(self, key, make):
        if key not in self.worked_out:
            self.worked_out[key] = make()
        return self.worked_out[key]

    def add(self, **m):
        self.worked_out.clear()
        self.moves.append({"about": None, "edge": (0, 0), "rate": "smooth", "lag": 0, "back": False, "size": 1., "turn": 0., **m})

    # the order
    def order(self):
        return self._once("order", self._order)

    def _order(self):
        def when(m):
            return m["back"], np.ceil(m["begin"] - .5 - 1e-9), m["begin"] < m["end"]

        left, out = sorted(self.moves, key=when), []
        while left:
            tied = [m for m in left if when(m) == when(left[0])]
            out.append(next(m for m in tied if not any(set(x["parts"]) < set(m["parts"]) for x in tied)))
            left.remove(out[-1])
        return out

    def known(self, part, t) -> bool:
        """Whether the rule says where `part` is at `t`: how a move that turns its object and takes it to a place goes there
        while another does too is no part of it, only where it ends. What starts or ends meanwhile finds it on that way."""
        for m in (m for m in self.moves if m["kind"] == "place" and m["turn"] and t > m["start"]):
            others = [j for j in self.moves if j is not m and not j["back"] and j["start"] < m["end"] and j["end"] > m["start"]]
            if others and part in m["parts"] and t < m["end"] or len(others) > 1 and any(
                    m["start"] < u < m["end"] for j in others for u in (j["start"], j["end"])):
                return False
        return True

    def corners(self, part, t):
        return _to(self.body({part}, self.order(), t), self.points[part])

    # how a body, all that `whole` names as one, has been moved
    def body(self, whole, moves, t, seen=None):
        return self._once((frozenset(whole), tuple(map(id, moves)), t, seen), lambda: self._body(whole, moves, t, seen))

    def _body(self, whole, moves, t, seen):
        out = np.eye(3)
        for i, m in enumerate(moves):
            if whole <= set(m["parts"]) and t >= m["start"] and (seen is None or seen(m)):
                if m["lag"] and len(whole) > 1:
                    raise ByItsOwnWay
                late = [j for j in moves[:i] if whole <= set(j["parts"]) and j["end"] > m["end"] and (seen is None or seen(j))]
                if m["kind"] in ("place", "along") and t > m["end"] and late:
                    out = self.goes_on(late, moves[:i], m, whole, t, seen)
                else:
                    out = self.map(m, whole, moves[:i], t, seen) @ out
        return out

    def goes_on(self, late, before, m, whole, t, seen):
        """Once `m` has put its object at a place: as it would be without that, as `m` has it turned and sized, about where
        the middle goes from there."""
        own, end = set(m["parts"]), m["end"]

        def at(j, moves, u):
            """Where the middle of what `j` found is, once `moves` have taken it on until `u`."""
            parts = set(j["parts"])
            try:
                way = self.body(parts, moves, u) @ np.linalg.inv(self.had(j))
            except ByItsOwnWay:  # as `whole` has been taken with it
                now, had = ([x for x in js if parts <= set(x["parts"])] for js in (moves, self.order()))
                way = self.body(whole, now, u) @ np.linalg.inv(self.body(whole, had, j["start"], self.before(j)))
            return _to(way, self.middle(j))

        late = [j for j in late if own <= set(j["parts"])]  # what moves a part of it only is in where that would be
        middle, about = at(m, [*before, m], end), [at(j, [*before, m], end) for j in late]
        for i, j in enumerate(late):
            earlier, its = before[:before.index(j)], m if set(j["parts"]) == own else j
            way = [at(its, moves, u) for u in (t, end) for moves in ([*earlier, j], earlier)]
            turns = [self.map(j, whole, earlier, u, seen)[:2, :2] for u in (t, end)]
            rest = _affine(np.eye(2) if its is m else turns[0] @ np.linalg.inv(turns[1]), about[i], (way[0] - way[1]) - (way[2] - way[3]))
            middle, about = _to(rest, middle), [_to(rest, a) if set(k["parts"]) <= set(j["parts"]) else a for k, a in zip(late, about)]
        without = at(m, before, t)
        return _affine(self.map(m, whole, before, end, seen)[:2, :2], without, middle - without) @ self.body(whole, before, t, seen)

    # what a move found, of what lasts
    def before(self, m):
        """Whether `j` had moved what `m` found: an instant is over as another move starts there, and none of one frame
        finds what another does."""
        return self._once(("before", id(m)), lambda: lambda j: not j["back"] and (j["start"] < m["start"] or j["start"] == m["start"] and j["begin"] == j["end"] < m["end"]))

    def found(self, m):
        return self._once(("found", id(m)), lambda: self._found(m))

    def _found(self, m):
        return np.concatenate([_to(self.body({k}, self.order(), m["start"], self.before(m)), self.points[k]) for k in m["parts"]])

    def had(self, m):
        return self.body(set(m["parts"]), self.order(), m["start"], self.before(m))

    def middle(self, m):
        return _anchor(self.found(m), (0, 0))

    def gone(self, m, before, t):
        """The points of what `m` found and their middle, once the moves of that whole have taken them on until `t`."""
        try:
            way = self.body(set(m["parts"]), before, t) @ np.linalg.inv(self.had(m))
            return _to(way, self.found(m)), _to(way, self.middle(m))
        except ByItsOwnWay:
            out = []
            for k in m["parts"]:  # each as far as it has come
                found = _to(self.body({k}, self.order(), m["start"], self.before(m)), self.points[k])
                had, now = (self.body({k}, [j for j in js if set(m["parts"]) <= set(j["parts"])], u, seen) for js, u, seen in (
                    (self.order(), m["start"], self.before(m)), (before, t, None)))
                out.append(_to(now @ np.linalg.inv(had), found))
            return np.concatenate(out), _anchor(np.concatenate(out), (0, 0))

    def map(self, m, whole, before, t, seen):
        share, kind, value = self.share(m, whole, t), m["kind"], m["value"]
        if kind == "way":
            return _affine(way=np.array(value) * (share - (1 if m["back"] and m["rate"] != "back" else 0)))
        if kind == "map" and m["about"] is not None:
            return _affine(value(share), m["about"])
        _, middle = self.gone(m, before, t)
        if kind == "map" and m["edge"] == (0, 0):
            return _affine(value(share), middle)
        # by its box: as it is at the end of the move (now, where that leaves its object as it was), about the middle
        points, then = self.gone(m, before, t if m["back"] else m["end"])
        box = points - then + middle
        if kind == "map":
            return _affine(value(share), _anchor(box, m["edge"]))
        if kind == "width":
            if not np.ptp(box[:, 0]):
                raise ByItsOwnWay  # nothing is as wide as asked of what is flat
            return _affine((1 + share * (value / np.ptp(box[:, 0]) - 1)) * np.eye(2), _anchor(box, (0, 0)))
        centre = _anchor(box, (0, 0))
        if kind == "along":
            return _affine(way=np.array(value[0]) + share * (np.array(value[1]) - value[0]) - centre)
        there = _affine(m["size"] * _turn(m["turn"]), centre)
        there[:2, 2] += np.array(value) - _anchor(_to(there, box), m["edge"])
        if m["turn"]:  # one turn, about the point that stays where it is
            return _affine(_turn(share * m["turn"]), np.linalg.solve(np.eye(2) - there[:2, :2], there[:2, 2]))
        return np.eye(3) + share * (there - np.eye(3))

    @staticmethod
    def share(m, whole, t):
        p = min(max((t - m["begin"]) / (m["end"] - m["begin"]), 0.), 1.) if m["begin"] < m["end"] else 1.
        if m["lag"]:
            p = min(max(p * ((len(m["parts"]) - 1) * m["lag"] + 1) - m["parts"].index(min(whole)) * m["lag"], 0.), 1.)
        return RATES[m["rate"]](p)


def _figure(rng, scene, by=None, figure=P.VGroup):
    """`by`: a value of 1 that one property of each part goes by."""
    objects, points = {}, {}
    for k in "abc":
        at, drawn = np.array([rng.uniform(-3, 3), rng.uniform(-2, 2)]), rng.choice([(0, 0), (1, -.6), (-.5, -.4)])
        points[k] = CORNERS + drawn + at  # the point it is placed by isn't its middle
        objects[k] = P.Polygon(*[[*c, 0] for c in CORNERS + drawn], key=k, color=P.RED, fill_opacity=1).shift([*at, 0])
        if by is not None:
            goes, middle = rng.choice(["place", "turn", "size", None]), np.mean(_box(points[k]), 0)
            if goes == "place":
                objects[k].move_to((middle[0] * by, middle[1] * by, 0.))
            elif goes is not None:
                getattr(objects[k], "rotate" if goes == "turn" else "scale")(.7 * by)
                points[k] = _to(_affine(_turn(.7) if goes == "turn" else .7 * np.eye(2), middle), points[k])
    pair = P.VGroup(objects["a"], objects["b"])
    whole = figure(pair, objects["c"])
    scene.add(whole)
    return Script(points), [(objects["a"], "a"), (objects["b"], "b"), (pair, "ab"), (whole, "abc")]


EDGES = [(-1, 0), (1, 0), (0, -1), (1, 1)]


def _move(rng, script, targets, first, length, kinds, point=None, **when):
    """A random move of the SDK, and the same in the words of `Script`."""
    h, parts = rng.choice(targets)
    kind, timed = rng.choice(kinds), {"run_time": length / FPS}
    goal, edge = (rng.uniform(-3, 3), rng.uniform(-2, 2)), rng.choice(EDGES)
    lag = rng.choice([.5, 1.]) if kind == "lagged" and len(parts) > 1 else 0
    size, angle = rng.choice([.5, 1.5, 2.]), rng.choice([np.pi / 2, 1., -2.])
    point = rng.choice([{}, {"about_point": np.array([1., .5, 0])}, {"about_edge": np.array([*edge, 0.])}]) if point is None else point
    where = {"about": (1., .5)} if "about_point" in point else {"edge": edge} if point else {}
    chain = h.animate(**timed, **({"lag_ratio": lag} if lag else {}))
    back = h.animate(**timed, rate_func=P.there_and_back)
    at, ways = np.array([*goal, 0.]), np.array([*edge, 0.])
    even, turned = (lambda r, k=size: (1 + r * (k - 1)) * np.eye(2)), lambda r, a=angle: _turn(r * a)
    k, axis = rng.choice([.5, 1.5, -.8]), rng.choice([0, 1])
    across = {} if edge[axis] == 0 and "edge" in where else where  # a side it isn't stretched along: about the middle
    toward = lambda m: lambda r: np.eye(2) + r * (m - np.eye(2))  # every point goes straight to its image
    wide, bent = toward(np.diag([k, 1.] if axis == 0 else [1., k])), toward(np.array([[1., k], [.3, 1.]]))
    said, make = {
        "shift": ({"kind": "way", "value": goal}, lambda: chain.shift(at)),
        "lagged": ({"kind": "way", "value": goal, "lag": lag}, lambda: chain.shift(at)),
        "scale": ({"kind": "map", "value": even, **where}, lambda: chain.scale(size, **point)),
        "turn": ({"kind": "map", "value": turned, **where}, lambda: chain.rotate(angle, **point) if "edge" in where else
                 P.Rotate(h, angle, **timed, **point)),  # Manim's Rotate turns about the middle whatever edge it is given
        "flip": ({"kind": "map", "value": lambda r: np.diag([1 - 2 * r, 1.])}, lambda: chain.flip()),  # through a flat one, halfway
        "stretch": ({"kind": "map", "value": wide, **across}, lambda: chain.stretch(k, axis, **point)),
        "lean": ({"kind": "map", "value": bent, "about": (1., .5)},
                 lambda: chain.apply_matrix(bent(1.), about_point=np.array([1., .5, 0.]))),
        "turning": ({"kind": "map", "value": lambda r: _turn(r * 5), "rate": "linear"}, lambda: P.Rotating(h, angle=5., **timed)),
        "to": ({"kind": "place", "value": goal}, lambda: chain.move_to(at)),
        "beside": ({"kind": "place", "value": np.add(goal, .25 * np.array(edge)), "edge": tuple(-e for e in edge)}, lambda: chain.next_to(at, ways)),
        "sized to": ({"kind": "place", "value": goal, "size": size}, lambda: chain.scale(size).move_to(at)),
        "turned to": ({"kind": "place", "value": goal, "turn": angle}, lambda: chain.rotate(angle).move_to(at)),
        "width": ({"kind": "width", "value": 3.}, lambda: chain.set_width(3.)),
        "along": ({"kind": "along", "value": (goal, edge)}, lambda: P.MoveAlongPath(h, P.Line(at, ways), rate_func=P.smooth, **timed)),
        "accent": ({"kind": "map", "value": lambda r: even(r, 1.2), "rate": "back", "back": True}, lambda: P.Indicate(h, **timed)),
        "there and back": ({"kind": "map", "value": even, "rate": "back", "back": True, **where}, lambda: back.scale(size, **point)),
        "stretch and back": ({"kind": "map", "value": wide, "rate": "back", "back": True, **across}, lambda: back.stretch(k, axis, **point)),
        "way and back": ({"kind": "way", "value": goal, "rate": "back", "back": True}, lambda: back.shift(at)),
        "entrance": ({"kind": "way", "value": goal, "back": True}, lambda: P.FadeIn(h, shift=at, rate_func=P.smooth, **timed)),
        "grows": ({"kind": "map", "value": lambda r: r * np.eye(2), "edge": edge, "back": True}, lambda: P.GrowFromEdge(h, ways, **timed)),
    }[kind]
    script.add(parts=parts, name=kind, paints=kind in PAINTS, **said, **{"start": first, "begin": first, "end": first + length, **when})
    return make()


KINDS = ["shift", "scale", "turn", "to", "beside", "sized to", "stretch"]
BACK = ["accent", "there and back", "stretch and back", "way and back", "entrance", "grows"]
ALL = [*KINDS, "lean", "turned to", "width", "along", "lagged", "turning", *BACK]
PAINTS = {"accent", "entrance"}  # two of these on one object are refused for their paint
REFUSED = ("each by a way of its own", "is known only as the film plays", "flat (a flip is", "flat on that frame",
           "may collapse it to a scale of 0")


def _held(corners, script, first, last, atol=1e-5):
    for frame in range(first, last):
        for k in filter(lambda k: script.known(k, frame), "abc"):
            # what is flat for a moment is drawn a millionth wide (`frame._THIN`)
            np.testing.assert_allclose(corners(k, frame), script.corners(k, frame), atol=atol, err_msg=f"{k} {frame}")


@pytest.mark.parametrize("seed", range(32))
def test_moves_that_overlap_are_taken_one_on_another(pld_ir, tmp_path, seed):
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    script, targets = _figure(rng, s)
    plays, first = [], 0
    for _ in range(2):  # the second from where the first left it
        now = Script({k: script.corners(k, 1e9) for k in "abc"} if plays else script.points)
        items = []
        for _ in range(4):
            late = rng.choice([0, 3, 5])
            item = _move(rng, now, targets, first + late, rng.choice([5, 10] if seed % 2 else [0, 0, 5, 10, 15]), KINDS)
            items.append(P.Sequential(P.Wait(late / FPS), item) if late else item)
        s.play(P.Parallel(*items))
        plays.append((now, first, first := max(m["end"] for m in now.moves)))
        script = now
    corners = _drawn(pld_ir.exe, s, tmp_path)
    for play in plays:
        _held(corners, *play)


@pytest.mark.parametrize("seed", range(16))
def test_moves_that_stretch_and_lean_overlap_so_too(pld_ir, tmp_path, seed):
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    script, targets = _figure(rng, s)
    items = []
    for i in range(4):
        late = rng.choice([0, 3, 5])
        item = _move(rng, script, targets, late, rng.choice([0, 5, 10, 15]), ["stretch", "lean"] if i % 2 else KINDS)
        items.append(P.Sequential(P.Wait(late / FPS), item) if late else item)
    s.play(P.Parallel(*items))
    # A lean that goes on after a place takes the middle of the box that one found, which isn't the leaned middle of its
    # own: up to about a thousandth of a unit, which nothing in the rule says.
    _held(_drawn(pld_ir.exe, s, tmp_path), script, 0, max(m["end"] for m in script.moves), atol=2e-3)


@pytest.mark.parametrize("seed", range(8))
def test_members_of_one_group_that_overlap_are_taken_so_too(pld_ir, tmp_path, seed):
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    script, targets = _figure(rng, s)
    lag, items = [0, .3, .6, .5, .15, .25, .45, 1.][seed % 8], []
    for i in range(3):
        first = i * lag * 10
        items.append(_move(rng, script, targets, 0 if lag < 1 else first, 10, KINDS, begin=first, end=first + 10))
    s.play(P.LaggedStart(*items, lag_ratio=lag))
    _held(_drawn(pld_ir.exe, s, tmp_path), script, 0, round(20 * lag + 10))


def _read(h):
    """The corners of `h` after the plays so far; None where the read is refused as not known."""
    try:
        return np.array(h.get_vertices())[:, :2]
    except DiagnosticError as e:
        assert e.code == "PLAY_READ_UNKNOWN"
        return None


def _some(rng, script, targets, late, lengths, n=3, kinds=ALL, then=0.):
    """`n` random moves of `kinds`, which start at `late` frames, some (`then`) with another right after them."""
    items = []
    for _ in range(n):
        start = first = rng.choice(late)
        row = [P.Wait(first / FPS)] if first else []
        while len(row) < 2 or not isinstance(row[0], P.Wait) or rng.random() < then:
            length = rng.choice([x for x in lengths if x or all(m["begin"] < m["end"] or m["end"] != first for m in script.moves)])
            painted = any(m.get("paints") for m in script.moves)
            row.append(_move(rng, script, targets, first, length, [k for k in kinds if not (
                painted and k in PAINTS or not length and k in (*BACK, "along"))]))
            first += length
            if rng.random() >= then or first - start > 20:
                break
        items.append(P.Sequential(*row) if len(row) > 1 else row[0])
    return items


def _judged(pld_ir, s, script, tmp_path, read=None):
    """Whether the film is drawn: then as the rule has it."""
    s.wait(.1)
    try:
        corners, last = _drawn(pld_ir.exe, s, tmp_path), max(m["end"] for m in script.moves)
        _held(corners, script, 0, last + 1)
    except (DiagnosticError, NotImplementedError, ByItsOwnWay, np.linalg.LinAlgError) as e:
        assert isinstance(e, (ByItsOwnWay, np.linalg.LinAlgError)) or any(why in str(e) for why in REFUSED), e
        return False
    for k in read or ():
        if read[k] is not None:
            np.testing.assert_allclose(read[k], corners(k, last), atol=1e-6)
    return True


@pytest.mark.parametrize("seed", range(60))
def test_moves_of_every_kind_and_a_read_after_them(pld_ir, tmp_path, seed):
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    script, targets = _figure(rng, s)
    together, lengths = seed % 3 == 0, [10] if seed % 6 == 0 else [5, 8, 10, 14]
    s.play(P.Parallel(*_some(rng, script, targets, [0] if together else [0, 3, 5], lengths)))
    read = {parts: _read(h) for h, parts in targets[:2]}
    if together and len(lengths) == 1:
        assert all(r is not None for r in read.values())
    _judged(pld_ir, s, script, tmp_path, read)


UPRIGHT = [k for k in ALL if k not in ("turn", "turned to", "turning")]


@pytest.mark.parametrize("seed", range(80))
def test_moves_after_moves_beside_others(pld_ir, tmp_path, seed):
    """Instants, one of twice another's length, flips, and turns before and after an accent, all beside a longer move."""
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    script, targets = _figure(rng, s)
    kinds = [ALL, [*UPRIGHT, *["flip"] * 4], ["turn", "turn", "scale", *BACK]][seed % 3]
    long = [_move(rng, script, targets, 0, 20, ["shift", "flip" if kinds[-1] == "flip" else "to"])]
    s.play(P.Parallel(*long, *_some(rng, script, targets, [0, 5], [0, 5, 5, 10, 10], 2, kinds, then=.7)))
    _judged(pld_ir, s, script, tmp_path, {parts: _read(h) for h, parts in targets[:2]})


@pytest.mark.parametrize("seed", range(40))
def test_a_figure_moves_while_parts_of_it_are_accented(pld_ir, tmp_path, seed):
    """One whose parts one transform carries, as a text's letters: a place it takes by its box is that of its parts at rest."""
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    script, targets = _figure(rng, s, figure=Figure)
    parts, whole = targets[:2], targets[3:]
    items = [P.Sequential(P.Wait(first / FPS), _move(rng, script, [part], first, length, ["accent" if k == 0 else "there and back"], point={}))
             for k, part in enumerate(rng.sample(parts, rng.choice([1, 2])))
             for first, length in [(rng.choice([1, 2, 4]), rng.choice([8, 10, 16]))]]
    lasting = [k for k in ALL if k not in (*BACK, "lagged", "turned to")]
    items += _some(rng, script, whole, [0, 3, 6], [0, 5, 10, 10], 1 + seed % 2, lasting, then=.6)
    s.play(P.Parallel(*items))
    _judged(pld_ir, s, script, tmp_path)


def test_a_figure_of_values_moves_as_the_rule_has_its_numbers_or_is_refused(pld_ir, tmp_path):
    taken = 0
    for seed in range(40):
        plain_reads.HOOK[0] = None
        rng, s = random.Random(seed), P.Scene(fps=FPS)
        script, targets = _figure(rng, s, P.ValueTracker(1.).value)
        s.play(P.Parallel(*_some(rng, script, targets, [0, 0, 4], [6, 10], 2)))
        read = {parts: _read(h) for h, parts in targets[:2]}
        s.wait(.1)
        (folder := tmp_path / str(seed)).mkdir()
        try:
            corners, last = _drawn(pld_ir.exe, s, folder), max(m["end"] for m in script.moves)
        except DiagnosticError as e:
            assert e.code == "PROPERTY_CONFLICT" and "follows a value" in str(e) or any(why in str(e) for why in REFUSED), e
            continue
        taken += 1
        _held(corners, script, 0, last + 1)
        for k in "ab":
            if read[k] is not None:
                np.testing.assert_allclose(read[k], corners(k, last), atol=1e-6)
    assert taken > 20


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


# -- moves that went wrong once, each with the box it is to end in, or to have at a frame ---------------------------
def _wait(seconds, *items):
    return P.Sequential(P.Wait(seconds), *items)


def _squash(x, k=.7):
    return x.animate(rate_func=P.there_and_back).stretch(k, 1, about_edge=P.DOWN)


FLIPS = {  # `f` flips for 2 s; a move of 1 s ends on the frame where that has it flat
    "to a place": (lambda f, x: f.animate(run_time=1).move_to(P.ORIGIN), (-1, -1, 1, 1)),
    "that starts later": (lambda f, x: _wait(.4, f.animate(run_time=.6).move_to(P.ORIGIN)), (-1, -1, 1, 1)),
    "to a place and a size": (lambda f, x: f.animate(run_time=1).scale(.5).move_to((0, 2, 0)), (-.5, 1.5, .5, 2.5)),
    "to a corner": (lambda f, x: f.animate(run_time=1).to_corner(P.UL), (-64 / 9 - .5, 1.5, -64 / 9 + 1.5, 3.5)),
}


@pytest.mark.parametrize("fps, rate", [(10, None), (10, "linear"), (30, None), (60, None)])
@pytest.mark.parametrize("move", list(FLIPS))
def test_a_flip_that_is_halfway_as_a_place_is_reached_goes_on_there(pld_ir, tmp_path, move, fps, rate):
    s, a = P.Scene(fps=fps), P.Square(key="a").shift(P.RIGHT * 3)
    s.add(a)
    to, box = FLIPS[move]
    s.play(a.animate(run_time=2, **({} if rate is None else {"rate_func": P.linear})).flip(), to(a, None))
    s.wait(.1)
    points = _drawn(pld_ir.exe, s, tmp_path)("a", 2 * fps)
    np.testing.assert_allclose(np.concatenate(_box(points)), box, atol=1e-5)


def test_so_does_a_group_and_a_part_that_a_flip_of_all_has_flat_is_refused_a_place(pld_ir, tmp_path):
    a, b = P.Square(key="a"), P.Square(key="b").shift(P.RIGHT * 3)
    s, g = P.Scene(fps=FPS), P.VGroup(a, b)
    s.add(g)
    s.play(g.animate(run_time=2).flip(), g.animate(run_time=1).move_to((0, 2, 0)))
    s.wait(.1)
    corners = _drawn(pld_ir.exe, s, tmp_path)
    np.testing.assert_allclose(np.concatenate(_box(corners("a", 20))), (.5, 1, 2.5, 3), atol=1e-5)
    np.testing.assert_allclose(np.concatenate(_box(corners("b", 20))), (-2.5, 1, -.5, 3), atol=1e-5)
    s = P.Scene(fps=FPS)
    s.add(g := P.VGroup(a := P.Square(), P.Square().shift(P.RIGHT * 3)))
    s.play(g.animate(run_time=2).flip(), _wait(.2, a.animate(run_time=.8).move_to((0, 2, 0))))
    with pytest.raises(DiagnosticError, match="flat on that frame"):
        s.to_wire()


ACCENTS = {  # beside `x`, a rectangle of 2 by 1 in the middle, or `g` with it, that walks: where it is after all, and halfway
    "it grows and turns": (lambda x, g: (x, [P.GrowFromEdge(x, P.DOWN), P.Rotate(x, P.PI / 2)]), (3.5, -1, 4.5, 1)),
    "it is squashed and turns": (lambda x, g: (x, [_squash(x), P.Rotate(x, P.PI / 2)]), (3.5, -1, 4.5, 1)),
    "it swells about its foot and turns": (
        lambda x, g: (x, [x.animate(rate_func=P.there_and_back).scale(1.5, about_edge=P.DOWN), P.Rotate(x, P.PI / 2)]), (3.5, -1, 4.5, 1)),
    "it turns and grows": (lambda x, g: (x, [P.Rotate(x, P.PI / 2), P.GrowFromEdge(x, P.DOWN)]), (3.5, -1, 4.5, 1)),
    "one after another in a group": (
        lambda x, g: (x, [P.LaggedStart(P.GrowFromEdge(x, P.DOWN), P.Rotate(x, P.PI / 2), lag_ratio=1)]), (3.5, -1, 4.5, 1)),
    "it grows and all turns": (lambda x, g: (g, [P.GrowFromEdge(x, P.DOWN), P.Rotate(g, P.PI / 2, about_point=np.zeros(3))]), None),
}


@pytest.mark.parametrize("what", list(ACCENTS))
def test_an_accent_about_an_edge_is_beside_the_turns_before_and_after_it(pld_ir, tmp_path, what):
    s, x = P.Scene(fps=FPS), P.Rectangle(width=2, height=1, key="a")
    s.add(g := P.VGroup(x, P.Square(key="b").shift(P.RIGHT * 3)))
    make, box = ACCENTS[what]
    walks, does = make(x, g)
    s.play(walks.animate(run_time=3).shift(P.RIGHT * 4), P.Sequential(*does))
    s.wait(.1)
    corners = _drawn(pld_ir.exe, s, tmp_path)
    at = np.concatenate(_box(corners("a", 30)))
    if box is not None:
        np.testing.assert_allclose(at, box, atol=1e-5)
    else:
        assert np.ptp(at[[0, 2]]) == pytest.approx(1, abs=1e-5) and np.ptp(at[[1, 3]]) == pytest.approx(2, abs=1e-5)


def test_an_accent_about_an_edge_of_what_turns_meanwhile_is_refused():
    s, x = P.Scene(fps=FPS), P.Rectangle(width=2, height=1)
    s.add(x)
    s.play(P.GrowFromEdge(x, P.DOWN), P.Rotate(x, P.PI / 2))
    with pytest.raises(DiagnosticError, match="known only as the film plays"):
        s.to_wire()


JUMPS = {  # the first of `b`, then, from its middle on, a jump and another move
    "to a place, then a size": (lambda b, g: (P.GrowFromCenter(b), g.animate(run_time=0).move_to((-3, 1, 0)), g.animate.scale(.5)),
                                (-4.25, .5, -3.25, 1.5), 15),
    "by a way, then an accent": (lambda b, g: (P.GrowFromCenter(b, run_time=2), g.animate(run_time=0).shift(P.UP * 2),
                                               P.Indicate(g, scale_factor=2)), (-3.5, 0, .5, 4), 10),
    "of the part, then a place": (lambda b, g: (P.Indicate(b), b.animate(run_time=0).shift(P.UP * 2), g.animate.move_to(P.ORIGIN)),
                                  (-2.5, -2, -.5, 0), 15),
}


@pytest.mark.parametrize("what", list(JUMPS))
def test_a_jump_on_the_frame_the_next_move_starts_counts_once(pld_ir, tmp_path, what):
    a, b = P.Square(key="a"), P.Square(key="b").shift(P.RIGHT * 3)
    s, g = P.Scene(fps=FPS), P.VGroup(a, b)
    s.add(g)
    make, box, frame = JUMPS[what]
    first, jump, then = make(b, g)
    s.play(P.Parallel(first, _wait(.5, jump, then)))
    s.wait(.1)
    np.testing.assert_allclose(np.concatenate(_box(_drawn(pld_ir.exe, s, tmp_path)("a", frame))), box, atol=1e-5)


def test_two_jumps_of_a_figure_by_its_box_while_a_part_is_accented(pld_ir, tmp_path):
    ends = []
    for accented in (False, True):
        (folder := tmp_path / str(accented)).mkdir()
        s, g = P.Scene(fps=FPS), Figure(a := _part("a"), _part("b", (3, 0)), _part("c", (-3, 1)))
        s.add(g)
        s.play(P.Parallel(*[_wait(.1, P.Indicate(a))] * accented, _wait(.3, g.animate(run_time=0).next_to((1, .5, 0), P.DL)),
                          _wait(.6, g.animate(run_time=0).rotate(1.5))))
        s.wait(.1)
        corners = _drawn(pld_ir.exe, s, folder)
        ends.append([corners(k, frame) for k in "bc" for frame in (3, 6)])
    np.testing.assert_allclose(*ends, atol=1e-6)


# -- a text or an equation, whose letters its one transform carries -------------------------------------------------
def _stands(scene, folder, pld_ir) -> dict:
    """How each node stands on the last frame of the film as a script builds it: the matrix to the scene."""
    folder.mkdir()
    assert runner.run(scene, ["--build", "--out", str(folder)], script=folder / "s.py") == runner.EXIT_OK
    package, = folder.glob("*.pldn")
    said = [json.loads(subprocess.run([pld_ir, what, str(package)], capture_output=True, text=True, check=True).stdout.splitlines()[-1])
            for what in ("dump", "evaluate")]
    return {n["type_name"]: np.array([float.fromhex(v) for v in said[1]["nodes"][str(n["id"])]["world"]])
            for n in said[0]["composition"]["nodes"] if n.get("type_name") in ("MathTex", "Text", "Square")}


def _equation():
    return P.MathTex("a", "=", "b")


LETTERS = {
    "a term, to an edge": (_equation, lambda t: P.Indicate(t[0]), lambda t, g: [t.animate.to_edge(P.UP)]),
    "a term, sized": (_equation, lambda t: P.Indicate(t[0]), lambda t, g: [t.animate.scale(1.5)]),
    "a term, to a place": (_equation, lambda t: P.Indicate(t[0]), lambda t, g: [t.animate.move_to((2, 1, 0))]),
    "a term that wiggles, turned": (_equation, lambda t: P.Wiggle(t[0]), lambda t, g: [P.Rotate(t, .3)]),
    "a term, all in a group": (_equation, lambda t: P.Indicate(t[0]), lambda t, g: [g.animate.to_edge(P.UP)]),
    "a term, one move after another": (_equation, lambda t: P.Indicate(t[0], run_time=1.4), lambda t, g: [
        t.animate(run_time=.3).to_edge(P.UP), t.animate(run_time=.4).to_edge(P.LEFT)]),
    "a letter": (lambda: P.Text("abcd"), lambda t: P.Indicate(t[1]), lambda t, g: [t.animate.to_edge(P.UP)]),
    "letters that come from above": (lambda: P.Text("abcd"), lambda t: P.LaggedStartMap(P.FadeIn, t, shift=P.UP * 2),
                                     lambda t, g: [t.animate.to_edge(P.UP)]),
}


@pytest.mark.parametrize("what", list(LETTERS))
def test_an_accent_on_a_letter_changes_nothing_of_where_the_text_goes(pld_ir, release, tmp_path, what):
    make, accent, moves = LETTERS[what]
    ends = []
    for accented in (False, True):
        plain_reads.HOOK[0] = None
        s, t = P.Scene(fps=FPS), make()
        s.add(g := P.VGroup(t, P.Square().shift(P.RIGHT * 2)))
        s.play(P.Parallel(*[accent(t)] * accented, _wait(.5, *moves(t, g))))
        s.wait(.1)
        ends.append(_stands(s, tmp_path / str(accented), pld_ir.exe))
    assert len(ends[0]) == 2
    for name, stands in ends[0].items():
        np.testing.assert_allclose(ends[1][name], stands, atol=1e-5, err_msg=name)
