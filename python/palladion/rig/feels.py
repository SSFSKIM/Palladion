"""A change of feeling as one word: `{2.0: {"feels": "worried"}}`.

`"face": "worried"` is a face as it is; `"feels"` is how somebody comes to it from whatever they felt before. That goes through a person in an
order, and the order is what is read: the eyes stop and the lids answer; what the mouth had goes out of it, one corner after the other; the brows
come; the breath goes in and stays there; the new mouth comes last, head, chest and shoulders with it; then the lips close on a swallow, and what
there is of it goes on. A smile is the other way round, in the eyes before the mouth. All of it is made of a pose's own words at their own moments
(`spelled`), and of what is added to head, chest, shoulders, breath and lips for as long as the feeling lasts (`given`), so that whatever a later
pose says of a part is what that part does.

`HOW` has for each expression how one comes to it. Nothing here knows whether a figure is drawn or solid: `spelled` takes and gives controls."""

from __future__ import annotations

import math
from dataclasses import dataclass, fields, replace
from typing import Callable, Mapping, NamedTuple

import numpy as np

from . import breath, looks
from .pose import Way, _slopes

FEELS = "feels"
FELT = "felt"
#: How far the eyes stay where they are and the lids are not their own, as something is taken in.
STARES = FELT, ("stares",)


@dataclass(frozen=True)
class How:
    """How one comes to feel something. Moments are shares of the seconds that it `takes` until the new face is all there."""

    takes: float = 1.2
    #: How far the lids start open as it strikes, before anything else; and how long the eyes stay where they are, taking it in.
    flash: float = 0.0
    stares: float = .5
    #: When the lids close on it, None for not at all, and how much slower than a blink.
    blink: float | None = .45
    slow: float = 1.0
    #: How full the chest is, at which moments; and how it breathes from then on (`breath.WAYS`), by how much of that.
    breath: tuple = ((.35, .45), (.55, .45), (1.1, 0.0))
    way: str = "usual"
    ways: float = 1.0
    #: How much of a swallow there is, once the new face is there; how much lips and breath tremble; and laughter, and sobs, that shake it.
    swallows: float = 0.0
    trembles: float = 0.0
    laughs: float = 0.0
    sobs: float = 0.0
    #: What the body does with it, in radians, for as long as it lasts: chest and head up, the head to its right shoulder and to its left, the shoulders up and forward.
    chest: float = 0.0
    head: float = 0.0
    tilt: float = 0.0
    turn: float = 0.0
    up: float = 0.0
    fore: float = 0.0
    #: How far the eyes drop for a moment before they come back, 1 as far as they go.
    drops: float = 0.0
    #: How much the eyes look through what they are on.
    far: float = 0.0
    #: How much of the face goes again by itself once it has been there: nobody holds a cry or a start.
    ebbs: float = .10


HOW: dict[str, How] = {
    "calm": How(1.3, blink=.4, breath=((.3, .3), (.5, .2), (1.1, -.25), (1.7, 0))),
    "content": How(1.1, breath=((.4, .4), (1.2, 0)), chest=.02, head=.02),
    "happy": How(.85, flash=.35, stares=.3, blink=None, breath=((.45, .8), (.8, .7), (1.7, 0)), chest=.05, head=.05, up=.05, ebbs=0.22),
    "laughing": How(.8, flash=.2, stares=.2, blink=None, breath=((.4, 1.0), (.7, .5), (1.6, 0)), laughs=1.0, chest=.03, head=.08, up=.06, ebbs=0.4),
    "sad": How(2.0, flash=.25, stares=.7, blink=.50, slow=1.5, breath=((.22, .55), (.62, .60), (1.0, -.35), (1.5, 0)), way="shallow", ways=.5, swallows=.7, trembles=.25, chest=-.075, head=-.10, fore=.07, up=-.04, drops=.3),
    "angry": How(.9, stares=1.0, blink=None, breath=((.45, 1.0), (1.0, .8), (1.7, .1), (2.2, 0)), way="heavy", ways=.25, chest=.05, head=-.08, up=.08, ebbs=0.35),
    "surprised": How(.42, flash=1.0, stares=1.6, blink=None, breath=((.6, 1.1), (2.0, .9), (4.0, 0)), chest=.045, head=.05, up=.08, ebbs=0.6),
    "afraid": How(.60, flash=1.0, stares=2.0, blink=None, breath=((.5, 1.1), (2.2, .9), (3.2, 0)), way="quick", ways=.8, swallows=.8, trembles=.35, chest=-.05, head=.02, up=.16, fore=.05, ebbs=0.45),
    "suspicious": How(1.2, stares=.9, blink=None, breath=((.4, .3), (.9, .3), (1.5, 0)), head=.02, turn=.10, tilt=-.04),
    "sleepy": How(2.2, stares=0, blink=.55, slow=2.6, breath=((.5, .7), (.8, .6), (1.4, -.3), (1.8, 0)), way="slow", chest=-.05, head=-.07, up=-.04),
    "determined": How(1.1, stares=1.0, blink=.35, breath=((.45, .9), (.7, .85), (1.3, 0)), chest=.055, head=-.05, up=-.02),
    "excited": How(.7, flash=.7, stares=.3, blink=None, breath=((.4, 1.0), (.8, .8), (1.8, 0)), way="quick", ways=.4, chest=.06, head=.06, up=.10, ebbs=0.25),
    "tender": How(1.5, blink=.45, slow=1.5, breath=((.4, .5), (.7, .45), (1.4, 0)), way="slow", ways=.5, chest=-.02, head=-.02, tilt=.09),
    "proud": How(1.6, blink=.3, slow=1.4, breath=((.6, .9), (1.0, .7), (1.6, 0)), chest=.11, head=.07, fore=-.06),
    "mischievous": How(1.0, stares=.4, blink=None, head=-.06, tilt=.07, up=.05),
    "winking": How(.5, stares=.2, blink=None, breath=((.4, .3), (1.2, 0)), tilt=.07),
    "shy": How(1.4, blink=.35, slow=1.2, breath=((.35, .4), (.8, .35), (1.4, 0)), head=-.12, tilt=.06, up=.07, fore=.05, drops=.7),
    "bored": How(1.8, stares=0, blink=.5, slow=2.0, breath=((.35, .4), (1.0, -.5), (1.4, 0)), way="slow", ways=.5, chest=-.06, head=-.04, tilt=.08, up=-.04),
    "confused": How(1.1, flash=.2, stares=.9, blink=.6, head=.01, tilt=.10, turn=-.03),
    "worried": How(1.2, flash=.35, stares=.9, blink=.60, breath=((.35, .6), (1.0, .6), (1.7, 0)), way="shallow", ways=.7, swallows=.35, chest=-.02, head=-.03, up=.06),
    "sulking": How(1.4, blink=.4, slow=1.4, breath=((.35, .5), (.6, .4), (1.0, -.4), (1.4, 0)), chest=-.05, head=-.10, turn=.10, up=.06, fore=.08),
    "disgusted": How(.75, stares=.4, blink=.6, breath=((.4, -.3), (1.4, -.2), (2.2, 0)), chest=.03, head=.06, turn=.12, up=.05, ebbs=0.35),
    "in pain": How(.40, stares=0, blink=None, breath=((.6, .9), (2.4, .8), (3.6, 0)), way="quick", ways=.5, trembles=.3, chest=-.10, head=-.10, up=.16, fore=.06, ebbs=0.3),
    "crying": How(1.9, flash=.15, stares=.4, blink=None, breath=((.3, .7), (.6, .5), (1.0, 0)), way="quick", ways=.4, swallows=.5, trembles=1.0, sobs=1.0, chest=-.12, head=-.16, up=.08, fore=.10, ebbs=0.15),
    "amazed": How(.75, flash=.9, stares=1.3, blink=.9, breath=((.5, .9), (1.3, .8), (2.4, 0)), chest=.04, head=.05, ebbs=0.45),
    "curious": How(.9, flash=.3, stares=.6, blink=None, breath=((.4, .4), (1.2, 0)), chest=-.03, head=.01, tilt=.08),
    "thinking": How(1.3, stares=.2, blink=.3, breath=((.4, .35), (.9, .3), (1.5, 0)), head=-.03, tilt=.05),
    "doubtful": How(1.2, stares=.8, blink=.35, breath=((.4, .3), (.8, .3), (1.4, -.1), (1.8, 0)), chest=.02, head=.02, tilt=-.08, turn=.05),
    "hopeful": How(1.2, flash=.4, stares=.7, blink=.65, breath=((.4, .8), (1.0, .8), (1.8, 0)), way="shallow", ways=.4, chest=.045, head=.05, up=.03),
    "awed": How(1.3, flash=.6, stares=1.5, blink=.85, slow=1.5, breath=((.5, .8), (1.2, .8), (2.0, 0)), way="slow", ways=.6, chest=.03, head=.07, ebbs=0.2),
    "moved": How(1.9, flash=.25, stares=.8, blink=.55, slow=1.7, breath=((.3, .7), (.8, .75), (1.4, 0)), way="shallow", ways=.6, swallows=.9, trembles=.5, chest=.01, head=-.02, tilt=.06, up=.03),
    "relieved": How(1.8, stares=.3, blink=.30, slow=2.4, breath=((.22, .9), (.36, .9), (.85, -.7), (1.3, 0)), way="slow", ways=.5, chest=-.05, head=-.04, up=-.09, ebbs=0.2),
    # Not there: eyes that rest on nothing, and a face that nothing moves. Whoever comes back from it finds the thing again.
    "dazed": How(1.6, stares=0, blink=.3, slow=2.0, breath=((.4, .1), (1.0, 0)), way="slow", ways=.7, chest=-.03, head=-.02, far=1.0, ebbs=0.0),
}
#: What of a mouth's shapes opens it: a smile that comes to one is there before it opens.
OPENS = {"grin": .75, "laugh": .85}
#: Eyes that are glad come before the mouth.
GLAD = frozenset(("smile", "glad"))
#: How much later than the other side one brow comes, and one corner of a mouth, in seconds; and by how much of a smile that corner is behind.
LATE, CORNER = .05, .16
#: How a swallow goes, from the moment it is said: `(control, ((seconds, how much), ...))`. The lips close and roll in, the chin comes up under them and the lids come down; then
#: the head goes up a little over the throat and back.
SWALLOW = (*((("face", "mouthPress" + s), ((0, 0), (.14, .55), (.42, .45), (.68, 0))) for s in ("Left", "Right")), (("face", "mouthRollLower"), ((0, 0), (.16, .40), (.40, .35), (.64, 0))),
           (("face", "mouthRollUpper"), ((0, 0), (.16, .25), (.40, .20), (.64, 0))), (("face", "mouthShrugLower"), ((.06, 0), (.24, .75), (.42, .55), (.74, 0))),
           (("face", "jawOpen"), ((.42, 0), (.62, .035), (.95, 0))), (("face", "blink"), ((.05, 0), (.22, .32), (.42, .28), (.62, 0))),
           (("head", "nod"), ((.05, 0), (.22, -.030), (.46, .026), (.90, 0))), (("face", "breath"), ((0, 0), (.20, .12), (.50, .10), (.90, -.10), (1.3, 0))))
#: Of which feature what comes and goes with a feeling is, by its control: a later word for that feature ends it, and another feeling or a whole face all of it. How long that takes, in seconds.
COMES = {**{c: "mouth" for c, _ in SWALLOW}, ("face", "mouthSmileLeft"): "mouth", ("face", "mouthSmileRight"): "mouth", ("face", "blink"): "eyes", ("face", "look y"): "eyes", ("stares",): "eyes", ("face", "breath"): None}
ENDS = .16
#: What is of an author's own word and not of a feeling.
SAID = "said"
#: How soon, after its face is there, a trembling fades to so much of it, in seconds; and laughter.
FADES = {"trembles": ((1.6, .8), (4.0, .3)), "laughs": ((1.1, .9), (2.2, .3), (4.0, .12)), "sobs": ((3.0, .8), (7.0, .4))}
#: A breath of `rig.breath` in what a chest has as full.
FULL = .45


class Over(Way):
    """A way that is told though it goes nowhere: what an act before left on its way ends by it."""

    lifts = True


class Felt(NamedTuple):
    """What comes of the feelings of an act: poses of its features at their seconds, `{t: {control: value}}`; when the way to each begins, `{(t, control): seconds}`; and the ways of what is added."""

    keys: dict
    begins: dict
    ways: dict


def told(name: str, v, controls: Mapping, number: Callable) -> dict:
    """The controls of what a pose says by `feels`, `hides`, `swallows` and `trembles`."""
    if name != FEELS:
        return {(FEELS, (name,)): number(name, v)}
    says = {"calm": 1.0} if v is None else {v: 1.0} if isinstance(v, str) else v
    if not isinstance(says, Mapping) or not says:
        raise TypeError(f"{FEELS!r}: a pose says one of the face's expressions, or several by how much of each, `{{'worried': .6, 'hopeful': .4}}`, not {v!r}")
    if odd := next((n for n in says if n not in controls), None):
        raise KeyError(f"{FEELS!r}: a face has no {odd!r}: it feels {', '.join(controls)}")
    return {(FEELS, ("it", n)): number(FEELS, much) for n, much in says.items()}


def how(mix: Mapping[str, float]) -> How:
    """How one comes to several at once: as to each, by its share; what the body does, by how much there is of it."""
    some = {n: w for n, w in mix.items() if w > 0} or {"calm": 1.0}
    total = sum(some.values())
    if len(some) == 1:
        (n, w), = some.items()
        out = HOW.get(n, How())
    else:
        them = [(HOW.get(n, How()), w / total) for n, w in some.items()]
        main = max(them, key=lambda h: h[1])[0]
        out = replace(main, **{f.name: sum(getattr(h, f.name) * w for h, w in them) for f in fields(How) if f.name not in ("breath", "way", "blink")})
    much = min(total, 1.5)
    return replace(out, breath=tuple((u, v * math.sqrt(much)) for u, v in out.breath), **{k: getattr(out, k) * much for k in ("flash", "ways", "swallows", "trembles", "laughs", "sobs", "chest", "head", "tilt", "turn", "up", "fore", "drops", "far")})


def says_any(says) -> bool:
    return any(c[0] == FEELS or breath.is_once(c) for c in says)


#: The features of a face: a pose that says all of them has another face on.
FACE = ("left eye", "right eye", "left brow", "right brow", "mouth")
_PACE = breath.RATE, breath.MUCH
#: Whether it is by a feeling that it breathes as it does, and not by a word of its own.
BREATHES = FELT, ("breathes",)


def _anew(says: Mapping, parts=FACE) -> bool:
    """Whether a pose puts on a whole face, by which what was felt before is over."""
    return {c[0] for c in says if isinstance(c[1], tuple) and c[1][0] == "drawing"} >= set(parts)


def _feels(says: Mapping) -> bool:
    """Whether a figure that is told so is in the middle of a feeling: a word for what trembles alone is none."""
    return any(c[0] == FELT and v and c[1] not in (("trembles",), ("breathes",)) for c, v in says.items())


def over(says: Mapping, had: Mapping) -> dict:
    """What ends for a figure that was told `had` and is now set in a pose with another whole face on."""
    by_it = had.get(BREATHES, 0.0) > .5
    if by_it and any(c in _PACE for c in says):
        by_it, says = False, {**says, BREATHES: 0.0}
    if says_any(says) or not _feels(had) or not _anew(says):
        return dict(says)
    return dict.fromkeys((c for c in had if c[0] == FELT), 0.0) | (dict.fromkeys(_PACE, 1.0) if by_it else {}) | dict(says)


def _taken(says: dict) -> tuple:
    """Takes out of what a pose says what it says of feelings: `(which, what beside them, breaths of a moment)`."""
    mine = {c: says.pop(c) for c in [c for c in says if c[0] == FEELS or breath.is_once(c)]}
    mix = {c[1][1]: v for c, v in mine.items() if c[0] == FEELS and c[1][0] == "it"}
    return mix, {c[1][0]: v for c, v in mine.items() if c[0] == FEELS and c[1][0] != "it"}, {c[1][1]: v for c, v in mine.items() if c[0] == breath.BREATH}


def _body(h: How) -> dict:
    """What is added to a body for as long as it feels so."""
    return {("chest", "nod"): h.chest, ("head", "nod"): h.head, ("head", "tilt"): h.tilt, ("head", "turn"): h.turn, ("shoulders", "up"): h.up, ("shoulders", "forward"): h.fore, ("eyes", "far"): h.far}


def _breathes(h: How) -> dict:
    rate, much = breath.WAYS[h.way]
    return {breath.RATE: 1 + h.ways * (rate - 1), breath.MUCH: 1 + h.ways * (much - 1)}


def _hidden(mouth: dict, old: dict, hides: float) -> dict:
    """A mouth that is not to show it: pressed, with some of what was on it before."""
    if hides <= 0:
        return mouth
    h = min(hides, 1.0)
    out = {d: v * (1 - .8 * h) for d, v in mouth.items()}
    for d, v in old.items():
        out[d] = max(out.get(d, 0.0), .35 * h * v)
    out["press"] = out.get("press", 0.0) + .45 * h
    return out


def stood(says: Mapping, pose: Callable) -> dict:
    """A pose as it is once what it feels is all there: what a figure is told that is set in it or begins so."""
    if not says_any(says):
        return dict(says)
    says = dict(says)
    mix, more, _ = _taken(says)
    if not mix:
        return says | ({(FELT, ("trembles",)): more["trembles"]} if "trembles" in more else {})
    h = how(mix)
    face = {c: v for c, v in pose({"face": mix}).items()}
    if more.get("hides"):
        face |= pose({"mouth": _hidden(_weights(face, "mouth"), {}, more["hides"])})
    return face | _breathes(h) | {BREATHES: float(not any(c in _PACE for c in says))} | says | {(FELT, c): v for c, v in _body(h).items() if v} | {(FELT, ("trembles",)): more.get("trembles", .3 * h.trembles + .3 * more.get("hides", 0.0) * h.trembles)}


def _weights(says: Mapping, part: str) -> dict:
    """The shapes of a feature with how much there is of each, but for the first, which has the rest."""
    return {c[1][1]: v for c, v in says.items() if c[0] == part and isinstance(c[1], tuple) and c[1][0] == "drawing" and v and c[1][1] != "rest"}


def _way(points) -> Way:
    """A way through points at their seconds, that stands before the first and after the last."""
    out = []
    for t, v in sorted(points, key=lambda p: p[0]):
        t = max(t, 0.0)
        out.append((max(t, out[-1][0] + 1e-3) if out else t, v))
    x, y = (np.array(v, float) for v in zip(*out))
    return Way(x, y, _slopes(x, y))


def total(ways: list) -> Way:
    """Several ways at once."""
    if len(ways) == 1:
        return ways[0]
    x = np.unique(np.concatenate([w.times for w in ways]))
    y, m = np.zeros(len(x)), np.zeros(len(x))
    for w in ways:
        y, m = y + w(x), m + _pace(w, x)
    return Way(x, y, m)


def _pace(w: Way, t):
    """How fast a way goes at a moment."""
    x, y, m = w.times, w.values, w.slopes
    if len(x) == 1:
        return 0.0 * t
    i = np.clip(np.searchsorted(x, t, "right") - 1, 0, len(x) - 2)
    h = x[i + 1] - x[i]
    v = (t - x[i]) / h
    out = 6 * v * (1 - v) * (y[i + 1] - y[i]) / h + m[i] * (1 - v) * (1 - 3 * v) + m[i + 1] * v * (3 * v - 2)
    return np.where((t < x[0]) | (t > x[-1]), 0.0, out)


def _let_go(plain: Mapping[float, dict], begins: Mapping, start: Mapping) -> Felt | None:
    """Of an act that says nothing of feelings: what an act before it left on its way, a swallow, a blink, is over as this one says how that feature is."""
    ways = {}
    for t in sorted(plain):
        of = _features(plain[t])
        for control in [c for c, part in COMES.items() if part in of and (FELT, c) in start and (FELT, c) not in ways]:
            since, v = _since(t, begins), start[FELT, control]
            w = _way([(0.0, v), (since, v), (since + ENDS, v)])
            ways[FELT, control] = Over(w.times, w.values, w.slopes)
    return Felt({}, {}, ways) if ways else None


def _features(says: Mapping) -> set:
    """Of which features, by `COMES`, a pose says how they are."""
    return {"mouth" if c[0] == "mouth" else "eyes" for c in says if isinstance(c[1], tuple) and c[1][0] == "drawing" and (c[0] == "mouth" or c[0].endswith("eye"))}


def _since(t: float, begins: Mapping) -> float:
    """From when on what a pose says at `t` is on its way."""
    return begins[t] if t in begins else max(t - .3, 0.0)


def spelled(plain: Mapping[float, dict], begins: Mapping, start: Mapping, pose: Callable, parts: Mapping[str, float], seed: int = 0, seconds: float = math.inf) -> Felt | None:
    """What the poses of an act say of feelings, as poses of its features and as ways of what is added to the rest; it is taken out of `plain`, as is what they say of those
    features, for that goes through the same act. `begins`: of a pose that is said as a pair, when it begins. `pose`: what a pose says, as controls. `parts`: the features, by how much
    later than its moment an act has each there. None where nothing is felt."""
    feels_ = _feels(start)
    breathes = start.get(BREATHES, 0.0) > .5
    if not any(says_any(says) or feels_ and _anew(says, parts) or breathes and any(c in _PACE for c in says) for says in plain.values()):
        return _let_go(plain, begins, start)
    side, other = ("Left", "Right") if seed % 2 else ("Right", "Left")
    now = {c: v for c, v in start.items() if c[0] in parts and isinstance(c[1], tuple) and c[1][0] == "drawing"}
    body = {c[1]: v for c, v in start.items() if c[0] == FELT and v}
    steps: dict = {c: [(0.0, v)] for c, v in body.items()}  # of what is added, for as long as it is
    once: dict = {}  # and what comes and goes
    let_go: dict = {}  # until when what an act before had come and go may do so
    keys: dict = {}
    out_begins: dict = {}
    moments = sorted(plain)
    said = {t: _taken(plain[t]) for t in moments}
    felt: dict = {}  # what it feels since the last word for it
    leaves = lambda t: begins.get(t, t)  # noqa: E731
    changes = [leaves(t) for t in moments if said[t][0]]

    def pulse(control, points, part=None):
        """Something that comes and goes; `part`: of which feature it is, whose own word ends it."""
        once.setdefault(control, []).append((_way(points), part))

    def ends(t, parts=None):
        """What comes and goes is over from then on, all of it that a feeling has, or that of these features: something else is said."""
        for control, them in once.items():
            for i, (w, part) in enumerate(them):
                if part != SAID and (parts is None or part in parts) and w.times[-1] > t:
                    them[i] = _way([*((u, v) for u, v in zip(w.times, w.values) if u < t), (t, float(w(t)) if w.times[0] < t else 0.0), (t + ENDS, 0.0)]), part
        for control in [c for c, part in COMES.items() if (FELT, c) in start and c not in let_go and (parts is None or part in parts)]:  # and what an act before this one has left on its way
            let_go[control] = _way([(t, 0.0), (t + ENDS, 0.0)])

    def goes(control, points):
        """What is added goes from what it is to these, one after the other."""
        t0 = points[0][0]
        row = steps.setdefault(control, [(0.0, 0.0)])
        v = float(_way(row)(max(t0, 0.0)))
        row[:] = [p for p in row if p[0] < t0 - 1e-3] + [(max(t0, 0.0), v), *points[1:]]

    def by_itself(t, v):
        """From then on it breathes by a feeling, or no longer."""
        if t > 0 or BREATHES[1] in steps:
            goes(BREATHES[1], [(max(t, 0.0), None), (max(t, 0.0) + .01, v)])
        else:
            steps[BREATHES[1]] = [(0.0, v)]

    def swallow(t, much):
        for control, points in SWALLOW:
            pulse(control, [(t + s, v * much) for s, v in points], "mouth")

    for t in moments:
        mix, more, breaths = said[t]
        mine = {c: plain[t].pop(c) for c in [c for c in plain[t] if c[0] in parts and isinstance(c[1], tuple) and c[1][0] == "drawing"]}
        for name, much in breaths.items():
            first, *_ = its = breath.ONCE[name]
            since = max(t, .5 * (first.at - first.begins) - first.at)  # one that is said as the act begins has its time to breathe in
            pulse(("face", "breath"), [(max(since + first.begins, 0.0), 0.0), *((since + k.at, FULL * much * k.full) for k in its)], SAID)
        if not mix:
            if breathes and any(c in _PACE for c in plain[t]) and not plain[t].get(BREATHES):
                breathes = False
                by_itself(leaves(t), 0.0)
            if mine:
                keys.setdefault(t, {}).update(mine)
                for c in mine:
                    if t in begins:
                        out_begins[t, c] = begins[t]
                now |= mine
                anew = feels_ and _anew(mine, parts)
                ends(_since(t, begins), None if anew else _features(mine))
                if anew:  # a whole face put on: what was felt before is over, but for what a pose that was kept says of it itself
                    kept = {c[1]: plain[t].pop(c) for c in [c for c in plain[t] if c[0] == FELT]}
                    for control in dict.fromkeys(c for c in (*steps, *kept) if c != BREATHES[1]):
                        goes(control, [(max(leaves(t) - .4, 0.0), None), (t + .3, kept.get(control, 0.0))])
                    if breathes and not kept.get(BREATHES[1]):
                        plain[t] |= {c: 1.0 for c in _PACE if c not in plain[t]}
                        by_itself(t, 0.0)
                        breathes = False
                    feels_, felt = any(kept.values()), {}
            if more.get("swallows"):
                swallow(leaves(t), more["swallows"])
            if "trembles" in more:
                goes(("trembles",), [(max(leaves(t) - .2, 0.0), None), (max(t, .1), more["trembles"])])
            continue
        h, hides = how(mix), min(max(more.get("hides", 0.0), 0.0), 1.0)
        if mix == felt:  # nothing strikes it: more of what it feels already shows, or less
            h = replace(h, flash=0.0, stares=0.0, takes=.6 * h.takes)
        felt = mix
        feels_, breathes = True, not any(c[0] == breath.BREATH for c in plain[t])
        by_itself(leaves(t), float(breathes))
        face = dict(pose({"face": mix}))
        for control in [c for c in face if c[0] not in parts or not isinstance(c[1], tuple) or c[1][0] != "drawing"]:  # numbers of the face that its expressions raise
            plain[t].setdefault(control, face.pop(control))
        face |= mine
        if t <= 0 and t not in begins:  # as it begins it feels so already
            if hides:
                face |= pose({"mouth": _hidden(_weights(face, "mouth"), {}, hides)})
            keys.setdefault(0.0, {}).update(face)
            now = face
            for control, v in _body(h).items():
                if v or control in steps:
                    steps[control] = [(0.0, v)]
            steps[("trembles",)] = [(0.0, more.get("trembles", .3 * h.trembles))]
            steps |= {(k,): [(0.0, 0.0)] for k in ("laughs", "sobs") if (k,) in steps}
            ends(0.0)
            plain[t] |= {c: v for c, v in _breathes(h).items() if c not in plain[t]}
            continue
        t0 = leaves(t)
        T = t - t0 if t > t0 else h.takes
        until = min((c for c in changes if c > t0 + 1e-6), default=math.inf)
        ends(t0)

        def at(part, u, values, since, own=0.0, begins=None):
            """A pose of one feature so far into it, whose way begins at another moment of it, both as shares; `own`, seconds later, and `begins` of its beginning."""
            stops = min([until, *(leaves(s) for s in moments if s > t and any(c[0] == part for c in plain[s]))])  # from then on it is somebody else's  # noqa: B023
            begins_, there = t0 + since * T + (own if begins is None else begins), t0 + u * T + own  # noqa: B023
            if begins_ > stops - .06:
                return
            there = min(there, stops) if there - begins_ > .12 else there
            late = parts[part]
            s = max(there - late, 1e-3)
            for c, v in values.items():
                keys.setdefault(s, {})[c] = v
                out_begins[s, c] = max(begins_ - late, 0.0)

        shapes = lambda part, weights: {c: v for c, v in pose({part: weights or "rest"}).items() if c[0] == part}  # noqa: E731
        strikes = min(.13 / T, .25)
        for part in parts:
            to = {c: v for c, v in face.items() if c[0] == part}
            new, old = _weights(to, part), _weights(now, part)
            if part.endswith("eye"):
                glad = sum(new.get(n, 0.0) for n in GLAD) > sum(old.get(n, 0.0) for n in GLAD) + .1
                since = .05
                if h.flash > .02:
                    at(part, strikes, shapes(part, {n: v * .35 for n, v in old.items()} | {"wide": max(.35 * old.get("wide", 0.0), .75 * h.flash)}), 0.0)
                    since = strikes + min(.12 / T, .1)
                at(part, max(.40 if glad else .62, since + .2), to, since if glad or h.flash > .02 else .15)
            elif part.endswith("brow"):
                at(part, .52, to, .07, own=LATE if part.startswith(other.lower()) else 0.0)
            else:
                lost = sum(max(v - new.get(n, 0.0), 0.0) for n, v in old.items())
                if hides:
                    to = shown = shapes(part, _hidden(new, old, hides))
                if lost > .2:  # what was on it goes out first, and nothing is on it for a moment
                    at(part, .50, shapes(part, {n: max(min(v, new.get(n, 0.0)), (.12 + .6 * hides) * v) for n, v in old.items()}), .10)
                    at(part, 1.0, to, .52)
                    if old.get("smile", 0) + old.get("grin", 0) + old.get("laugh", 0) > .25:  # one corner after the other
                        much = CORNER * min(lost, 1.0)
                        pulse(("face", f"mouthSmile{other}"), [(t0 + .12 * T, 0), (t0 + .36 * T, much), (t0 + .60 * T, 0)], "mouth")
                        pulse(("face", f"mouthSmile{side}"), [(t0 + .10 * T, 0), (t0 + .28 * T, -.6 * much), (t0 + .52 * T, 0)], "mouth")
                else:
                    if not hides and (opens := sum(w * new.get(n, 0.0) for n, w in OPENS.items())) > .2:
                        at(part, .50, shapes(part, {**{n: .6 * v for n, v in new.items() if n not in OPENS}, "smile": max(opens, new.get("smile", 0.0))}), .12)
                    at(part, 1.0, to, .16)
                    if new.get("smile", 0) + new.get("grin", 0) + new.get("laugh", 0) > .25 and not lost > .2:
                        pulse(("face", f"mouthSmile{side}"), [(t0 + .16 * T, 0), (t0 + .48 * T, CORNER), (t0 + .85 * T, 0)], "mouth")
        face |= {c: v for c, v in shown.items() if c[0] == "mouth"} if hides else {}
        if h.ebbs > .02:
            for part, much, since, there in (("mouth", 1.0, .7, 2.4), *((p, .5, 1.0, 2.6) for p in parts if p.endswith("eye")), *((p, .4, 1.2, 3.0) for p in parts if p.endswith("brow"))):
                if part in parts and not any(c[0] == part for c in mine):
                    left = shapes(part, {n: v * (1 - much * h.ebbs) for n, v in _weights(face, part).items()})
                    at(part, 1.0, left, 1.0, own=there, begins=since)
                    face |= left
        now = {**now, **face}
        # The lids close on it, and the eyes stay where they are till then.
        if h.blink is not None and (b := t0 + h.blink * T) < until - .2:
            pulse(("face", "blink"), [(b - .075 * h.slow, 0), (b, 1), (b + .035 * h.slow ** 2, 1), (b + .035 * h.slow ** 2 + .17 * h.slow, 0)], "eyes")
        if h.stares > 0 or h.blink is not None:
            lasts = min(t0 + max(h.stares * T, .25, h.blink * T + .35 if h.blink is not None else 0.0), until)
            pulse(("stares",), [(t0 - .05, 0), (t0 + .04, 1), (lasts, 1), (lasts + .5, 0)], "eyes")
        if h.drops > .02:
            pulse(("face", "look y"), [(t0 + .56 * T, 0), (t0 + .56 * T + .07, -h.drops), (t0 + 1.05 * T, -.8 * h.drops), (t0 + 1.05 * T + .08, 0)], "eyes")
        # The breath, and what the body does.
        pulse(("face", "breath"), [(t0 + .05 * T, 0.0), *((t0 + u * T, v) for u, v in h.breath)])
        for c, v in _breathes(h).items():
            if not any(k[0] == breath.BREATH for k in plain[t]):
                s = t0 + .4 * T
                if any(t < u <= s and (any(k in _PACE for k in plain[u]) or said[u][0] or _anew(plain[u], parts)) for u in moments):
                    continue  # something else is said of it before it has come to that
                keys.setdefault(s, {})[c] = v
                out_begins[s, c] = max(t0, 0.0)
        for control, v in _body(h).items():
            if v or control in steps:
                part = control[0]
                since, there = (h.blink or .3, (h.blink or .3) + .08 / T) if control == ("eyes", "far") else {"head": (.10, .85), "chest": (.16, 1.05)}.get(part, (.08, .80))
                goes(control, [(t0 + since * T, None), (t0 + max(there * T, .3), v)])
        gone = t0 + T
        for k in ("trembles", "laughs", "sobs"):
            much = getattr(h, k)
            if k == "trembles":
                much = more.get(k, much * (1 + .8 * hides))
            if much or (k,) in steps:
                goes((k,), [(t0 + (.45 if k != "laughs" else .30) * T, None), (gone if k != "laughs" else t0 + .55 * T, much), *((gone + s, much if k == "trembles" and k in more else much * w) for s, w in FADES[k])])
        if (much := more.get("swallows", 0.0 if any(c[0] == "mouth" for c in mine) else max(h.swallows, .6 * hides * (h.swallows > 0)))) > .05 and gone + .1 < until:
            swallow(gone + .12, much)
    if any(c in _PACE for says in keys.values() for c in says):  # how it breathes by a feeling and how it is told to otherwise are one way
        for t in moments:
            for c in [c for c in _PACE if c in plain[t]]:
                keys.setdefault(t, {})[c] = plain[t].pop(c)
                if t in begins:
                    out_begins[t, c] = begins[t]
    ways = {}
    for control in dict.fromkeys([*steps, *once, *let_go]):
        w = total([*([_way(steps[control])] if control in steps else ()), *(w for w, _ in once.get(control, ())), *([let_go[control]] if control in let_go else ())])
        ways[FELT, control] = Over(w.times, w.values, w.slopes) if control in let_go else w
    return Felt(keys, out_begins, ways)


def given(told: dict, t=None, seed: int = 0) -> None:
    """Puts what is felt into what a figure is told, `told`: numbers, arrays or expressions by control. `t`: the second, for what trembles and shakes; none of that without it."""
    felt = {c[1]: told.pop(c) for c in [c for c in told if c[0] == FELT]}
    if not felt:
        return
    add = lambda c, v: told.__setitem__(c, told.get(c, 0.0) + v)  # noqa: E731
    shaking = {k: felt.pop((k,), None) for k in ("trembles", "laughs", "sobs", "stares", "breathes")}
    if t is not None:
        wave = lambda f, k: np.sin(2 * math.pi * f * t + 1.7 * k + seed)  # noqa: E731
        if (a := shaking["trembles"]) is not None:
            comes = .62 + .38 * looks.sway(t, seed + 83, 3.0)  # never evenly
            lip = .6 * wave(5.7, 0) + .4 * wave(8.3, 1)
            add(("face", ("number", "mouthShrugLower")), a * comes * (.32 + .30 * lip))
            for s, k in (("Left", 2), ("Right", 3)):
                add(("face", ("number", "mouthFrown" + s)), a * comes * (.10 + .10 * wave(6.4, k)))
                add(("face", ("number", "eyeSquint" + s)), a * comes * .07 * (1 + wave(4.3, k)))
            add(("face", ("number", "breath")), a * .10 * wave(5.1, 4) * comes)
        for k, beat, (chest, head, up, full, jaw) in (("laughs", 4.7, (-.035, -.022, .07, .55, .10)), ("sobs", 2.7, (-.040, -.030, .10, .60, .05))):
            if (a := shaking[k]) is not None:
                bout = .55 + .45 * np.tanh(3 * looks.sway(t, seed + 89, 2.2))
                much = a * bout * (.5 + .5 * wave(beat, 0))
                for c, v in ((("chest", "nod"), chest), (("head", "nod"), head), (("left shoulder", "up"), up), (("right shoulder", "up"), up), (("face", ("number", "breath")), full), (("face", ("number", "jawOpen")), jaw)):
                    add(c, v * much)
    if (still := shaking["stares"]) is not None:
        for c in [c for c in told if c[0] == "gaze" and isinstance(c[1], tuple) and c[1][0] in ("dart", "sway")]:
            told[c] = told[c] * (1.0 - (.9 if c[1][0] == "dart" else .6) * still)
    for (part, *k), v in felt.items():
        k = k[0]
        if part == "face" and k == "blink":
            c = ("face", ("number", "blink"))
            told[c] = 1.0 - (1.0 - told.get(c, 0.0)) * (1.0 - v)
        elif part == "face":
            add(("face", ("number", k)), v)
        elif part == "shoulders":
            for s in ("left", "right"):
                add((f"{s} shoulder", k), v)
        elif part == "eyes":
            add(("gaze", (k,)), v)
        else:
            add((part, k), v)


__all__ = ["FEELS", "FELT", "Felt", "HOW", "How", "given", "how", "over", "says_any", "spelled", "stood", "told"]
