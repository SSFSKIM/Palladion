"""Where the camera stands, said by a place of the world or by data (`Camera.at`, `Camera.turn`), and which way is up in
its picture as it passes over what it looks at.

The camera goes by what it looks at, a distance and two angles (`camera.py`); a place gives these. Two things are not in
a place. An azimuth is an angle, so it is counted on from the last one and never starts anew at half a turn. And straight
above, the azimuth says nothing, and close to there it runs round within a frame or two, and the picture with it: so
within ten degrees of straight above or below, the azimuth its author stated last goes over into the one that decides
which way is up. A picture that would have to turn there turns over the length of the way instead (`over_the_top`)."""

from __future__ import annotations

import functools
import math

import numpy as np

from palladion import expr as X
from palladion.expr import Op
from palladion.mobject.frame import add, mul, multiplied
from palladion.mobject.values import fold, is_expr

_CLOSE, _ABOVE = math.radians(80), math.radians(85)  # from here on the azimuth stated last counts, from there it alone
_STIFF = 0.05  # how little the picture turns while the view does (`over_the_top`)


def sub(a, b):
    return add(a, mul(-1.0, b))


def ratio(f, *of):
    """`f` of numbers and expressions, a number where all are."""
    return fold(f(*of))


def wrapped(angle):
    """The angle within half a turn of 0 that is the same way."""
    return ratio(X.arctan2, ratio(X.sin, angle), ratio(X.cos, angle)) if is_expr(angle) or angle else 0.0


def dot(a, b):
    return add(add(mul(a[0], b[0]), mul(a[1], b[1])), mul(a[2], b[2]))


def seen_from(v, azimuth, home) -> tuple:
    """(distance, azimuth, elevation) of what stands `v` from what is looked at, the azimuth being the one within half a turn
    of `azimuth`; straight above it is `home`."""
    c, s, off = ratio(X.cos, azimuth), ratio(X.sin, azimuth), sub(home, azimuth)
    far = ratio(X.sqrt, dot(v, v))
    hair = mul(1e-12, far)  # so that straight above it is defined
    along = add(add(mul(v[0], c), mul(v[1], s)), mul(hair, ratio(X.cos, off)))
    across = add(sub(mul(v[1], c), mul(v[0], s)), mul(hair, ratio(X.sin, off)))
    level = ratio(X.sqrt, add(mul(v[0], v[0]), mul(v[1], v[1])))
    return far, add(azimuth, ratio(X.arctan2, across, along)), ratio(X.arctan2, v[2], level)


# -- the pace of a way that comes nearer ---------------------------------------------------------------
def nearing(a, b, least=1e-3):
    """The logarithm of how many times as far as `a` the distance `b` is. One that follows a value may come to nothing, and
    counts as `least` of the other then."""
    if is_expr(b):
        b = X.maximum(b, mul(least, a))
    if is_expr(a):
        a = X.maximum(a, mul(min(least, 1e-12), b))
    return ratio(lambda x, y: X.log(X.lift(x) / y), b, a)


def turning(share, a, b):
    """How far along the straight way from a point `a` away to one `b` away it is, of what is seen from there to turn from the
    one to the other: `share` of the turn done. Going evenly along the way itself, the turn would nearly all come last where the
    end is much nearer."""
    if not any(map(is_expr, (share, a, b))):
        return share if not 0 < share < 1 or a == b else share * a / (share * a + (1 - share) * b)
    if a is b:
        return share
    there = mul(share, a)
    return X.where(X.minimum(share, sub(1.0, share)) > 0.0, there / X.maximum(add(there, mul(sub(1.0, share), b)), 1e-300), share)


def by_ratio(end, times, share):
    """What goes to the distance `end`, the logarithm of whose ratio to the first is `times`, by equal ratios in equal
    shares, so that a flight through powers of ten takes as long for each: `end` itself at 1."""
    return mul(end, ratio(X.exp, mul(times, sub(share, 1.0))))


def from_by_ratio(start, end, times, share):
    """The same from `start`, which it is at 0 also where `times` is not all of the way, of an end that comes to nothing."""
    return add(end, mul(left_by_ratio(share, times), sub(start, end))) if is_expr(times) else by_ratio(end, times, share)


def left_by_ratio(share, times):
    """How much of a straight way is left by then, on which the distance goes `by_ratio`: 1 - share where it stays the same."""
    small = mul(share, sub(1.0, mul(mul(0.5, times), mul(sub(1.0, share), add(1.0, mul(mul(1 / 6, times), sub(mul(2.0, share), 1.0)))))))
    if not is_expr(times) and abs(times) < 1e-3:
        return sub(1.0, small)
    whole = ratio(X.exp, times)
    much = lambda by: fold(sub(whole, ratio(X.exp, mul(share, times))) / by)  # noqa: E731
    if not is_expr(times):
        return much(whole - 1.0)
    same = abs(times) < 1e-3
    return X.where(same, sub(1.0, small), much(X.where(same, 1.0, whole - 1.0)))


def _by_which_side(elevation):
    """1 above and -1 below, what a turn of the azimuth is in the picture there; between, where none is made, on the way."""
    return ratio(lambda e: X.clip(3.0 * e, -1.0, 1.0), elevation)


def lean(up, azimuth, elevation):
    """How far the picture is rolled, for the azimuth `up` to be the one that says which way is up in it."""
    off = sub(up, azimuth)
    return mul(mul(-1.0, _by_which_side(elevation)), wrapped(off))


def up_at(azimuth, elevation, home):
    """The azimuth that says which way is up in the picture of a camera that stays where it is."""
    k = ratio(lambda e: X.smoothstep(abs(X.lift(e)), over=(_CLOSE, _ABOVE)), elevation)
    if not is_expr(k) and k == 0:
        return azimuth
    off = sub(home, azimuth)
    return add(azimuth, ratio(X.arctan2, mul(k, ratio(X.sin, off)), add(sub(1.0, k), mul(k, ratio(X.cos, off)))))


@functools.cache
def to_come() -> X.SampledTable:
    """What stands in for the table that the build finds which way is up by (`core.nodes.Upright`): nobody else's is equal
    to it."""
    return X.SampledTable(-1.0, 0.0, [[-1.0] * 3, [1.0] * 3])


def lean_to_come(azimuth, elevation):
    """The roll that is added near straight above, by the table that the build makes. Rounded, so that how it is read from
    a table which is longer or shorter for another part of the film changes no bit of it."""
    x, y, share = (X.sampled(to_come(), X.time(), k) for k in range(3))
    lean = share * X.clip(3.0 * X.sin(elevation), -1.0, 1.0) * wrapped(sub(azimuth, X.arctan2(y, x)))
    return X.floor(lean * 2.0 ** 32 + 0.5) / 2.0 ** 32


def over_the_top(v: np.ndarray, home: float, first: float | None = None, last: float | None = None) -> np.ndarray | None:
    """The azimuth that says which way is up, all along a way: `v`, n places from what is looked at. None where it nowhere
    comes near enough to straight above or below for that to be another than its own.

    It is the smoothest there is that keeps to the way's own where the view is level enough to show an upright, and to
    `home` where the way stays above: of all such, the one with the least of (turned a radian of the view's turning)^2.
    So the picture turns with the view, at a few times its speed at the most, and not in the instant of passing. `first`
    and `last` hold its ends."""
    level = np.hypot(v[:, 0], v[:, 1])
    steep = np.arctan2(np.abs(v[:, 2]), level)
    if steep.max() < _CLOSE:
        return None
    own = np.unwrap(np.arctan2(v[:, 1], v[:, 0]))
    ways = v / np.linalg.norm(v, axis=1)[:, None]
    chord = np.linalg.norm(np.diff(ways, axis=0), axis=1)
    step = 2 * np.arcsin(np.clip(chord / 2, 0, 1)) + 1e-4  # how far the view turns, and a little for the time it stays
    near = np.clip((steep - _CLOSE) / (_ABOVE - _CLOSE), 0, 1)
    near = near * near * (3 - 2 * near)
    upright = (level / np.maximum(np.abs(v[:, 2]), level / 100)) ** 2 * (1 - near)
    # `home` is an angle: the turn of it that is nearest to where the way comes in, or goes out, of being above.
    def nearest(angle, by):
        return angle + math.tau * round((by - angle) / math.tau)

    anchor, inside = np.zeros(len(v)), near > 0
    ends = [own[0], own[-1]]  # by which the angles of its two ends are counted
    edges = np.flatnonzero(np.diff(np.concatenate([[0], inside.astype(int), [0]])))
    for a, b in zip(edges[::2], edges[1::2] - 1):
        starts, stays = a == 0, b == len(v) - 1
        by = own[a] if stays else own[b] if starts else (own[a] + own[b]) / 2
        anchor[a:b + 1] = nearest(home, by)
        ends = [by if starts else ends[0], by if stays else ends[1]]
    share = np.concatenate([step, [0.0]]) / 2 + np.concatenate([[0.0], step]) / 2
    stiff = _STIFF / step
    main = share * (upright + near) + np.concatenate([stiff, [0.0]]) + np.concatenate([[0.0], stiff])
    right = share * (upright * own + near * anchor)
    for at, value, by in ((0, first, ends[0]), (-1, last, ends[1])):
        if value is not None:
            main[at], right[at] = main[at] + 1e9, right[at] + 1e9 * nearest(value, by)
    return _solved(main.tolist(), (-stiff).tolist(), right.tolist())


def _solved(main: list, side: list, right: list) -> np.ndarray:
    """The solution of a symmetric system of three diagonals."""
    for i in range(1, len(main)):
        w = side[i - 1] / main[i - 1]
        main[i] -= w * side[i - 1]
        right[i] -= w * right[i - 1]
    right[-1] /= main[-1]
    for i in range(len(main) - 2, -1, -1):
        right[i] = (right[i] - side[i] * right[i + 1]) / main[i]
    return np.array(right)


# -- a turn from data ---------------------------------------------------------------------------------
def quaternion(azimuth, elevation, roll, aside=None) -> tuple:
    """The turn of a camera, which looks along its own -z with y up. `aside` (`beside`): what it looks at is not in the middle
    of its picture."""
    if aside is not None:
        pan, tilt = aside
        q = quaternion(azimuth, elevation, add(roll, level(elevation, pan)))
        q = multiplied(q, (0.0, X.sin(0.5 * pan), 0.0, X.cos(0.5 * pan)))
        return tuple(multiplied(q, (X.sin(-0.5 * tilt), 0.0, 0.0, X.cos(0.5 * tilt))))
    tilt, turn = 0.5 * (math.pi / 2 - elevation), 0.5 * (azimuth + math.pi / 2)
    out = multiplied((0.0, 0.0, X.sin(turn), X.cos(turn)), (X.sin(tilt), 0.0, 0.0, X.cos(tilt)))
    if is_expr(roll) or roll:
        out = multiplied(out, (0.0, 0.0, X.sin(-0.5 * roll), X.cos(-0.5 * roll)))
    return tuple(out)


# -- what it looks at, at another place of the picture than its middle -----------------------------------
def beside(x, y, ahead) -> tuple:
    """(pan, tilt): how far a camera that looks at something turns to the left and down for that to be seen at (x, y) of its
    frame, which is `ahead` of it, as wide as its units there."""
    return ratio(X.arctan2, x, ratio(X.sqrt, add(mul(y, y), mul(ahead, ahead)))), ratio(X.arctan2, y, ahead)


def level(elevation, pan, over=None):
    """The roll by which its horizon stays level, turned so far aside. Near straight above or below no camera has what it
    looks at aside and a level horizon, and before that this goes over into none. `over`: (how much of what is up lies along
    the way it looks, and how much across), where that is another than the scene's."""
    along, across = over or (X.sin(elevation), X.cos(elevation))
    reach = math.pi / 2 - abs(X.lift(pan))  # to where there is none
    steep = X.arctan2(abs(X.lift(along)), abs(X.lift(across)))
    gone = X.clip((steep - 0.6 * reach) / (0.35 * reach), 0.0, 1.0)
    across = X.where(abs(X.lift(across)) < 1e-9, 1e-9, across)
    return fold(X.arcsin(X.clip(-1.0 * X.tan(pan) * along / across, -1.0, 1.0)) * (1.0 - gone * gone * (3.0 - 2.0 * gone)))


def towards(aside) -> tuple:
    """Where what it looks at is, of its own axes: right, up and back."""
    pan, tilt = aside
    return X.sin(pan), X.cos(pan) * X.sin(tilt), -1.0 * X.cos(pan) * X.cos(tilt)


def turned_aside(axes, aside) -> tuple:
    """(back, right, up) of a camera once it is turned so far."""
    back, right, up = axes
    (sa, ca), (st, ct) = ((X.sin(v), X.cos(v)) for v in aside)
    of = lambda a, b, c: tuple(add(mul(a, r), add(mul(b, u), mul(c, k))) for r, u, k in zip(right, up, back))  # noqa: E731
    return of(sa * ct, st, ca * ct), of(ca, 0.0, -1.0 * sa), of(-1.0 * sa * st, ct, -1.0 * ca * st)


def seen_by_turn(q, azimuth, home) -> tuple:
    """(towards the camera, azimuth, elevation, roll) of a camera turned by the four numbers `q`."""
    x, y, z, w = q
    two = ratio(lambda s: 2.0 / s, add(add(mul(x, x), mul(y, y)), add(mul(z, z), mul(w, w))))
    of = lambda a, b, c, d, sign: mul(two, add(mul(a, b), mul(sign, mul(c, d))))  # noqa: E731
    back = (of(x, z, y, w, 1.0), of(y, z, x, w, -1.0), sub(1.0, mul(two, add(mul(x, x), mul(y, y)))))
    right = (sub(1.0, mul(two, add(mul(y, y), mul(z, z)))), of(x, y, z, w, 1.0), of(x, z, y, w, -1.0))
    _, azimuth, elevation = seen_from(back, azimuth, home)
    ca, sa = ratio(X.cos, azimuth), ratio(X.sin, azimuth)
    ce, se = ratio(X.cos, elevation), ratio(X.sin, elevation)
    level, up = (mul(-1.0, sa), ca, 0.0), (mul(-1.0, mul(se, ca)), mul(-1.0, mul(se, sa)), ce)
    return back, azimuth, elevation, ratio(X.arctan2, mul(-1.0, dot(right, up)), dot(right, level))


def between_turns(a, b, share) -> tuple:
    """On the way from the turn `a` to `b`, the shorter way."""
    near = add(add(mul(a[0], b[0]), mul(a[1], b[1])), add(mul(a[2], b[2]), mul(a[3], b[3])))
    side = ratio(lambda d: X.where(X.lift(d) < 0.0, -1.0, 1.0), near)
    return tuple(add(mul(sub(1.0, share), p), mul(share, mul(side, q))) for p, q in zip(a, b, strict=True))


# -- along the time -----------------------------------------------------------------------------------
_OVER = {Op.Add: np.add, Op.Sub: np.subtract, Op.Mul: np.multiply, Op.Div: np.true_divide, Op.Neg: np.negative, Op.Pow: np.power,
         Op.Sin: np.sin, Op.Cos: np.cos, Op.Tan: np.tan, Op.Asin: np.arcsin, Op.Acos: np.arccos, Op.Atan: np.arctan,
         Op.Atan2: np.arctan2, Op.Sinh: np.sinh, Op.Cosh: np.cosh, Op.Tanh: np.tanh, Op.Exp: np.exp, Op.Log: np.log,
         Op.Sqrt: np.sqrt, Op.Abs: np.abs, Op.Floor: np.floor, Op.Ceil: np.ceil, Op.Min: np.minimum, Op.Max: np.maximum,
         Op.Lt: np.less, Op.Le: np.less_equal, Op.Eq: np.equal, Op.Not: np.logical_not, Op.And: np.logical_and,
         Op.Or: np.logical_or, Op.Mod: np.mod, Op.Select: np.where}


def over_time(values, times: np.ndarray | None, moved: set, box=None, given=None) -> np.ndarray | None:
    """`values` at each of `times`, (n, values), as near as a drawing needs; None where one goes by what is known only as the
    film plays. `moved`: the ids of the nodes that an animation moves. `box(read)`: what a read of the box of a thing gives, a
    LookupError where that isn't known; without it none is. `given`: by the id of a tracker's node, what it is at each of n
    moments; with it `times` may be None, for which what goes by the time isn't known."""
    from palladion.core import Tracker

    memo: dict = {}

    def at(e):
        if not is_expr(e):
            return e
        if id(e) in memo:
            return memo[id(e)][1]
        if e.op == Op.Const:
            out = e.value
        elif e.op == Op.Time and times is not None:
            out = times
        elif e.op == Op.Sampled and e.owner != to_come():
            t, x = e.owner, at(e.args[0])
            out = np.interp(x, np.linspace(t.domain_min, t.domain_max, len(t.values)), t.values[:, e.index])
        elif given is not None and e.op == Op.Read and e.owner.channel == "property" and id(e.owner.node) in given:
            out = given[id(e.owner.node)]
        elif e.op == Op.Read and e.owner.channel == "property" and isinstance(e.owner.node, Tracker) and (
                id(e.owner.node) not in moved):
            memo[id(e)] = e, math.nan  # should it read itself
            v = e.owner.node.base("value")
            out = at(v[e.owner.component] if isinstance(v, tuple) else v)  # a table's rows have one: their time
        elif e.op in _OVER:
            out = _OVER[e.op](*map(at, e.args))
        elif box is not None and e.op == Op.Read and e.owner.channel in ("points_box", "anchor_box") and e.owner.frame is None:
            out = box(e.owner)
        else:
            raise LookupError
        memo[id(e)] = e, out
        return out

    shape = next(iter(given.values())).shape if times is None else times.shape
    try:
        with np.errstate(all="ignore"):
            out = np.stack([np.broadcast_to(np.asarray(at(v), float), shape) for v in values], 1)
    except (LookupError, RecursionError):
        return None
    return out if np.isfinite(out).all() else None


__all__ = ["beside", "between_turns", "by_ratio", "from_by_ratio", "lean", "left_by_ratio", "level", "nearing", "over_the_top", "over_time", "quaternion", "seen_by_turn", "seen_from", "sub", "towards", "turned_aside", "turning", "up_at", "wrapped"]
