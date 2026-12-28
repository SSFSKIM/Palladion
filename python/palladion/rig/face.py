"""A face that acts: brows, eyes and a mouth, each one drawing that goes smoothly into any of its shapes, laid on a head that
turns.

**The shapes are given for faces in general** (`EYES`, `BROWS`, `MOUTHS`), as they are seen from the front, in measures of the
feature itself: an angry brow, a closed lid, a wide laugh. A character says where its own features lie when it is at rest, by a
few places read off its drawing, and gets the rest: the shapes are carried over onto its features, and onto the view it is drawn
in by the `form.Form` they lie on. A character may have shapes of its own beside them.

**An expression is a pose.** Each feature is a part with drawings (`pose.Controls`), so `{"mouth": "grin", "brows": {"up": .4}}`
says what a face shows, poses mix and are kept like any other, and `EXPRESSIONS` are such poses. All shapes of a feature have the
same curves, so a mixture of them is a drawing too: nothing jumps and nothing folds on the way from one to another.

What moves besides: `look` (the irises, and the lids a little with them), `blink` over whatever the lids do, and the head's
`turn`.

**A view may lack some of it.** Seen from the side a face has one eye, one brow and half a mouth, up to the edge of the face; from behind
it has none. Its shapes keep their names, and what a pose says of what isn't there shows nothing."""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group, LinearPath
from palladion.ir import schema_fb as fb

from .bend import Marks
from .expressions import EXPRESSIONS as EXPRESSIONS
from .form import Alike, Form, Turn, _none
from .skeleton import SIDES, _list, _near

_V = fb.PathVerb

# -- shapes ------------------------------------------------------------------------------------
# Each feature lies from -1 to 1 along x, its outer end first and its inner one last (a mouth from one corner to the other), y up
# in the same measure. An eye: five places over its upper lid from corner to corner, three along the lower one.

#: The lids. `lash`: how thick the line over them is; `crease`: the fold above the eye, there where a lid hangs; `iris`: its size.
EYES: dict[str, dict] = {
    "rest": dict(upper=[(-1, -.25), (-.84, .42), (-.08, 1), (.72, .66), (1, .02)], lower=[(-.70, -.76), (-.02, -1), (.72, -.74)]),
    "wide": dict(upper=[(-1.08, -.22), (-.93, .56), (-.10, 1.22), (.78, .86), (1.08, .06)], lower=[(-.76, -.86), (-.02, -1.12), (.78, -.84)], lash=.85, iris=.80),
    "smile": dict(upper=[(-1.03, -.22), (-.86, .40), (-.08, .95), (.72, .62), (1.03, .0)], lower=[(-.68, -.46), (-.02, -.60), (.70, -.48)]),
    "glad": dict(upper=[(-1.12, -.36), (-.70, .20), (-.02, .42), (.66, .18), (1.10, -.36)], lower=[(-.70, .20), (-.02, .42), (.66, .18)], lash=1.25),
    "shut": dict(upper=[(-1.05, -.34), (-.64, -.66), (0, -.80), (.64, -.68), (1.05, -.38)], lower=[(-.64, -.66), (0, -.80), (.64, -.68)], lash=1.0),
    "low": dict(upper=[(-1.25, -.34), (-.62, -.22), (0, -.13), (.62, -.05), (1.10, .02)], lower=[(-.68, -.76), (-.02, -.98), (.70, -.74)], lash=1.0, crease=1.0),
    "narrow": dict(upper=[(-1.30, .12), (-.66, .17), (0, .23), (.62, .28), (1.12, .33)], lower=[(-.70, -.72), (-.02, -.92), (.72, -.70)], lash=1.0),
    "angry": dict(upper=[(-1.08, -.02), (-.78, .46), (-.14, .46), (.52, .04), (1.0, -.34)], lower=[(-.70, -.66), (-.02, -.88), (.68, -.72)], lash=1.0),
    "sad": dict(upper=[(-1.28, -.06), (-.68, .30), (0, .53), (.64, .72), (1.12, .84)], lower=[(-.70, -.74), (-.02, -.96), (.74, -.68)], lash=1.0),
}

#: The brows: five places along the middle of each and half its thickness there. `furrow`: a line beside its inner end.
BROWS: dict[str, dict] = {
    "rest": dict(line=[(-1, -.45), (-.47, .06), (.32, .28), (.82, .19), (1.02, .02)], thick=[.0, .10, .13, .09, .0]),
    "up": dict(line=[(-1.10, .02), (-.54, .66), (.20, .96), (.76, .86), (.98, .64)], thick=[.0, .11, .14, .10, .0]),
    "glad": dict(line=[(-1.18, -.32), (-.64, .24), (.12, .52), (.68, .44), (.94, .22)], thick=[.0, .10, .13, .09, .0]),
    "lazy": dict(line=[(-1.20, -.28), (-.70, .34), (.04, .66), (.62, .74), (.92, .60)], thick=[.01, .10, .14, .12, .04]),
    "sad": dict(line=[(-1.25, -.22), (-.55, -.18), (.32, .06), (.92, .46), (1.16, .94)], thick=[.01, .09, .14, .13, .01], furrow=.5),
    "afraid": dict(line=[(-1.18, .10), (-.45, .26), (.38, .52), (.98, .92), (1.18, 1.36)], thick=[.01, .09, .13, .12, .01], furrow=.8),
    "angry": dict(line=[(-1.40, -.12), (-.80, -.06), (.22, -.52), (1.08, -1.10), (1.52, -1.20)], thick=[.03, .16, .21, .17, .01], furrow=1.0),
    "low": dict(line=[(-1.45, -.24), (-.80, -.30), (.24, -.54), (1.04, -.62), (1.36, -.24)], thick=[.02, .13, .18, .16, .01], furrow=.7),
}

#: The mouth: seven places along the upper lip from corner to corner and seven along the lower one, in halves of its own width at
#: rest. `teeth`: the lower edge of the upper teeth, `tongue` the tongue's upper edge, `bite` the line between closed teeth,
#: `chin` a fold under the lip.
MOUTHS: dict[str, dict] = {
    "rest": dict(upper=[(-1, .07), (-.72, -.03), (-.38, -.10), (0, -.12), (.38, -.10), (.72, -.03), (1, .07)]),
    "smile": dict(upper=[(-1.35, .34), (-1.0, .06), (-.54, -.10), (0, -.15), (.54, -.10), (1.0, .06), (1.35, .34)]),
    "grin": dict(upper=[(-1.85, .34), (-1.30, .30), (-.66, .25), (0, .23), (.66, .25), (1.30, .30), (1.85, .34)],
                 lower=[(-1.85, .34), (-1.66, -.70), (-1.02, -1.66), (0, -2.10), (1.02, -1.66), (1.66, -.70), (1.85, .34)],
                 teeth=[(-1.62, .26), (-1.42, -.02), (-.80, -.24), (0, -.31), (.80, -.24), (1.42, -.02), (1.62, .26)],
                 tongue=[(-1.62, -1.10), (-1.05, -.84), (-.52, -.86), (0, -1.00), (.52, -1.24), (.86, -1.60), (.92, -1.80)]),
    "laugh": dict(upper=[(-1.86, .62), (-1.32, .60), (-.68, .54), (0, .52), (.68, .54), (1.32, .60), (1.86, .62)],
                  lower=[(-1.86, .62), (-1.72, -.78), (-1.08, -1.98), (0, -2.48), (1.08, -1.98), (1.72, -.78), (1.86, .62)],
                  teeth=[(-1.62, .54), (-1.44, .18), (-.80, -.08), (0, -.16), (.80, -.08), (1.44, .18), (1.62, .54)],
                  tongue=[(-1.72, -1.00), (-1.22, -.74), (-.66, -.76), (0, -.94), (.62, -1.30), (.96, -1.84), (.98, -2.10)]),
    "frown": dict(upper=[(-1.16, -.60), (-.80, -.22), (-.40, .02), (0, .10), (.40, .02), (.80, -.22), (1.16, -.60)], chin=1.0),
    "smirk": dict(upper=[(-1.10, -.52), (-.74, -.18), (-.36, .02), (.04, .10), (.46, .10), (.88, .02), (1.24, -.12)]),
    "sly": dict(upper=[(-.92, .02), (-.66, -.08), (-.32, -.12), (.08, -.10), (.52, .04), (.98, .30), (1.38, .62)]),
    "pout": dict(upper=[(-.66, -.22), (-.50, .02), (-.28, .14), (0, .10), (.28, .14), (.50, .02), (.66, -.22)], chin=1.6),
    "sneer": dict(upper=[(-1.30, -.44), (-.98, -.02), (-.50, .26), (.04, .42), (.62, .62), (1.12, .60), (1.44, .10)],
                  lower=[(-1.30, -.44), (-1.02, -.48), (-.54, -.40), (.02, -.32), (.62, -.24), (1.16, -.14), (1.44, .10)],
                  teeth=[(-1.30, -.44), (-1.02, -.48), (-.54, -.40), (.02, -.32), (.62, -.24), (1.16, -.14), (1.44, .10)],
                  bite=[(-1.05, -.26), (-.52, -.08), (.04, .04), (.62, .18), (1.20, .20)]),
    "press": dict(upper=[(-1.05, -.02), (-.72, .0), (-.38, .02), (0, .03), (.38, .02), (.72, .0), (1.05, -.02)], chin=.6),
    "snarl": dict(upper=[(-1.66, -.46), (-1.36, .16), (-.70, .50), (0, .36), (.70, .50), (1.36, .16), (1.66, -.46)],
                  lower=[(-1.66, -.46), (-1.44, -.86), (-.74, -.70), (0, -.62), (.74, -.70), (1.44, -.86), (1.66, -.46)],
                  teeth=[(-1.34, -.42), (-1.22, -.68), (-.70, -.56), (0, -.49), (.70, -.56), (1.22, -.68), (1.34, -.42)],
                  bite=[(-1.30, -.30), (-.70, -.06), (0, -.10), (.70, -.06), (1.30, -.30)], chin=.8),
    "oh": dict(upper=[(-.52, -.10), (-.44, .36), (-.25, .62), (0, .70), (.25, .62), (.44, .36), (.52, -.10)],
               lower=[(-.52, -.10), (-.44, -.58), (-.25, -.86), (0, -.95), (.25, -.86), (.44, -.58), (.52, -.10)],
               tongue=[(-.50, -.30), (-.34, -.18), (-.16, -.18), (0, -.24), (.14, -.40), (.24, -.66), (.26, -.84)]),
    "wail": dict(upper=[(-1.95, -.90), (-1.62, .16), (-.90, .74), (0, .52), (.90, .74), (1.62, .16), (1.95, -.90)],
                 lower=[(-1.95, -.90), (-1.76, -1.46), (-.92, -1.20), (0, -1.02), (.92, -1.20), (1.76, -1.46), (1.95, -.90)],
                 teeth=[(-1.60, -.12), (-1.24, -.10), (-.66, .16), (0, .10), (.66, .16), (1.24, -.10), (1.60, -.12)],
                 tongue=[(-1.84, -1.00), (-1.30, -.62), (-.66, -.44), (0, -.42), (.66, -.52), (1.26, -.86), (1.56, -1.24)], chin=1.2),
    "yawn": dict(upper=[(-.92, -.40), (-.82, .46), (-.48, .94), (0, 1.08), (.48, .94), (.82, .46), (.92, -.40)],
                 lower=[(-.92, -.40), (-.84, -1.30), (-.50, -1.84), (0, -2.02), (.50, -1.84), (.84, -1.30), (.92, -.40)],
                 tongue=[(-.88, -.76), (-.62, -.52), (-.30, -.52), (0, -.66), (.28, -.96), (.48, -1.44), (.50, -1.80)]),
}

#: What a shape of each feature has to say, and what it may.
_SAYS = {"eyes": (("upper", "lower"), ("lash", "crease", "iris")), "brows": (("line", "thick"), ("furrow",)),
         "mouth": (("upper",), ("lower", "teeth", "tongue", "bite", "chin"))}

#: How wide a mouth is that is seen from the side, against its height as from the front; how far past its far end at rest it can go, round the
#: edge of the face; and how far back the lower jaw goes as it goes down.
FROM_ASIDE, ROUND, BACK = .75, .12, .25
#: How much of the way that the lower lip goes down the chin goes too.
SWINGS = .5
#: Seen from the side: how nearly the lower lip goes straight from the corner of the mouth to the front of the jaw, and how high the upper lip can go, in
#: halves of a mouth's width.
WEDGE, RISES = .6, .5
#: How far at the front of an eye that is seen from the side its iris stands, in halves of the eye.
AHEAD = .5
#: How far an iris goes across its eye when `look` is 1, in halves of that.
ACROSS = .46
#: What of a mouth's shape a muscle at one corner does by itself, and at which end that is, the figure's right one first (`Features._with_corners`).
CORNERS = {"right corner": 0, "left corner": 1}
#: Which of the seven places along a mouth lie by the five of its bite, and within its corners: of a whole one, and of the half that is
#: seen of a face from its right side or its left.
_FIVE = {None: [0, 2, 3, 4, 6], "right": [0, 2, 3], "left": [0, 1, 3]}
_WITHIN = {None: [1, 2, 3, 4, 5], "right": [1, 2, 3], "left": [0, 1, 2]}


# -- lines -------------------------------------------------------------------------------------


# Each takes many lines of as many points at once, lines x points x 2: a face has hundreds.


def _slopes(p: np.ndarray, x: np.ndarray) -> np.ndarray:
    """The curve's direction at each of its points, a parabola's through a point and its neighbours."""
    h = (x[..., 1:] - x[..., :-1])[..., None]
    d = (p[..., 1:, :] - p[..., :-1, :]) / h
    if d.shape[-2] == 1:
        return np.repeat(d, 2, axis=-2)
    out = np.empty_like(p)
    out[..., 1:-1, :] = (d[..., :-1, :] * h[..., 1:, :] + d[..., 1:, :] * h[..., :-1, :]) / (h[..., 1:, :] + h[..., :-1, :])
    out[..., 0, :], out[..., -1, :] = 1.5 * d[..., 0, :] - .5 * out[..., 1, :], 1.5 * d[..., -1, :] - .5 * out[..., -2, :]
    return out


def curve(points) -> np.ndarray:
    """A smooth curve through the points, as cubics: its first point, then three for each of them."""
    p = np.asarray(points, float)
    x, go = np.zeros(p.shape[:-1]), p[..., 1:, :] - p[..., :-1, :]
    np.cumsum(np.maximum(np.sqrt((go * go).sum(-1)), 1e-9) ** .5, axis=-1, out=x[..., 1:])
    m, h = _slopes(p, x), (x[..., 1:] - x[..., :-1])[..., None] / 3
    out = np.empty((*p.shape[:-2], 3 * p.shape[-2] - 2, 2))
    out[..., ::3, :], out[..., 1::3, :], out[..., 2::3, :] = p, p[..., :-1, :] + h * m[..., :-1, :], p[..., 1:, :] - h * m[..., 1:, :]
    return out


def along(c: np.ndarray, each: int) -> tuple[np.ndarray, np.ndarray]:
    """Points of a curve, `each` a cubic, and the unit normals there, left of the way along."""
    t, many = np.linspace(0, 1, each, endpoint=False)[:, None], c.shape[-2] - 1
    a, b, d, e = (c[..., i:many - 2 + i:3, None, :] for i in range(4))
    at, way = (np.empty((*c.shape[:-2], many // 3 * each + 1, 2)) for _ in range(2))
    flat = (*c.shape[:-2], -1, 2)
    at[..., :-1, :] = ((1 - t) ** 3 * a + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * d + t ** 3 * e).reshape(flat)
    way[..., :-1, :] = ((1 - t) ** 2 * (b - a) + 2 * t * (1 - t) * (d - b) + t * t * (e - d)).reshape(flat)
    at[..., -1, :], way[..., -1, :] = c[..., -1, :], c[..., -1, :] - c[..., -2, :]
    long = np.sqrt((way * way).sum(-1, keepdims=True))
    way = np.where(long > 1e-12, way / np.maximum(long, 1e-12), (1.0, 0.0))
    return at, np.stack([-way[..., 1], way[..., 0]], -1)


def beside(points: np.ndarray, line, now) -> np.ndarray:
    """Points that go with a line through some places as that goes to others: as far beside it as they were, and past its ends as far, so that what is drawn along
    it keeps its thickness."""
    (a, n), (b, m) = along(curve(line), 48), along(curve(now), 48)
    i = np.linalg.norm(points[:, None] - a, axis=2).argmin(1)
    longer = np.linalg.norm(np.diff(b, axis=0), axis=1) / np.maximum(np.linalg.norm(np.diff(a, axis=0), axis=1), 1e-12)
    off, turned = points - a[i], lambda v: np.stack([v[:, 1], -v[:, 0]], axis=1)  # the way along, of a normal
    on, up = (off * turned(n[i])).sum(1), (off * n[i]).sum(1)
    k = np.where(on < 0, i - 1, i)
    on = on * np.where((k < 0) | (k >= len(longer)), 1.0, longer[np.clip(k, 0, len(longer) - 1)])
    return b[i] + on[:, None] * turned(m[i]) + up[:, None] * m[i]


class Between(NamedTuple):
    """What lies between two curves that begin and end together, or are closed by straight lines."""

    a: np.ndarray
    b: np.ndarray

    @staticmethod
    def outlines(them: Sequence["Between"]) -> tuple[list, np.ndarray]:
        a, b = (curve(np.array(v, float)) for v in zip(*them))
        return [_V.MoveTo, *[_V.CubicTo] * (a.shape[1] // 3), _V.LineTo, *[_V.CubicTo] * (b.shape[1] // 3), _V.Close], np.concatenate([a, b[:, ::-1]], 1)


class Stroke(NamedTuple):
    """A line drawn with a pen that presses and lifts: `thick` is half its thickness at each of the points. `side`: -1 has it
    lie wholly on the right of the way along, 1 on the left. `to`: what all of it is made larger by then, x and y."""

    points: np.ndarray
    thick: np.ndarray
    side: float = 0.0
    to: Sequence = (1.0, 1.0)

    @staticmethod
    def outlines(them: Sequence["Stroke"], each: int = 3) -> tuple[list, np.ndarray]:
        points, thick, side, to = (np.array(v, float) for v in zip(*them))
        p, n = along(curve(points), each)
        at = np.linspace(0, thick.shape[1] - 1, p.shape[1])
        k = np.minimum(at.astype(int), thick.shape[1] - 2)
        w = thick[:, k] + (at - k) * (thick[:, k + 1] - thick[:, k])
        by = np.pad(w, ((0, 0), (1, 1)), mode="edge")
        w = (.25 * by[:, :-2] + .5 * w + .25 * by[:, 2:]) * (w > 0)
        w[:, 0], w[:, -1] = thick[:, 0], thick[:, -1]
        off = n * w[..., None]
        mid = p + side[:, None, None] * off
        left, right = curve(mid + off), curve(mid - off)[:, ::-1]
        first, last = (mid[:, k] + s * w[:, k, None] * n[:, k, ::-1] * (1, -1) for k, s in ((0, -1), (-1, 1)))  # rounded a little
        cap = lambda a, tip, b: np.stack([(a + 2 * tip) / 3, (b + 2 * tip) / 3, b], 1)  # noqa: E731
        out = np.concatenate([left, cap(left[:, -1], last, right[:, 0]), right[:, 1:], cap(right[:, -1], first, left[:, 0])], 1)
        return [_V.MoveTo, *[_V.CubicTo] * (2 * (left.shape[1] // 3) + 2), _V.Close], out * to[:, None]


#: What the head is seen in of which the mouth is seen from the side: all but the opening before its lips. Of its outline as cubics: the opening, from far off
#: below it in to the lips and out again above, and how many points of that go with the lower lip.
OPENS, OPENING, LOWER = "before the lips", slice(6, 22), 8
#: The edge of the upper lip over that opening, which a face that is one view of a head has none of: there the line of its skin goes on round the lips (`view.View`).
LIP = "upper lip's edge"


class Run(NamedTuple):
    """Where the points of a mouth's piece lie on it, that goes along its upper edge, over at the end, and back along the lower one: `lane` 0 on the upper one,
    1 on the lower, 2 where it goes over at the right corner of the mouth and 3 at the left; `at`: how far along from the right corner to the left, 0 to 1, or
    from the upper edge to the lower. `ends`: between which places it lies, half a mouth between a corner and .5."""

    lane: np.ndarray
    at: np.ndarray
    ends: tuple[float, float]

    @staticmethod
    def of(count: int, aside: str | None) -> "Run":
        ends = {None: (0.0, 1.0), "right": (0.0, .5), "left": (.5, 1.0)}[aside]
        open_ = (count - 4) % 6 == 0  # the inside of half a mouth begins at the corner, whichever that is, and comes back to it
        n = (count - (4 if open_ else 7)) // 2  # points along an edge, but one
        along, over = np.linspace(*(ends[::-1] if open_ and aside == "left" else ends), n + 1), np.array([1, 2]) / 3
        first, last = (3, 2) if open_ and aside == "left" else (2, 3)
        lane = [np.zeros(n + 1), np.full(2, last), np.ones(n + 1), *([] if open_ else [np.full(2, first), np.zeros(1)])]
        return Run(np.concatenate(lane).astype(int), np.concatenate([along, over, along[::-1], *([] if open_ else [over[::-1], along[:1]])]), ends)

    def on(self, other: "Run", swapped: bool) -> tuple[np.ndarray, np.ndarray]:
        """For each point the one of another run that is the same, or nearest to it where that is but half of this, and the one of this that goes there.
        `swapped`: the left of the one is the right of the other."""
        lane, at = self.lane.copy(), self.at.copy()
        if swapped:
            at = np.where(lane < 2, 1 - at, at)
            lane = np.where(lane < 2, lane, 5 - lane)
        low, high = other.ends
        edge = np.clip(at, low, high)
        mine = np.where(lane < 2, self._nearest(self.lane, 1 - edge if swapped else edge), np.arange(len(at)))
        for k, end, inner in ((2, 0.0, low), (3, 1.0, high)):  # where this goes over past the end of the other: from the one edge to the other there
            if inner != end:
                on = np.flatnonzero(lane == k)
                mine[on] = self._nearest((at[on] > .5).astype(int), 1 - inner if swapped else inner)
        own = tuple(1 - e for e in self.ends[::-1]) if swapped else self.ends
        there = np.where(lane < 2, other._nearest(lane, edge), 0)
        for k in np.flatnonzero(lane > 1):
            same, end = np.flatnonzero(other.lane == lane[k]), lane[k] - 2
            if len(same) and not low < own[end] < high:
                there[k] = same[np.abs(other.at[same] - at[k]).argmin()]
            else:  # it ends where that goes on
                there[k] = other._nearest(np.array([int(at[k] > .5)]), np.clip(own[end], low, high))[0]
        return there, mine

    def at_the(self, place: float) -> np.ndarray:
        """The points of the upper and the lower edge there."""
        return self._nearest(np.array([0, 1]), place)

    def _nearest(self, lane: np.ndarray, at) -> np.ndarray:
        """The points on these edges at these places."""
        off = np.abs(self.at[None] - np.broadcast_to(at, np.shape(lane))[:, None]) + 9.0 * (self.lane[None] != np.asarray(lane)[:, None])
        return off.argmin(1)


# -- a face ------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Ink:
    """The colours of a face, each a colour or a gradient, and how thick its lines are: the lash line's half thickness in halves
    of the eye's height, the mouth's in halves of its width. `brow`: as `line`, unless given."""

    line: tuple = (.216, .10, .03)
    white: tuple = (.957, .902, .835)
    shade: tuple = (.87, .79, .71)
    iris: tuple = (.24, .105, .035)
    glow: tuple = (.40, .20, .11)
    light: tuple = (1.0, .99, .97)
    mouth: tuple = (.42, .13, .09)
    tongue: tuple = (.86, .44, .37)
    teeth: tuple = (.98, .95, .90)
    fold: tuple = (.58, .34, .17)
    brow: tuple | None = None
    lash: float = .125
    lips: float = .045


class Line(NamedTuple):
    """The line along the outline of a piece, as the core paints it."""

    colour: tuple
    width: float
    opacity: float = 1.0
    cap: int = fb.LineCap.Butt
    join: int = fb.LineJoin.Miter


class Drawn(NamedTuple):
    """A path of a feature's own drawing: its outline, the colour of its fill and how much of that there is, and its line if it has one."""

    verbs: np.ndarray
    points: np.ndarray
    colour: tuple
    filled: float = 1.0
    line: Line | None = None


class Piece(NamedTuple):
    """One shape of a face: whose shapes it follows, what draws it and how it is painted, and what it shows only inside of."""

    name: str
    part: str
    draws: object
    colour: tuple
    inside: str | None = None
    filled: float = 1.0
    line: Line | None = None
    share: float = 1.0  # how much of a light reaches it (`set_light`)

    def paint(self, node) -> None:
        """Paints the core's node that draws it."""
        node.fill_color, node.fill_opacity, node.stroke_opacity = self.colour, self.filled, 0
        if self.line is not None:
            node.stroke_color, node.stroke_width, node.stroke_opacity, node.cap, node.join = self.line


class Iris:
    """What lies on the eyeball and goes with the look: an outline about the iris's middle."""

    def __init__(self, form: Form, middle, verbs, points):
        self.form, self.verbs = form, verbs
        self.at, self.ways = form.lifted(middle)[0], form.across(middle)
        self.columns = np.asarray(points, float) @ self.ways

    def values(self, look, size, frame) -> list[tuple]:
        """`look` how far it goes along the face, x and y; `frame` the form's in a turn."""
        r, centre = frame
        at = [float(self.at[k]) + look[0] * float(self.ways[0][k]) + look[1] * float(self.ways[1][k]) for k in range(3)]
        place = tuple(sum((r[i][k] * at[k] for k in (1, 2)), r[i][0] * at[0]) + centre[i] for i in (0, 1))
        return [*((r[0][k] * size, r[1][k] * size) for k in range(3)), place]

    def points(self, values) -> np.ndarray:
        return np.c_[self.columns, np.ones(len(self.columns))] @ np.array(values, float)

    def path(self, values, **kw) -> LinearPath:
        return LinearPath(self.verbs, [(self.columns.astype(np.float32), values[:3]), (np.ones((len(self.columns), 1)), values[3:])], **kw)


def ellipse(at, radii, turn: float = 0.0) -> tuple[list, np.ndarray]:
    k = .5522847498
    p = np.array([(1, 0), (1, k), (k, 1), (0, 1), (-k, 1), (-1, k), (-1, 0), (-1, -k), (-k, -1), (0, -1), (k, -1), (1, -k), (1, 0)]) * radii
    c, s = math.cos(turn), math.sin(turn)
    return [_V.MoveTo, *[_V.CubicTo] * 4, _V.Close], p @ np.array([[c, s], [-s, c]]) + at


class Features:
    """The features of one character, where they lie in its drawing when it is at rest.

    `eyes`, for each side: eight places round the eye, five over the upper lid from the outer corner to the inner one and three
    along the lower lid the same way. `brows`: five along each from its outer end. `mouth`: from its right corner to its left one,
    three places or more. A side is the character's own: its right eye is on the left of a face that looks at us. One eye alone, and its brow, are
    of a face seen from the side, whose mouth goes from its corner to the edge of the face; none, and no mouth, of one seen from behind. `shapes`: more
    shapes or others by feature ("eyes", "brows", "mouth"), as `EYES`, `BROWS` and `MOUTHS` give them. `own`: a brow's own drawing,
    `{"left brow": (Drawn(...), ...)}`, which is bent as its line goes, in place of the usual."""

    def __init__(self, form: Form, *, eyes: Mapping[str, Sequence], brows: Mapping[str, Sequence], mouth: Sequence | None, ink: Ink = Ink(),
                 shapes: Mapping[str, Mapping[str, dict]] | None = None, own: Mapping[str, Sequence[Drawn]] | None = None):
        self.form, self.ink, more, self._own = form, ink, shapes or {}, dict(own or {})
        if odd := set(more) - {"eyes", "brows", "mouth"}:
            raise ValueError(f'shapes: a face has "eyes", "brows" and a "mouth", not {sorted(odd)[0]!r}')
        for what, (has, may) in _SAYS.items():
            for n, s in more.get(what, {}).items():
                if odd := [k for k in s if k not in (*has, *may)]:
                    raise KeyError(f"shapes: {n!r} of the {what} says {odd[0]!r}, which is nothing of theirs: {_near(odd[0], (*has, *may))}")
                if out := [k for k in has if k not in s]:
                    raise KeyError(f"shapes: {n!r} of the {what} doesn't say its {out[0]!r}; it needs {_list(has)} and may have {_list(may)}")
        self.aside = next(iter(eyes)) if len(eyes) == 1 and set(eyes) <= set(SIDES) else None  # the side that is seen of a face drawn from there
        for what, given, count in (("eyes", eyes, 8), ("brows", brows, 5)):
            if set(given) != set(SIDES) and (set(given) != set(eyes) or not set(eyes) <= set(SIDES)):
                raise ValueError(f'{what}: one for the "left" side and one for the "right", not {_list(given) if given else "none"}' + (
                    f"; a face seen from the side has one eye and the brow over it, here the {self.aside} one" if self.aside else ""))
            for side, places in given.items():
                if len(places) != count:
                    raise ValueError(f"{what}: the {side} one has {len(places)} places and not {count}, " + (
                        "five over the upper lid and three along the lower" if count == 8 else "from its outer end to its inner one"))
                x = form.front(places)[:, 0]
                if (x[4] > x[0]) != (side == "right"):
                    raise ValueError(f"{what}: the {side} one goes from its inner end to its outer one, or the sides are changed: a face's own right "
                                     "side is on the left of the drawing, and an eye's and a brow's outer end comes first")
        if mouth is not None and (len(mouth) < 3 or form.front(mouth)[0, 0] > form.front(mouth)[-1, 0]):
            raise ValueError("mouth: three places or more, from the corner on the left of the drawing to the one on its right" +
                             (", of which one is the edge of the face" if self.aside else ""))
        self.pieces: list[Piece] = []
        self._size: dict[str, np.ndarray] = {}
        self._shrink: dict[str, dict] = {}
        self._jaw, self._open, self._closed, self.high, self.opens, self.opens_in_head = {}, set(), set(), 1.0, None, None
        #: How far aside of its middle, in halves of the eye, an iris stands that looks straight ahead.
        self.ahead = AHEAD * math.copysign(1, math.sin(form.view[0])) if form.side else 0.0
        tall = max((np.linalg.norm(np.subtract(b[-1], b[0])) for b in brows.values()), default=0.0) if form.side else 0.0
        shapes = {what: usual | dict(more.get(what, {})) for what, usual in (("eyes", EYES), ("mouth", MOUTHS), ("brows", BROWS))}
        for side in SIDES[::-1]:
            if side in eyes:
                self._eye(f"{side} eye", form.front(eyes[side]), shapes["eyes"])
        if mouth is not None:
            self._mouth(form.front(mouth), shapes["mouth"], self.aside)
        for side in SIDES[::-1]:
            if side in brows:
                self._brow(f"{side} brow", form.front(brows[side]), shapes["brows"], tall, self.aside is not None)
        #: The parts and their shapes, as `pose.Controls` takes them, those too that this view doesn't show, and what one name says of two.
        self.drawings = {part: tuple(shapes[what]) for part, what in (("right eye", "eyes"), ("left eye", "eyes"), ("mouth", "mouth"), ("right brow", "brows"), ("left brow", "brows"))}
        self.pairs = {"eyes": ("right eye", "left eye"), "brows": ("right brow", "left brow")}

    def _add(self, name, part, draw, shapes, colour, inside=None, **paint) -> None:
        made = [draw(s) for s in shapes.values()]
        if hasattr(made[0], "outlines"):
            verbs, points = made[0].outlines(made)
        else:
            verbs, points = made[0][0], np.array([p for _, p in made], float)
        self.pieces.append(Piece(name, part, Alike(verbs, self._with_corners(shapes, points) if part == "mouth" else dict(zip(shapes, points)), self.form), colour, inside, **paint))

    def _with_corners(self, shapes, points) -> dict:
        """The shapes of a piece of the mouth, and that of each corner alone pulled up as in a smile (`felt.CORNERS`), which no pose names."""
        ways = dict(zip(shapes, points))
        low, high = self._corners
        for n, end in CORNERS.items():
            at = np.clip((ways["rest"][:, 0] - low) / max(high - low, 1e-9), 0.0, 1.0)
            u = np.clip(1.0 - (at if end == 0 else 1.0 - at) / .62, 0.0, 1.0)  # all of it at the corner, nothing a little past the middle
            ways[n] = ways["rest"] + (u * u * (3 - 2 * u))[:, None] * (ways["smile"] - ways["rest"])
        return ways

    def _eye(self, part: str, own: np.ndarray, shapes: dict) -> None:
        rest = shapes["rest"]
        carry = Marks({str(i): p for i, p in enumerate([*rest["upper"], *rest["lower"]])})
        off = own - carry.rest
        on = lambda p: carry.bent(p, off)  # noqa: E731
        middle, half = (own.max(0) + own.min(0)) / 2, np.ptp(own, axis=0) / 2
        self._size[part] = half
        out = 1.0 if own[4, 0] > own[0, 0] else -1.0  # which side of the way from the outer corner is up
        lids = {n: (on(s["upper"]), np.r_[on(s["upper"])[:1], on(s["lower"]), on(s["upper"])[-1:]], s) for n, s in shapes.items()}
        ink, thick = self.ink, self.ink.lash * half[1]
        self._add(f"{part} white", part, lambda s: Between(s[0], s[1]), lids, ink.white)
        self._iris(part, middle, half, f"{part} white")
        self._add(f"{part} shade", part, lambda s: Between(s[0], s[0] + .09 * (s[1] - s[0])), lids, ink.shade, f"{part} white")
        self._add(f"{part} under", part, lambda s: Stroke(along(curve(s[1]), 2)[0][3:7], np.array([.0, .3, .3, .0]) * thick), lids, ink.line)
        self._add(f"{part} crease", part, lambda s: Stroke(on(np.array([(-1.0, .55), (-.62, 1.02), (0, 1.22), (.62, 1.05), (.98, .62)])),
                                                        np.array([.0, .22, .28, .20, .0]) * thick * s[2].get("crease", 0.0)), lids, ink.line)
        self._add(f"{part} lashes", part, lambda s: Stroke(s[0], np.array([.12, .72, 1.0, .85, .12]) * thick * s[2].get("lash", 1.0), side=out), lids, ink.line)
        self._shrink[part] = {n: s.get("iris", 1.0) for n, s in shapes.items()}
        self._closed = {n for n, s in shapes.items() if [*s["upper"][1:4]] == [*s["lower"]]}

    def _iris(self, part, middle, half, inside) -> None:
        w, h = .52 * half[0], .82 * half[1]
        if self.form.side:  # an eye told as it is seen from the side has a narrow iris, and that at its front
            ahead = math.sin(self.form.view[0])
            w, middle = (.36 + .8 * (1 - abs(ahead))) * half[0], middle + (self.ahead * half[0], 0)
        add = lambda name, shape, colour: self.pieces.append(Piece(f"{part} {name}", part, Iris(self.form, middle, *shape), colour, inside))  # noqa: E731
        add("iris", ellipse((0, 0), (w, h)), self.ink.iris)
        verbs, p = Between.outlines([Between([(-.86, -.30), (-.62, -.10), (-.34, -.42), (0, -.55), (.34, -.42), (.62, -.10), (.86, -.30)],
                                             [(-.86, -.30), (-.74, -.56), (-.44, -.80), (0, -.90), (.44, -.80), (.74, -.56), (.86, -.30)])])
        add("glow", (verbs, p[0] * (w, h)), self.ink.glow)
        add("light", ellipse((-.02 * w, .50 * h), (.27 * w, .22 * h)), self.ink.light)

    def _brow(self, part: str, own: np.ndarray, shapes: dict, tall: float = 0.0, edge: bool = False) -> None:
        """`tall`: how long the longest brow is that is seen from the side: the other goes up and down as far. `edge`: its inner end is at the edge
        of the face, and goes round it."""
        rest = np.array(shapes["rest"]["line"], float)
        (at, size), out = self._frame(own, rest), 1.0 if own[-1, 0] > own[0, 0] else -1.0
        wide, size = size, max(size, tall / float(np.linalg.norm(rest[-1] - rest[0])))
        at = at + (rest[0] + rest[-1]) / 2 * (0, wide - size)
        narrow = np.array([wide / size, 1.0])

        def on(p) -> np.ndarray:
            p = np.array(p, float)
            if edge:
                past = np.maximum(p[:, 0] - rest[-1, 0], 0)
                p[:, 0] -= past - ROUND * np.tanh(past / ROUND) + BACK * np.maximum(rest[0, 1] - p[:, 1], 0)
            return at + p * (out * wide, size)

        off, ink = own - on(rest), self.ink
        if part in self._own:
            for k, d in enumerate(self._own[part]):
                at_front = self.form.front(d.points)
                self._add(part if k == 0 else f"{part} {k}", part, lambda s, v=d.verbs, p=at_front: (v, beside(p, own, on(s["line"]) + off)), shapes, d.colour,
                          filled=d.filled, line=d.line)
        else:
            self._add(part, part, lambda s: Stroke((on(s["line"]) + off) / narrow, np.array(s["thick"]) * size, to=narrow), shapes, ink.line if ink.brow is None else ink.brow)
        if self.form.side:  # the folds between the brows are not seen from there
            return
        for k, (x, y, long) in enumerate(((.20, .10, .40), (.36, .22, .26))):

            def furrow(s, x=x, y=y, long=long):
                end = on(s["line"])[-1] + off[-1]
                p = [(x - .10, y - long), (x + .07, y - .1 * long), (x + .05, y + long)]  # it bends about the brow's end
                return Stroke(end + np.array(p) * (out * wide, size), np.array([.0, .045, .0]) * size * s.get("furrow", 0.0))

            self._add(f"{part} furrow {k}", part, furrow, shapes, ink.fold)

    @staticmethod
    def _frame(own, rest):
        """The middle and the size of a feature, its ends where the general one's are."""
        size = np.linalg.norm(own[-1] - own[0]) / np.linalg.norm(rest[-1] - rest[0])
        return (own[0] + own[-1]) / 2 - (rest[0] + rest[-1]) / 2 * (np.sign(own[-1, 0] - own[0, 0]) * size, size), size

    def _mouth(self, own: np.ndarray, shapes: dict, aside: str | None = None) -> None:
        """`aside`: the side that is seen of a face drawn from there, whose mouth is the half of one: from its corner to the edge."""
        # Of seven places along it and of five: those that are seen.
        cut, five = {None: (slice(7), slice(5)), "right": (slice(4), slice(3)), "left": (slice(3, 7), slice(2, 5))}[aside]
        rest = np.array(shapes["rest"]["upper"], float)[cut]
        own = along(curve(own), 24)[0]
        far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(own, axis=0), axis=1))]
        share = (rest[:, 0] + 1) / 2 if aside is None else (rest[:, 0] - rest[0, 0]) / (rest[-1, 0] - rest[0, 0])
        own = np.stack([np.interp(share * far[-1], far, own[:, k]) for k in (0, 1)], axis=1)
        at, size = self._frame(own, rest)
        way = math.copysign(1, self.ahead) if self.form.side else 0.0
        if way:  # it is as high as from the front, and as wide as it is seen
            at, size = at + (rest[0] + rest[-1]) / 2 * (0, size - size / FROM_ASIDE), np.array([size, size / FROM_ASIDE])
        off, ink = own - (at + rest * size), self.ink
        self.high = high = float(np.max(size))
        thick = ink.lips * high

        def on(p, more=off, cut=cut) -> np.ndarray:
            p = np.array(p, float)[cut]
            if way:
                p[:, 1] = np.where(p[:, 1] > 0, RISES * np.tanh(p[:, 1] / RISES), p[:, 1])  # the nose is over it
                past = np.maximum(way * p[:, 0] - 1, 0)
                p[:, 0] -= way * (past - ROUND * np.tanh(past / ROUND))
            p = at + p * size + more
            if way:  # the jaw hangs by the ear, and under the lips the edge of the face goes back
                low, far = np.tanh(np.maximum(at[1] - p[:, 1], 0) / (.4 * high)), np.clip(way * (p[:, 0] - at[0]) / size[0], 0, 1) ** 2
                p[:, 0] -= way * (BACK * np.maximum(at[1] - .3 * high - p[:, 1], 0) + ROUND * size[0] * low * far)
            return p

        #: From where to where along the face the mouth goes at rest; of one that is seen from the side its other corner is as far past its front.
        self._corners = [float(own[0, 0]), float(own[-1, 0])]
        if aside:
            self._corners[1 if aside == "right" else 0] += (1 if aside == "right" else -1) * abs(own[-1, 0] - own[0, 0])
        front, corner = (0, -1) if way < 0 else (-1, 0)
        edge = float(own[front, 0])

        def lips(s) -> dict:
            upper = on(s["upper"])
            lower = on(s["lower"]) if "lower" in s else upper
            if aside and "lower" in s:  # a jaw that swings opens a wedge, and no bow
                a, b = lower[corner], lower[front]
                t = np.clip((lower[:, 0] - a[0]) / (b[0] - a[0]), 0, 1)
                lower[:, 1] += WEDGE * (a[1] + (b[1] - a[1]) * t ** .8 - lower[:, 1])
            return {"upper": upper, "lower": lower, "teeth": on(s["teeth"]) if "teeth" in s else upper, "tongue": on(s["tongue"]) if "tongue" in s else lower,
                    "bite": on(s["bite"], off[_FIVE[aside]], five) if "bite" in s else ((upper + lower) / 2)[_WITHIN[aside]],
                    "chin": lower[len(lower) // 2] + np.array([(-.40, -.52), (0, -.36), (.40, -.52)]) * size, "s": s}

        made = {n: lips(s) for n, s in shapes.items()}
        self._jaw = {n: float(max(0.0, -.55 - np.array(s["lower"])[:, 1].min()) * SWINGS * high) for n, s in shapes.items() if "lower" in s}
        part, self._open = "mouth", {n for n, s in shapes.items() if "lower" in s}
        self._size[part] = np.array([high, high])
        press = lambda w, cut=cut: np.array(w)[cut] * thick  # noqa: E731

        def ends(s, round_by=(.30, .36)) -> tuple:
            """Seen from the side: the front of the open mouth, the two places by which that goes in between the lips, and the way each lip goes round
            to the edge of the face, the upper one and the lower, rounded by so much."""
            u, l = s["upper"][front], s["lower"][front]
            tall = u[1] - l[1]
            o = float(np.clip(tall / (.6 * high), 0, 1))
            o, into = o * o * (3 - 2 * o), np.array([-way * .08 * tall, 0])
            up, down = round_by
            round_ = [np.array([p, p + (.30 * w, y * .08), p + (.75 * w, y * .45), p + (w, y)]) for p, y in ((u, up * high * o), (l, -down * high * o))
                      for w in (way * (max(way * (edge - p[0]), 0) + .30 * high),)]
            return into + (3 * u + l) / 4, into + (u + 3 * l) / 4, round_

        def under(s) -> np.ndarray:
            """Where the tongue ends below: past the lower lip, along what of it lies between the tongue's two ends."""
            if s["tongue"] is s["lower"]:
                return s["lower"]
            lip = along(curve(s["lower"]), 16)[0]
            ends = [np.argmin(np.linalg.norm(lip - p, axis=1)) for p in s["tongue"][[0, -1]]]
            if aside:  # there it goes on past the front of the jaw, where the drawing ends
                ends[front] = [0, len(lip) - 1][front]
            at = np.linspace(*ends, len(s["lower"]))
            return np.stack([np.interp(at, np.arange(len(lip)), lip[:, k]) for k in (0, 1)], axis=1) - (0, .25 * high)

        def inside(s) -> tuple[list, np.ndarray]:
            if aside is None:
                return Between(s["upper"], s["lower"])
            a, b = (curve(s[n] if way > 0 else s[n][::-1]) for n in ("upper", "lower"))  # each from the corner to the front
            return [_V.MoveTo, *[_V.CubicTo] * (len(a) // 3 + 1 + len(b) // 3), _V.Close], np.r_[a, ends(s)[:2], b[::-1]]

        self._add("mouth inside", part, inside, made, ink.mouth, share=.4)
        self._add("tongue", part, lambda s: Between(s["tongue"], under(s)), made, ink.tongue, "mouth inside", share=.5)
        self._add("teeth", part, lambda s: Between(s["upper"], s["teeth"]), made, ink.teeth, "mouth inside", share=.7)
        self._add("bite", part, lambda s: Stroke(s["bite"], press([.0, .5, .5, .5, .0], five) * ("bite" in s["s"])), made, ink.line, "mouth inside")
        self._add("lower lip", part, lambda s: Stroke(s["lower"], press([.55, .9, 1, 1, 1, .9, .55])), made, ink.line)
        self._add("upper lip", part, lambda s: Stroke(s["upper"], press([.6, .95, 1, 1, 1, .95, .6])), made, ink.line)
        if aside is None:
            self._add("chin fold", part, lambda s: Stroke(s["chin"], press([.0, .6, .0]) * s["s"].get("chin", 0.0)), made, ink.fold)
        else:  # it opens the edge of the face: all of the head is seen but what lies before the open lips, which go round to that edge
            tip = lambda s: Stroke(ends(s)[2][0], np.array([1, .8, .5, 0]) * thick * (np.ptp(ends(s)[2][0][:, 1]) > 0))  # noqa: E731
            self._add(LIP, part, tip, made, ink.line)
            far = 6 * float(max(self.form.radii))
            verbs = [_V.MoveTo, *[_V.LineTo] * 3, *[_V.CubicTo] * 3, *[_V.LineTo] * 3, _V.Close]

            def seen(m, *round_by) -> np.ndarray:
                a, b, (up, low) = ends(m, *round_by)
                return np.array([(-way * far, -far), (way * far, -far), (way * far, low[3, 1]), low[3], low[2], low[1], m["lower"][front], b, a, m["upper"][front], up[1], up[2], up[3],
                                 (way * far, up[3, 1]), (way * far, far), (-way * far, far)])

            # As one view of a head it has the skin's own lips drawn there, so between them it goes nearly straight out (`skin.Jaw`).
            self.opens, self.opens_in_head = (Piece(OPENS, part, Alike(verbs, self._with_corners(made, [seen(m, *by) for m in made.values()]), self.form), ink.mouth) for by in ((), ((.06, .06),)))

    def wear(self, drawings: Mapping[str, Sequence[str]], also: Mapping[str, Sequence[str]] = {}) -> None:
        """Has some of them be drawings of their own, by their names, which are shapes a pose may say too: nothing else is drawn there, and the chin goes as it does.
        `also`: those of another view of its head."""
        self.pieces = [p for p in self.pieces if p.part not in drawings]
        self.drawings |= {part: (*(had := self.drawings[part]), *(n for n in names if n not in had)) for part, names in {**also, **drawings}.items()}
        if "mouth" in drawings:
            self.opens = self.opens_in_head = None

    def __deepcopy__(self, memo) -> "Features":
        return self  # never changed

    # -- in a pose -------------------------------------------------------------------------
    def jaw(self, pose: Mapping):
        """How far down the chin is in a pose, in the drawing's units: a mouth that opens takes it along. Seen from the side it goes back besides (`BACK`)."""
        return sum((pose.get(("mouth", ("drawing", n)), 0.0) * v for n, v in self._jaw.items() if v), 0.0)

    def values(self, pose: Mapping, *, look=(0.0, 0.0), blink=0.0, turn: Sequence = Turn(), tall: float = 1.0, sits: Mapping[str, np.ndarray] | None = None,
               m=X) -> dict[str, list[tuple]]:
        """What each feature's outlines are multiplied by: for the parts, and for `"right eye look"` and the other. `pose` as
        `pose.Controls` keeps it, `{(part, ("drawing", name)): how much}`, in numbers or expressions; `look` -1 to 1 to positive
        x and up, `blink` 1 with the lids shut; `tall` how much higher than drawn a mouth opens; `sits`: how far in the head's own space each part is
        from the form, and how much deeper it is as the head comes round to us (`Form.at`)."""
        out, on = {}, self.form.frame(turn, m)
        first, by = {p.part: p.draws for p in self.pieces if isinstance(p.draws, Alike)}, self.form.round_(turn, m)
        for part, draws in first.items():
            frame = on if sits is None or part not in sits else \
                (on[0], [at + sum(float(v) * k for v, k in zip(sits[part], (*r, toward))) for at, r, toward in zip(on[1], on[0], by)])
            w = {n: pose.get((part, ("drawing", n)), 0.0) for n in draws.names[1:]}
            if part.endswith("eye"):
                half = self._size[part]
                size = 1.0 + sum((w[n] * (k - 1.0) for n, k in self._shrink[part].items() if k != 1 and n in w), 0.0)
                out[f"{part} look"] = self.iris(part).values((look[0] * ACROSS * float(half[0]), look[1] * .30 * float(half[1])), size, frame)
                w = self._lids(w, look[1], blink, m)
            elif part == "mouth":  # nor lips
                w = {n: v if _none(v) or n not in self._open else m.maximum(v, 0.0) for n, v in w.items()}
            out[part] = draws.values(w, frame, tall if part == "mouth" else 1.0)
        return out

    def _lids(self, w: dict, up, blink, m) -> dict:
        """The lids go with the look, and a blink over all they do. Lids that meet go no farther, whatever a pose adds up to or an act
        goes past: the closed shapes are together 1 at most, and the open ones share what those leave."""
        w["low"] = w.get("low", 0.0) + .55 * m.maximum(0.0 - up, 0.0)
        w["wide"] = w.get("wide", 0.0) + .35 * m.maximum(0.0 + up, 0.0)
        w = {n: v for n, v in w.items() if not _none(v)}
        shut = sum((m.maximum(v, 0.0) for n, v in w.items() if n in self._closed), 0.0)
        left = 1.15 * (1.0 - m.minimum(shut, 1.0))
        most = {True: m.maximum(shut, 1.0), False: m.maximum(sum((m.maximum(v, 0.0) for n, v in w.items() if n not in self._closed), 0.0) / m.maximum(left, 1e-9), 1.0)}
        w = dict.fromkeys(self.drawings["right eye"][1:], 0.0) | {
            n: v * (1.0 - blink) / most[n in self._closed] for n, v in w.items()}
        w["shut"] = w["shut"] + blink
        return w

    def comes_to(self, part: str, much: float, but: str = "") -> list[tuple[dict, np.ndarray]]:
        """Where the outlines of a part come to on the form in each of its shapes, `much` of it: the pose, and the places in the head's own space. An
        eye's with its lids up, down and shut as well; its iris is seen in it alone. `but`: a piece that isn't there."""
        ways, out = [p.draws for p in self.pieces if p.part == part and p.name != but and isinstance(p.draws, Alike)], []
        shapes = [n for n in ways[0].names[1:] if n not in CORNERS]
        for n in (None, *shapes):
            told = {k: much * (k == n) for k in shapes} | dict.fromkeys(CORNERS, 0.0)
            each = [self._lids(dict(told), up, shut, np) for up, shut in ((0, 0), (1, 0), (-1, 0), (0, 1))] if part.endswith("eye") else [told]
            out.append(({} if n is None else {(part, ("drawing", n)): much}, np.concatenate(
                [d.columns[0] + sum(float(w[k]) * c for k, c in zip(d.names[1:], d.columns[1:]) if w[k]) for d in ways for w in each])))
        return out

    def iris(self, part: str) -> Iris:
        return next(p.draws for p in self.pieces if p.part == part and isinstance(p.draws, Iris))

    def nodes(self, values: Mapping[str, list], *, key: str = "") -> Group:
        """The face for a scene: a group to be laid on the head's drawing. `values` as `values` gives them, in expressions."""
        out, ring, inner = Group(key=f"{key}face"), {}, {}

        def path(p: Piece, name: str) -> LinearPath:
            return p.draws.path(values[f"{p.part} look" if isinstance(p.draws, Iris) else p.part], key=f"{key}{name}")

        for p in self.pieces:
            n = path(p, p.name)
            p.paint(n)
            if p.inside is None:
                ring[p.name] = p
                out.add(n)
                continue
            if p.inside not in inner:
                clip = path(ring[p.inside], f"{p.inside} clip")
                clip.group_part = fb.Part.Clip
                inner[p.inside] = Group(clip, key=f"{key}inside {p.inside}")
                out.add(inner[p.inside])
            inner[p.inside].add(n)
        return out

    def drawn(self, values: Mapping[str, list]) -> list[tuple[Piece, np.ndarray]]:
        """Every piece's points, back to front, in numbers."""
        return [(p, p.draws.points(values[f"{p.part} look" if isinstance(p.draws, Iris) else p.part])) for p in self.pieces]
