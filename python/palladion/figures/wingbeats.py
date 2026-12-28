"""How what flies uses its wings: which beats, glides and folds its way asks for, and what they do to its body, head and tail.

A card has it by `strokes` in its [goes], beside the `beats` that say how long one takes (`going.py`); one without goes on beating evenly. All of it follows from the size
of the bird and from how it is moved: slow, climbing and gathering speed it beats deep, and fast and shallow where it is carried; it glides, or shuts its wings for a
moment where it is small, as often as it has power to spare. A wing is spread as it goes down and folded at the wrist as it comes up. Its lift comes with the stroke, so
the body rises with that and falls with the next, and the head is held still against it. No beat is quite like the last: a seed says how, so that a moment is always the same.

Worked out in numpy as rows of the walk's table; the words of [own] that it moves are `WORDS`, those that a card lacks are left out."""

from __future__ import annotations

import dataclasses
import functools
import math
from collections.abc import Mapping

import numpy as np

from palladion.rig import walk as G

GRAVITY = 9.81
FLAPS, BENT, DRAWN, TURNED, UNEVEN, SPREAD, UP, WAG, NECK = "flaps", "wings bent", "wings drawn", "wings turned", "wings uneven", "tail spread", "tail up", "wag", "neck out"
#: Those that it says itself: a card's own `beats` of them only say how long one takes.
WORDS = (FLAPS, BENT, DRAWN, TURNED, UNEVEN, SPREAD, UP, WAG, NECK)
#: The kilograms of a bird of a span of one metre, and by which power of that they go (Pennycuick's measured birds: 1.17 m a kilogram to the .39).
HEAVY = 1.17 ** -2.56, 2.56
#: What flight takes, against how fast it is for its size: to stay up when slow, to push through the air when fast; what climbing and gathering speed take on top.
LIFTS, PUSHES, CLIMBS, GATHERS = .36, .07, 1.7, .5
#: From how much of that on it never glides, and where it beats no more; its deepest stroke, and what of it goes up and down.
WORKS, RESTS, MOST, RAISED, LOWERED = .56, .14, 1.15, (1.05, .06), .85
#: A small and light one shuts its wings between its beats, up to so wide and so heavy; how far shut, and for how long, in seconds.
BOUNDS, SHUTS, BOUND = (.42, .11), .85, (.13, .30)
#: Where the wings are as it glides, the shortest beat, in seconds (four frames of a film), and by how much one differs from the next, how long and how deep; and one bird, or
#: flight, from another: how long, and how hard it takes the same way.
GLIDE, SHORTEST, UNLIKE = .10, .17, (.11, .18, .12, .16)
#: How much of its lift is gone on an upstroke, fast and slow; how much more its body goes up and down than that would throw it, since a film shows it small and followed by the
#: camera; and how far it may go to and fro under its head, in spans.
LOSES, SHOWN, SURGES = (.40, .85), 1.9, .05
#: How far its neck goes to hold the head still, and how much of what is asked of it, and how far its body nods for the rest, in radians; how far a long neck is stretched out ahead, and how far its head
#: looks round.
CRANES, PIVOTS, STRETCHED, GLANCES = (.24, .2), .13, 1.4, .30


def strokes(F, goes) -> dict | None:
    """What its card says of its strokes, `strokes = { span = .72, weight = .3 }`: either may be left out, `true` leaves out both."""
    says = goes.get("strokes")
    if not says:
        return None
    says = dict(says) if isinstance(says, Mapping) else {}
    if odd := sorted(set(says) - {"span", "weight"}):
        raise KeyError(f"the card's [goes] says {odd[0]!r} of its strokes: it has span, weight")
    if not any(FLAPS == w for w in F.card.own):
        raise KeyError(f"the card's [goes] speaks of strokes, and its [own] has no {FLAPS!r}")
    span = float(says.get("span") or np.ptp(F.points[:, 0]))
    return dict(span=span, weight=float(says.get("weight") or HEAVY[0] * span ** HEAVY[1]))


@dataclasses.dataclass(frozen=True)
class Beats:
    """A flight's strokes, one piece after the other: `kind` 0 down, 1 up, 2 to where it glides, 3 held there, 4 up from there. From `begins` to `ends`, and there the wings
    are `high` and `low`; `share`: how much of what a stroke does this one does, and `shut`, how far they are shut while they are held."""

    begins: np.ndarray
    ends: np.ndarray
    kind: np.ndarray
    high: np.ndarray
    low: np.ndarray
    share: np.ndarray
    shut: np.ndarray


def effort(fast, climbs, gathers):
    """How hard it works, about .43 on a level way at its own pace: of how fast it is and climbs, against its pace, and gathers speed, against its weight."""
    x = np.maximum(fast, .3)
    brakes = G._smooth((.95 - fast) / .4)  # slowing down it is carried by its speed, until that is gone: then it beats against it
    return np.clip(LIFTS / x ** 1.5 + PUSHES * x ** 3 + CLIMBS * climbs * (1 - brakes * (climbs < 0)) + GATHERS * np.where(gathers < 0, gathers * (1 - 3 * brakes), gathers), 0.0, 1.25)


def beats(t, hard, slow, much, hurry, each: float, bounds: bool, seed, *, begins=0.0, ends=None, glides=True, deep=None) -> Beats:
    """The pieces of a flight whose moments are `t`: at each it works so `hard`, is so `slow`, and beats `much` of what it would, by its way of going, and `hurry` times as fast; a beat takes it `each`
    seconds. From when it `begins` to beat and by when it has stopped (`ends`), and whether it `glides` into that and out of it. `deep`: how deep a stroke may go there."""
    rng, rows = np.random.default_rng(seed), []
    at = lambda v, x: float(np.interp(x, t, v))  # noqa: E731
    ends = float(t[-1]) if ends is None else ends
    add = lambda long, kind, a, b, share=0.0, shut=0.0: rows.append((now, now + long, kind, a, b, share, shut))  # noqa: E731
    long_of = lambda x: max(each * (1.22 - .30 * at(hard, x)) / at(hurry, x), SHORTEST)  # noqa: E731

    def size(x):  # how high the next stroke begins, and how deep it goes
        work, more = max(at(hard, x), at(hard, x + .4 * each)), at(much, x)
        a = min((.42 + .62 * work) * (1 + UNLIKE[1] * rng.uniform(-1, 1)), MOST) * more
        low = LOWERED * a if deep is None else min(LOWERED * a, at(deep, x), at(deep, x + .5 * each))
        return min(RAISED[0] * a, 1.3) + RAISED[1], -low

    now, level = begins, GLIDE if glides else 0.0
    if glides and at(hard, now) < WORKS:  # of several that set out together each is somewhere else in its beat
        add(rng.uniform(0, 1.6) * each, 3, level, level)
        now = rows[-1][1]
    beating, done, wants, carried, longest = False, 0, 0, 0.0, float(np.clip(6 * each, .8, 3.0)) * rng.uniform(.4, 1.0)
    high = level
    while True:
        P = long_of(now)
        works, may = max(at(hard, now), at(hard, now + .6 * P)), at(much, now) > .05  # it knows what comes
        spare = float(np.clip((WORKS - works) / (WORKS - RESTS), 0, 1))
        left = ends - now
        if not beating:
            if left < 2.0 * P:  # no room for one more
                break
            if not may or works < RESTS and carried < longest:  # it is let down on still wings, and gives a beat now and then
                add(.1, 3, level, level)
                now, carried = rows[-1][1], carried + .1
                continue
            high, low = size(now)
            add(.5 * P, 4, level, high)
            now, beating, done = rows[-1][1], True, 0
            wants = int(rng.integers(3, 9) if not bounds else rng.integers(3, 6)) + round(3 * (1 - spare)) if works > RESTS else int(rng.integers(1, 4))
            continue
        if left < 1.6 * P or not may or done >= wants and spare > .08 or done and works < RESTS and wants > 3:
            shuts = bounds and works > .25 and may and left > 3 * P
            add((.45 if shuts else .6) * P, 2, high, level, 0, SHUTS * shuts)
            now = rows[-1][1]
            beating = False
            if left < 1.6 * P:
                break
            still = rng.uniform(*BOUND) if shuts else float(np.clip(done * P * spare / (1.05 - spare), .8 * P, 2.4)) * rng.uniform(.75, 1.25)
            until = now + min(still, max(ends - now - 2.7 * P, 0.0))
            x = now
            while x < until and (at(hard, x) < WORKS + .06 or x - now < .12):  # and no longer than that carries it
                x += .02
            if x > now:
                add(x - now, 3, level, level, 0, SHUTS * shuts)
            carried, now = x - now, max(x, now)
            longest = float(np.clip(6 * each, .8, 3.0)) * rng.uniform(.7, 1.3)
            continue
        P *= 1 + UNLIKE[0] * rng.uniform(-1, 1)
        P = max(P, SHORTEST)
        s = at(slow, now)
        down = .5 + .11 * s
        share = max(-low, 0.0) / LOWERED
        add(down * P, 0, high, low, share)
        now = rows[-1][1]
        was = low
        high, low = size(now + (1 - down) * P)
        add((1 - down) * P, 1, was, high, share)
        now = rows[-1][1]
        done += 1
    add(max(float(t[-1]) - now, 0.0) + 1.0, 3, level, level)
    b, e, kind, a, z, share, shut = map(np.array, zip(*rows))
    return Beats(b, e, kind.astype(int), a, z, share, shut)


def _lagged(v, t, by: float):
    return np.interp(t - by, t, v)


def _blurred(v, wide):
    """A flight shorter than a frame still has three samples; don't pad them out to a whole stroke."""
    from . import walking

    return walking._blurred(v, min(wide, len(v)))


def wing(high, low, kind, u, share, slow, draws):
    """What a stroke is so far (`u`) through one of its pieces: how high the wings are, how far they bend, are drawn in and turned."""
    round_, down, up = np.sin(np.pi * u), kind == 0, (kind == 1) | (kind == 4)
    flaps = high + (low - high) * (1 - np.cos(np.pi * u)) / 2
    bent = share * round_ * (np.where(down, -.30, 0.0) + np.where(up, .85, 0.0))
    drawn = np.where(up, share ** .5 * draws * np.sin(np.pi * np.clip(u, 0, 1) ** .8) ** 1.4, 0.0)
    turned = share * round_ * (np.where(down, .55, 0.0) - np.where(up, .35 + .65 * slow, 0.0))
    return flaps, bent, drawn, turned


def poses(how: Mapping, hard: float, n: int) -> dict:
    """The words of `n` moments of a beat so deep, for whoever asks how much room it takes (`going.stroke`)."""
    q = np.arange(n) / n
    kind, u = (q >= .5).astype(int), (2 * q) % 1
    top, low = RAISED[0] * hard + RAISED[1], -hard
    share = np.full(n, hard / LOWERED)
    flaps, bent, drawn, turned = wing(np.where(kind == 0, top, low), np.where(kind == 0, low, top), kind, u, share, 0.0, .4)
    return {FLAPS: flaps, BENT: np.minimum(bent, 0), DRAWN: 0 * drawn, TURNED: turned}


def _noise(rng, t, each: float):
    """A row that wanders slowly between -1 and 1, some seconds from one to the other."""
    n = max(math.ceil(float(t[-1]) / each) + 3, 4)
    x = np.arange(n) * each - rng.uniform(0, each)
    return G._through(x, rng.uniform(-1, 1, n), t)


@functools.lru_cache(None)
def _neck(F, word: str | None):
    """What nods of its neck and its head do to where that is, up, to how it looks, and to where it is, back, for each radian; and what one of its hips does. None without a neck."""
    body = F.card.body
    if "head" not in body or "neck" not in body:
        return None
    e, n = .1, 4
    rows = {("walk", (part, "nod")): e * (np.arange(n) == k + 1) for k, part in enumerate(("neck", "head", "hips"))}
    if word:
        rows["walk", ("word", word)] = np.ones(n)
    S = F.rig(F.said(rows, n, looks=False), n)
    bone, rest = body["head"][-1][0], F.points
    front = F.rig.bones[bone]["rest"][:3, 3] - (0, .5 * abs(float(rest[:, 1].min() - F.rig.bones[bone]["rest"][1, 3])), 0)
    M = S.matrix(bone) @ F.rig.bones[bone]["back"]
    at = M[:, :3, :3] @ front + M[:, :3, 3]
    looks = M[:, :3, :3] @ np.array([0.0, -1.0, 0.0])
    up, back, nods = (at[1:, 2] - at[0, 2]) / e, (at[1:, 1] - at[0, 1]) / e, (np.arcsin(np.clip(looks[1:, 2], -1, 1)) - math.asin(np.clip(looks[0, 2], -1, 1))) / e
    return up, nods, back


def still_head(F, word, up, nod):
    """How far its neck, its head and the whole of it nod against a body that goes `up` and nods, so that the head stays where it is and level: the body turns below the head for what its
    neck is too short for. And how far back that takes the head."""
    has = _neck(F, word)
    if has is None:
        return 0 * up, -.9 * nod, 0 * up, 0 * up
    (a, b, c), (p, q, r), back = has
    if abs(a * q - b * p) < 1e-3 * (abs(a) + abs(b)) or abs(a) < 1e-6:
        return 0 * up, -.9 * nod, 0 * up, 0 * up
    raises, looks = -(up + c * nod), -r * nod
    neck = CRANES[0] * np.tanh(CRANES[1] / CRANES[0] * (raises * q - b * looks) / (a * q - b * p))
    left = up + c * nod + a * neck + b * (looks - p * neck) / q
    pivots = PIVOTS * np.tanh(-left / (c - b * r / q) / PIVOTS) if c - b * r / q > .1 * abs(a) else 0 * up
    head = (-r * (nod + pivots) - p * neck) / q
    return neck, head, pivots, back[0] * neck + back[1] * head + back[2] * (nod + pivots)


class Flight:
    """The rows of a flight. `air`: what it is of a walk that begins and ends on the ground, how far it is in the air."""

    def __init__(self, F, goes, how: Mapping, seed):
        self.F, self.goes, self.span, self.weight, self.seed = F, goes, how["span"], how["weight"], seed
        first = goes["beats"].get(FLAPS) or next(iter(goes["beats"].values()), {})
        self.each = float(first.get("seconds", .30 * self.span ** .8)) * (1 + UNLIKE[2] * np.random.default_rng([*seed, 5]).uniform(-1, 1))
        self.bounds = self.span < BOUNDS[0] and self.weight < BOUNDS[1]
        self.has = {w for w in WORDS if F.card.own.get(w)}

    def speeds(self, climbs):
        """How many times as fast it goes where its way climbs so steeply (the sine), its mean 1: slower up, faster down, and never quite evenly."""
        rng = np.random.default_rng([*self.seed, 7])
        n = len(climbs)
        x = np.linspace(0, 1, n)
        wander = G._through(np.linspace(0, 1, 9), rng.uniform(-1, 1, 9), x)
        v = np.clip(1 - .55 * np.maximum(climbs, 0) + .40 * np.maximum(-climbs, 0), .6, 1.35) * (1 + .05 * wander)
        return v

    def _work(self, t, place, high, pace: float, how):
        v = np.stack([_blurred(np.gradient(x, t), .06 / t[1]) for x in (*place.T, high)], 1) if len(t) > 2 else np.zeros((len(t), 3))
        fast = np.linalg.norm(v, axis=1)
        self.fast, self.up = fast / pace, _blurred(v[:, 2], .10 / t[1]) / pace
        gathers = _blurred(np.gradient(fast, t), .12 / t[1]) / GRAVITY
        own = np.random.default_rng([*self.seed, 6])
        self.hard = _blurred(effort(self.fast, self.up, gathers), .08 / t[1]) + UNLIKE[3] * _noise(own, t, 1.2)
        self.slow = G._smooth((1.15 - self.fast + .5 * np.maximum(self.up, 0)) / .8)
        self.much, self.hurry = np.asarray(how.much, float), np.asarray(how.pace, float) ** .5

    def rows(self, t, place, high, turn, pace: float, how, bank, *, air=None, clear=1.0, begins=0.0, ends=None, deep=None, word=None) -> dict:
        """The rows of its words and of its body, by their names in `Figure.said`; the nod and tilt of the way itself are `going`'s, `bank` how far it leans into it. `clear`: how far it is
        from what it would touch as it goes down, 1 where nothing is near."""
        self._work(t, place, high, pace, how)
        air, aloft = np.ones(len(t)) if air is None else air, air is None
        B = self.beats = beats(t, self.hard, self.slow, self.much, self.hurry, self.each, self.bounds, [*self.seed, 1], begins=begins, ends=ends, glides=aloft, deep=deep)
        k = np.clip(np.searchsorted(B.begins, t, "right") - 1, 0, len(B.kind) - 1)
        u, kind, share = np.clip((t - B.begins[k]) / np.maximum(B.ends[k] - B.begins[k], 1e-9), 0, 1), B.kind[k], B.share[k]
        before = t < B.begins[0]
        u, kind, share = np.where(before, 0, u), np.where(before, 3, kind), np.where(before, 0, share)
        slow, draws = self.slow, np.clip(.62 + .30 * self.slow, 0, 1)
        flaps, bent, drawn, turned = wing(np.where(before, B.high[0], B.high[k]), np.where(before, B.high[0], B.low[k]), kind, u, share, slow, draws)
        # Between its beats it holds them a little drawn in, the more the faster it goes.
        holds = np.where(kind == 3, 1.0, np.where(kind == 2, G._smooth(u), np.where(kind == 4, 1 - G._smooth(u), 0.0)))
        edge = G._smooth((t - t[0]) / .35) * G._smooth((t[-1] - t) / .35)  # one flight begins as another ends
        drawn = drawn + holds * (.10 + edge * np.clip(1.3 * (self.fast - 1), -.05, .35))
        shut = np.where(kind == 3, B.shut[k], np.where(kind == 2, B.shut[k] * G._smooth(u), 0.0))
        rise = np.flatnonzero((B.kind == 4) & (np.r_[0, B.shut[:-1]] > 0))
        for i in rise:  # opened again as they go up
            on = k == i
            shut[on & ~before] = B.shut[i - 1] * (1 - G._smooth(1.4 * u[on & ~before]))
        P = self.each
        rng = np.random.default_rng([*self.seed, 2])
        wander = [_noise(rng, t, x) * edge for x in (.55, .9, 1.3, 1.1)]
        rolls = np.gradient(bank, t)
        flaps, bent = flaps + holds * .07 * wander[1], bent + holds * (.10 + .14 * wander[2])  # the air is never quite even
        rows = {("word", FLAPS): flaps, ("word", BENT): _lagged(bent, t, .07 * P), ("word", DRAWN): drawn, ("word", TURNED): _lagged(turned, t, .03 * P),
                ("word", UNEVEN): edge * (.10 * wander[0] * (.4 + share) + .10 * np.tanh(.6 * rolls))}
        self.shut = shut

        # -- its weight hangs from the wings: up with one stroke, down with the other
        dt = t[1] - t[0]
        lost, half = LOSES[0] + (LOSES[1] - LOSES[0]) * slow, np.sin(np.pi * u) ** 2
        long = B.ends - B.begins
        gives = np.where(kind == 0, (np.r_[long[1:], 0.0] / np.maximum(long, 1e-9))[k], np.where(kind == 1, -1.0, 0.0))  # what the stroke down gives the one up takes
        a = GRAVITY * 2 * lost * half * np.minimum(share, 1.0) * gives - .8 * GRAVITY * shut
        wide = max(1.3 * P, .30) / dt
        v = np.cumsum(a) * dt
        z = np.cumsum(v - _blurred(v, wide)) * dt
        z = SHOWN * (z - _blurred(z, wide)) * edge
        most = .18 * self.span
        self.heave = z = most * np.tanh(z / most)
        nod = .06 * share * _lagged(np.where(kind == 0, np.sin(np.pi * u), np.where(kind == 1, -np.sin(np.pi * u), 0.0)), t, .1 * P) * edge
        if aloft:
            rows["hips", "x"], rows["hips", "z"] = .05 * self.span * wander[1], z + .045 * self.span * wander[2]
        else:
            rows["hips", "z"] = z
        rows["hips", "nod"], rows["hips", "tilt"] = nod + (.32 * slow ** 2 * edge if aloft else 0.0), .08 * wander[3]
        rows["head", "turn"] = edge * self._looks(t, turn)
        rows["neck", "nod"], rows["head", "nod"], pivots, back = still_head(self.F, word, z, nod)
        rows["hips", "nod"] = rows["hips", "nod"] + pivots
        most = SURGES * self.span
        rows["hips", "y"] = -most * np.tanh(back / most)

        # -- its tail steers and brakes
        brakes = G._smooth((.75 - self.fast) / .5)
        rows["word", UP] = edge * (np.clip(1.2 * self.up, -.6, .5) - .9 * brakes + .10 * wander[2]) - 2.2 * _lagged(nod, t, .15 * P)
        rows["word", WAG] = edge * (.45 * np.clip(bank, -.8, .8) + .07 * wander[0])
        rows["word", SPREAD] = edge * (1.0 * np.maximum(brakes, .7 * slow) + .5 * np.minimum(np.abs(bank), .8) - .30 * (1 - slow)) + .10 * share * half
        if sum(b.startswith("neck") for b in self.F.rig.bones) > 2:  # one with a long neck lays that along its way
            rows["word", NECK] = np.full(len(t), STRETCHED)
        by = {n: air if n in (("word", SPREAD), ("word", NECK)) else air * clear if n[0] != "word" or n[1] in (UP, WAG) else 1.0 for n in rows}
        return {n: v * by[n] for n, v in rows.items() if n[0] != "word" or n[1] in self.has}

    def _looks(self, t, turn):
        """How far its head is turned: to where the way will have it soon, and now and then to a side, at once and for a while."""
        rng = np.random.default_rng([*self.seed, 3])
        ahead = np.clip(np.interp(t + .45, t, turn) - turn, -.6, .6)
        at, to = [0.0], [0.0]
        while at[-1] < t[-1]:
            stays = rng.uniform(.5, 1.5)
            at += [at[-1] + stays, at[-1] + stays + .14]
            to += [to[-1], GLANCES * rng.uniform(-1, 1) * (rng.uniform() < .7)]
        return .6 * ahead + G._through(at, to, t)


__all__ = ["WORDS", "Flight", "beats", "effort", "poses", "still_head", "strokes"]
