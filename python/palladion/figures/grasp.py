"""A hand that has a thing: where that sits in it, and how far each joint of each finger is closed.

What meets is skin and skin (`skin.Field`). In a palm a thing lies against the palm, and each finger closes until it meets it, the joints past the one
that did going on until they do. Between thumb and forefinger it is where these two, coming from both sides, have some of it between their pads, as near to
where the pose has the hand as there is such a place: a ring by its side and not by its hole, a card by its edge. Whether the hand gets there in one way or
another is tried for many places at once."""

from __future__ import annotations

import numpy as np

from . import turns as T
from .words import HANDS

FINGERS = ("thumb", "index", "middle", "ring", "pinky")
#: In how many steps a finger closes, how far past a fist and a pinch it may, how open a hand comes to a thing, by how much of what it closes, and how
#: far one closes that meets nothing.
STEPS, PAST, COMES_OPEN, MEETS_NONE = 28, 1.12, .55, .62
#: How thick a lower arm is, of the way from wrist to knuckles; how far over the palm a thumb is tried, and where on each of a finger's bones it is looked whether it meets the thing.
THICK = .33
THUMB = np.linspace(-.25, .95, 9)
ALONG = ((.55, .8, 1.0), (.25, .5, .75, 1.0))


def row(name: str, f: str, hand) -> np.ndarray:
    """A finger's angles in one of a hand's drawings, all of its bend shared among the joints that it has there; one that no hand has is straight or, in a fist, rolled up."""
    n = len(hand.bones[f])
    return shared(HANDS[name][f], f, hand) if f in FINGERS else np.full(n, 1.5 if name == "fist" else 0.0)


def shared(angles, f: str, hand) -> np.ndarray:
    """A finger's angles for one of this hand, which is bent as much. The first of a thumb is how far over the palm it is, if it swings so (`hand.swings`)."""
    a, n = np.asarray(angles, float), len(hand.bones[f])
    first = a[:0]
    if f == "thumb" and len(a) == 3:
        a, first = a[1:], a[:1] if hand.swings else first
    n -= len(first)
    return np.concatenate([first, a if len(a) == n else np.diff(np.interp(np.linspace(0, 1, n + 1), np.linspace(0, 1, len(a) + 1), np.r_[0.0, np.cumsum(a)]))])


def places(hand, f: str, angles) -> np.ndarray:
    """Where the joints of a finger are and its end, from the wrist in the hand's own frame, for rows of its joints' angles."""
    p = [*hand.joints[f][:-1], hand.flesh[f][0]]
    M, at = np.eye(3)[None], np.broadcast_to(np.asarray(p[0], float), (len(angles), 3))
    out = [at]
    for k, (u, v) in enumerate(zip(p, p[1:])):
        M = M @ T.from_axis(np.broadcast_to(hand.axes[f][k], (len(angles), 3)), angles[:, k])
        at = at + M @ np.asarray(v - u, float)
        out.append(at)
    return (np.stack(out, 1) - hand.wrist) @ hand.frame


def _spots(joints) -> list:
    """Of the bones between places of joints, the spots by the bone."""
    return [np.stack([joints[:, k] + s * (joints[:, k + 1] - joints[:, k]) for s in ALONG[min(k, 1)]], 1) for k in range(joints.shape[1] - 1)]


def _from_bones(spots, joints, r: float):
    """How far spots (n x m x 3) are from a finger whose joints are at places (n x k x 3)."""
    a, b = joints[:, None, :-1], joints[:, None, 1:]
    d, v = b - a, spots[:, :, None] - a
    s = np.clip((v * d).sum(-1) / np.maximum((d * d).sum(-1), 1e-18), 0.0, 1.0)
    return np.linalg.norm(v - s[..., None] * d, axis=-1).min(2) - r


def closes(field, hand, f: str, begin, end, at, whole=False, over=()):
    """How far a finger closes on a thing from the angles `begin` toward `end`, for rows of places `at` to which the thing is moved in the hand: its angles,
    how far each of its bones then is from the thing, and how far of its way it went, 1 where it met nothing. `whole`: all its joints stop as its end meets it. `over`: other fingers that it lies on, `[(their joints' places, how thick)]`."""
    n, r = len(at), hand.flesh[f][1]
    begin, end = (np.broadcast_to(np.asarray(v, float), (n, np.shape(v)[-1])) for v in (begin, end))
    in_palm = np.r_[1e3 * (f == "thumb" and hand.swings), np.zeros(begin.shape[1] - 1)]  # the thumb's first bone is of the palm
    step, a, going = (end - begin) / STEPS, begin.copy(), np.ones(begin.shape)

    def far(a):
        out = []
        for s in _spots(places(hand, f, a)):
            d = field(s - at[:, None])
            for joints, thick in over:
                d = np.minimum(d, _from_bones(s, joints, thick))
            out.append(d.min(1) - r)
        return np.stack(out, 1) + in_palm

    was, went = far(a), np.zeros(n)
    going *= np.cumprod(was[:, ::-1] > 0, 1)[:, ::-1] if not whole else (was.min(1) > 0)[:, None]
    for _ in range(STEPS):
        if not going.any():
            break
        b = a + going * step
        now = far(b)
        meets = (now <= 0) & (was > 0)
        part = np.where(meets, was / np.maximum(was - now, 1e-12), 1.0).min(1)  # to where the first of them met it
        a = a + going * step * part[:, None]
        went += going[:, -1] * part / STEPS
        was = np.where((part < 1)[:, None], far(a), now)
        stop = np.where(now <= 0, 0.0, 1.0)
        going = going * (stop.min(1)[:, None] if whole else np.cumprod(stop[:, ::-1], 1)[:, ::-1])
    return a, was, went


def _deep(field, spots, at, r=0.0):
    """How deep spots of a hand are in the thing, all together, for rows of its places."""
    return np.maximum(r - field(spots[None] - at[:, None]), 0.0).sum(1)


def _arm(hand, elbow) -> np.ndarray:
    """Spots of the lower arm next to the hand, which is no more in the thing than that is."""
    return np.zeros((0, 3)) if elbow is None else np.linspace(.08, .6, 6)[:, None] * np.asarray(elbow, float)


def _others(field, hand, at, met: dict, limit: str) -> dict:
    """The fingers that aren't in `met`, each closed until it meets the thing, or as in a drawing; and those of a hand that is round it that pass it by, as far as their neighbours."""
    out = dict(met)
    for f in FINGERS:
        if f in hand.bones and f not in out:
            out[f] = closes(field, hand, f, row("open", f, hand), row(limit, f, hand), at)[0][0]
    return out


def pinched(field, hand, at, elbow=None) -> tuple | None:
    """Where a thing is between thumb and forefinger, from `at`, as near as it can be, and the angles of all fingers: `(its shift, {finger: angles})`; None
    where these two get round nothing of it."""
    long = float(np.linalg.norm(hand.knuckles - hand.wrist))
    begin, closed = ({f: row(name, f, hand) for f in FINGERS if f in hand.bones} for name in ("open", "pinch"))
    rest = np.concatenate([hand.inside, *(np.concatenate(_spots(places(hand, f, a[None])), 1)[0] for f, a in closed.items() if f not in ("thumb", "index"))])
    begin = {f: begin[f] for f in ("thumb", "index")}
    end = {f: begin[f] + 1.45 * (closed[f] - begin[f]) for f in begin}
    arm = _arm(hand, elbow)
    size = np.clip(np.ptp(field.near, 0) / 2 + .1 * long, .15 * long, 1.3 * long)
    s = np.stack(np.meshgrid(*(np.linspace(-x, x, m) for x, m in zip(size, (11, 9, 9))), indexing="ij"), -1).reshape(-1, 3)
    pads = np.mean([places(hand, f, begin[f][None] + .8 * (closed[f] - begin[f]))[0, -1] for f in begin], 0)
    some = field.near[:: max(len(field.near) // 500, 1)]  # and with each of some spots of its skin between the pads: what is thin on it
    s = np.concatenate([s, pads - at - some[np.linalg.norm(some - (pads - at), axis=1) < 3 * long]])
    step, best = 2 * size / (10, 8, 8), None
    for _ in range(3):
        p = at + s
        a, d, went = {}, {}, {}
        for f in begin:
            a[f], d[f], went[f] = closes(field, hand, f, begin[f], end[f], p, whole=True)
        j = {f: places(hand, f, a[f]) for f in begin}
        ends = {f: j[f][:, -1] for f in j}
        r = {f: hand.flesh[f][1] for f in j}
        between = ends["index"] - ends["thumb"]
        far = np.linalg.norm(between, axis=1)
        u = between / np.maximum(far, 1e-9)[:, None]
        out = {f: field.out(ends[f] - p, .3 * r[f]) for f in j}
        faces = np.minimum((out["index"] * u).sum(1), -(out["thumb"] * u).sum(1))  # 1 where the two push at each other through it
        miss = sum(np.maximum(d[f][:, -1], 0.0) for f in j) / long
        inside = sum(np.maximum(-d[f][:, k], 0.0) for f in j for k in range(d[f].shape[1])) / long
        deep = _deep(field, rest, p, .5 * r["index"]) / long + 3.0 * _deep(field, arm, p, THICK * long) / long
        middle = field((ends["index"] + ends["thumb"]) / 2 - p) / long  # what is between them is the thing
        cost = 2.6 * (1 - faces) + 14 * miss + 10 * inside + 2.0 * deep + 8 * np.maximum(middle, 0.0) + .9 * np.linalg.norm(s, axis=1) / long + 3 * (far < r["index"] + r["thumb"])
        order = np.argsort(cost, kind="stable")
        if best is None or cost[order[0]] < best[0]:
            i = order[0]
            best = float(cost[i]), s[i], {f: a[f][i] for f in a}, float(faces[i]), float(miss[i]), float(inside[i]), float(deep[i])
        near = []  # and finer about the best of them that lie apart
        for i in order[:200]:
            if all((np.abs(s[i] - s[k]) > 1.1 * step).any() for k in near):
                near.append(i)
            if len(near) == 8:
                break
        step = step / 2.5
        off = np.stack(np.meshgrid(*[np.linspace(-1, 1, 5)] * 3, indexing="ij"), -1).reshape(-1, 3) * step * 1.25
        s = np.concatenate([s[k] + off for k in near])
    cost, shift, met, faces, miss, inside, deep = best
    if faces < .4 or miss > .03:
        return None
    return shift, _others(field, hand, (at + shift)[None], met, "pinch"), best


def _touches(hand, f, d):
    """How well a finger's bones that are so far from a thing lie on it, the last of them above all."""
    return ((d < .1 * hand.flesh[f][1]) * np.r_[np.full(max(d.shape[1] - 3, 0), .3), .3, .7, 1.0][-d.shape[1]:]).sum(1) - 4 * np.maximum(-d, 0.0).sum(1) / float(np.linalg.norm(hand.knuckles - hand.wrist))


def held(field, hand, at, still=False, elbow=None, flat=None) -> tuple:
    """The same of a thing in the palm: `(its shift, {finger: angles})`. `still`: it stays where it is, and the fingers alone go to it. `flat`:
    the angles of a hand that is held so whatever is in it, on which it only lies."""
    long = float(np.linalg.norm(hand.knuckles - hand.wrist))
    arm = _arm(hand, elbow)
    most = float(np.clip(.5 * np.ptp(field.near[:, 0]) / long, .5, 1.6))
    s = np.stack(np.meshgrid(np.r_[np.linspace(-.35, .5, 9), np.arange(.6, most, .12)] * long, np.array([0.0]), indexing="ij"), -1).reshape(-1, 2)
    s = np.concatenate([s, np.zeros((len(s), 1))], 1)
    z = np.linspace(-1.6, 1.6, 81)[::-1] * long  # from away to the palm, until it meets that
    skin, thick = hand.inside, np.zeros(len(hand.inside))
    if flat is not None:
        s = s[np.abs(s[:, 0]) < 1e-9 * long] if (np.abs(s[:, 0]) < 1e-9 * long).any() else np.zeros((1, 3))
        spots = {f: np.concatenate(_spots(places(hand, f, np.asarray(a, float)[None])), 1)[0] for f, a in flat.items() if f in hand.bones and f != "thumb"}
        skin, thick = np.concatenate([skin, *spots.values()]), np.concatenate([thick, *(np.full(len(x), hand.flesh[f][1]) for f, x in spots.items())])
    far = np.stack([(field(skin[None] - (at + s + (0, 0, h))[:, None]) - thick).min(1) for h in z], 1)
    met = far <= 0
    i = np.where(met.any(1), met.argmax(1), 0)
    k = np.arange(len(s))
    a, b = far[k, np.maximum(i - 1, 0)], far[k, i]
    s[:, 2] = np.where(met.any(1), z[np.maximum(i - 1, 0)] + (z[i] - z[np.maximum(i - 1, 0)]) * np.where(i > 0, a / np.maximum(a - b, 1e-12), 0.0), 0.0)
    if flat is not None:
        return s[0], None
    if still:
        s = np.zeros((1, 3))
    p, touch, angles = at + s, 0.0, {}
    for f in (f for f in hand.bones if f != "thumb"):
        n = len(hand.bones[f])
        begin = np.broadcast_to(row("flat", f, hand), (len(p), n)).copy()
        for _ in range(3):  # straight it is in the thing: it lies back under it
            deep = closes(field, hand, f, begin, begin, p)[1].min(1) < -.1 * hand.flesh[f][1]
            begin[deep] -= np.r_[.16, np.full(n - 1, .05)]
        angles[f], d, _ = closes(field, hand, f, begin, PAST * row("fist", f, hand), p)
        touch = touch + _touches(hand, f, d)
    if "thumb" in hand.bones:  # it comes from as far over the palm as is best, over what is there and onto the fingers
        n, m = len(p), len(THUMB) if hand.swings else 1
        many = lambda v: np.repeat(v, m, 0)  # noqa: E731
        first = np.tile(THUMB if hand.swings else (.3,), n)
        ends = [np.tile(shared(a, "thumb", hand), (n * m, 1)) for a in ((0.0, -.05, -.05), (0.0, .85, 1.05))]
        for e in ends if hand.swings else ():
            e[:, 0] = first
        over = [(many(places(hand, f, angles[f])), hand.flesh[f][1]) for f in ("index", "middle") if f in angles]
        a, d, went = closes(field, hand, "thumb", *ends, many(p), over=over)
        tip = places(hand, "thumb", a)[:, -1] - many(p)
        across = field.out(tip, .3 * hand.flesh["thumb"][1])[:, 2]  # from the side of it that the palm isn't on
        good = _touches(hand, "thumb", d) + 1.0 * across * (field(tip) < 2 * hand.flesh["thumb"][1]) - .5 * np.abs(first - .3) - .6 * (went > .98) - 6 * (went <= 0) * (d.min(1) < -.3 * hand.flesh["thumb"][1])
        i = good.reshape(n, m).argmax(1) + m * np.arange(n)
        angles["thumb"], touch = a[i], touch + 1.5 * good[i]
    cost = -.25 * touch + 1.2 * np.abs(s[:, 0]) / long + 6.0 * _deep(field, arm, p, THICK * long) / long
    i = int(np.argmin(cost))
    out = {f: a[i] for f, a in angles.items()}
    meets = [f for f in out if f != "thumb" and (closes(field, hand, f, out[f], out[f], p[i][None])[1] < .15 * hand.flesh[f][1]).any()]
    for f in out:  # those that pass it by go as far as their neighbours
        if f != "thumb" and f not in meets:
            out[f] = np.mean([shared(out[g], f, hand) for g in meets], 0) if meets else MEETS_NONE * row("fist", f, hand)
    return s[i], out, (float(cost[i]), float(touch[i]), meets)


def wrapped(field, hand, at, elbow=None) -> tuple:
    """The same of one finger that goes round a thing to whatever side is best, the tip of a trunk: its joints' angles are of two ways each, first all of the one and then
    all of the other."""
    f, = hand.bones
    best = None
    for angle in np.arange(8) * np.pi / 4:
        one = hand.beside(angle)
        R = hand.frame.T @ one.frame
        shift, angles, (cost, *_) = held(field.turned(R), one, at @ R, elbow=None if elbow is None else elbow @ R)
        cost += .1 * (1 - np.cos(angle))
        if best is None or cost < best[0] - 1e-9:
            best = cost, R @ shift, {f: np.r_[np.cos(angle) * angles[f], np.sin(angle) * angles[f]]}
    return best[1], best[2]
