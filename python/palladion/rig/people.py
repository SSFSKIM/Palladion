"""What people do whom nobody told to, measured in recordings of their motion: how they stir while they stand and wait, what of a reach is the arm's and what the body's, what of a look is the neck's.
Any kind of figure, drawn or solid, takes its numbers from here, in lengths of its own legs and arms.

The recordings are the CMU Graphics Lab's (mocap.cs.cmu.edu, free for all uses), some 80 of them, each turned into places and turns of the parts and brought to one height."""

from __future__ import annotations

import functools

import numpy as np

from palladion import expr as X

#: Who stands and puts a hand somewhere between the hips and the face, ahead, across or out, so many lengths of the arm from where the shoulder is while the arm hangs: how far the shoulder comes ahead with it, in arms, and how far
#: the chest turns with that shoulder and bows, in degrees. The middle of 135 arms, 40,000 moments. The arm stretches out first, to .95 and more, whichever way it goes.
REACHES = ((.0, .0, 0, 0), (.90, .01, 2, 0), (1.0, .05, 8, 1), (1.05, .08, 11, 2), (1.10, .14, 15, 5), (1.15, .19, 23, 8), (1.25, .29, 27, 14))
#: Who stands and looks aside by so many degrees, as the head is turned from the feet: how far the chest is round and how far the hips. Of 20,000 moments. No head is more than some 57 round on its chest.
LOOKS = ((0, 0, 0), (60, 13, 6), (90, 35, 15))
#: Who hits with a hammer, one blow after the other: how long it goes up, how long it is at the top, how long it goes down and how long it rests on what it hit, in seconds, from the least to the most; and how far the head goes up and
#: down meanwhile, in metres of somebody 1.72 m tall. Three recordings, 62_07, 62_08 and 62_10.
BLOWS = {"up": (.35, .77), "top": (.05, .17), "down": (.10, .20), "low": (.05, .20), "head": (.010, .024)}
#: Two who pass a thing from hand to hand: how far apart they stand, hip to hip, in metres; how far the giver's arm is stretched and the taker's, by its length; how long both have it, in seconds. 22_13 with 23_13.
PASSES = {"apart": (1.25, 1.32), "gives": .97, "takes": (.58, .70), "both": .6}
#: How people stir who stand and do little else: how far each part goes, as the root of the mean square, in four bands of so many times a second. Hips in hundredths of a leg to the side and ahead, and in degrees
#: turned, nodded and tilted; the chest on the hips and the head on the chest in degrees; a hand from its shoulder in hundredths of an arm: to the side, ahead, up. The middle of what stands still for two seconds
#: and more in CMU's recordings of people who talk, wait, drink and look on (18 to 23, 40, 62), heads without what they look at.
BANDS = ((.12, .35), (.35, .80), (.80, 1.6), (1.6, 3.2))
STIRS = {
    "hips": ((.42, .26, .10, .03), (.65, .40, .18, .05), (1.2, .60, .22, .15), (.80, .30, .16, .10), (.30, .30, .18, .08)),
    "chest": ((1.2, .56, .25, .16), (1.0, .75, .45, .16), (1.2, .62, .33, .16)),
    "head": ((1.0, .95, .60, .30), (.90, .85, .55, .22), (.80, .75, .55, .26)),
    "left hand": ((1.4, .65, .42, .22), (1.2, .95, .65, .25), (1.0, .80, .50, .19)),
}
STIRS["right hand"] = STIRS["left hand"]
#: How long a round of it takes, in seconds, how finely that is told, in rows a second, and of how many waves each band is.
STIRRED, RATE, WAVES = 47.0, 30, 3
_STIRS = tuple((part, k) for part, ways in STIRS.items() for k in range(len(ways)))


@functools.lru_cache(64)
def _stirring(seed: int) -> X.SampledTable:
    """The round of one: each of `_STIRS` at each moment, in legs, radians and arms."""
    rng = np.random.default_rng(seed + 83)
    t = np.arange(round(STIRRED * RATE) + 1) / RATE
    out = np.zeros((len(t), len(_STIRS)))
    for i, (part, k) in enumerate(_STIRS):
        one = np.pi / 180 if part in ("chest", "head") or part == "hips" and k > 1 else .01
        for (lo, hi), much in zip(BANDS, STIRS[part][k]):
            waves = rng.choice(np.arange(np.ceil(lo * STIRRED), np.floor(hi * STIRRED) + 1), WAVES, replace=False)
            for w in waves:
                out[:, i] += one * much * (2 / WAVES) ** .5 * np.sin(2 * np.pi * (w * t / STIRRED + rng.uniform(0, 1)))
    return X.SampledTable(0.0, STIRRED, out)


def stirs(t, seed: int, part: str) -> list:
    """How far a part goes at `t`, a number, an array or an expression, each way that `STIRS` has of it."""
    rows, of = _stirring(seed), [i for i, (p, _) in enumerate(_STIRS) if p == part]
    if isinstance(t, X.Expr):
        at = X.mod(t, STIRRED)
        return [X.sampled(rows, at, i) for i in of]
    at, values = np.mod(t, STIRRED), rows._values
    return [np.interp(at, np.linspace(0.0, STIRRED, len(values)), values[:, i]) for i in of]
