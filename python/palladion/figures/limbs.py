"""Limbs that a card names besides hands and feet: a creature's legs, a trunk, a tail, a wing, an arm of a machine. A limb is a chain of bones from where
it hangs to its end, of any number; its end is put somewhere, and its joints bend so that it gets there."""
from __future__ import annotations

from dataclasses import dataclass, field

import numpy

from . import turns as T
from .tape import np

SIDES = ("left", "right")
#: A limb of so many segments and more, a trunk, a tail, a neck, curls up: as its ends come nearer than so much of its length, or than they do as it is built if that is less, it goes over from how it is built to one even round, at most so much of the one that closes.
CURLS, FROM, ROUND = 5, (.66, .76), .92


@dataclass(frozen=True)
class Limb:
    name: str
    #: The bones from where it hangs to its end. Without `to` its end is where the last of them begins, a hand's or a foot's bone; else that point, at rest: of a hand, its palm.
    bones: tuple
    to: tuple | None = None
    #: It stands where it stands until a pose puts it elsewhere, flat as it was.
    stands: bool = False
    #: Which way its joint goes out, in the figure's space; None: as it is bent at rest.
    bends: tuple | None = None
    #: Its end stays upright however the limb goes, as a hook does, a tray, a wrist that holds a cup.
    level: bool = False
    #: What of it closes on a thing, beyond its last bone: a machine's hand with its `thumb`, `index` and so on, or the tip of a trunk, one finger that goes
    #: round it to any side. `{a finger's name: its bones, from the last one of the limb out}`.
    fingers: dict | None = field(default=None, compare=False)

    @property
    def ends(self) -> bool | str:
        """What its end does: "hand", it turns by itself, as a hand that closes on things; True, it is a bone that turns; False, a mere point."""
        return "hand" if len(self.bones) > 1 and self.fingers and len(self.fingers) > 1 and not self.level and not self.stands else self.to is None

    @property
    def side(self):
        first = self.name.split(" ")[0]
        return first if first in SIDES else None


def read(table: dict, bones, side) -> dict:
    """A card's `[limbs]` by their names; one with a `*` in its name is two."""
    from .words import _way

    out = {}
    for name, of in table.items():
        if odd := set(of) - {"bones", "to", "stands", "bends", "level", "fingers"}:
            raise KeyError(f"the card's limb {name!r} says {', '.join(sorted(odd))}: a limb has bones, to, stands, bends, level and fingers")
        for s in SIDES if "*" in name else (None,):
            called = name.replace("*", s or "")
            own = called.split(" ")[0]
            own = own if own in SIDES else None
            row = tuple(side(b, s) if s else b for b in of["bones"])
            for b in row:
                if b not in bones:
                    raise KeyError(f"the card's limb {name!r}: the rig has no bone {b!r}")
            for up, b in zip(row, row[1:]):
                at = b
                while at is not None and at != up:
                    at = bones[at]["parent"]
                if at is None:
                    raise ValueError(f"the card's limb {name!r}: {b!r} does not hang from {up!r}; name its bones from where it hangs to its end")
            to = of.get("to")
            if len(row) + (to is not None) < 2:
                raise ValueError(f"the card's limb {name!r} is one bone: say where it ends, `to = [x, y, z]`, or a second bone")
            fingers = {f: tuple(side(b, s) if s else b for b in bs) for f, bs in of.get("fingers", {}).items()} or None
            for f, bs in (fingers or {}).items():
                if odd := [b for b in bs if b not in bones or row[-1] not in above(b, bones)]:
                    raise KeyError(f"the card's limb {name!r}, its {f}: {', '.join(map(repr, odd))} is no bone beyond its last one, {row[-1]!r}")
            x = -1.0 if s == "right" else 1.0
            bends = of.get("bends")
            out[called] = Limb(called, row, None if to is None else (x * to[0], *map(float, to[1:])), bool(of.get("stands", False)), None if bends is None else tuple(float(v) for v in _way(f"{name}: bends", bends, own) * (1, -1, 1)), bool(of.get("level", False)), fingers)
    return out


def above(bone, bones) -> set:
    """What a bone hangs from."""
    out = set()
    while (bone := bones[bone]["parent"]) is not None:
        out.add(bone)
    return out


def in_turn(limbs, bones) -> list:
    """The limbs, one that hangs from another after that."""
    return sorted(limbs.items(), key=lambda e: len(above(e[1].bones[0], bones)))


def _else(way, usual):
    """The usual way as far as none is told: `way` has the length of how much it is."""
    much = np.sqrt((way * way).sum(-1) + 1e-18)[:, None]
    return way + np.maximum(1.0 - much, 0.0) * usual


class Chain:
    """A limb as the rig has it at rest, and how it bends. All joints lie in one plane with where it hangs and where its end goes, but for what of them
    lies beside that at rest. Each has at rest an angle from the line between the two ends; by one number for all, these grow as the ends come
    together and shrink as they part, so a limb folds as it is built, whatever the number of its joints."""

    def __init__(self, limb: Limb, bones):
        self.limb, self.rest = limb, bones
        at = [numpy.asarray(bones[b]["rest"], float)[:3, 3] for b in limb.bones]
        points = numpy.array(at if limb.to is None or limb.ends == "hand" else [*at, limb.to], float)
        self.end = points[-1] if limb.to is None else numpy.array(limb.to, float)
        self.palm = self.end - points[-1]  # how far beyond its last joint that is: a hand turns there by itself
        self.segments = len(points) - 1
        d = T.unit(points[-1] - points[0])
        off = points - points[0]
        off = off - (off @ d)[:, None] * d
        far = numpy.linalg.norm(off, axis=1)
        long = float(numpy.linalg.norm(points[-1] - points[0]))
        if limb.bends is not None:
            up = numpy.array(limb.bends) - (numpy.array(limb.bends) @ d) * d
            if numpy.linalg.norm(up) < .05:
                raise ValueError(f"the card's limb {limb.name!r} bends along itself: say `bends` as the way that its joint goes out")
        elif far.max() > .03 * long:
            up = off[int(far.argmax())]
        elif self.segments == 1:
            up = numpy.cross(d, (1.0, 0, 0) if abs(d[0]) < .7 else (0, 1.0, 0))
        else:
            raise ValueError(f"the card's limb {limb.name!r} is straight at rest, so which way it bends is not to be seen: say it, `bends = \"forward\"`")
        up = up / numpy.linalg.norm(up)
        self.up, self.frame = up, numpy.stack([d, up, numpy.cross(d, up)], -1)
        v = numpy.diff(points, axis=0)
        a, b = v @ d, v @ up
        self.along = d  # from the one end to the other, at rest
        self.longs, self.first = numpy.hypot(a, b), numpy.arctan2(b, a)
        # A limb that is nearly straight bends all along itself, out to that way and back.
        m, angles = self.segments, self.first
        if m > 1:
            beside = off @ up
            if limb.bends is not None and beside[int(numpy.abs(beside).argmax())] < -.02 * long:  # built bent the other way than the card says
                angles = -angles
            wide = float(numpy.ptp(angles))
            angles = angles + max(.5 - wide, 0) / 2 * (1 - 2 * numpy.arange(m) / (m - 1))
            wide = float(numpy.ptp(angles))
            self.most = (.999 * numpy.pi / wide) ** 2
            self.near = float(abs((self.longs * numpy.exp(1j * numpy.sqrt(self.most) * angles)).sum()))
            self.even = None
            if m >= CURLS:
                self.round = 2 * ROUND * (m - 1) / m
                on = 1 - 2 * numpy.arange(m) / (m - 1)  # out to where its joints go, and back
                self.even = (-1.0 if on @ angles < -1e-9 else 1.0) * wide / 2 * on
                self.curls_from = min(FROM[0], long / float(self.longs.sum()))
                self.near = float(abs((self.longs * numpy.exp(1j * numpy.sqrt(self.most) * self.round * self.even)).sum()))
        self.angles, self.long = angles, float(self.longs.sum())

    def _curls(self, far):
        """How far it has gone over into one even round, with its ends so far apart."""
        u = np.clip((1.0 - far / (self.curls_from * self.long)) / (1.0 - FROM[1]), 0.0, 1.0)
        return u * u * (3.0 - 2.0 * u)

    def shape(self, far) -> list:
        """The angles of its segments that grow all alike, with its ends so far apart."""
        if self.segments < 3 or self.even is None:
            return [float(v) for v in self.angles]
        u = self._curls(far)
        return [float(v) + u * float(w - v) for v, w in zip(self.angles, self.even)]

    def folded(self, far):
        """By how much the angles grow so that the ends are as far apart: Newton's way in the square of it, from the straight limb, which comes nearer
        from one side alone."""
        L, a, most = self.longs, self.shape(far), self.most
        if self.segments == 2:
            c = (far * far - L[0] ** 2 - L[1] ** 2) / (2 * L[0] * L[1])
            return np.arccos(np.clip(c, -1.0, 1.0)) / abs(float(a[1] - a[0]))
        if self.even is not None:
            most = most * (1.0 + (self.round - 1.0) * self._curls(far)) ** 2
        pairs = [(2 * L[i] * L[j], (a[i] - a[j]) ** 2) for i in range(len(a)) for j in range(i) if self.even is not None or abs(a[i] - a[j]) > 1e-9]
        q = (self.long ** 2 - far * far) / sum(k * w / 2 for k, w in pairs)
        for _ in range(7 if self.even is None else 9):
            q = np.clip(q, 1e-12, most)
            s = np.sqrt(q)
            x, y = sum(l * np.cos(b * s) for l, b in zip(L, a)), sum(l * np.sin(b * s) for l, b in zip(L, a))
            dx, dy = sum(-l * b * np.sin(b * s) for l, b in zip(L, a)), sum(l * b * np.cos(b * s) for l, b in zip(L, a))
            q = q - (x * x + y * y - far * far) / np.minimum((x * dx + y * dy) / s, -1e-9 * self.long ** 2)
        return np.sqrt(np.clip(q, 1e-12, most))

    def fitted(self, angles, far):
        """By how much angles that nearly fit grow so that the ends are as far apart, or as near to that as they come: a few steps from as they are."""
        L, s = self.longs, 1.0
        for _ in range(5):
            rows = [(l, b, l * np.cos(b * s), l * np.sin(b * s)) for l, b in zip(L, angles)]
            x, y = sum(c for _, _, c, _ in rows), sum(e for *_, e in rows)
            r = np.sqrt(x * x + y * y + 1e-12)
            u, v = sum(-b * e for _, b, _, e in rows), sum(b * c for _, b, c, _ in rows)  # how x and y go with it
            by = (x * u + y * v) / r
            # Where the ends come no nearer the way turns round: it stops there, and doesn't leap over it.
            turns = (u * u + v * v - x * sum(b * b * c for _, b, c, _ in rows) - y * sum(b * b * e for _, b, _, e in rows) - by * by) / r
            s = np.clip(s - (r - far) * by / (by * by + np.maximum((r - far) * turns, 0.0) + (.02 * self.long) ** 2), .4, 1.8)
        return s

    def folds(self, turns, much):
        """How it is folded where lines of a card say it: `turns` has for a bone's number how far that turns on the one before, `(n, 3)` in the figure's ways, of which
        what is about the axis of its joints counts; `much`: how far that is said at all, 0 to 1. The angle of each segment from the line between the ends."""
        by, angles = 0.0 * much, []
        for i in range(self.segments):
            if i in turns:
                by = by + turns[i] @ self.frame[:, 2]
            angles.append(self.angles[i] + (self.first[i] - self.angles[i]) * much + by)
        lean = lambda its: np.arctan2(sum(l * np.sin(a) for l, a in zip(self.longs, its)), sum(l * np.cos(a) for l, a in zip(self.longs, its)))  # noqa: E731
        middle = lean(angles)
        return [a - middle for a in angles]

    def bent(self, first, to, body, way, folds=None, much=0.0):
        """The rotation of each segment from how it is at rest, as its end goes to a place. Its joints go out to where the shortest turn of the limb from
        how it is at rest in the `body` takes them, so that they come round with it, wherever it goes; where a pose says a `way`, to that. As far as `much`, its segments lie to one another as `folds`
        has them (`self.folds`), and only as much more or less as its end is further or nearer; where that is far from what they were said for, it folds as it is built."""
        d = to - first
        far = np.sqrt((d * d).sum(-1) + 1e-18)
        d = d / far[:, None]
        rest, up0 = self.along, self.up
        inside = np.einsum("nji,nj->ni", body, d)
        # The shortest turn from `rest` to there: up' = up - (up . (rest + d)) / (1 + rest . d) (rest + d), and up is square to `rest`.
        out = up0 - (inside @ up0 / np.maximum(1.0 + inside @ rest, 1e-6))[:, None] * (rest + inside)
        h = T.unit(np.cross(d, _else(way, np.einsum("nij,nj->ni", body, out))))
        up = np.cross(h, d)
        back = self.frame.T
        if self.segments == 1:
            return [np.stack([d, up, h], -1) @ back]
        within = np.clip(far, self.near * 1.0001 + 1e-6, self.long * (1 - 1e-7))
        s, L, a = self.folded(within), self.longs, self.shape(within)
        if folds is not None:
            x, y = sum(l * np.cos(b) for l, b in zip(L, folds)), sum(l * np.sin(b) for l, b in zip(L, folds))
            off = np.clip((np.abs(np.sqrt(x * x + y * y + 1e-12) - far) / self.long - .08) * 4, 0.0, 1.0)
            much = much * (1.0 - off * off * (3 - 2 * off))
            a = [b * s * (1.0 - much) + f * much for b, f in zip(a, folds)]
            s = self.fitted(a, within if self.segments == 2 else np.minimum(far, self.long * (1 - 1e-7)))  # of two, none comes nearer; more may be folded nearer than as built
        x, y = sum(l * np.cos(b * s) for l, b in zip(L, a)), sum(l * np.sin(b * s) for l, b in zip(L, a))
        aside, out = np.arctan2(y, x), []
        for i in range(self.segments):
            turn = a[i] * s - aside - self.first[i]
            c, e = np.cos(turn)[:, None], np.sin(turn)[:, None]
            out.append(np.stack([d * c + up * e, up * c - d * e, h], -1) @ back)
        return out
