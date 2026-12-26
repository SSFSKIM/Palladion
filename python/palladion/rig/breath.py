"""How a figure breathes, as poses say it: `{"breath": "slow"}`, from then on; `{1.2: {"breath": "sigh"}}` in an act, once, at that moment.

By itself a figure that is `alive` breathes evenly. What a pose says goes over that by four numbers: `rate`, how fast it breathes, 1 as usual; `much`, how
deep; `hush`, how much of its own breath is held back; and `full`, how full the chest is besides, in breaths, below 0 as it is emptied. The words are
combinations of these, so that a figure that isn't alive sighs too. A breath that goes faster and slower has a clock of its own, which is baked frame
after frame, as a spring is."""

from __future__ import annotations

import math
from typing import Mapping, NamedTuple

from palladion.timeline.stepped import Stepped

from .reads import write

BREATH = "breath"
FULL, HUSH, MUCH, RATE = ((BREATH, k) for k in ("full", "hush", "much", "rate"))
REST = {"full": 0.0, "hush": 0.0, "much": 1.0, "rate": 1.0}
#: How long a breath of a figure takes that nobody says anything of (`stance.breathing`), in seconds.
EVERY = 3.6
#: How long the change from one way of breathing to another takes at most, in seconds.
TURNS = .8

#: Ways to breathe: how fast, how deep. A breath that is held goes on afterwards as it went before.
WAYS = {"usual": (1.0, 1.0), "slow": (.6, 1.6), "quick": (2.1, 1.4), "shallow": (1.3, .45), "heavy": (2.0, 3.4)}
HELD = {FULL: 1.4, HUSH: 1.0}


class Key(NamedTuple):
    """A moment of a single breath, in seconds from that at which it is said: when the way there begins, how full the chest then is, and how much of the
    figure's own breath it holds back."""

    begins: float
    at: float
    full: float
    hush: float


#: What happens once. A sigh is heard as it goes out, a gasp as it goes in, and a deep breath is full at its moment.
ONCE = {"sigh": (Key(-1.15, -.1, 3.0, .9), Key(.0, 1.05, -2.2, .9), Key(1.35, 2.5, 0.0, 0.0)),
        "gasp": (Key(-.14, .04, 4.0, 1.0), Key(.75, 1.75, -.6, .7), Key(1.85, 2.7, 0.0, 0.0)),
        "deep": (Key(-1.4, 0.0, 3.4, 1.0), Key(.2, 1.9, -.8, .9), Key(2.0, 2.9, 0.0, 0.0))}


def told(v, number) -> dict:
    """The controls that a pose's `breath` says."""
    says = {v: 1.0} if isinstance(v, str) else v
    if not isinstance(says, Mapping) or not says:
        raise TypeError(f"{BREATH!r}: a pose says a word, {_words()}, or these by how much, `{{'sigh': .5}}`, or numbers, `{{'every': 2, 'much': 1.5}}`, not {v!r}")
    out: dict = {}
    for k, much in says.items():
        much = number(BREATH, much)
        if k in ONCE:
            out[BREATH, ("once", k)] = much
        elif k == "held":
            out |= {c: much * x for c, x in HELD.items()}
        elif k in WAYS:
            out |= {FULL: 0.0, HUSH: 0.0} | {c: 1.0 + much * (x - 1.0) for c, x in zip((RATE, MUCH), WAYS[k])}
        elif k == "every":
            if isinstance(much, float) and not much > 0:
                raise ValueError(f"{BREATH!r}: `every` is how many seconds a breath takes, above 0, not {much:g}")
            out |= {HUSH: 0.0, RATE: EVERY / much}
        elif k in ("much", "full"):
            out |= {(BREATH, k): much} | ({HUSH: 0.0} if k == "much" else {})
        else:
            raise KeyError(f"{BREATH!r}: a figure breathes {_words()}, or by numbers `every`, `much` and `full`, not {k!r}")
    return out


def _words() -> str:
    *some, last = map(repr, (*WAYS, "held", *ONCE))
    return f"{', '.join(some)} or {last}"


def is_once(c) -> bool:
    return c[0] == BREATH and isinstance(c[1], tuple)


class Breathes:
    """The part of a figure that breathes as its poses say."""

    def _spelled(self, moments: list) -> list:
        """An act's poses with those of its single breaths among them, which last until they are over or another pose says how it breathes."""
        if not any(is_once(c) for m in moments for c in m.pose):
            return super()._spelled(moments)
        out, plain = [], [isinstance(m.at, (int, float)) for m in moments]
        taken = {float(m.at) for m, p in zip(moments, plain) if p}
        next_ = {m.at: m.at - max((-ONCE[c[1][1]][0].begins for c in m.pose if is_once(c)), default=TURNS)  # when what comes after it begins
                 for m, p in zip(moments, plain) if p and any(c[0] == BREATH for c in m.pose)}
        for m, number in zip(moments, plain):
            once = {c[1][1]: v for c, v in m.pose.items() if is_once(c)}
            pose = type(m.pose)({c: v for c, v in m.pose.items() if not is_once(c)}, m.pose.of, m.pose.figure)
            for i, (name, much) in enumerate(once.items()):
                keys, since = ONCE[name], m.at
                if number:  # one that is said as the act begins has its time to breathe in
                    since = max(float(m.at), .5 * (keys[0].at - keys[0].begins) - keys[0].at)
                until = min((begins for t, begins in next_.items() if number and t > m.at), default=math.inf)
                for k in keys:
                    at, begins = since + k.at, since + k.begins
                    if number:
                        at, begins = max(at, .05), max(begins, 0.0)
                        if at > until:
                            break
                        while at in taken:
                            at += 1e-3
                        taken.add(at)
                    out.append(m._replace(at=at, begins=begins, stays=0.0, of=(m.of, name, i, k.at), pose=type(pose)({FULL: much * k.full, HUSH: min(much, 1.0) * k.hush}, pose.of, pose.figure)))
            if pose or not once:
                out.append(m._replace(pose=pose))
        if all(plain):
            out.sort(key=lambda m: m.at)
        return super()._spelled(out)

    def get_pose(self):
        """The pose at this line, every control in numbers, and how it is told to breathe."""
        pose, said = super().get_pose(), [c for c in self._all_said() if c[0] == BREATH]
        return pose | type(pose)({c: v for c, v in self._pose_of(said).items() if c in said}, pose.of, pose.figure) if said else pose

    def _placed_whole(self, pose) -> Mapping:
        if once := next((c[1][1] for c in pose if is_once(c)), None):
            raise ValueError(f"{BREATH!r}: a {once} is at a moment, and what is set stays: say it in an act, `P.Act(figure, {{1.2: {{{BREATH!r}: {once!r}}}}})`")
        return super()._placed_whole(pose)

    def _at_rest(self, control) -> float:
        if control == MUCH and not self._itself.alive:
            return 0.0  # it doesn't breathe until a pose says how
        return super()._at_rest(control)

    def _directed(self) -> bool:
        """Whether anything has been said of its breath."""
        return any(c[0] == BREATH for c in self._said)

    def _breathes(self, clock, much) -> tuple:
        """Its own breath's seconds and how much there is of it, as it is told, and how full the chest is besides."""
        read = lambda c, rest: self._said[c].node.read("value", 0) if c in self._said else rest  # noqa: E731
        if RATE in self._said:
            rate = self._said[RATE].node
            if clock.node.__dict__.get("_stepped") is None:
                write(clock.node, "value", (0.0, 0.0))
            clock.node._stepped = Stepped(lambda dt, n=clock.node: [(n, lambda s: (s.value[0] + dt * rate.read("value", 0), 0.0))])
        return clock.node.read("value", 0), much.node.read("value", 0) * read(MUCH, self._at_rest(MUCH)) * (1.0 - read(HUSH, 0.0)), read(FULL, 0.0)


__all__ = ["BREATH", "Breathes", "ONCE", "WAYS", "is_once", "told"]
