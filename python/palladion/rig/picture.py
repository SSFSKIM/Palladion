"""Hands, feet and hips that are told a place of the picture, of a figure that is drawn from several sides and turns.

Such a figure is posed and walks in the plane in which it was drawn from the side (`views`): a stride and a bent back are the same whichever way it looks. A place of the
scene is no such thing. It is where it is seen, whether the figure looks at it, away from it or at us, and an arm that goes there lies in the picture: it is bent there by the two
bones of its limb, as in any figure of one side. In the figure's own plane it reaches as far to the front or the back as that is seen, so that its back and its other joints know of it. From the
side the two are the same."""

from __future__ import annotations

import math
from dataclasses import replace
from typing import Iterable, Mapping, NamedTuple, Sequence

from palladion import expr as X

from .pose import TURN
from .skeleton import Moves, Placed, Reach, hanging
from .views import DOWN

#: How far down fingers are seen to point that point straight at us, against how long they are.
AT_US = .15
#: How much of a knee goes along where the hips are told a place of the picture that is aside of the figure's own plane.
KNEE = .5


class Told(NamedTuple):
    """A place that a pose tells the end of a limb: where its joint is then seen, by how much it is there, and what its limb reaches for in the figure's own plane."""

    to: tuple
    much: object
    reach: Reach


def wrapped(a):
    return X.arctan2(X.sin(a), X.cos(a))


def seen_way(a, k):
    """The angle at which a way of the figure's own plane is seen; `k`: how far that plane is turned to the picture, 1 as it was drawn and -1 the other way about. It is its own
    other way round."""
    return X.arctan2(X.sin(a) - AT_US * (1 - abs(k)), k * X.cos(a))


class InPicture:
    """What a figure of several sides does with the places that it is told; a part of `figure.Rig`."""

    _told_at: Mapping[str, Told] = {}

    #: Where the joints are in the plane in which it is posed, and where these are seen, of one whose parts are turned each by its own number (`Stages._seen_from`).
    _as_posed: tuple | None = None

    def _aspect(self, j: str | None = None):
        """How far the plane in which it is posed is turned to the picture: 1 as it was drawn, 0 where it looks at us, -1 the other way about. `j`: of what hangs from a joint, which
        a chest may have turned farther."""
        return self.skeleton.profile * self._faces(() if j is None else self._frame_of(j))[0]

    def _gone_over(self, at) -> tuple:
        """How far it has gone over the paper on its feet that has gone `at` in its own plane."""
        if (TURN, "view") not in self._said:
            return at
        went = self._gone_as_seen()[0].node
        return went.read("value", 0), at[1] + went.read("value", 1)

    def _is_seen(self, j: str, x, y) -> tuple:
        """Where a joint is seen that is at a place of the plane in which the figure is posed."""
        s, v, at = self.skeleton, self._views, self._goes
        if self._as_posed is not None:  # each bone of it goes the way that what carries it is turned
            (placed, there), up = self._as_posed, s.parent[j]
            sine, cosine = self._faces(() if up is None else self._frame_of(j if j in v.feet else up))
            ahead = s.profile * (x - placed[j].x)
            return there[j][0] + ahead * sine, there[j][1] + y - placed[j].y - DOWN * ahead * cosine
        frame = self._frame_of(j)
        (gx, gy), (ox, oy), (sine, cosine), root = self._gone_over(at), self._by_stances("out", j, True, frame), self._faces(frame), s.rest[s.root][0]
        forward = s.profile * (x - at[0] - root)
        return root + gx + forward * sine + v.across[j] * cosine + ox, y - at[1] + gy - DOWN * (forward - v.forward(j)) * cosine + oy

    def _told(self, name: str, p) -> tuple:
        """A place of the picture in the plane in which the figure is posed, and after that as it is seen."""
        if self._views is None or name not in self.skeleton.rest:
            return p
        s, v, at, k, frame = self.skeleton, self._views, self._goes, self._aspect(name), self._frame_of(name)
        (gx, gy), (ox, oy), cosine = self._gone_over(at), self._by_stances("out", name, True, frame), self._faces(frame)[1]
        root = s.rest[s.root][0]
        middle = s.rest[self._begins(name)][0] - root  # of one that faces us it goes neither forward nor back
        ahead = (1 - k * k) * middle + k * (p[0] - root - gx - v.across[name] * cosine - ox)
        return at[0] + root + ahead, p[1] - gy + at[1] + DOWN * (s.profile * ahead - v.forward(name)) * cosine - oy, p[0], p[1]

    def _stood(self, name: str, p) -> tuple:
        """The same of a place on the ground under it, which it is told in that plane."""
        return p if self._views is None or name not in self.skeleton.rest else (*p, *self._is_seen(name, *p))

    def _begins(self, end: str) -> str:
        """The joint that a limb begins with."""
        s = self.skeleton
        return end if s.parent[end] is None else s.parent[s.parent[end]] or end

    @staticmethod
    def _less(at: tuple, dx, dy, seen: tuple | None = None) -> tuple:
        """A told place less a way in the figure's own plane, which is `seen` so."""
        return (at[0] - dx, at[1] - dy) if seen is None else (at[0] - dx, at[1] - dy, at[2] - seen[0], at[3] - seen[1])

    # -- as it is seen ---------------------------------------------------------------------
    def _bent_in_picture(self, placed: Mapping[str, Placed], moves: Moves, seen_at: tuple, top: str, hips=None) -> Iterable[dict]:
        """Of each told limb that begins at `top`, which is seen at `seen_at`: by how much its joints are seen elsewhere, and turned otherwise, than the figure's own plane has them there,
        its hips having gone so far aside; of `top` itself only how it is turned."""
        s = self.skeleton
        base = (placed[s.parent[top]].turn if s.parent[top] is not None else 0.0) + moves.swing.get(top, 0.0) * s.side[top]  # the way round that the limb's own turns are counted
        merged = {r.end: r for r in moves.reaches}
        for end, (to, much, mine) in self._told_at.items():
            if end == s.root or self._begins(end) != top or end not in merged:
                continue
            fix: dict = {}
            r, middle = replace(merged[end], to=mine.to, part=mine.part, level=mine.level), s.parent[end]
            own = moves.turn.get(end, 0.0) * s.side[end]
            k, shown = self._aspect(end), self._shown(end)
            side, way = s.drawn_side(end) if r.bend is None else r.bend, X.where(k < 0, -1.0, 1.0)
            faces = hanging(s.side[end]) if end not in {leg[-1] for leg in self._legs()} else lambda x, y, m, side=s.side[end]: .3 * side
            faces = self._kept_side(end, faces, True)

            def bend(x, y, m, side=side, faces=faces, way=way):
                return abs(k) * (side(x, y, m) if callable(side) else side) + (1 - abs(k)) * way * faces(way * x, y, m)

            def ends(at, r, own=own, end=end, middle=middle) -> list:
                (a, u), (b, v) = s._two(r, at, base, moves.stretch, X, own)
                places = []
                for turn, long, bone in ((a, u, s.bone(middle)), (b, v, s.bone(end))):
                    c, w = X.cos(turn), X.sin(turn)
                    at = at[0] + long * (c * bone[0] - w * bone[1]), at[1] + long * (w * bone[0] + c * bone[1])
                    places.append((*at, turn))
                if r.part is not None:  # a forearm that comes towards us is shorter, and the hand on it is not
                    (px, py), less, c, w = r.part, v / moves.stretch.get(end, 1.0) - 1.0, X.cos(b + own), X.sin(b + own)
                    places[1] = at[0] + less * (c * px - w * py), at[1] + less * (w * px + c * py), b
                return places

            here = ends((placed[top].x, placed[top].y), r)
            part = None if r.part is None else (abs(shown) * r.part[0], r.part[1])
            there = ends((way * seen_at[0], seen_at[1]), replace(r, to=(way * to[0], to[1]), bend=bend, part=part), abs(shown) * own)
            for j, (x, y, turn), (u, v, seen) in zip((middle, end), here, there):
                sx, sy = self._is_seen(j, x, y)
                if hips is not None and (aside := self._goes_aside(j)):
                    sx = sx + aside * hips
                if j == end and r.level is not None:
                    lies, held = r.level
                    turn, seen = turn + own + held * wrapped(lies - turn), way * seen + shown * own + held * wrapped(self._level_of(end, seen=True)[0] - way * seen)
                elif j == end:
                    turn, seen = turn + own, way * seen + shown * own
                else:
                    if sum(p == top for p in s.parent.values()) == 1:
                        a, b = here[0][2], there[0][2]
                        fix[top] = much * wrapped(way * b - self._aspect(top) * a)
                    turn, seen = here[1][2], way * there[1][2]  # what hangs from the elbow turns with the forearm
                fix[j] = much * (way * u - sx), much * (v - sy), much * wrapped(seen - self._aspect(j) * turn) if r.turn is None or j != end else 0.0
            yield fix

    def _goes_by_told(self, j: str) -> bool:
        """Whether a joint is the end of a limb that is told a place, or hangs from that."""
        while j is not None and j != self.skeleton.root:
            if j in self._told_at and self._told_at[j].reach.turn is None:
                return True
            j = self.skeleton.parent.get(j)
        return False

    def _legs(self) -> Sequence:
        try:
            return self.limbs.legs
        except ValueError:
            return ()

    def _hips_aside(self):
        """How far the hips go to a place that they are told, aside of the plane in which it is posed; None where they are told none."""
        s = self.skeleton
        if (told := self._told_at.get(s.root)) is None:
            return None
        stands = self._is_seen(s.root, s.rest[s.root][0] + self._goes[0], s.rest[s.root][1] + self._goes[1])
        return told.much * (1 - self._aspect() ** 2) * (told.to[0] - stands[0])

    def _goes_aside(self, j: str) -> float:
        """How much of a joint goes along as the hips go aside: all but the legs, whose feet stay."""
        for leg in self._legs():
            if j in leg:
                return (1.0, KNEE, 0.0)[leg.index(j)]
        s = self.skeleton
        p = s.parent[j]
        return 1.0 if p is None else self._goes_aside(p)


__all__ = ["InPicture", "Told", "seen_way", "wrapped"]
