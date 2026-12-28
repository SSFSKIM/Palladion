"""A generated head whose face acts: the plain face laid on it takes the place of its skin from the forehead to the chin, painted with its colours;
hair, ears, a hat stay as they were made and go along with what moves beside them; eyes, teeth and a tongue lie inside."""

from __future__ import annotations

from dataclasses import dataclass, replace

import numpy as np

from ..bake import covered
from ..clean import groups
from ..colour import lab, looked_up, rgb, step
from ..rays import Rays, across, dot, unit
from . import plain, wears
from .fit import Room
from .marks import Marks, apart
from .plain import BROWS, IRIS, LIPS_IN, SIDES
from .surface import Near, Nothing, Surface, edges, filled, finer, laid, mean_of, met, normals, seen, sliced, smoothed

#: Of the face's width: how far within the edge of our skin the generated one ends, how far ours goes on under that, and how deep.
EDGE, UNDER, DIP = .035, .033, .010
#: How far beside that edge the two are brought together.
MEET = .07
#: How many times as far as the plain face's artists had them go some shapes are made, so that a word of feeling is at 1 all that a face can show of it.
FULL = {"mouthFrown": 1.7, "mouthSmile": 1.2, "browInnerUp": 1.7, "browOuterUp": 1.35, "browDown": 1.15, "mouthShrugLower": 1.2, "cheekSquint": 1.2}
#: Of a ball: how far from its middle the skin hangs from the lids of a drawn eye.
AROUND = 3.8


def from_line(x: np.ndarray, line: np.ndarray) -> np.ndarray:
    """How far places are from a line of points."""
    a, v = line[:-1], np.diff(line, axis=0)
    t = np.clip(((x[:, None] - a) * v).sum(2) / np.maximum((v * v).sum(1), 1e-12), 0, 1)
    return np.linalg.norm(x[:, None] - (a + t[..., None] * v), axis=2).min(1)


@dataclass
class Head:
    marks: Marks
    room: Room
    face: Surface
    rest: Surface  # what stays of the generated head
    whole: Surface  # the generated head as it came
    at_rest: np.ndarray  # where the plain face's points lie, and how far each goes with each shape
    shapes: dict[str, np.ndarray]
    lids: np.ndarray  # which points of ``face`` lie on the edges of its lids, one of which shuts on the other
    under: np.ndarray  # and which of them lie under ``rest``


class Skin:
    """What of a mesh is of the colour of its face: 1 skin, 0 hair, cloth, a lip."""

    def __init__(self, s: Surface, marks: Marks):
        from scipy.spatial import cKDTree

        self.lab = lab(s.colours)
        near = cKDTree(s.points).query(marks.at[[50, 280, 101, 330, 205, 425, 36, 266, 5, 195, 151, 9]], 12)[1]
        its = self.lab[near]
        self.tone = np.median(its.reshape(-1, 3), 0)
        # Red cheeks and a pale brow are both skin; hair over a brow isn't.
        self.tones = [self.tone, *(t for i in ((0, 2, 4, 6), (1, 3, 5, 7), (8, 9), (10, 11)) if self._far(t := np.median(its[list(i)].reshape(-1, 3), 0), self.tone) < 1.7)]
        self.much = self.of(self.lab)

    @staticmethod
    def _far(c: np.ndarray, tone: np.ndarray) -> np.ndarray:
        return np.sqrt((((c - tone) / (24, 11, 11)) ** 2).sum(-1))

    def of(self, c: np.ndarray) -> np.ndarray:
        return 1 - step(np.min([self._far(c, t) for t in self.tones], 0), .9, 1.7)


def headed(plain_face: plain.Face, h: Surface, marks: Marks, log=lambda *_: None, shown=None, frame: Surface | None = None) -> Head:
    """``shown``: what a picture of this face has at a place (``paint.Shown``). ``frame``: the glasses that were taken off it."""
    room, wide, f = Room(plain_face, marks, log, None if shown is None else shown.looks), marks.wide, plain_face
    rest = f.points.copy()
    for e, its in zip(f.eyes, room.eyes):
        rest[e.on] = e.posed(its.high, its.low)
    tone, outer = Skin(h, marks), (seen(h.points, h.faces, ways=24) > .04)[h.faces].any(1)  # and what lies hidden, as skin under a modelled brow, is nothing to go by
    if not outer.any():
        raise Nothing("of the head that was made from near nothing is seen from outside: its faces look inwards")
    at_rest = _onto(f, room, _hung(f, room, rest), h, h.faces[outer], tone, marks, log)
    at_rest = _drawn_out(f, room, _beside(f, room, at_rest, h, tone, marks), h, h.faces[outer])
    at_rest = _tucked(f, _shut(f, _before(f, room, _flat(f, room, _dented(f, at_rest, h, marks))), marks), marks)
    shapes = {n: filled(d, f.nostrils, f.mean) if np.abs(d[f.nostrils]).max(initial=0) > 1e-6 else d for n, d in _shapes(f, room, rest, at_rest).items()}
    much = _smiles(f, at_rest, shapes, wide)
    if much > .05:
        log(f"the picture smiles by {much:.0%} of all it can: at rest it doesn't, and at 1 its smile is as wide as it would have been")
        shapes[REST] = _straight(f, at_rest, shapes, much, marks) - at_rest
    skin = Surface(at_rest, f.three, _layout(f), shapes=dict(shapes))
    skin.pictures["colour"] = _painted(f, room, skin, h.only(outer), tone, marks, shown, frame)
    skin = _lined(f, room, skin)
    left, rim = _left(f, room, skin, h, tone, marks, log)
    left.shapes = along(room, skin, left, marks)
    lids = np.zeros(len(skin.points), bool)
    lids[np.concatenate([e.lip(f, np.linspace(.02, .98, 49), upper)[0].ravel() for e in f.eyes for upper in (True, False)])] = True
    # Past the line where theirs ends, ours dips under it.
    by = np.append(f.edge, np.ones(len(skin.points) - len(f.edge))) * room.size / wide
    skin, over, lids = sliced(skin, by - EDGE, lids)
    skin = replace(skin, points=skin.points - DIP * wide * step(-over / UNDER)[:, None] * normals(skin.points, skin.faces))
    skin, level, over, lids = sliced(skin, over + UNDER, over, lids)
    skin, over, lids = skin.only(level[skin.faces].max(1) > 1e-12, over, lids)
    left = met(left, rim, skin, wide)
    if REST in shapes:
        for s in (skin, left):
            s.points, s.shapes = _rested(s.points, s.shapes, much)
        at_rest, shapes = _rested(at_rest, shapes, much)
    return Head(marks, room, skin, left, h, at_rest, shapes, lids, over < 0)


#: The two shapes of a smile, and what is a shape only until a face has been painted: from where it stood in its picture to where it stands at rest.
SMILES, REST = ("mouthSmileLeft", "mouthSmileRight"), "rest"


def _smiles(f, at_rest: np.ndarray, shapes: dict[str, np.ndarray], wide: float) -> float:
    """How far a face smiles where it is said to be at rest, 1 for all that its shapes can: by how much higher the corners of its mouth are than the middle."""
    from scipy.spatial import cKDTree

    i = cKDTree(f.points).query(f.marks_of([78, 308, 13, 14]))[1]
    up = lambda x: float(x[i[:2], 2].mean() - x[i[2:], 2].mean())  # noqa: E731
    most = up(sum(shapes[n] for n in SMILES if n in shapes) + np.zeros_like(at_rest))
    if most < .01 * wide:
        return 0.0
    return float(np.clip((up(at_rest) - .002 * wide) / most, 0, .85))


def _straight(f, x: np.ndarray, shapes: dict[str, np.ndarray], much: float, marks: Marks) -> np.ndarray:
    """A face without the smile that it was made with, its lips as shut as they were."""
    q = x - much * sum(shapes[n] for n in SMILES if n in shapes)
    return _tucked(f, _shut(f, q, marks), marks)


def _rested(points: np.ndarray, shapes: dict[str, np.ndarray], much: float) -> tuple[np.ndarray, dict[str, np.ndarray]]:
    """What a face is made of once it rests: the smile that is no longer in it is in the shapes that smile."""
    out = {n: d * (1 + much) if n in SMILES else d for n, d in shapes.items() if n != REST}
    return points + shapes.get(REST, 0), out  # what lies far from the mouth hasn't got it


def _lined(f, room, skin: Surface) -> Surface:
    """What is behind the lids goes on into the ball, so that nothing is seen between."""
    side = np.concatenate([skin.faces[:, [0, 1]], skin.faces[:, [1, 2]], skin.faces[:, [2, 0]]])
    uv = np.concatenate([skin.uv[:, [0, 1]], skin.uv[:, [1, 2]], skin.uv[:, [2, 0]]])
    n = len(skin.points)
    key = np.minimum(*side.T) * n + np.maximum(*side.T)
    _, back, times = np.unique(key, return_inverse=True, return_counts=True)
    for e, its in zip(f.eyes, room.eyes):
        c = room.there(its.middle)
        on = (times[back] == 1) & (np.linalg.norm(skin.points[side] - c, axis=2) < 1.7 * room.size * its.size * e.r).all(1)
        rim, i = np.unique(side[on], return_inverse=True)
        (a, b), (ua, ub), m = side[on].T, uv[on].transpose(1, 0, 2), len(skin.points)
        i = i.reshape(-1, 2) + m
        k = np.minimum(.93 * room.size * its.size * e.r / np.linalg.norm(skin.points[rim] - c, axis=1), .9)[:, None]
        more = lambda v, rest: np.concatenate([v, rest + (v[rim] - rest) * k])  # noqa: B023, E731
        skin = replace(skin, points=more(skin.points, c), shapes={k: more(v, 0) for k, v in skin.shapes.items()},
                       faces=np.concatenate([skin.faces, np.stack([b, a, i[:, 0]], 1), np.stack([b, i[:, 0], i[:, 1]], 1)]),
                       uv=np.concatenate([skin.uv, np.stack([ub, ua, ua], 1), np.stack([ub, ua, ub], 1)]))
    return skin


def _open(f: plain.Face, room: Room, x: np.ndarray) -> np.ndarray:
    """How far places are from the middle of either eye, 1 on the rim of its lids, as one sees it from in front. What lies about an eye that is much
    larger than a real one, as it is drawn, is no larger: beyond the rim it is told in a real one's measure."""
    out = np.full(len(x), np.inf)
    y = room.back(x)
    for e, its in zip(f.eyes, room.eyes):
        v = (y - its.middle) @ its.turn / its.size
        a, u, ahead = v @ e.a, v @ e.u, v @ e.f
        t = (a - e.ends[0]) / e.ends[1]
        top, bottom = (1.03 * e.r * np.sin(np.interp(.5, e.t, w)) for w in (its.high, its.low))
        k = np.hypot((t - .5) / .5, (u - (top + bottom) / 2) / ((top - bottom) / 2))
        k = np.where(k > 1, 1 + (k - 1) * max(1.0, its.size * (top - bottom) / (.75 * e.r)), k)
        out = np.minimum(out, np.where(ahead > -.6 * e.r, k, np.inf))
    return out


def _hollow(f, e) -> np.ndarray:
    """The hollow that an eye ends in beside the nose."""
    t, high, rho = e.polar(f.points)
    return (t > .9) & (t < 1.3) & (np.abs(high - np.interp(1, e.t, e.low)) < .3) & (rho < 1.25 * e.r)


def _drawn(e, its) -> float:
    """How surely an eye is a drawn one, from 0 to 1: it stands open twice as far as a real one does."""
    return float(step(np.interp(.5, e.t, its.high - its.low), .9, 1.2))


def _wider(f, which: np.ndarray, rings: int) -> np.ndarray:
    for _ in range(rings):
        which = f.mean @ which.astype(float) > 0
    return which


def _hung(f, room, x: np.ndarray, by: np.ndarray | float = 0.0) -> np.ndarray:
    """Where places ``x`` of the plain face's skin, moved ``by`` a shape, are here. About a drawn eye the skin that a lid has to
    spare would lie in folds: there it hangs between the edges of the lids, the brow and the cheek, each part of it going less far than the one before,
    evenly, and before the ball."""
    q, own, far = room(x + by, f.points, f.deep), None, np.stack([np.linalg.norm(f.points - e.c, axis=1) for e in f.eyes])
    for i, (e, its) in enumerate(zip(f.eyes, room.eyes)):
        k = _drawn(e, its)
        if not k:
            continue
        own = room(f.points + by, f.points, f.deep) if own is None else own
        hollow, (t, h, _) = _hollow(f, e), e.polar(f.points)
        # Of the lids their edges alone go where they are told to.
        moves = (far[i] < 1.1 * AROUND * e.r) & (far[i] == far.min(0)) & ~f.inner & ~_wider(f, f.lining > .05, 1) & ~hollow
        hangs = moves & (far[i] < AROUND * e.r) & (h < np.interp(t, e.t, e.brow) - .05)
        there = own + filled(np.where(moves[:, None], 0, q - own), hangs, f.mean)
        soft = _wider(f, hollow, 6) & ~_wider(f, f.lining > .05, 2) & ~f.inner
        for which, rounds in ((hangs & ~_wider(f, f.lining > .05, 5), 80), (soft, 16)):
            for _ in range(rounds):
                there[which] = .5 * there[which] + .5 * (f.mean @ there)[which]
        on, c, r = hangs | soft, room.there(its.middle), room.size * its.size * e.r
        v = there[on] - c
        least = 1.045 * r * step(v @ (room.turn @ its.turn @ e.f) / r, -.9, -.2)
        there[on] = c + v * np.maximum(least / np.maximum(np.linalg.norm(v, axis=1), 1e-9), 1)[:, None]
        q = q * (1 - k) + there * k
    return q


def _brows(q, marks: Marks) -> np.ndarray:
    """How far places are from either brow, as one sees them from in front."""
    return np.min([from_line(q[:, [0, 2]], marks.at[list(line)][:, [0, 2]]) for side in SIDES for line in BROWS[side]], 0)


def _onto(f, room, q, h, outer, tone, marks, log) -> np.ndarray:
    """Our skin brought onto the generated one, but for the lids and what lies inside."""
    wide = marks.wide
    near = Near(h.points, outer, unit(across(h.points, outer)))
    eyes, lips = _open(f, room, q), from_line(q, marks.at[LIPS_IN + LIPS_IN[:1]]) / wide
    still = (eyes < 1.12) | (f.lining > .2) | f.inner & (f.deep > 0) | (lips < .004)  # stays where the warp has it
    hollow = np.any([_hollow(f, e) for e in f.eyes], 0)
    still |= hollow
    free = _wider(f, hollow, 5 if any(map(_drawn, f.eyes, room.eyes)) else 0) | (eyes < 1.5) | f.inner | f.behind  # hangs between that and what is laid on
    top = max(marks.at[list(BROWS[s][0]), 2].max() for s in SIDES) + .02 * wide
    q = _unfolded(f, room, _bulb(f, q), still | (eyes < 2))
    brows = _brows(q, marks) < .035 * wide
    shows, thick = Rays(h.points, outer), np.flatnonzero(brows & ~still & ~free)
    first = q
    for reach, stiff in ((.07, 3000), (.05, 100), (.05, 2)):
        n = normals(q, f.three)
        found = near(q, facing=n)
        there = near.at(h.points, found)
        off = dot(there - q, n)
        much = near.at(tone.much, found)
        paint = (eyes < 3) & (much < .5) & ~brows  # a lash that was modelled
        for _ in range(3):
            paint = f.mean @ paint.astype(float) > 0
        ok = (np.linalg.norm(there - q, axis=1) < reach * wide) & (much + (q[:, 2] < top) > .5) & ~still & ~free & ~(paint & (eyes < 2.4))
        # A brow may stand on the skin as a thick piece, with more skin under it: what shows is what counts.
        hit = shows.cast(q[thick] + .055 * wide * n[thick], -n[thick], .055 * wide)
        off[thick] = np.where(hit.face >= 0, np.maximum(.055 * wide - hit.far, off[thick]), off[thick])
        ok[thick] |= hit.face >= 0
        sure = np.where(ok, step(lips, .002, .02) * np.clip((f.mean @ ok.astype(float) - .4) / .4, 0, 1), 0)
        q = q + n * laid(off, sure, still, f.mean, stiff, np.where(brows, .05, .01) * wide)[:, None]
    may = sure
    if not (may > 0).any():
        raise Nothing("the head that was made from near has no skin where its picture shows a face")
    q = _tucked(f, _shut(f, _together(f, q, first), marks), marks)
    q = _before(f, room, q)
    if (may > .9).any():
        log(f"its skin lies {np.median(np.abs(off[ok & (may > .9)])) * 1000 * 0.2 / wide:.2f} mm from theirs (on a face 20 cm wide), moved by {np.percentile(np.linalg.norm(q - first, axis=1)[may > .9], 95) / wide:.1%} of its width at most")
    return q


def _before(f, room, q) -> np.ndarray:
    """Skin before the ball of its eye, and what is behind a lid behind that."""
    from scipy.spatial import cKDTree

    q = q.copy()
    for e, its in zip(f.eyes, room.eyes):  # deep in its socket or not: skin stays before the ball, and what is behind a lid behind it
        c, r = room.there(its.middle), room.size * its.size * e.r
        v = q[e.on] - c
        far = np.linalg.norm(v, axis=1)
        behind = f.lining[e.on] > .05
        front = ~behind & ((e.x - e.c) @ e.f > -.9 * e.r)
        to = np.where(front, np.maximum(far, 1.03 * r * step((e.x - e.c) @ e.f / e.r, -.9, -.2)), far)
        way = v / np.maximum(far, 1e-9)[:, None]
        over = to[front][cKDTree(way[front]).query(way[behind], 6)[1]].min(1)
        to[behind] = np.minimum(far[behind], np.maximum(over - .05 * r * step(f.lining[e.on][behind], .05, .3), .9 * r))
        q[e.on] = c + way * to[:, None]
    return q


def _beside(f, room, q, h, tone, marks) -> np.ndarray:
    """Our skin near its edge brought onto theirs, which goes on there, wherever that is skin: from here on it is the one or the other that one sees."""
    wide, by = marks.wide, f.edge * room.size
    some = np.flatnonzero((by < (EDGE + MEET) * wide) & ~f.inner)
    n, near = normals(q, f.three), Near(h.points, h.faces, unit(across(h.points, h.faces)))
    found = near(q[some], facing=n[some])
    there = near.at(h.points, found)
    ok = (near.at(tone.much, found) > .5) & (np.linalg.norm(there - q[some], axis=1) < .06 * wide)
    move, known = np.zeros_like(q), np.ones(len(q), bool)
    move[some[ok]], known[some[~ok]] = (there - q[some])[ok], False
    move = smoothed(filled(move, ~known, f.mean), f.mean, 3)
    return q + move * (1 - step(by / wide, EDGE, EDGE + MEET))[:, None]


def _bulb(f, q) -> np.ndarray:
    """A nose without its nostrils and wings, a film from its tip to the lip and the cheeks: whatever shape another one has, nostrils and all, this is laid
    on it without a fold. The plain one's, laid in another nose, come out through it."""
    from scipy.spatial import cKDTree

    if not f.nostrils.any():
        return q
    near = cKDTree(f.points[f.nostrils]).query(f.points)[0] < .0075
    return filled(q, near & ~f.inner & ~f.behind, f.mean)


def _folded(f, q, may: np.ndarray) -> np.ndarray:
    """The points of its skin that lie folded over what is beside them."""
    on, bad = f.three[may[f.three].all(1)], np.zeros(len(q), bool)
    n = unit(smoothed(normals(q, f.three), f.mean, 5))
    bad[on[dot(unit(across(q, on)), n[on].mean(1)) < 0]] = True
    return bad


def _nose(f) -> np.ndarray:
    from scipy.spatial import cKDTree

    return cKDTree(f.points[f.nostrils]).query(f.points)[0] < .015 if f.nostrils.any() else np.zeros(len(f.points), bool)


def _creased(f, q, may: np.ndarray) -> np.ndarray:
    """The points along which its skin turns back on itself, as a flap between two hollows does, that has no side of its own to be folded over."""
    on = f.three[may[f.three].all(1)]
    side = np.sort(np.concatenate([on[:, [0, 1]], on[:, [1, 2]], on[:, [2, 0]]]), 1)
    order = np.lexsort(side.T)
    side, of = side[order], np.tile(np.arange(len(on)), 3)[order]
    two = np.flatnonzero((side[1:] == side[:-1]).all(1))
    n, bad = unit(across(q, on)), np.zeros(len(q), bool)
    bad[side[two[dot(n[of[two]], n[of[two + 1]]) < -.2]]] = True
    return bad


def _drawn_out(f, room, q, h, outer) -> np.ndarray:
    """Our skin about a nose, and wherever it was laid in folds or stretched over a hollow, drawn out on theirs until it lies there evenly."""
    from scipy.spatial import cKDTree

    near, q, e = Near(h.points, outer, unit(across(h.points, outer))), q.copy(), edges(f.three)
    long = room.size * np.linalg.norm(f.points[e[:, 0]] - f.points[e[:, 1]], axis=1)
    lips = from_line(f.points, f.marks_of(LIPS_IN + LIPS_IN[:1])) / .14
    may = ~f.inner & ~f.behind & (_open(f, room, q) > 2.2) & (lips > .02) & (f.edge > .002)
    nose = _nose(f)
    for on, rounds in ((nose & may, 160), (None, 60), (None, 60)):
        if on is None:
            on = _folded(f, q, may)
            on[e[np.linalg.norm(q[e[:, 0]] - q[e[:, 1]], axis=1) > 3.5 * long]] = True
            on = _wider(f, on & may, 5) & may
        for i in range(rounds if on.any() else 0):  # over a hollow each round takes it further in
            q[on] = .4 * q[on] + .6 * (f.mean @ q)[on]
            if i % 2:
                q[on] = near.at(h.points, near(q[on], among=8, facing=normals(q, f.three)[on]))
    on = may & (lips < .07)  # without a ledge where it goes over into the lips, which stay
    for _ in range(12):
        q[on] = .4 * q[on] + .6 * (f.mean @ q)[on]
    return q


def _dented(f, q, h, marks) -> np.ndarray:
    """In a nose as deep a dent for each nostril as theirs has, if it has any."""
    wide, about = marks.wide, _wider(f, f.nostrils, 6)
    n = unit(smoothed(normals(q, f.three), f.mean, 20))
    hit = Rays(h.points, h.faces).cast(q[about] + .01 * wide * n[about], -n[about], .07 * wide)
    deep = np.zeros(len(q))
    deep[about] = np.where(hit.face >= 0, np.maximum(hit.far - .01 * wide, 0), 0)
    # A nostril is a hollow and no scratch: its half is deep.
    of = groups(len(q), *f.three[about[f.three].all(1)][:, [[0, 1], [1, 2]]].reshape(-1, 2).T)
    for i in np.unique(of[f.nostrils]):
        its = about & (of == i)
        if np.median(deep[its & f.nostrils]) < .015 * wide:
            deep[its] = 0
    return q - n * smoothed(deep, f.mean, 4)[:, None]


def _flat(f, room, q) -> np.ndarray:
    """What is still folded, flat between what is around it, further and further out. What hangs about the eyes and what lies behind the lips stay."""
    may = ~f.inner & (_open(f, room, q) > 2.2) & (from_line(f.points, f.marks_of(LIPS_IN + LIPS_IN[:1])) > .03 * .14)
    nose = may & _nose(f)
    for rings in (2, 4, 7, 11):
        bad = _folded(f, q, may) | _creased(f, q, nose)
        if not bad.any():
            break
        q = filled(q, _wider(f, bad, rings) & may, f.mean)
    return q


def _unfolded(f, room, q, still) -> np.ndarray:
    """What the warp would lay over itself, about eyes much larger than the plain ones, drawn flat between what is around it."""
    before = unit(across(f.points, f.three)) @ room.turn.T
    # About a mouth, which may hang far before the skin under it, below a moustache, what folds is moved as what is around it, further and further out.
    about, plain_ = (from_line(f.points, f.marks_of(LIPS_IN + LIPS_IN[:1])) < .2 * .14) & ~f.inner & ~f.behind, room.there(f.points)
    for rings in (4, 7, 11, 16):
        over = (dot(before, unit(across(q, f.three))) < .1) & about[f.three].all(1)
        if not over.any():
            break
        bad = np.zeros(len(q), bool)
        bad[f.three[over]] = True
        for _ in range(rings):
            bad = f.mean @ bad.astype(float) > 0
        q = plain_ + filled(q - plain_, bad, f.mean)
    for _ in range(3):
        over = (dot(before, unit(across(q, f.three))) < .1) & ~(still | f.inner)[f.three].any(1)
        bad = np.zeros(len(q), bool)
        bad[f.three[over]] = True
        for _ in range(3):
            bad = f.mean @ bad.astype(float) > 0
        q = filled(q, bad & ~still & ~f.inner, f.mean)
    return q


def _together(f, q, first) -> np.ndarray:
    """The two lips beside the line between them, and what lies behind it, moved from where the warp has them as one piece: brought onto another face each by
    itself, they would part there, and fold in the corners. ``first``: that place."""
    from scipy.spatial.distance import cdist

    line, size = from_line(f.points, f.marks_of(LIPS_IN + LIPS_IN[:1])) / .14, .14
    shows = np.flatnonzero((line > .015) & (line < .16) & ~f.inner & ~f.behind)
    shows = shows[np.random.default_rng(0).permutation(len(shows))[:900]]
    its = np.flatnonzero((line < .10) | (f.inner | f.behind) & (line < .30))
    w = np.exp(-(cdist(f.points[its], f.points[shows]) / (.035 * size)) ** 2 / 2) + 1e-12
    soft = w @ (q - first)[shows] / w.sum(1, keepdims=True)
    k = np.where((f.inner | f.behind)[its], 1, 1 - step(line[its], .02, .10))[:, None]
    out = q.copy()
    out[its] = q[its] * (1 - k) + (first[its] + soft) * k
    return out


def _shut(f, q, marks) -> np.ndarray:
    """Lips that touch as one sees them from in front touch all the way in."""
    if not (apart(marks.at) < .03 if marks.shut is None else marks.shut):
        return q
    by, known = np.zeros_like(q), np.zeros(len(q), bool)
    x, *ends = _rims(f, q)
    deep = marks.wide * (.002 + .005 * step(np.abs(np.linspace(-1, 1, len(x))), .6, .95))  # a little into one another, or what is behind shines through
    for lip, end, other in zip(f.lips, ends, ends[::-1]):
        its = np.interp(q[lip, 0], x, end)
        lip = lip[np.abs(q[lip, 2] - its) < .006 * marks.wide]
        by[lip, 2] = np.interp(q[lip, 0], x, (other - end) / 2 + (-deep if end is ends[0] else deep))
        known[lip] = True
    return q + filled(by, ~known & (from_line(q, marks.at[LIPS_IN + LIPS_IN[:1]]) < .05 * marks.wide), f.mean)


def _tucked(f, q, marks) -> np.ndarray:
    """What lies behind lips and cheeks, no less far back than that asks here: these may be thinner or lie further in than the plain ones."""
    faces = f.three[~(f.behind | f.inner)[f.three].any(1) & (np.linalg.norm(q[f.three].mean(1) - marks.at[13], axis=1) < .5 * marks.wide)]
    faces = faces[across(q, faces)[:, 1] < 0]
    x, most = q[f.behind], np.zeros(len(q))
    hit = Rays(q, faces).cast(x - (0, .01 * marks.wide, 0), np.broadcast_to((0.0, 1.0, 0.0), x.shape))
    most[f.behind] = np.where((hit.face >= 0) & (hit.far < .35 * marks.wide), hit.far, 0)  # under a nose like a ball the lip begins far back
    by = most
    for _ in range(25):  # what hangs together goes together
        by = np.where(f.behind | f.inner, np.maximum(most, .3 * by + .7 * (f.mean @ by)), 0)
    return q + np.outer(by, (0, 1, 0))


def _rims(f, q) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """How low the upper lip hangs and how high the lower one stands, from corner to corner."""
    from scipy.ndimage import gaussian_filter1d

    low, high = (g(q[np.concatenate(f.lips), 0]) for g in (np.min, np.max))
    x = np.linspace(low, high, 48)
    out = []
    for lip, least in zip(f.lips, (np.minimum, np.maximum)):
        end = np.full(48, np.inf if least is np.minimum else -np.inf)
        least.at(end, np.round((q[lip, 0] - low) / (high - low) * 47).astype(int), q[lip, 2])
        ok = np.isfinite(end)
        out.append(gaussian_filter1d(np.interp(x, x[ok], end[ok]), 1))
    return x, *out


def _shapes(f, room, rest, at_rest) -> dict[str, np.ndarray]:
    """What each shape does on this face, from where it stands at rest."""
    deep, here, out, hung = f.deep, room(rest, f.points, f.deep), {}, _hung(f, room, rest)
    names = [str(n) for n in plain.data()["shapes"]]

    def gone(x: np.ndarray) -> np.ndarray:
        on = np.flatnonzero(np.abs(x - rest).max(1) > 1e-6)
        d = np.zeros_like(rest)
        d[on] = room(x[on], f.points[on], deep[on]) - here[on]
        return d

    for n in names:
        if not n.startswith("eye"):
            out[n] = gone(rest + f.shape(n))
    # Lips turned out are those turned in the other way round: a shape of its own, since none goes below 0; at 1 it is a pout's.
    out["mouthRollOut"] = gone(rest - .8 * f.shape("mouthRollUpper") - .96 * f.shape("mouthRollLower"))
    for e, its, side in zip(f.eyes, room.eyes, ("Left", "Right")):
        def lids(high, low, shut=0.0, e=e):
            x = rest.copy()
            x[e.on] = e.posed(high, low, shut)
            return x

        def goes(x, by=0.0):
            return _hung(f, room, x, by) - hung

        bell = np.sin(np.pi * np.clip(e.t, 0, 1)) ** .7
        tall = np.maximum(its.high - its.low, 0)
        shut, half = (goes(lids(its.high, its.low, a)) for a in (1.0, .5))
        far = np.linalg.norm(shut, axis=1)
        flat = (at_rest - hung) * (step(far / far.max(), .15, .6) * _drawn(e, its))[:, None]  # a drawn lid, let down, lies on the ball, whatever it was folded into
        one, half = _clear(f, room, e, its, at_rest, shut - flat), _clear(f, room, e, its, at_rest, half - flat / 2)
        out["eyeBlink" + side], out[f"eyeBlink{side}.mid"] = one, half - one / 2
        out["eyeWide" + side] = goes(lids(its.high + np.minimum(.30 * tall, .22) * bell, its.low - .05 * tall))
        out["eyeLookUp" + side] = goes(lids(its.high + np.minimum(.22 * tall, .16) * bell, its.low + .04 * tall))
        out["eyeLookDown" + side] = goes(lids(its.high - .42 * tall, its.low - .10 * tall * bell))
        squint = lids(its.high - .06 * tall, its.low + .17 * tall)  # a glad eye, more than half shut and squinting by 1.6, is still open by a slit
        out["eyeSquint" + side] = goes(squint, f.shape("eyeSquint" + side) * .6)
        for n in ("eyeLookIn", "eyeLookOut"):
            out[n + side] = goes(rest, f.shape(n + side))
        for n in (f"eyeSquint{side}", f"eyeLookIn{side}", f"eyeLookOut{side}", f"cheekSquint{side}", f"browDown{side}"):  # nothing goes through the ball
            out[n] = _clear(f, room, e, its, at_rest, out[n])
    for n, d in out.items():
        out[n] = d * next((k for name, k in FULL.items() if n.startswith(name)), 1.0)
    return {n: d for n, d in out.items() if np.abs(d).max() > 1e-6}


def _clear(f, room, e, its, at_rest, d):
    c, r = room.there(its.middle), room.size * its.size * e.r
    on = e.on
    x = at_rest[on] + d[on]
    v = x - c
    far = np.linalg.norm(v, axis=1)
    least = np.minimum(np.linalg.norm(at_rest[on] - c, axis=1), e.least * r)  # 0 for what lies inside
    d = d.copy()
    d[on] += np.where(far < least, least / np.maximum(far, 1e-9) - 1, 0)[:, None] * v
    return d


def _layout(f: plain.Face) -> np.ndarray:
    """Where each corner lies in the face's own picture: the piece that is seen fills it, the others, of what lies inside, get places one over another at its side."""
    uv = np.concatenate([f.uv[:, :3], f.uv[:, [0, 2, 3]]])
    quads = np.concatenate([f.quads[:, :3], f.quads[:, [0, 2, 3]]])
    ok = (quads[:, 0] != quads[:, 1]) & (quads[:, 1] != quads[:, 2]) & (quads[:, 2] != quads[:, 0])
    uv = uv[ok]
    corner = np.unique(np.c_[f.three.ravel(), np.round(uv.reshape(-1, 2) * 1e5)].astype(np.int64), axis=0, return_inverse=True)[1].reshape(-1, 3)
    of = groups(corner.max() + 1, corner[:, [0, 1]].ravel(), corner[:, [1, 2]].ravel())[corner[:, 0]]
    area = np.bincount(of, np.linalg.norm(across(f.points, f.three), axis=1))
    out, size = np.empty_like(uv), np.sqrt(area)
    size[main := area.argmax()] = 0
    first, high = .01, .97 / max(size.sum(), 1e-12)
    for i in np.unique(of):
        its = uv[of == i]
        low, wide = its.reshape(-1, 2).min(0), np.maximum(np.ptp(its.reshape(-1, 2), axis=0), 1e-9)
        if i == main:
            out[of == i] = (its - low) / wide * (.92, .98) + (.005, .01)
        else:
            out[of == i] = (its - low) / wide * (.055, .92 * size[i] * high) + (.94, first + .04 * size[i] * high)
            first += size[i] * high
    return out


def _painted(f, room, skin: Surface, h: Surface, tone: Skin, marks: Marks, shown=None, frame=None, size: int = 2048) -> np.ndarray:
    from scipy.ndimage import distance_transform_edt

    q, wide, theirs = skin.points, marks.wide, h.pictures["colour"]
    near = Near(h.points, h.faces)
    # What a picture has at the line between the lips is worn where ours meet.
    off = np.zeros_like(q)
    if marks.shut:
        line = marks.at[LIPS_IN[:11]]
        x, high, low = _rims(f, q)
        lips = np.concatenate([lip[np.abs(q[lip, 2] - np.interp(q[lip, 0], x, end)) < .006 * wide] for lip, end in zip(f.lips, (high, low))])
        off[lips, 2] = np.interp(q[lips, 0], x, (high + low) / 2) - np.interp(q[lips, 0], *line[np.argsort(line[:, 0])][:, [0, 2]].T)
        some = from_line(q, marks.at[LIPS_IN + LIPS_IN[:1]]) < .09 * wide
        some[lips] = False
        off = filled(off, some, f.mean)
    seen_at, shut = q - off, q + skin.shapes["eyeBlinkLeft"] + skin.shapes["eyeBlinkRight"]
    found = near(seen_at)
    own, n = looked_up(theirs, (h.uv[found[0]] * found[1][..., None]).sum(1)) / 255, normals(q, f.three)
    if shown is not None:
        its, holds = shown(seen_at, n)
        own = own + (its - own) * holds[:, None]
        holds = np.clip(1 - 2.5 * smoothed(1 - holds, f.mean, 6), 0, 1)  # it ends evenly, and not along the sides of the triangles that go in behind something
    eyes, seam = _open(f, room, q), from_line(f.points, f.marks_of(LIPS_IN + LIPS_IN[:1])) / .14
    # Round the open eye: what a generator paints or models there, lashes, their shade, the white, is no colour of a lid; nor is the line between lips.
    lid = 1 - step(eyes, 1.9, 2.8)
    for side, e, its in zip(SIDES, f.eyes, room.eyes):
        brow, (t, _, high) = marks.at[BROWS[side][1]], ((q - room.there(its.middle)) @ (room.turn @ its.turn @ np.stack([e.a, e.f, e.u], 1))).T
        o = np.argsort(brow[:, 0])
        top = room.size * its.size * 1.03 * e.r * np.sin(np.interp((t / (room.size * its.size) - e.ends[0]) / e.ends[1], e.t, its.high))
        up = (high - top) / np.maximum(np.interp(q[:, 0], brow[o, 0], brow[o, 2]) - room.there(its.middle)[2] - top, .02 * wide)
        lid = np.where((q[:, 0] > marks.at[168, 0]) == (side == "left"), lid * (1 - step(up, .50, .75)), lid)
    lid = np.minimum(lid, step(_brows(q, marks) / wide, .02, .05))  # nor is a brow, however low it lies, for it is no lid
    for e, its, name in zip(f.eyes, room.eyes, ("eyeBlinkLeft", "eyeBlinkRight")):  # what is drawn over a drawn eye would come down with its lid
        goes = np.linalg.norm(skin.shapes[name], axis=1)
        lid = np.maximum(lid, _drawn(e, its) * step(goes / np.percentile(goes[goes > 0], 99), .1, .3))
    lining, c = step(f.lining, .05, .4), lab(own)
    about = (eyes > 1.8) & (eyes < 3.4) & (lid > .1) & (tone.of(c) > .5)
    skin_there = np.median(c[about], 0) if about.sum() > 40 else tone.tone
    odd = np.linalg.norm((c - skin_there) / (17, 9, 9), axis=1) > 1
    line = ~f.inner & (seam < .018)
    hidden = (np.linalg.norm(near.at(h.points, found) - seen_at, axis=1) > .012 * wide) & (seam > .05)  # as under a nose: what is seen nearest to it is another place
    bad = ((eyes < 1.6) | (lining > 0) | (lid > .1) & (f.mean @ odd.astype(float) > 0) | line | hidden) & (~f.inner | (lining > 0))
    if frame is not None:
        dark = np.linalg.norm((c - filled(c, wears.under(q, frame, wide, .05) > .5, f.mean)) / (11, 9, 9), axis=1) > 1  # a picture of it lies a little beside
        bad |= ((wears.under(q, frame, wide) > .5) | (wears.under(q, frame, wide, .04) > .5) & (f.mean @ (f.mean @ dark.astype(float)) > .1)) & ~f.inner
    whole = np.clip(filled(own, bad | f.inner | (eyes < 3.6) & (f.mean @ odd.astype(float) > 0), f.mean), 0, 1)
    whole = whole * .75 + .25 * np.where((eyes < 3)[:, None], rgb(skin_there), whole)
    bad = np.clip(smoothed((bad | f.inner) * 1.0, f.mean, 6) * 1.4, 0, 1)
    lips = own[[np.linalg.norm(q - (marks.at[i] + marks.at[j]) / 2, axis=1).argmin() for i, j in ((87, 84), (14, 17), (317, 314))]]  # the lower one, which no hair covers
    whole = np.where((f.inner & (lining == 0) & (seam < .4))[:, None], np.median(lips, 0) * (.86, .74, .74), whole)
    behind = step(f.deep, 0, .6)[:, None]
    lip = whole * (1 - behind) + np.array([.60, .23, .21]) * behind
    lip = lip * (1 - .5 * lining)[:, None] + (rgb(skin_there) * (.95, .62, .58)) * .5 * lining[:, None]
    whole = whole * (1 - .5 * lining)[:, None] + (rgb(skin_there) * (1, .68, .64)) * .5 * lining[:, None]
    inside, light = f.inner * step(f.within, .0008, .003), lab(whole)[:, 0]
    uv = (skin.uv * size).reshape(-1, 2)
    out, much = np.zeros((size * size, 3), "f4"), np.zeros(size * size, bool)
    for part in covered(uv, np.arange(len(uv)).reshape(-1, 3), size, size):
        x, y, t, b, c = part()
        ok = (x >= 0) & (x < size) & (y >= 0) & (y < size)
        x, y, t, b, c = x[ok], y[ok], t[ok], b[ok], c[ok]
        share = np.stack([1 - b - c, b, c], 1)
        mix = lambda v: (v[f.three[t]] * (share if v.ndim == 1 else share[..., None])).sum(1)  # noqa: B023, E731
        g = near(mix(seen_at), among=6)
        colour = looked_up(theirs, (h.uv[g[0]] * g[1][..., None]).sum(1)) / 255
        if shown is not None:
            its, k = shown(mix(seen_at), unit(mix(n)))
            colour = colour + (its - colour) * np.minimum(k, mix(holds))[:, None]
        dark = step(np.abs(mix(light) - lab(colour)[:, 0]), 7, 14) * step(mix(lid), .1, .5)  # a stroke finer than our points
        k, i = np.maximum(mix(bad), dark)[:, None], step(mix(inside), .2, .8)[:, None]
        plain_ = lab(mix(whole))
        if shown is not None:
            plain_[:, 0] += shown.grain(mix(shut), unit(mix(n)), plain_)  # a lid is folded away while its eye is open
        colour = colour * (1 - k) + rgb(plain_) * k
        out[y * size + x], much[y * size + x] = colour * (1 - i) + mix(lip) * i, True
    j, i = distance_transform_edt(~much.reshape(size, size), return_distances=False, return_indices=True)
    return (np.clip(out.reshape(size, size, 3)[j, i], 0, 1) * 255 + .5).astype(np.uint8)


def _left(f, room, skin: Surface, h: Surface, tone: Skin, marks: Marks, log) -> tuple[Surface, np.ndarray]:
    """The generated head without what our skin takes the place of; and which of its points lie on the line where it ends."""
    wide, q, count = marks.wide, skin.points, len(h.faces)
    front = f.three[~f.inner[f.three].any(1) & (f.lining[f.three].max(1) < .5)]
    near = Near(q, front)
    beside = np.linalg.norm(h.points - marks.at[1], axis=1) < 1.5 * wide
    far = np.full(len(h.points), np.inf)
    far[beside] = np.linalg.norm(near.at(q, near(h.points[beside])) - h.points[beside], axis=1)
    h, _ = finer(h, far < .06 * wide, .02 * wide)
    much = tone.of(lab(h.colours))
    some = np.flatnonzero(np.linalg.norm(h.points - marks.at[1], axis=1) < 1.5 * wide)
    p = h.points[some]
    found = near(p)
    at, n = near.at(q, found), unit(near.at(normals(q, f.three), found))
    over, far = dot(p - at, n) / wide, np.linalg.norm(p - at, axis=1) / wide
    beyond = np.sqrt(np.maximum(far ** 2 - over ** 2, 0))  # past our edge, where the nearest of ours is that
    edge = near.at(f.edge, found) * room.size / wide - np.where(near.at(f.edge, found) < 1e-3, beyond, 0)
    eyes = _open(f, room, p)
    # Of hair, a beard, a hat it is what stands on our skin that stays; its own skin makes place for ours wherever there is any.
    top, mean = max(marks.at[list(BROWS[s][0]), 2].max() for s in SIDES) + .02 * wide, mean_of(h.faces, len(h.points))
    other = smoothed(1 - much, mean, 6)[some] > .5
    stands = other & ((over > .012 + .04 * step(edge, .02, .07)) & (eyes > 1.7) | (p[:, 2] > top) & (over > -.004))
    # And from the eyes up all hair that hangs from outside our skin, however little it is off that.
    hangs = np.zeros(len(h.points), bool)
    hangs[some] = other & (over > .004) & (eyes > 1.7) & (p[:, 2] > min(marks.at[IRIS[s][0], 2] for s in SIDES))
    three = h.faces[hangs[h.faces].all(1)]
    of, off = groups(len(h.points), three[:, [0, 1]].ravel(), three[:, [1, 2]].ravel()), np.zeros(len(h.points))
    off[some] = edge < 0
    lock = hangs[some] & (np.bincount(of, off * hangs) > 40)[of[some]]
    stands |= lock
    level = np.where((far < .10) & ~stands | (far < .20) & ~other & (edge > .06), edge - EDGE, -.01)
    level = np.where((eyes < 1.5) & (over < .10) & (over > -.2) | (eyes < 2.6) & (over < .03) & (over > -.05) & ~lock, np.maximum(level, .01), level)  # lashes that were modelled
    whole, beyond = np.full(len(h.points), -.02), np.full(len(h.points), -1.0)
    whole[some], beyond[some] = level, edge - EDGE
    s, level, beyond, other = sliced(h, smoothed(whole, mean, 1), beyond, smoothed(1 - much, mean, 6))
    s, level, beyond, other = s.only(level[s.faces].min(1) < -1e-12, level, beyond, other)
    if not len(s.faces):
        raise Nothing("of the head that was made from near nothing is left beside its face")
    # Nothing stands on our skin that doesn't hang together with what is beside it, as a brow's upper hairs don't; but a moustache does.
    of = groups(len(s.points), s.faces[:, [0, 1]].ravel(), s.faces[:, [1, 2]].ravel())
    many, off = (np.bincount(of, v, minlength=of.max() + 1) for v in (None, beyond < -.003))
    hair, high = (np.bincount(of, v, minlength=of.max() + 1) / np.maximum(many, 1) for v in (other > .5, s.points[:, 2] > marks.at[1, 2]))
    size = np.bincount(of[s.faces[:, 0]], np.linalg.norm(across(s.points, s.faces), axis=1) / 2, minlength=of.max() + 1) / wide ** 2
    s, level = s.only(((many > 100) & (off > 40) | (hair > .7) & (high < .1) & (size > .03))[of[s.faces[:, 0]]], level)
    if not len(s.faces):
        raise Nothing("of the head that was made from near only crumbs are left beside its face")
    log(f"{count - len(s.faces)} of its {count} triangles make place for our skin")
    return s, np.abs(level) < 1e-12


def carried(room: Room, marks: Marks, x: np.ndarray, names) -> dict[str, np.ndarray]:
    """What each shape does to places on and about the head and its neck, as the plain head's skin there does it, and nothing far from that."""
    d, wide = plain.data(), marks.wide
    p, faces = d["points"].astype(float), plain.three(d["faces"][d["part"] <= 1].astype(np.int64))
    faces = faces[~d["inner"][faces].any(1)]
    here = room(p)
    near = Near(here, faces)
    b = near(x)
    off = 1 - step(np.linalg.norm(x - near.at(here, b), axis=1) / wide, .06, .25)
    return {n: near.at(room(p + plain.moves(n), p) - here, b) * off[:, None] for n in names if n in d["shapes"] and not n.startswith("eye")}


def along(room, skin: Surface, left: Surface, marks: Marks) -> dict[str, np.ndarray]:
    """What each shape does to the rest of the head: beside our skin what it does there, further off what the plain head's skin does."""
    wide, some = marks.wide, np.flatnonzero(np.linalg.norm(left.points - marks.at[1], axis=1) < 2 * marks.wide)
    x = left.points[some]
    ours = Near(skin.points, skin.faces)
    a = ours(x)
    beside, theirs = 1 - step(np.linalg.norm(x - ours.at(skin.points, a), axis=1) / wide, 0, .10), carried(room, marks, x, skin.shapes)
    out = {}
    for n, by in skin.shapes.items():
        one = ours.at(by, a) * beside[:, None]
        if n in theirs:
            one = one + theirs[n] * (1 - beside)[:, None]
        if np.abs(one).max() > 2e-4 * wide:
            out[n] = np.zeros_like(left.points)
            out[n][some] = one
    return out
