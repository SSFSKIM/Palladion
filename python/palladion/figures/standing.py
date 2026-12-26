"""How somebody stands who waits: the weight on one leg, the other foot set a little ahead and turned out with its knee loose, the arms and the fingers not alike. Now and
then the weight goes to the other leg, and it takes two small steps to do that: the free foot comes back under the body, and once the weight is on it the other one is set
down where it has it easy.

All of it is a minute of one's own, by the figure's seed, worked out once and gone round without a seam: a value for each moment, of the time alone."""

from __future__ import annotations

import functools

import numpy as np

from palladion import expr as X
from palladion.rig.looks import smooth

#: How long a round takes and how finely it is told, in seconds and in rows a second.
LONG, RATE = 61.0, 30
#: How far apart the changes are: at least, and how much more in the middle.
APART, MORE = 4.0, 2.6
#: Where a foot that carries nothing stands, over where it does at rest: further out, ahead, in legs, and turned out, in radians; from the least to the most.
OUT, AHEAD, TURNED = (.010, .045), (.035, .115), (.10, .30)
#: How high it comes on the way, in legs.
LIFT = .035
#: How much a hand that hangs is held in, as a share of the most, and how much more its fingers close: the one on the leg that carries, and the other.
EASY, CLOSES = ((.05, .30), (.35, 1.0)), ((-.04, .06), (.05, .20))
#: When in a change what goes, in seconds after it begins: the free foot comes back, the weight goes over, the other foot is set down, and the arms go after it.
BACK, OVER, SETS, ARMS = (0.0, .36), (.20, .86), (.74, 1.12), (.30, 1.25)

SIDES = ("left", "right")
FEET, HANDS = ("x", "y", "turn", "z"), ("easy", "closes")
NAMES = ("weight", *((s, k) for s in SIDES for k in FEET), *((s, k) for s in SIDES for k in HANDS))


@functools.lru_cache(64)
def table(seed: int) -> X.SampledTable:
    """The round of one: `NAMES` at each moment. The weight is 1 on the left leg and -1 on the right one."""
    rng = np.random.default_rng(seed + 61)
    at = [float(rng.uniform(1.2, 1.2 + APART))]
    while at[-1] + 2 * APART + 1.5 < LONG:
        at.append(at[-1] + APART + float(rng.gamma(2.0, MORE / 2)))
    at = [s for s in at if s < LONG - 1.6]
    at = at[:len(at) - len(at) % 2]  # it ends on the leg that it began on
    many, first = len(at), 1.0 if rng.random() < .5 else -1.0
    within = lambda span, free=1.0: float(rng.uniform(*span)) * free  # noqa: E731
    rests = []  # how it stands between one change and the next
    for k in range(many):
        left = first * (-1.0) ** k > 0
        how = {"weight": (1.0 if left else -1.0) * float(rng.uniform(.82, 1.0))}
        for i, s in enumerate(SIDES):
            carries, x = left == (i == 0), 1.0 if i == 0 else -1.0
            how |= {(s, "x"): 0.0 if carries else x * within(OUT), (s, "y"): 0.0 if carries else -within(AHEAD), (s, "turn"): x * (.05 if carries else within(TURNED))}
            how |= {(s, "easy"): within(EASY[not carries]), (s, "closes"): within(CLOSES[not carries])}
        rests.append(how)
    t = np.arange(round(LONG * RATE) + 1) / RATE
    out = {n: np.full(len(t), rests[0].get(n, 0.0)) for n in NAMES}
    goes = lambda s, span: smooth((t - s - span[0]) / (span[1] - span[0]))  # noqa: E731
    for k, s in enumerate(at):
        was, now = rests[k], rests[(k + 1) % many]
        came = SIDES[0 if now["weight"] > 0 else 1]  # the leg that the weight comes to
        for n in NAMES:
            if n == "weight" or n[1] in HANDS:
                out[n] += (now[n] - was[n]) * goes(s, OVER if n == "weight" else ARMS)
            elif n[1] != "z":
                out[n] += (now[n] - was[n]) * goes(s, BACK if n[0] == came else SETS)
            else:
                u = np.clip((t - s - (span := BACK if n[0] == came else SETS)[0]) / (span[1] - span[0]), 0.0, 1.0)
                out[n] += LIFT * 16 * (u * (1 - u)) ** 2
    return X.SampledTable(0.0, LONG, np.stack([out[n] for n in NAMES], 1))


def stands(t, seed: int, names=NAMES) -> dict:
    """What some of `NAMES` are at `t`, a number, an array or an expression."""
    rows = table(seed)
    if isinstance(t, X.Expr):
        at = X.mod(t, LONG)
        return {n: X.sampled(rows, at, i) for i, n in enumerate(NAMES) if n in names}
    at, values = np.mod(t, LONG), rows._values
    return {n: np.interp(at, np.linspace(0.0, LONG, len(values)), values[:, i]) for i, n in enumerate(NAMES) if n in names}
