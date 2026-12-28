"""Which parts of two drawings are the same part: a head for a head, a sleeve for a sleeve, whichever way it points in the one and in the other.

A drawing is taken apart into its **parts**, each a piece that it is painted with (`Part`), and it is seen which of them touch. A pair of parts, one of each drawing, costs little
where they are alike by what a turn and a bend leave as it is: how large they are, how long their edge, how they are painted, how well the one lies on the other when it is turned, moved and
sized. And parts that touch in the one drawing are held to touch in the other at the same place of them (`_Beside`): the hand of an arm that is raised is the one at the end of the sleeve that is raised.
So it is asked of every part which it goes with and turned how far, all at once, by passing on along what touches what the others would have it (least sums, `_agreed`), and at last each goes with one
at the most. Then what is held by nothing beside it is let go, and a limb that is bent too much to be known by its form is known by its paint and size (`_held`); a leg that one of the two hides is behind
its twin (`_twins`); and what is painted at one place in both, a smile and an open mouth, is one (`_instead`).

`met` gives the pairs, what each of the two alone has, and how much of the two drawings the pairs are."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import NamedTuple, Sequence

import numpy as np

from palladion.core import nodes as N
from palladion.ir import schema_fb as fb
from palladion.morph.laid.outline import area
from palladion.rig.bend import cubics

from .drawn import Drawn, Piece, cover, stroked

#: On so many squares it is looked at what is seen and what touches what; and by so many places a line is told for laying it on another.
SQUARES, TOLD = 224, 64
#: More parts than this are not looked through for what goes with what; and so many numbers are held at once while they are laid on each other.
MOST, AT_ONCE = 1200, 2 ** 23
#: How far off, of all of a drawing, two parts may lie from one another and touch.
TOUCH = .012
#: What a pair of parts costs at the most by each thing: how they are painted, how much is there, how long the edge, how badly they lie on each other, where in the whole, in which order painted, a shape and
#: a line; and what is taken off for one name; and from which difference on it costs all of that.
COLOUR, MUCH, LONG, LIES, PLACE, ORDER, KIND, NAMED = (.55, .30), (.7, 1.1), (.4, .8), (.7, .30), ((.45, .12), .45), (.12, .5), .35, .5
#: How much of a part counts that is not seen.
HIDDEN = .25
#: What it costs to be painted otherwise than one that is there.
SHADE = .3
#: What it costs to be turned round.
TURNS = .15
#: How much the parts beside it count, each at the most by so much; and what a pair may cost with that before the two are none.
BESIDE, OTHER, ALIKE = 1.8, .6, 1.9
#: How much of what touches a part must go where it goes; and what two parts may cost by paint and size alone that are held to be one by all that touches them.
HELD, KIN = .2, .35
#: What a part may cost that is a twin of another beside it, and how far it may turn to go behind that.
TWIN, FOLLOWS, UPRIGHT = .75, 1.0, .1
#: So near to where it was, of its length, another thing is there instead of it.
NEARBY = .6
#: How many of the other's parts are looked at for each, how many ways turned, how many beside it, and how often it is passed on, and all of it gone through.
FEW, WAYS, NEAR, ROUNDS, OFTEN = 9, 4, 7, 7, 3


@dataclass(eq=False)
class Part:
    """`lines`: its outline, each piece of it by places and whether it closes, the largest first; `wide`: its stroke's width, of one that is only a line. `share`: how much of it is there by what
    holds it. `whole`: a group that shows as one, a clip and what lies in it, and no single shape. `formed`: its stroke is no line of one width all along it, or has ends where the fill has none."""

    piece: Piece
    leaves: list[Piece]
    lines: list[tuple[np.ndarray, bool]]
    wide: float
    colour: np.ndarray
    share: tuple
    plain: bool
    whole: bool = False
    names: frozenset = frozenset()
    formed: bool = False
    much: float = 0.0
    long: float = 0.0
    seen: float = 0.0
    middle: np.ndarray = field(default_factory=lambda: np.zeros(2))

    @property
    def closed(self) -> bool:
        return self.lines[0][1]

    @property
    def line(self) -> np.ndarray:
        return self.lines[0][0]


def lines_of(p: Piece, cell: float, closes: bool | None = None) -> list[tuple[np.ndarray, bool]]:
    """The outline of a piece as places so close that lines between them stand for it."""
    out = []
    for c, closed in cubics(p.line.verbs, p.points):
        bent = 6 * np.maximum(np.linalg.norm(c[:, 0] - 2 * c[:, 1] + c[:, 2], axis=1), np.linalg.norm(c[:, 1] - 2 * c[:, 2] + c[:, 3], axis=1))
        n = np.maximum(1, np.ceil(np.sqrt(bent / (8 * .05 * cell)))).astype(int)
        k = np.repeat(np.arange(len(c)), n)
        t = (np.arange(len(k)) - np.repeat(np.cumsum(n) - n, n)) / n[k]
        by = np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3], 1)
        q = np.vstack([np.einsum("nk,nkd->nd", by, c[k]), c[-1:, 3]])
        closed = closed if closes is None else closes
        if closed and len(q) > 1 and np.linalg.norm(q[0] - q[-1]) < 1e-9:
            q = q[:-1]
        out.append((q, closed))
    return sorted(out, key=lambda x: -_large(abs(area(x[0])) if x[1] else _length(x[0], False) ** 2 * 1e-3))


def _large(much: float) -> float:
    """How large, so roughly that of pieces as large as each other, some dashes, the first is the first in either drawing."""
    return round(math.log(max(much, 1e-30)), 1)


def _length(q: np.ndarray, closed: bool) -> float:
    d = np.diff(np.vstack([q, q[:1]]) if closed else q, axis=0)
    return float(np.linalg.norm(d, axis=1).sum())


def _whole(p: Piece) -> bool:
    """Whether what a piece holds shows only as one."""
    if p.line is not None and p.kids or p.clip is not None or p.mask is not None or _bound(p):
        return True
    several = sum(len(k.leaves()) for k in p.kids) > 1
    return several and (float(p.value("layer_opacity")[0]) != 1 or p.node.blend != fb.BlendMode.Normal) or any(
        k.node.blend != fb.BlendMode.Normal for k in p.kids)


def _bound(p: Piece) -> bool:
    """Whether it is writing, or holds the shadow or the glow of something in it."""
    return isinstance(p.node, (N.Text, N.Equation)) or any(k.node.casts is not None or isinstance(k.node, N.WholePicture) for k in p.kids)


def tops_of(drawing: Drawn) -> tuple[list[Piece], tuple, Piece | None]:
    """The outermost pieces of a drawing that hold several, how much of all of it is there by what holds those, and the edge of the page that it is cut at, if it is."""
    its, share, page = drawing.tops, (1.0, 1.0, 1.0), None
    while len(its) == 1 and its[0].line is None and its[0].mask is None and its[0].node.blend == fb.BlendMode.Normal and its[0].kids:
        if _bound(its[0]) or any(k.node.blend != fb.BlendMode.Normal for k in its[0].kids):  # what is painted into what lies behind it stays with that
            break
        if (clip := its[0].clip) is not None:
            if page is not None or not len(clip.points) or len(cubics(clip.line.verbs, clip.points)) != 1:
                break
            page = clip
        share = tuple(a * float(its[0].value(k)[0]) for a, k in zip(share, _SHARES))
        its = its[0].kids
    return its, share, page


_SHARES = ("opacity", "layer_opacity", "brightness")


class NoParts(ValueError):
    """A drawing of which something is seen that is no part."""


def parts_of(drawing: Drawn, names: dict | None = None) -> list[Part]:
    """The parts of a drawing, from the back to the front, all that is seen of it."""
    low, high = np.reshape(drawing.box, (2, 2))
    size = float((high - low).max())
    cell, out, names = size / 488, [], names or {}

    def go(p: Piece, share: tuple, above: tuple) -> None:
        above = (*above, *names.get(id(p.node), ()))
        own = tuple(a * float(p.value(k)[0]) for a, k in zip(share, _SHARES))
        if own[0] * own[1] <= 0:
            return
        if _whole(p):
            leaves = [q for q in p.leaves() if len(q.points)]
            ranked = [p.clip] if p.clip is not None and len(p.clip.points) else sorted(leaves, key=lambda q: -_large(q.wide ** 2 + abs(area(q.points))))
            if leaves:
                if (part := next((x for q in ranked if (x := _part(p, leaves, q, share, above, True)) is not None), None)) is None:
                    raise NoParts
                out.append(part)
            return
        if p.line is not None and len(p.points):
            if part := _part(p, [p], p, share, above, False):
                out.append(part)
        for k in p.kids:
            go(k, own, above)

    def _part(p, leaves, of, share, above, whole):
        value = lambda k: float(of.value(k)[0])  # noqa: E731
        fill, stroke = value("fill_opacity") > 0, value("stroke_opacity") > 0 and of.wide > 0
        if not whole and not fill and not stroke:
            return None
        its = _outline(of, True) if fill or whole else []
        if not its and (whole or stroke):  # it has no inside
            fill, its = False, _outline(of, None)
        round_ = fill or whole and its and its[0][1]
        if not its:
            return None
        colour = np.array(of.value("fill_color" if fill else "stroke_color"), float)
        #: whether its line can't be drawn as another outline's
        formed = stroke and (of.line.widths is not None or _stretched(of.map) > 1.02 or fill and any(not c for _, c in cubics(of.line.verbs, of.points)))
        plain = not whole and not formed and of.node.dash is None and (not fill or of.node.fill_paint is None) and (not stroke or of.node.stroke_paint is None)
        if not plain and (use := getattr(of.node, "fill_paint" if fill else "stroke_paint", None)) is not None:
            colour = _mean(of, use, fill, colour)
        part = Part(p, leaves, its, 0.0 if round_ else max(of.wide, 1e-3 * size), colour, share, plain, whole, frozenset(above), formed)
        if part.wide:
            part.long = 2 * sum(_length(q, c) for q, c in its)
            part.much = part.long * part.wide / 2
        else:
            part.long, part.much = sum(_length(q, True) for q, _ in its), abs(sum(area(q) for q, _ in its))
            part.much = max(part.much, abs(area(its[0][0])) * .2, 1e-12)
        part.middle = (its[0][0].min(0) + its[0][0].max(0)) / 2
        return part

    def _outline(of: Piece, closes: bool | None) -> list:
        return [(q, c) for q, c in lines_of(of, cell, closes) if len(q) > (2 if c else 1) and np.ptp(q, 0).max() > 1e-6 * size and (not c or abs(area(q)) > 1e-9 * size * size)]

    tops, *_ = tops_of(drawing)
    if len(tops) > 1 and any(t.node.blend != fb.BlendMode.Normal for t in tops):
        raise NoParts
    for t in tops:
        go(t, (1.0, 1.0, 1.0), ())
    return out


def _stretched(m: tuple) -> float:
    """How much more a map stretches one way than another."""
    s = np.linalg.svd(np.reshape(m[:4], (2, 2)), compute_uv=False)
    return float(s[0] / max(s[1], 1e-12))


def _mean(p: Piece, use, fill: bool, own: np.ndarray) -> np.ndarray:
    """What colour a paint has on the mean."""
    q = p.points
    t = np.linspace(.1, .9, 7)
    low, high = q.min(0), q.max(0)
    at = low + np.stack(np.meshgrid(t, t), 2).reshape(-1, 2) * (high - low)
    try:
        got = p._paint(use, at, float((high - low).max()) / 64, "fill" if fill else "stroke")
    except (ValueError, IndexError):
        return own
    much = got[:, 3].sum()
    return got[:, :3].sum(0) / much if much > 1e-6 else own


class Looks(NamedTuple):
    """What of a drawing's parts is seen, and which touch: `touch[i, k]` how much of the two lies on or beside one another, in squares; `at[i, k]` the middle of that place."""

    parts: list[Part]
    touch: np.ndarray
    at: np.ndarray
    size: float
    masks: np.ndarray
    low: np.ndarray
    cell: float


def looked(drawing: Drawn, names: dict | None = None) -> Looks:
    from scipy import ndimage

    parts = parts_of(drawing, names)
    if not parts or len(parts) > MOST:
        raise NoParts
    low, high = np.reshape(drawing.box, (2, 2))
    size = float((high - low).max())
    cell = size / (SQUARES - 8)
    low = (low + high) / 2 - SQUARES / 2 * cell
    n, k = SQUARES, int(math.ceil(TOUCH * SQUARES))
    masks = np.zeros((len(parts), n, n), np.float32)
    top = np.full((n, n), -1)
    for i, p in enumerate(parts):
        a = np.zeros((n, n), np.float32)
        for q in p.leaves if not p.whole else (p.piece.clip,) if p.piece.clip is not None else p.leaves:
            if q.line is None or not len(q.points):
                continue
            if float(q.value("fill_opacity")[0]) > 0 or p.whole:
                a = np.maximum(a, cover(q.line.verbs, q.points, low, cell, (n, n), getattr(q.node, "fill_rule", fb.FillRule.NonZero)))
            if float(q.value("stroke_opacity")[0]) > 0 and q.wide > .5 * cell:
                a = np.maximum(a, stroked(q.line, q.points, q.wide, low, cell, (n, n)))
        if p.wide and a.max() < .5:
            a = np.maximum(a, stroked(p.leaves[0].line, p.leaves[0].points, max(p.wide, 1.5 * cell), low, cell, (n, n)))
        a[tuple(np.clip(((p.middle - low) / cell).astype(int), 0, n - 1)[::-1])] = max(a.max(), .5) if a.max() < .3 else a[tuple(np.clip(((p.middle - low) / cell).astype(int), 0, n - 1)[::-1])]
        there = a >= min(.5, .8 * float(a.max()))
        if float(p.leaves[0].value("fill_opacity")[0] if not p.whole else 1.0) * p.share[0] * p.share[1] > .4 or p.wide:
            top[there] = i
        masks[i] = there
    seen = np.bincount(top[top >= 0], minlength=len(parts))
    disc = np.hypot(*np.mgrid[-k:k + 1, -k:k + 1]) <= k + .3
    wide = np.stack([ndimage.binary_dilation(m > 0, disc) for m in masks]).astype(np.float32) if len(parts) else masks
    y, x = np.mgrid[:n, :n].astype(np.float32)
    flat, more = masks.reshape(len(parts), -1), wide.reshape(len(parts), -1)
    touch = more @ flat.T
    touch = touch + touch.T
    at = np.stack([(more * v.ravel()) @ flat.T + ((more * v.ravel()) @ flat.T).T for v in (x, y)], 2) / np.maximum(touch, 1)[..., None]
    np.fill_diagonal(touch, 0)
    for i, p in enumerate(parts):
        p.seen = float(seen[i]) * cell * cell
    return Looks(parts, touch, low + (at + .5) * cell, size, masks > 0, low, cell)


# -- how one lies on another ------------------------------------------------------------------------------------
def even(line: np.ndarray, closed: bool, n: int = TOLD) -> np.ndarray:
    """A line as complex numbers, evenly told."""
    q = np.vstack([line, line[:1]]) if closed else line
    s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))]
    u = np.arange(n) / n * s[-1] if closed else np.linspace(0, s[-1], n)
    return np.interp(u, s, q[:, 0]) + 1j * np.interp(u, s, q[:, 1])


class Turned(NamedTuple):
    """How a line lies on another: `turn` and `grows` one complex number, `about` its middle and `to` where that goes; `off` how badly, of its size; `begins`: how far along the other its beginning lies."""

    turn: np.ndarray
    about: np.ndarray
    to: np.ndarray
    off: np.ndarray
    begins: np.ndarray


def lies(a: np.ndarray, b: np.ndarray, closed: bool, ways: int = WAYS, upright: float = 0.0) -> Turned:
    """All lines `a` (n x TOLD, complex) laid on all lines `b`, the best few ways of each two: arrays n x m x ways. `upright`: how much worse it may lie to be turned half round less."""
    if len(a) > 1 and len(a) * len(b) * a.shape[1] > AT_ONCE:
        few = max(1, AT_ONCE // (len(b) * a.shape[1]))
        its = [lies(a[k:k + few], b, closed, ways, upright) for k in range(0, len(a), few)]
        return Turned(*(np.concatenate([x[f] for x in its]) if f != 2 else its[0].to for f in range(5)))
    p, q = a.mean(1), b.mean(1)
    a, b = a - p[:, None], b - q[:, None]
    much, more = (np.abs(a) ** 2).sum(1), (np.abs(b) ** 2).sum(1)
    n = a.shape[1]
    if closed:
        c = np.fft.ifft(np.conj(np.fft.fft(a, axis=1))[:, None] * np.fft.fft(b, axis=1)[None], axis=2)
    else:
        c = np.stack([np.conj(a) @ b.T, np.conj(a) @ b[:, ::-1].T], 2)
    good = np.abs(c) / np.sqrt(np.maximum(much[:, None] * more[None], 1e-30))[..., None]
    if upright:
        k = (good - upright * np.abs(np.angle(c)) / math.pi).argmax(2)[..., None]
    elif closed:
        peak = (good >= np.roll(good, 1, 2)) & (good >= np.roll(good, -1, 2))
        rank = np.where(peak, good, good - 2.0)
        k = np.argsort(-rank, axis=2)[:, :, :ways]
    else:
        k = np.broadcast_to(np.arange(2), (*c.shape[:2], 2))
    got = np.take_along_axis(good, k, 2)
    peaks = np.take_along_axis(rank, k, 2) > 0 if closed and not upright else np.ones_like(got, bool)
    off = np.sqrt(np.maximum(1 - got ** 2, 0))
    return Turned(np.take_along_axis(c, k, 2) / np.maximum(much, 1e-30)[:, None, None], p, q, np.where(peaks, off, 9.0), k / n if closed else k.astype(float))


# -- which goes with which ----------------------------------------------------------------------------------------
class Met(NamedTuple):
    """`pairs`: numbers of the parts that are one; `turns`: how each of them turns and grows, a complex number; `alone`: what each of the two has besides; `much`: how much of what is seen of each
    the pairs are, by how alike they are; `costs`: what each pair costs. `behind`: of pairs of which one of the two doesn't show its part, for it lies behind another, `(which of the two, its rank
    there)`, by the pair's number."""

    pairs: list[tuple[int, int]]
    turns: list[complex]
    alone: tuple[list[int], list[int]]
    much: tuple[float, float]
    costs: list[float]
    behind: dict = {}


def met(first: Looks, second: Looks, same: Sequence[tuple[set, set]] = (), marks: Sequence[tuple] = ()) -> Met:
    """`same`: numbers of parts of the one and of the other known to be the same, taken together; `marks`: places likewise."""
    if not first.parts or not second.parts:
        return Met([], [], (list(range(len(first.parts))), list(range(len(second.parts)))), (0.0, 0.0), [])
    alike = _Alike(first, second, same, marks)
    # an arm may have gone far, or hardly: of both guesses that which it all agrees with better
    pairs, turns, costs = _held(first, second, *min((_agreed(alike, place) for place in PLACE[0]), key=lambda x: x[0])[1:])
    behind: dict = {}
    if len(pairs) > 1:
        for of in (0, 1):
            _twins((first, second), of, pairs, turns, costs, behind)
    _instead((first, second), pairs, turns, costs, behind)
    alone = tuple([k for k in range(len(x.parts)) if k not in {p[of] for p in pairs}] for of, x in enumerate((first, second)))
    much = []
    for of, x in enumerate((first, second)):
        seen = np.array([p.seen for p in x.parts])
        sure = sum(seen[p[of]] * max(0.0, 1 - (max(c, 0.0) / ALIKE) ** 2) for k, (p, c) in enumerate(zip(pairs, costs)) if k not in behind)
        much.append(float(sure / max(seen.sum(), 1e-12)))
    return Met(pairs, turns, alone, tuple(much), costs, behind)


def _twins(sides: tuple[Looks, Looks], of: int, pairs: list, turns: list, costs: list, behind: dict) -> None:
    """What only one of the two drawings shows and is like a limb beside it that both show, the other leg of one who stands sideways: it lies behind that in the other drawing. So it goes there."""
    from scipy.optimize import linear_sum_assignment

    look = sides[of]
    has = {p[of]: k for k, p in enumerate(pairs) if k not in behind}
    alone, mine = [k for k in range(len(look.parts)) if k not in {p[of] for p in pairs}], sorted(has)
    if not alone or not mine:
        return
    left = set(alone)
    while left:
        group = todo = [left.pop()]
        while todo:
            on = [m for k in todo for m in left if look.touch[k, m] > 0]
            left -= set(on)
            todo = list(dict.fromkeys(on))
            group = group + todo
        group = sorted(set(group))
        much = np.array([look.parts[k].much for k in group])
        if len(group) < 2 and much[0] < .01 * sum(p.much for p in look.parts):
            continue
        for upright in (0.0, UPRIGHT):  # as they lie best, or the same way up
            fit = lies(*(np.stack([even(look.parts[k].line, look.parts[k].closed) for k in x]) for x in (group, mine)), True, upright=upright)
            cost, back = np.full((len(group), len(mine)), 9.0), fit.off.argmin(2)
            for a, k in enumerate(group):
                for b, m in enumerate(mine):
                    p, q = look.parts[k], look.parts[m]
                    if p.closed == q.closed and p.plain == q.plain and bool(p.wide) == bool(q.wide):
                        cost[a, b] = 2 * float(np.abs(p.colour - q.colour).max()) + abs(math.log(p.much / q.much)) + .5 * min(float(fit.off[a, b, back[a, b]]), 1) + .1 * abs(k - m) / len(look.parts)
            i, j = linear_sum_assignment(cost)
            good = cost[i, j] < TWIN
            if much[i[good]].sum() < .8 * much.sum():
                continue
            its = [(group[a], has[mine[b]], a, b) for a, b in zip(i[good], j[good])]
            to = [pairs[k][1 - of] for _, k, *_ in its]
            turn = [turns[k] if of == 0 else 1 / turns[k] for _, k, *_ in its]
            z = [fit.turn[a, b, back[a, b]] * t for (*_, a, b), t in zip(its, turn)]
            w = np.array([look.parts[k].much for k, *_ in its])
            whole = np.angle(np.sum(w * np.array([x / abs(x) for x in z])))
            if abs(whole) > FOLLOWS or w[np.abs(np.angle(np.array(z) * np.exp(-1j * whole))) > FOLLOWS].sum() > .1 * w.sum():
                continue
            for x, (order, j) in enumerate(sorted(zip([k for k, *_ in its], range(len(its))))):
                behind[len(pairs)] = 1 - of, min(to) - 1 + (x + 1) / (len(its) + 1)
                pairs.append((order, to[j]) if of == 0 else (to[j], order))
                turns.append(complex(z[j] if of == 0 else 1 / z[j]))
                costs.append(0.0)
            break


def _instead(sides: tuple[Looks, Looks], pairs: list, turns: list, costs: list, behind: dict) -> None:
    """What is painted on a part in the one drawing, and something else at the same place of it in the other, a smile and an open mouth: the one becomes the other."""
    from scipy.optimize import linear_sum_assignment

    own = [x.masks.reshape(len(x.parts), -1).sum(1) for x in sides]
    host: list[dict] = []
    for of, x in enumerate(sides):
        its, has = {}, {p[of]: k for k, p in enumerate(pairs) if k not in behind}
        for k in range(len(x.parts)):
            if k not in {p[of] for p in pairs}:
                on = [m for m in has if m < k and own[of][m] > own[of][k] and (x.masks[k] & x.masks[m]).sum() > .8 * own[of][k]]
                if on:
                    its[k] = has[max(on)]
        host.append(its)
    one, two = map(list, host)
    if not one or not two:
        return
    far = np.full((len(one), len(two)), 9.0)
    long = [[float(np.ptp(x.parts[k].line, 0).max()) for k in its] for x, its in zip(sides, (one, two))]
    for a, i in enumerate(one):
        for b, j in enumerate(two):
            if (h := host[0][i]) == host[1][j] and 1 / 3 < long[1][b] / max(long[0][a], 1e-12) / abs(turns[h]) < 3:
                d, e = (x.parts[k].middle - x.parts[m].middle for x, k, m in zip(sides, (i, j), pairs[h]))
                far[a, b] = abs((d[0] + 1j * d[1]) * turns[h] - (e[0] + 1j * e[1])) / max(long[1][b], long[0][a] * abs(turns[h]))
    for a, b in zip(*linear_sum_assignment(far)):
        if far[a, b] < NEARBY:
            pairs.append((one[a], two[b]))
            turns.append(turns[host[0][one[a]]] * long[1][b] / max(long[0][a], 1e-12) / abs(turns[host[0][one[a]]]))
            costs.append(ALIKE)


class _Alike:
    """What every two parts cost by themselves, but for where they lie, and the ways each lies on each."""

    def __init__(self, first: Looks, second: Looks, same, marks):
        self.sides, n, m = (first, second), len(first.parts), len(second.parts)
        value = lambda f: (np.array([f(p) for p in x.parts], float) for x in self.sides)  # noqa: E731
        self.middles = tuple(value(lambda p: p.middle))
        (a, b), (c, d) = value(lambda p: p.much), value(lambda p: p.long)
        self.much, self.closed = (a, b), tuple(value(lambda p: p.closed and not p.wide))
        col = list(value(lambda p: p.colour))
        off = np.abs(col[0][:, None] - col[1][None]).max(2)
        cost = COLOUR[0] * np.sqrt(np.minimum(1, off / COLOUR[1]))
        #: How much larger the second is: by what is alike in colour, on the mean.
        self.ratio, self.longer = np.log(b[None] / a[:, None]) / 2, np.log(d[None] / c[:, None])
        near = np.exp(-(cost / COLOUR[0] / .4) ** 4) * np.sqrt(a[:, None] * b[None])
        self.grows = _middle(self.ratio.ravel(), near.ravel()) if near.sum() > 1e-9 * a.sum() else .5 * math.log(b.sum() / a.sum())
        # one that is there in its very paint and as large goes to that sooner than to its twin in the shade
        itself = (off < .01) & (np.abs(self.ratio - self.grows) < .15)
        cost = cost + SHADE * (off > .03) * (itself.any(1)[:, None] | itself.any(0)[None])
        rank = [np.arange(k) / max(1, k - 1) for k in (n, m)]
        cost = cost + ORDER[0] * np.minimum(1, np.abs(rank[0][:, None] - rank[1][None]) / ORDER[1])
        both = self.closed[0][:, None] == self.closed[1][None]
        self.painted = cost + KIND * ~both
        lines = [[np.stack([even(p.line, closed) for p in x.parts]) for closed in (True, False)] for x in self.sides]
        round_ = lies(lines[0][0], lines[1][0], True)
        open_ = lies(lines[0][1], lines[1][1], False)
        neither = (self.closed[0][:, None] == 0) & (self.closed[1][None] == 0)
        pad = lambda x, v: np.concatenate([x, np.full((n, m, round_.turn.shape[2] - 2), v)], 2)  # noqa: E731
        self.turn = np.where(neither[..., None], pad(open_.turn, 0), round_.turn)
        self.off = np.where(neither[..., None], pad(open_.off, 9.0), round_.off)
        # a line that is told by as many places in the same way goes the same way round
        told = [[(len(p.line), p.piece.line is not None and p.piece.line.verbs.tobytes()) for p in x.parts] for x in self.sides]
        self.off[..., 1] += .1 * (neither & np.array([[a == b for b in told[1]] for a in told[0]]))
        self.about = [np.where(c[:, None] == 0, np.stack([o.real, o.imag], 1), np.stack([r.real, r.imag], 1)) for c, o, r in
                      ((self.closed[0], open_.about, round_.about), (self.closed[1], open_.to, round_.to))]
        names = np.array([[bool(p.names & q.names) for q in second.parts] for p in first.parts])
        self.painted -= NAMED * names
        for one, two in same:
            i, j = (np.isin(np.arange(k), list(x)) for k, x in ((n, one), (m, two)))
            self.painted[i[:, None] != j[None]] += 9.0
            self.painted[i[:, None] & j[None]] -= 1.0
        for x, y in marks:
            near = [np.exp(-.5 * (np.array([_from(p, at) for p in s.parts]) / (.05 * s.size)) ** 2) for s, at in zip(self.sides, (x, y))]
            self.painted += .8 * np.abs(near[0][:, None] - near[1][None]) - .5 * near[0][:, None] * near[1][None]
        self.beside = [_Beside(x) for x in self.sides]

    def cost(self, grows: float) -> np.ndarray:
        """What each pair of parts costs, for each of the ways turned."""
        by = self.painted + MUCH[0] * np.minimum(1, np.abs(self.ratio - grows) / MUCH[1]) + LONG[0] * np.minimum(1, np.abs(self.longer - grows) / LONG[1])
        return by[..., None] + LIES[0] * np.minimum(self.off / LIES[1], 1 + (self.off > 8) * 9) + TURNS * np.abs(np.angle(self.turn)) / math.pi


def _middle(x: np.ndarray, w: np.ndarray) -> float:
    k = np.argsort(x)
    s = np.cumsum(w[k])
    return float(x[k][np.searchsorted(s, s[-1] / 2)])


def _from(p: Part, at) -> float:
    """How far a place lies from a part, 0 in it."""
    from .contour import _within

    if p.closed and _within(p.line, np.asarray(at, float)[None])[0]:
        return 0.0
    return float(np.linalg.norm(p.line - at, axis=1).min()) - p.wide / 2


class _Beside:
    """What touches each part of a drawing: `of[i]` the numbers of those, `how[i]` how much each counts, `at[i]` where."""

    def __init__(self, looks: Looks):
        n = len(looks.parts)
        much = np.array([max(p.much, 1e-12) for p in looks.parts])
        own = looks.masks.reshape(n, -1).sum(1)
        k = min(NEAR, max(0, n - 1))
        flat = looks.masks.reshape(n, -1).astype(np.float32)
        both = flat @ flat.T
        # those most that lie on it as large as it is, the skin of an arm on its line
        over = 1 + 3 * both / np.maximum(own[:, None] + own[None] - both, 1)
        how = over * looks.touch / (looks.touch + .5 * np.minimum(own[:, None], own[None]) + 1e-9) * (much / much.max())[None] ** .3
        self.of = np.argsort(-how, axis=1)[:, :k]
        self.how = np.take_along_axis(how, self.of, 1)
        self.how = self.how / np.maximum(self.how.sum(1), .35)[:, None] if k else self.how
        self.at = np.take_along_axis(looks.at, self.of[..., None], 1)
        #: How much of the part lies on each of them, before it.
        self.inside = np.take_along_axis(np.tril(both / np.maximum(own, 1)[:, None]), self.of, 1)


def _held(first: Looks, second: Looks, pairs: list, turns: list, costs: list, more: list) -> tuple:
    """The pairs without those that nothing beside them holds: of a part of which none that touches it goes where it goes; and with those that all beside them would have, `more` of them, the cheapest first,
    for a limb that is bent much is not alike to itself in anything but what it hangs on."""
    own = [x.masks.reshape(len(x.parts), -1).sum(1) for x in (first, second)]
    on = [x.touch / np.maximum(np.minimum(n[:, None], n[None]), 1) for x, n in zip((first, second), own)]
    much = [np.array([max(p.much, 1e-12) for p in x.parts]) ** .3 for x in (first, second)]
    to = {i: (j, z, c) for (i, j), z, c in zip(pairs, turns, costs)}

    def held(i: int, j: int, known: bool = False, by=min) -> float:
        """How much of what touches a part, in either drawing, touches its partner; `known`: of what has a partner itself; `by`: in the one drawing and in the other."""
        out = []
        back = {b: a for a, (b, *_) in to.items()}
        for of, k, m, it in ((0, i, j, {a: b for a, (b, *_) in to.items()}), (1, j, i, back)):
            w = np.minimum(on[of][k], 1) * much[of]
            total = w[list(it)].sum() if known else w.sum()
            out.append(sum(w[a] for a in np.flatnonzero(w) if a in it and on[1 - of][m, it[a]] > 0) / total if total else 1.0)
        return by(out)

    def loosen(its, least: float, by=min) -> None:
        while loose := [i for i in its if i in to and held(i, to[i][0], False, by) < least and len(to) > 1]:
            for i in loose:
                del to[i]

    loosen(list(to), HELD)
    # all of a limb at once, and then what of that isn't held by the rest is none; an arm that hung over a leg and is up has left that, so it is asked in the one drawing that knows more
    came, taken = [], {j for j, *_ in to.values()}
    for c, i, j, z in more:
        if i not in to and j not in taken and held(i, j, True, max) > .5:
            to[i] = j, z, min(c, ALIKE)
            taken.add(j)
            came.append(i)
    loosen(came, .5, max)
    its = sorted(to.items())
    return [(i, j) for i, (j, *_) in its], [z for _, (_, z, _) in its], [c for _, (*_, c) in its]


def _agreed(alike: _Alike, place: float) -> tuple:
    """The pairs that cost least with all that touches, `place` how much it costs to be elsewhere in the whole: what all of it costs, but for that; the pairs, how each is turned, and what each
    costs; and others that are alike by themselves, though they lie on each other badly."""
    from scipy.optimize import linear_sum_assignment

    first, second = alike.sides
    n, m = len(first.parts), len(second.parts)
    beside, how = alike.beside[0], alike.beside[0].how
    few, grows = min(FEW, m), alike.grows
    middles = [np.average(x, axis=0, weights=w) for x, w in zip(alike.middles, alike.much)]
    to = middles[1] + (alike.middles[0] - middles[0]) * math.exp(grows)
    known = np.zeros(n, bool)
    much = [np.sqrt([p.seen + HIDDEN * p.much for p in x.parts]) for x in (first, second)]
    best = None
    for again in range(OFTEN):
        cost = alike.cost(grows)
        far = np.linalg.norm(to[:, None] - alike.middles[1][None], axis=2) / second.size
        still, cost = cost, cost + (place * np.minimum(1, far / np.where(known, .5 * PLACE[1], PLACE[1])[:, None]))[..., None]
        ways = cost.shape[2]
        its = np.argsort(cost.min(2), axis=1)[:, :few]  # the few for each
        labels = np.take_along_axis(cost, its[..., None], 1).reshape(n, -1)
        which, way = np.repeat(its, ways, 1), np.tile(np.arange(ways), (n, few))
        rows = np.arange(n)[:, None]
        turn, about, there = alike.turn[rows, which, way], alike.about[0], alike.about[1][which]

        def sent(i, at):
            """Where every label of a part puts places."""
            d = (at - about[i])[..., 0] + 1j * (at - about[i])[..., 1]
            z = turn[i] * d[..., None]
            return there[i] + np.stack([z.real, z.imag], -1)

        size = np.sqrt([max(p.much, 1e-12) for p in second.parts])[which]
        k, near = beside.of.shape[1], []
        for c in range(k):
            o = beside.of[:, c]
            a, b = sent(np.arange(n), beside.at[:, c]), sent(o, beside.at[:, c])  # n x labels x 2, both at the place where the two touch
            off = np.linalg.norm(a[:, :, None] - b[:, None], axis=3) / (.35 * (size[:, :, None] + size[o][:, None]) + .05 * second.size)
            same = which[:, :, None] == which[o][:, None]
            touch = second.touch[which[:, :, None], which[o][:, None]] > 0
            twist = np.abs(np.angle(turn[:, :, None] * np.conj(turn[o][:, None]))) / math.pi
            on = np.maximum(beside.inside[:, c], .15)[:, None, None]  # what is painted on another turns with it
            near.append(np.minimum(1, .7 * np.minimum(off, 1) + .2 * ~touch + 1.2 * on * twist) + 2.0 * same)
        # passed on from what touches, over and over: what the others would have a part be
        say = labels.copy()
        for _ in range(ROUNDS):
            on = labels.copy()
            for c in range(k):
                o = beside.of[:, c]
                on += BESIDE * how[:, c, None] * np.minimum((say[o][:, None] + near[c]).min(2) - say[o].min(1)[:, None], OTHER)
            say = .5 * say + .5 * on
        total = np.full((n, m, ways), np.inf)
        total[rows, which, way] = on
        least = total.min(2)
        full = np.minimum(least, ALIKE)
        weight = np.maximum(much[0][:, None], 1e-3 * much[0].max()) * np.maximum(much[1][None], 1e-3 * much[1].max())
        weight = np.sqrt(weight)
        i, j = linear_sum_assignment((full - ALIKE) * weight)
        good = least[i, j] < ALIKE
        pairs = list(zip(i[good].tolist(), j[good].tolist()))
        turns = [complex(alike.turn[a, b, total[a, b].argmin()]) for a, b in pairs]
        costs = [float(least[a, b]) for a, b in pairs]
        # what all of it costs, wherever it is: by itself, and by how those beside it lie to it
        at = [int(total[a, b].argmin()) for a, b in pairs]
        mine = {a: int(np.flatnonzero((which[a] == b) & (way[a] == w))[0]) for (a, b), w in zip(pairs, at)}
        whole = 0.0
        for (a, b), w in zip(pairs, at):
            apart = sum(how[a, c] * (near[c][a, mine[a], mine[o]] if (o := int(beside.of[a, c])) in mine else OTHER) for c in range(k))
            whole += float(weight[a, b]) * (float(still[a, b, w]) + BESIDE * min(1.0, float(apart)) - ALIKE)
        if best is None or whole < best[0]:
            by = alike.painted + MUCH[0] * np.minimum(1, np.abs(alike.ratio - grows) / MUCH[1]) + LONG[0] * np.minimum(1, np.abs(alike.longer - grows) / LONG[1])
            k = alike.off.argmin(2)
            more = sorted((float(by[a, b]), int(a), int(b), complex(alike.turn[a, b, k[a, b]])) for a, b in zip(*np.nonzero(by < KIN)))
            best = whole, pairs, turns, costs, more
        if not pairs:
            break
        # where all would lie by those of its neighbours that have found their own
        grows = _middle(np.array([alike.ratio[a, b] for a, b in pairs]), np.array([max(1e-12, first.parts[a].much) for a, _ in pairs]))
        its = dict(zip([a for a, _ in pairs], zip(turns, [b for _, b in pairs])))
        for a in range(n):
            here = [(w, *its[o], o) for o, w in zip(beside.of[a], how[a]) if o in its and w > .05]
            if here:
                sure = []
                for w, z, b, o in here:
                    d = alike.middles[0][a] - alike.about[0][o]
                    z = z * (d[0] + 1j * d[1])
                    sure.append((w, alike.about[1][b] + (z.real, z.imag)))
                w = np.array([x[0] for x in sure])
                to[a], known[a] = (np.array([x[1] for x in sure]) * w[:, None]).sum(0) / w.sum(), True
    return best


__all__ = ["Looks", "Met", "Part", "looked", "met"]
