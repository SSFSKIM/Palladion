"""How many legs a mesh has, against how many its bones say it stands on.

A model that makes a form from one picture now and then draws a leg twice, where the picture had the far one half behind the near one: the bones are right then, and the leg
that is over moves with one of the others, or stands in its place. It is seen where the mesh is cut level, between the ground and where its legs join its trunk: there each leg
is an outline of its own. One that lies round none of the bones of a leg, that goes with legs or hips all the same, and that is there from cut to cut, is a leg over.
A tail and a wing go with bones of their own; a tail that a rigger hung on a leg comes down
further from all legs than one leg is from its twin. Where a cut goes round two legs at once, as under a dress or a long coat, nothing can be said from it.
All places are the engine's, z up. NumPy."""

from __future__ import annotations

from typing import NamedTuple, Sequence

import numpy as np

from .bones import SIDES, Named

#: Where it is cut, as shares of how high its lowest leg hangs.
CUTS = tuple(.08 + .04 * k for k in range(14))
#: At how many cuts one after the other something is there that is counted: feet and claws are done with sooner.
LONG = 4
_HUMAN = ("UpperLeg", "LowerLeg", "Foot")


class Legs(NamedTuple):
    """``over``: where legs are that no bones are for, as words. ``bare``: the legs of which there are bones and no form. ``hidden``: whether so much of it is
    round several legs at once that nothing can be said."""

    over: list[str]
    bare: list[str]
    hidden: bool
    stands: int = 0  # on how many legs it has bones for


class _Outline(NamedTuple):
    loop: np.ndarray  # its points, in turn or not, (n, 2)
    low: np.ndarray
    high: np.ndarray
    ends: np.ndarray  # its pieces, (m, 2, 2)
    who: str  # the kind of bone that it goes with most


def _limbs(its: Named) -> dict[str, list[int]]:
    number = {n: i for i, n in enumerate(its.names)}
    out = {}
    for side, _ in SIDES:
        for name in ("front leg", "hind leg", "leg"):
            row = []
            while f"{side} {name} {len(row) + 1}" in number:
                row.append(number[f"{side} {name} {len(row) + 1}"])
            if row:
                out[f"{side} {name}"] = row
        if all(f"{side}{b}" in number for b in _HUMAN):
            out[f"{side} leg"] = [number[f"{side}{b}"] for b in _HUMAN]
    return out


def _cut(points, faces, z: float, kinds: np.ndarray, names: Sequence[str], size: float) -> list[_Outline]:
    """The outlines of a level cut, those within another one left out."""
    above = points[:, 2] > z
    n = above[faces].sum(1)
    some = faces[(n == 1) | (n == 2)]
    if not len(some):
        return []
    a = above[some]
    lone = np.where(a.sum(1) == 1, a.argmax(1), (~a).argmax(1))  # the corner that is by itself on its side
    rows = np.arange(len(some))
    tip, one, two = some[rows, lone], some[rows, (lone + 1) % 3], some[rows, (lone + 2) % 3]

    def between(p, q):
        t = (z - points[p, 2]) / (points[q, 2] - points[p, 2])
        return points[p, :2] + t[:, None] * (points[q, :2] - points[p, :2])

    ends = np.stack([between(tip, one), between(tip, two)], 1)
    edges = np.stack([np.sort(np.stack([tip, one], 1), 1), np.sort(np.stack([tip, two], 1), 1)], 1).reshape(-1, 2)
    which = np.unique(edges, axis=0, return_inverse=True)[1].reshape(-1, 2)
    up = np.arange(which.max() + 1)

    def top(i):
        while up[i] != i:
            up[i] = up[up[i]]
            i = up[i]
        return i

    for i, j in which:
        up[top(i)] = top(j)
    of = np.array([top(i) for i in which[:, 0]])
    out = []
    for k in np.unique(of):
        its = ends[of == k]
        low, high = its.reshape(-1, 2).min(0), its.reshape(-1, 2).max(0)
        if (high - low).max() < .012 * size:
            continue
        share = kinds[tip[of == k]].sum(0)
        out.append(_Outline(its.mean(1), low, high, its, names[int(share.argmax())]))
    out.sort(key=lambda o: -float(np.prod(o.high - o.low)))
    kept: list[_Outline] = []
    for o in out:  # a body is often of several shells
        if not any(_within(o.loop.mean(0), k) or _within(o.loop[0], k) for k in kept):
            kept.append(o)
    return kept


def _within(p, o: _Outline) -> bool:
    if (p < o.low).any() or (p > o.high).any():
        return False
    a, b = o.ends[:, 0], o.ends[:, 1]
    on = (a[:, 1] > p[1]) != (b[:, 1] > p[1])
    x = a[on, 0] + (p[1] - a[on, 1]) / (b[on, 1] - a[on, 1]) * (b[on, 0] - a[on, 0])
    return bool((x > p[0]).sum() % 2)


def _away(p, o: _Outline) -> float:
    return 0.0 if _within(p, o) else float(np.linalg.norm(o.loop - p, axis=1).min())


def counted(its: Named, points: np.ndarray, faces: np.ndarray) -> Legs | None:
    """What a mesh has of legs. ``points``: each place once, with the weights of ``its`` for each. None for a body without legs."""
    limbs = _limbs(its)
    if not limbs:
        return None
    kinds = ["leg" if any(i in row for row in limbs.values()) or " toes " in f" {n} " or n.endswith("Toes") else "trunk" if n == "hips" or n.startswith("spine") else "other"
             for i, n in enumerate(its.names)]
    names = ("leg", "trunk", "other")
    share = np.stack([its.weights[:, [i for i, k in enumerate(kinds) if k == n]].sum(1) for n in names], 1)
    ground, size = float(points[:, 2].min()), float(np.ptp(points, 0).max())
    hangs = min(its.places[row[0]][2] for row in limbs.values()) - ground
    if hangs <= .02 * size:
        return Legs([], [], True, len(limbs))
    tracks: list[list] = []  # of what is over: each the cuts that it is at, and where it was last
    seen, bare, together = 0, dict.fromkeys(limbs, 0), 0
    for k, at in enumerate(CUTS):
        z = ground + at * hangs
        outlines = _cut(points, faces, z, share, names, size)
        if not outlines:
            continue
        crossings = []  # where the bones of each leg go through the cut
        for name, row in limbs.items():
            for a, b in zip(its.places[row], its.places[row[1:]]):
                if (a[2] - z) * (b[2] - z) < 0:
                    crossings.append((name, (a + (z - a[2]) / (b[2] - a[2]) * (b - a))[:2]))
        if len({name for name, _ in crossings}) < len(limbs):
            continue  # below the last joint of one, or it is folded up
        seen += 1
        has: dict[int, set] = {}
        for name, p in crossings:
            away = [_away(p, o) for o in outlines]
            i = int(np.argmin(away))
            if away[i] < .10 * hangs:
                has.setdefault(i, set()).add(name)
        for name in limbs:
            bare[name] += not any(name in its_ for its_ in has.values())
        together += any(len(its_) > 1 for its_ in has.values())
        for i, o in enumerate(outlines):
            if i in has or o.who == "other" or float(np.linalg.norm(o.high - o.low)) < .035 * hangs:
                continue
            middle = (o.low + o.high) / 2
            if min(float(np.linalg.norm(p - middle)) for _, p in crossings) > .48 * hangs:
                continue
            near = min((t for t in tracks if k - t[0][-1] in (1, 2)), key=lambda t: float(np.linalg.norm(t[1] - middle)), default=None)
            if near is not None and np.linalg.norm(near[1] - middle) < .15 * hangs:
                near[0].append(k)
                near[1], near[2] = middle, near[2] + [o.who]
            else:
                tracks.append([[k], middle, [o.who], middle])
    over = []
    for cuts, middle, who, first in tracks:
        falls = (CUTS[cuts[-1]] - CUTS[cuts[0]]) * hangs
        steep = np.linalg.norm(middle - first) < .9 * falls
        if len(cuts) >= LONG and steep and who.count("leg") * 2 > len(who):
            name = min(limbs, key=lambda n: min(float(np.linalg.norm(its.places[i][:2] - middle)) for i in limbs[n]))
            over.append(f"one more beside its {name}")
    if seen < LONG:
        return Legs(over, [], True, len(limbs))
    return Legs(over, [n for n, much in bare.items() if much > .7 * seen], together > .5 * seen, len(limbs))
