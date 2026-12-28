"""A figure that says a line, and one that hears it.

    line = self.narrate("news", "It's from my brother. He's coming home!", **VOICE)
    self.play(line, P.Says(girl, line), P.Hears(boy, line), P.Act(girl, {line.cue("brother"): {"gaze": boy, "mouth": "smile"}}))

`narration/sounds.py` has the line's sounds, each with its time and how loud it is. A sound is a shape of the mouth (`SHAPES`, by the figure's own words for
one), and how strongly it holds each part of it: "m" shuts the lips whatever is beside it and leaves their width to its neighbours, "oo" rounds them
long before it is heard, "k" takes what is there. So at each moment a part of the mouth is where the sounds round about it draw it, each by its hold and
how near it is: fast speech opens the jaw less by itself, and no sound is a pose that is gone to and left.

The line is in the body too. Who speaks breathes in before a phrase, leans on its weightiest words with head and brows, and blinks as a phrase ends; who
hears it holds stiller, and blinks when a phrase is over. What the words mean to either is the poses', which this goes on top of.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Mapping, Sequence

import numpy as np

from palladion import expr as X
from palladion.rate import linear
from palladion.timeline.animation import Animation, Change

#: The parts of a mouth, by its controls; any other of a figure's goes with all of the shape.
PARTS = {"jaw": ("jawOpen", "jawForward"), "width": ("mouthStretch", "mouthNarrow", "mouthPucker", "mouthFunnel", "mouthSmile", "mouthDimple"),
         "seal": ("mouthPress", "mouthClose", "mouthRollUpper", "mouthRollLower")}
_PART = {n: k for k, part in PARTS.items() for n in part}
#: How long before and after a sound each part is still drawn by it, in seconds.
REACH = {"jaw": (.050, .060), "width": (.095, .070), "seal": (.024, .026), "lips": (.045, .050)}
#: How much before it is heard a sound is seen.
LEAD = .030

#: Each sound's shape, and its hold on jaw, width, lips and seal.
SHAPES: dict[str, tuple[dict, tuple]] = {
    "-": ({}, (.45, .35, .5, .5)),
    "AA": ({"ah": 1.0}, (3.2, .7, 1.0, 1.0)), "AE": ({"eh": .75, "ah": .45}, (3.0, .9, 1.0, 1.0)), "AH": ({"uh": 1.0}, (2.2, .3, .8, 1.0)), "AO": ({"aw": 1.0}, (2.8, 1.6, 1.0, 1.0)),
    "EH": ({"eh": 1.0}, (2.8, .8, 1.0, 1.0)), "ER": ({"er": 1.0}, (2.0, 1.1, .8, 1.0)), "IH": ({"ee": .5, "eh": .4}, (1.5, .7, .9, 1.0)), "IY": ({"ee": 1.0}, (1.5, 1.3, 1.0, 1.0)),
    "UH": ({"oo": .5, "uh": .5}, (1.0, 1.1, .8, 1.0)), "UW": ({"oo": 1.0}, (1.3, 2.0, 1.0, 1.0)), "UE": ({"oo": .9}, (1.3, 2.0, 1.0, 1.0)),
    **dict.fromkeys(("M", "B", "P"), ({"mm": 1.0}, (24.0, .15, 6.0, 14.0))), **dict.fromkeys(("F", "V"), ({"ff": 1.0}, (1.8, .25, 3.0, 8.0))),
    **dict.fromkeys(("S", "Z"), ({"ss": 1.0}, (2.2, .45, 1.0, 1.0))), **dict.fromkeys(("T", "D", "N"), ({"ss": .5, "ll": .4}, (1.0, .15, .5, .8))),
    **dict.fromkeys(("SH", "ZH", "CH", "JH"), ({"sh": 1.0}, (2.2, 1.8, 1.2, 1.0))), **dict.fromkeys(("TH", "DH"), ({"th": 1.0}, (1.3, .25, 1.0, 1.0))),
    "L": ({"ll": 1.0}, (.8, .2, .6, .8)), "R": ({"er": .9}, (.8, 1.0, .5, .8)), "W": ({"oo": 1.0}, (1.3, 2.4, 1.0, 1.0)), "Y": ({"ee": .7}, (.9, .7, .5, .6)),
    **dict.fromkeys(("K", "G", "NG"), ({"kk": 1.0}, (.4, .1, .2, .5))), "HH": ({}, (.05, .03, .05, .1)),
}
#: Words that a voice leans on only to say something by it.
_LIGHT = frozenset("a an the of to in on at by as is am are was were be been it its he she they we you i me him her them us my your his our their and or but so if that this for from with not do does did "
                   "has have had can will would could it's he's she's i'm we're they're you're i'll don't isn't there".split())


@dataclass(frozen=True)
class Phrase:
    """What is said in one breath: from `start` to `end`, and in it `accents`, the moments that the voice leans on, each `(seconds, how much)`."""

    start: float
    end: float
    accents: tuple = ()


def phrases(sounds: Sequence, words: Sequence[str] = (), pause: float = .22) -> list[Phrase]:
    """A line's phrases, cut where the voice stops for `pause` seconds."""
    runs, run = [], []
    for s in sounds:
        if s.name != "-":
            run.append(s)
        elif s.end - s.start >= pause and run:
            runs.append(run)
            run = []
    runs += [run] if run else []
    out = []
    for run in runs:
        by_word: dict[int, list] = {}
        for s in run:
            if s.vowel:
                by_word.setdefault(s.word, []).append(s)
        said = []
        for k, vowels in by_word.items():
            v = max(vowels, key=lambda s: (s.stress == 1, s.loud * (s.end - s.start)))
            light = k < len(words) and "".join(c for c in words[k].lower() if c.isalpha() or c in "'’").replace("’", "'") in _LIGHT
            said.append((v.start, (v.loud ** 1.5 * (.35 + min(sum(s.end - s.start for s in vowels), .35) / .35)) * (.45 if light else 1.0)))
        most = max((a for _, a in said), default=1.0) or 1.0
        accents, last = [], -1.0
        for t, a in sorted(said, key=lambda w: -w[1]):  # the weightiest first, none of the others nearer to them than a beat
            if a > .62 * most and all(abs(t - u) > .45 for u, _ in accents):
                accents.append((t, a / most))
        out.append(Phrase(run[0].start, run[-1].end, tuple(sorted(accents))))
    return out


def _near(t, a, b, before, after):
    """1 from a to b, and beyond that less and less."""
    d = np.where(t < a, (a - t) / before, np.where(t > b, (t - b) / after, 0.0))
    return np.exp(-d * d)


def lips(sounds: Sequence, level, shapes: Mapping[str, Mapping[str, float]], t, push: float = 1.0) -> dict[str, np.ndarray]:
    """The mouth's controls at each moment of `t`, seconds of the voice, by the figure's own `shapes`; and "talk", how much of it is the line's.
    The jaw goes down as far as the voice is loud (`level`, `narration.sounds.RATE` times a second)."""
    from palladion.narration.sounds import RATE

    wide = np.exp(-.5 * (np.arange(-12, 13) / 4.0) ** 2)
    loud = np.interp(t + LEAD, np.arange(len(level)) / RATE, np.convolve(level, wide / wide.sum(), "same"), left=0.0, right=0.0)
    names = list(dict.fromkeys(n for s in sounds for shape in SHAPES[s.name][0] for n in shapes.get(shape, {})))
    over = {n: np.zeros(len(t)) for n in names}
    under = {k: np.full(len(t), 1e-3) for k in REACH}
    talk = np.zeros(len(t))
    for s in sounds:
        shape, hold = SHAPES[s.name]
        a, b = s.start - LEAD, s.end - LEAD
        if s.name == "-":
            a, b = a + min(.10, .4 * (b - a)), b - min(.12, .4 * (b - a))
        elif s.vowel:
            a, b = a + .25 * (b - a), b - .35 * (b - a)
        elif b - a < .045:
            a, b = (a + b) / 2 - .0225, (a + b) / 2 + .0225
        closes = s.name in ("M", "B", "P")  # the last word over what is beside it, and at once: lips that don't meet are what an eye misses first
        near = {k: h * _near(t, a, b, *(REACH["seal"] if closes and k != "width" else REACH[k])) for k, h in zip(("jaw", "width", "lips", "seal"), hold)}
        for k, v in near.items():
            under[k] += v
        far = (.42 + .62 * s.loud) * (1.08 if s.stress == 1 else .95) if s.vowel else .75 + .25 * min(s.loud, 1.0) if s.name not in ("M", "B", "P", "F", "V") else 1.0
        for word, share in shape.items():
            for n, v in shapes.get(word, {}).items():
                part = _PART.get(n, "lips")
                over[n] += near[part] * share * v * (.5 + .55 * loud if part == "jaw" else 1 + .4 * (far - 1) if part == "width" else far) * (push if part != "seal" else 1.0)
        if s.name != "-":
            talk = np.maximum(talk, _near(t, s.start - LEAD, s.end - LEAD, .12, .16))
    return {n: v / under[_PART.get(n, "lips")] for n, v in over.items()} | {"talk": talk}


def _pulse(t, at, up, down):
    """Up to 1 at a moment and back, without a corner."""
    u = np.where(t < at, (t - at) / up + 1, (at - t) / down + 1)
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


def _step(t, at, long):
    u = np.clip((t - at) / long, 0, 1)
    return u * u * u * (u * (6 * u - 15) + 10)


def _closes(t, at):
    """A blink that is shut at a moment."""
    return _pulse(t, at, .085, .22)


def speaker(told: Sequence[Phrase], t, seed: int, beats: float) -> dict[str, np.ndarray]:
    """What the line does in the body of who says it: `nod`, `turn`, `tilt` of the head in radians, `brow`, `blink`, `breath`; `beat`, how
    far a hand that it holds up in the air comes down with a word that counts; and `lids`, how far its own blinks are put off meanwhile."""
    rng = np.random.default_rng(seed + 31)
    out = {k: np.zeros(len(t)) for k in ("nod", "turn", "tilt", "brow", "blink", "breath", "beat", "lids")}
    at = (0.0, 0.0, 0.0)
    for i, p in enumerate(told):
        # A phrase is a thought: the head carries it a little otherwise than the one before.
        to = tuple(float(v) for v in rng.uniform(-1, 1, 3) * np.radians((2.6, 1.8, 1.0)) * beats)
        for k, a, b in zip(("turn", "tilt", "nod"), at, to):
            out[k] += (b - a) * _step(t, p.start - .18, .55)
        at = to
        before = p.start - (told[i - 1].end if i else p.start - 1.0)
        long = min(max(.8 * before, .15), .55)
        full = min(.35 + .16 * (p.end - p.start), 1.0) * min(before / .3, 1.0)
        out["breath"] += full * _step(t, p.start - long - .03, long) * (1 - _step(t, p.start, max(p.end - p.start, .4) + .3))
        out["nod"] += np.radians(1.3) * beats * full * _step(t, p.start - long - .03, long) * (1 - _step(t, p.start - .02, .3))
        top = max((a for _, a in p.accents), default=0.0)
        for when, a in p.accents:
            out["nod"] -= np.radians(3.0) * beats * a ** 2 * _pulse(t, when + .05, .20, .42)
            out["beat"] += beats * a ** 2 * (_pulse(t, when + .04, .15, .40) - .35 * _pulse(t, when - .16, .16, .14))  # up a little first
            if a == top:
                out["brow"] += .30 * beats * _pulse(t, when, .16, .55)
        if beats:
            out["blink"] = np.maximum(out["blink"], _closes(t, p.end + float(rng.uniform(.02, .14))))
            out["lids"] = np.maximum(out["lids"], _step(t, p.start - .3, .2) * (1 - (_step(t, p.end + .5, .3) if p is not told[-1] else _step(t, p.end + .25, .3))))
    for k, a in zip(("turn", "tilt", "nod"), at):  # and back where the poses have it
        out[k] -= a * _step(t, told[-1].end + .02 if told else 0.0, Spoken.AFTER - .05)
    return out


def hearer(told: Sequence[Phrase], t, seed: int, beats: float) -> dict[str, np.ndarray]:
    """What the line does in the body of who hears it, before any of it is understood."""
    rng = np.random.default_rng(seed + 57)
    out = {k: np.zeros(len(t)) for k in ("nod", "turn", "tilt", "brow", "blink", "calm", "lids")}
    lean = float(rng.choice((-1.0, 1.0)))
    for i, p in enumerate(told):
        last = p is told[-1]
        out["calm"] = np.maximum(out["calm"], _step(t, p.start + .1, .5) * (1 - (_step(t, p.end, Spoken.AFTER - .05) if last else _step(t, p.end + .35, .7))))
        if beats:
            shuts = p.end + float(rng.uniform(.12, .30))
            if not last:  # what it makes of the whole is the poses' to show, and lids that come down then would hide it
                out["blink"] = np.maximum(out["blink"], _closes(t, shuts))
            out["lids"] = np.maximum(out["lids"], _step(t, p.start, .2) * (1 - _step(t, p.end + (.25 if last else 1.0), .3)))
        goes = _step(t, p.start + .35, max(p.end - p.start, .8))
        out["tilt"] += np.radians(1.5) * lean * beats * goes / len(told)
        for when, a in p.accents:
            if a > .95:
                out["brow"] += .12 * beats * _pulse(t, when + .32, .18, max(min(.6, told[-1].end + Spoken.AFTER - .05 - when - .32), .15))
    if told:
        out["tilt"] *= 1 - _step(t, told[-1].end, Spoken.AFTER - .05)
    return out


class Spoken:
    """A line's track for one figure: `rows`, its channels at `RATE` moments a second from `BEFORE` seconds before the voice begins to `AFTER` seconds after
    its last sound, by when all of it has come to nothing; and their `names`."""

    RATE = 120
    BEFORE, AFTER = .6, .6

    def __init__(self, sounds, level, words, shapes, seed: int, *, push: float = 1.0, beats: float = 1.0, hears: bool = False):
        self.sounds, self.long = sounds, max((s.end for s in sounds if s.name != "-"), default=0.0)
        n = math.ceil((self.long + self.BEFORE + self.AFTER) * self.RATE) + 1
        t = np.arange(n) / self.RATE - self.BEFORE
        self.phrases = phrases(sounds, words)
        got = hearer(self.phrases, t, seed, beats) if hears else lips(sounds, level, shapes, t, push) | speaker(self.phrases, t, seed, beats)
        self.names = [k for k, v in got.items() if np.any(np.abs(v) > 1e-6)]
        self.rows = np.stack([got[k] for k in self.names], 1) if self.names else np.zeros((n, 0))
        self.rows[-1] = 0.0

    def at(self, t) -> dict:
        """Its channels at seconds of the voice, numbers for a plain question."""
        t = np.asarray(t, float) + self.BEFORE
        x = np.arange(len(self.rows)) / self.RATE
        return {n: np.interp(t, x, self.rows[:, i], left=0.0, right=0.0) for i, n in enumerate(self.names)}


class Says(Animation):
    """A figure says a line of the scene's voice: `self.play(line, P.Says(girl, line), P.Act(girl, {...}))`, with `line = self.narrate(...)`. It goes with the
    voice wherever that is played. Lips and jaw go by its sounds, and the body by its phrases, over what the poses say of both: a smile stays in what is
    said. `push`: how far the mouth goes, above 1 for one that speaks out, below for one that mumbles. `beats`: how much of it is in head, brows, breath
    and lids; 0 leaves these to the poses. `english=False` for a line in Latin letters that is written as it is spoken, if it isn't seen from the text.
    `ahead`: how many seconds before the voice it begins, for the breath that is drawn first: .5, in a play in which the voice waits so long."""

    _HEARS = False
    _COMES_BACK = True  # a line after it, and an act beside it, find the figure as if nothing had been said (`ScriptState._decide`)

    def __init__(self, figure, line, *, push: float = 1.0, beats: float = 1.0, ahead: float = 0.0, english: bool | None = None, key: str | None = None):
        from palladion.narration.narration import Narration

        word = type(self).__name__
        if not hasattr(figure, "_track"):
            raise TypeError(f"P.{word} is of a P.Figure, which has a head and a mouth to pose, not of a {type(figure).__name__}")
        if not isinstance(line, Narration):
            raise TypeError(f"P.{word}(figure, line): the line is a voice of the scene, `line = self.narrate(\"hello\", \"Hello!\", **VOICE)`, not {line!r}")
        self._line, self._figure = line, figure
        if not 0 <= ahead <= Spoken.BEFORE:
            raise ValueError(f"P.{word}(ahead=): from 0 to {Spoken.BEFORE} seconds before the voice, not {ahead!r}")
        self._ahead = float(ahead)
        self._track = figure._spoken(line, push=float(push), beats=float(beats), english=english, hears=self._HEARS)
        self._values = figure._track(self._HEARS, self._track.names)
        seconds = (len(self._track.rows) - 1) / Spoken.RATE - Spoken.BEFORE + self._ahead
        super().__init__(figure, run_time=seconds, rate_func=linear, key=key)
        self.suspend_mobject_updating = False
        self.at(line.start - self._ahead if ahead else line.start)

    def _handles(self) -> list:
        return [self.mobjects[0], *self._values]

    def _written(self) -> list:
        return list(self._values)

    def _rows(self) -> np.ndarray:
        """Its channels from where it begins."""
        names, first = self._track.names, round((Spoken.BEFORE - self._ahead) * Spoken.RATE)
        rows = self._track.rows[first:].copy()
        if first and names:  # what would be on its way by then sets out here, and a breath takes its time
            t = np.arange(len(rows)) / Spoken.RATE
            rows *= np.stack([_step(t, 0.0, .35 if n == "breath" else .14) for n in names], 1)
        return rows

    def changes(self) -> list[Change]:
        rows = self._rows()
        table, long = X.SampledTable(0.0, (len(rows) - 1) / Spoken.RATE, rows), self.length[1]
        return [Change(v.node, "value", lambda p, cur, i=i: (X.sampled(table, self.alpha(p) * long, i), 0.0), destination=(0.0, 0.0)) for i, v in enumerate(self._values)]


class Hears(Says):
    """A figure hears a line that another says: `P.Hears(boy, line)`. While the voice speaks it holds stiller, its lids come down when a phrase is over and not
    amid one, its head goes a little aside as it goes on, its brows follow the weightiest word late. What it understands, and when, is an act's: `P.Act(boy,
    {line.cue("coming") + .4: {"eyes": {"wide": .5}}})`: a face answers a word some .3 to .6 seconds after it, and before the line is over.
    `beats`: how much of all this there is."""

    _HEARS = True

    def __init__(self, figure, line, *, beats: float = 1.0, key: str | None = None):
        super().__init__(figure, line, beats=beats, key=key)


__all__ = ["Says", "Hears", "Spoken", "lips", "phrases"]
