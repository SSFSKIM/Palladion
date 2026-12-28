"""Acts and walks on the SDK: `P.Act(girl, {.5: UP, .8: OUT, 1.4: girl.rest})`, `P.Act(value, {.3: 1, .8: .2})`, `P.Walk(girl, to=door)`."""

from __future__ import annotations

import dataclasses
import math
import warnings
import weakref
from fractions import Fraction
from typing import Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ComplexValueTracker, ValueTracker
from palladion.mobject.values import as_point
from palladion.rate import linear
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.timeline.animation import Animation, Change, Parallel, Sequential, TimePoint, _Anchor
from palladion.timeline.rests import GoesOn

from . import walk as G
from .drawings import switched
from .figure import Rig
from .paces import LATE, PACES, Going, Legs, Paces, as_fast, blend, over
from .gaze import GAZE
from .places import STEP, Against, is_place, is_rest
from .reads import _script, current_value, now
from .pose import TURN, Controls, Pose, Way, _is_number, _slopes, act
from .posed import Posable
from .skeleton import _list
from .stance import EASY
from .views import DOWN

#: Rows a second of what an act or a walk says: between two of them a hand is right to a twentieth of a pixel of a 4K frame.
RATE = 240
STANDS = {"drawn": None, "easy": EASY}
#: How far, in legs, a figure drawn from the front goes with side steps unless it is said how it goes.
NEAR = 2.0
#: Two walks by whose steps nobody tells them apart, as a share of the time a step takes, and by how much of a step each later one of those that set out together is later than the one before.
ALIKE, GOLDEN = .05, .618034


class _Number:
    """A value as an act has it: a figure of one control, its number."""

    class _Controls(Controls):
        def value_at_rest(self, control) -> float:
            return 0.0

    _IT, _controls, _ACTS = ("the value", "is"), _Controls(), {"overlap": .06, "push": 0.0}

    def _change(self) -> dict:
        return {}

    def __init__(self, value: ValueTracker):
        self.value = value

    def pose(self, says) -> Pose:
        if not _is_number(says):
            raise TypeError(f"an act takes a value through plain numbers, `P.Act(value, {{.3: 1, .8: .2}})`, not through {says!r}; to have it follow "
                            "another, `value.set_value(other.value)`")
        return Pose({self._IT: float(says)}, self._controls)

    def _pose_of(self, controls) -> Pose:
        return Pose({c: float(now([current_value(self.value)], "the value")[0]) for c in controls}, self._controls)

    def _mine(self, pose: Pose) -> None:
        if pose.of is not self._controls:
            raise TypeError(f"an act takes {self.value!r} through numbers, `{{.3: 1, .8: .2}}`, not through a figure's poses")

    def _all_said(self) -> dict:
        return {self._IT: self.value}

    def _starts(self, poses) -> Pose:
        return self._pose_of(dict.fromkeys(c for p in poses for c in p))

    def _elsewhere(self, start: Pose, poses) -> None:
        return None

    def _on_its_way(self, act, state) -> frozenset:
        return frozenset()

    def _spelled(self, moments: list) -> list:
        return moments

    def _ways_through(self, keys, start, **how) -> dict:
        return act(keys, start, **how)

    def _by_order(self) -> dict:
        return {}

    def _bare(self, keys: dict) -> dict:
        return keys

    def _value_of(self, way, t) -> None:
        return None

    def _value(self, control) -> ValueTracker:
        return self.value

    def _has(self, control) -> bool:
        return True


class _Said(NamedTuple):
    """A pose of an act: its moment; when the way to it begins, where that is said; how long it is held, of one in a list; and of which moment of the
    author's it is."""

    at: object
    pose: Pose
    begins: object = None
    stays: float = 0.0
    of: object = 0


class Act(Animation):
    """Goes through the poses at their seconds, without stopping at those it only passes. The hand comes a little after the
    elbow and the elbow after the shoulder: `overlap` seconds a joint, or a dict of chains and joints. It moves as animation
    does, back a little before it goes and past where it stops; `push` is how much of that, 0 for none.

    **It is as long as its last pose says**: what is still coming to rest then, a hand after its elbow, a chest that has gone past its pose, does so
    under whatever comes next, and holds up nothing. The next thing that is said of that joint or value ends it there: a pose set at once, `.animate`, an
    act that begins with a pose of it; another act goes on from it as it moves (`timeline.rests`). `run_time` has the last pose there at another
    time, and all before it and after it in proportion; so does a group that takes another time.

    A moment may be a spoken word or another item's start or end: `{voice.cue("hello"): UP, voice.cue("bye") + .3: girl.rest}`. After
    one of these the later ones are said so too, and the act goes on until the last.

    `times`: how often it goes through them, round and round without a stop, the last pose being where the next round begins:
    `P.Act(bird, {.18: DOWN, .4: UP}, times=9)`. By the overlap a chain's joints follow one another, so a wing's tip trails, and a fish's
    back bent one way and the other is a wave that runs down it.

    What is made of several drawings has poses too: `P.Act(head, {.3: "rising", .8: {"turn": .9}})`.

    A value goes through numbers, `P.Act(value, {.3: 1, .8: .2, 1.4: 0})`: in one smooth way that rests where two neighbours are equal.
    `push` is 0 for it unless you say it.

    A pose at 0 seconds is how the act begins: it stands so from its first frame.

    A hand that the poses have at places, `{.3: {"right hand": {"at": cup}}, .9: {"right hand": {"at": "mouth"}}}`, goes from one to the
    next in an arc round its shoulder; `arc=0`: straight, along a table.

    A pose names only what it moves, so another play can move the other arm at the same time.

    **What a pose of a figure moves stands still until it has to go** and arrives on the pose's moment: a limb sets out by how far it goes, the back
    sooner, a part's other drawing is there at the moment (`setting_out`). What has no limbs on a body, an arm by itself or a row of drawings, is on its way
    from pose to pose all the time. `within`: how long a change takes at most, in seconds or as a dict by
    part (`...` for all others); `float("inf")`: all the time since the pose before, as what goes round and round does; 0: it changes at the
    moment. A moment that is a pair, `{(5.2, 6.4): UP}`, says when the way to a pose begins and when it is there.

    A list in place of the poses is an exposure sheet, one after another, each held and then changed at once: `P.Act(smith, ["up", "swings",
    ("hits", 1), ("up", 8)])` for a `P.Drawings`, a number for a row's. Each is held for two frames of 24, or for so many as it says; `fps=12`:
    frames of 12 a second. A list may be at a moment as a pose is, `{voice.cue("thirty years"): ["turns", "looks"], voice.cue("sunburn"): "smiles"}`,
    the last held until the next moment, which is there at once too.

    With a `rate_func` other than `linear`, its own or a group's, time stops with the play: it comes to rest by its last pose, and goes through what
    leads to that faster."""

    _SETS_VALUES = True  # its changes say where they end: a line after it reads that (`ScriptState._decide`)
    _known = False  # whether the script has come to where it starts
    _comes = False  # and to the play that it is in
    _off = {}  # what is elsewhere then than when it was made, by how much
    _sides: Mapping = {}  # on which side of a thing a part comes to it, where that isn't the one its poses name (`against.Rests._sides_come_to`)
    #: The seconds of it that are played, where all of it has to come to rest in them (`_second`).
    _given: float | None = None

    def __init__(self, rig: Posable | ValueTracker, poses: Mapping[float, Pose | Mapping | str | float | list] | list, *, overlap: float | Mapping[str, float] | None = None, push: float | None = None,
                 arc: float = 1.0, within: float | Mapping | None = None, fps: float = 24, times: int = 1, run_time=None, rate_func=linear, key: str | None = None, **more):
        if not isinstance(rig, (Posable, ValueTracker)) or isinstance(rig, ComplexValueTracker):
            raise TypeError(f"an act is of a P.Rig, a P.Drawings or a P.Face, which have poses, or of a P.ValueTracker, not of a {type(rig).__name__}")
        subject, rig = rig, _figure(rig)
        if odd := more.keys() - rig._ACTS.keys():
            raise TypeError(f"Act({sorted(odd)[0]}=...): an act of {subject!r} takes no such word")
        given = {k: v for k, v in {"overlap": overlap, "push": push, "within": within, **more}.items() if v is not None}
        how = {**rig._ACTS, **{k: {**rig._ACTS[k], **v} if isinstance(v, Mapping) and isinstance(rig._ACTS.get(k), Mapping) else v for k, v in given.items()}}
        self._moments = _said(rig, poses, fps)
        points = [isinstance(m.at, _Anchor) for m in self._moments]
        self._cued = any(points)
        if self._cued and not all(points[points.index(True):]):
            raise ValueError("an act's moments after a word or an item's edge are said from one too: `voice.cue(\"bye\") + .3`; a number is "
                             "seconds from where the act begins")
        if self._cued and (run_time is not None or rate_func is not linear):
            raise ValueError("an act that keeps to words has their times: leave out run_time= and rate_func=")
        if times != 1:
            self._moments = self._again(times)
        if times != 1 and isinstance(how.get("within"), dict) and ... not in (within or ()):  # what goes round and round doesn't stand between its poses
            how["within"][...] = math.inf
        # How long is said of what goes there, and a drawing that takes another's place doesn't.
        how["drawn"] = {n: v for n, v in rig._change().items() if v == 0 or not isinstance(within, (int, float))}
        self._poses = self._timed(self._thought())  # until the words' times are known
        hands = dict.fromkeys(c[0] for m in self._moments for c, v in m.pose.items() if c[1] == "reach" and v)
        about = {h: at for h in hands if arc and (at := rig._round(h)) is not None}
        self._how, self._rig = {**how, "about": about, "arc": arc, **rig._by_order()}, rig
        self._is_of(self._how)
        self._work_out(rig._starts([*self._says_now().values()]))
        self._moves()
        super().__init__(subject, run_time=(0, None) if self._cued else self.seconds if run_time is None else run_time, rate_func=rate_func, key=key)
        self.suspend_mobject_updating = False
        if self._cued:
            self.until(self._moments[-1].at + self._after())
        elif run_time is None:
            self.__dict__["_given"] = self.seconds

    def _copy_tree(self, made: dict):
        """Another time that it is done: with a timing of its own, and the script has not come to it yet."""
        new = super()._copy_tree(made)
        new.__dict__["_how"] = {**self._how, **self._rig._by_order()}
        new._is_of(new._how)
        for name in ("_comes", "_known", "_short", "_others"):
            new.__dict__.pop(name, None)
        return new

    def _is_of(self, how) -> None:
        """What is known of when it is played knows it too, for acts that go by what it does (`holding.When.goes_by`)."""
        if (when := how.get("when")) is not None:
            when.act = weakref.ref(self)

    def _moves(self) -> None:
        for c in (c for c in self._ways if not _on_a_thing(c)):  # each has its value from here on, whichever play comes first
            self._rig._value(c).__dict__["_moves"] = True
        if any(_on_a_thing(c) for p in self._poses.values() for c in p):  # on the side of a thing that is towards the part where the act has that by then
            from .misses import instead

            figure = self._rig._itself
            sides = figure._sides_come_to(self._rig._bare(self._poses), self._start, lambda t: instead(figure, {**self._stay, **self._ways}, t), self)
            if sides != self._sides:
                self.__dict__["_sides"] = sides
                self._work_out(self._start)
            for c in filter(_on_a_thing, self._ways):
                self._rig._value(c).__dict__["_moves"] = True

    def _after(self) -> float:
        """How long after its last word an act goes on that keeps to words: as long as a list that begins there is."""
        return round(self.seconds - self._last, 6)

    def _thought(self):
        """For `_timed`: a word's second as far as the script knows it, so long after one of the same narration as it is spoken, and a second after
        any other."""
        known: list = []

        def at(point, last: float) -> float:
            apart = next((t + d for p, t in reversed(known) if (d := _apart(p, point)) is not None), None)
            known.append((point, last + 1.0 if apart is None else max(apart, 0.0)))
            return known[-1][1]

        return at

    def _again(self, times: int) -> list:
        """The poses of so many rounds; one of 0 seconds is how the first begins."""
        if self._cued:
            raise ValueError("an act that keeps to words goes through its poses once: leave out times=")
        if isinstance(times, bool) or not isinstance(times, (int, np.integer)) or times < 1:
            raise ValueError(f"times: how often the act goes through its poses, a whole number, not {times!r}")
        them = _until_the_next([(float(m.at), m) for m in self._moments])
        long = max((t + stays for t, _, stays in them), default=0.0)
        return [_Said(k * long + t, m.pose, None if m.begins is None else k * long + float(m.begins), stays, (k, m.of)) for k in range(times) for t, m, stays in them if t or not k or stays]

    def _timed(self, at) -> dict[float, Pose]:
        """The poses by their seconds from the act's start, `at(point, the seconds of the one before)` those of a word."""
        out, begins, last, them, ends, held = {}, {}, 0.0, [], 0.0, {}
        for m in self._moments:
            before, last = last, at(m.at, last) if isinstance(m.at, _Anchor) else float(m.at)
            if m.begins is not None:
                begins[last] = min(at(m.begins, before) if isinstance(m.begins, _Anchor) else float(m.begins), last)
            them.append((last, m))
        starts: dict = {}
        for t, m in them:
            starts[m.of] = min(starts.get(m.of, t), t)
        for t, m, stays in _until_the_next(them):
            if t in out:
                raise ValueError(f"two poses of an act are at one moment, {t:g} seconds after it begins: write them as one, `A | B`")
            out[t] = m.pose
            if stays:
                begins[t], ends, held[m.of] = t, max(ends, t + stays), held[m.of] | m.pose if m.of in held else m.pose
        for of, said in held.items():  # what a list has said stands until the next moment, whatever that says
            if (then := min((t for t in starts.values() if t > starts[of]), default=None)) is None:
                continue
            p, whole = out[then], lambda c: c[0] == GAZE or is_place(c[1]) or is_rest(c[1])  # noqa: E731  (where a hand is and what the eyes are on is said as a whole)
            named = {c[0] for c in p if whole(c)}
            stays = {c: v for c, v in said.items() if c not in p and c[0] != GAZE and not (whole(c) and c[0] in named)}
            if stays:
                out[then] = Pose({**stays, **p}, p.of, p.figure)
            if begins.get(then) != then:
                begins.update({(then, c[0] if whole(c) else c): then for c in said if c in stays or then not in begins})
        self.__dict__.update(_begins=begins, _ends=ends, _last=last)
        return out

    def _says_now(self) -> dict[float, Pose]:
        """The poses by their seconds, but for what goes by who has what until the script has come to where the act is played: a line that makes an act
        decides nothing of that, and one that is never played has done nothing."""
        poses = self._poses if self._comes else self._rig._bare(self._poses)
        if not self._sides:
            return poses
        return {t: Pose({(c[0], ("against", its[c[1][1]])) if _on_a_thing(c) and (its := self._sides.get((t, c[0]), {})).get(c[1][1]) else c: v for c, v in p.items()}, p.of, p.figure)
                for t, p in poses.items()}

    def _by_hands(self) -> bool:
        """Whether it goes by who has what: its hands take or let go of something, or had it before."""
        return self._rig._bare(self._poses) is not self._poses or any(c[0] == "holds" for c in self._rig._all_said()) or self._rig._by_where(self._poses)

    def _in_play(self, play: int, later: float, about) -> None:
        """The script has come to the play in which the act is, `later` seconds after its begin at the least, before any act of it starts there. `about`: how
        many seconds after the play begins a word or an item's edge is, as near as is known before the timeline is."""
        if (when := self._how.get("when")) is None:
            return
        self.__dict__["_comes"] = True
        if self._cued and self._by_hands():  # who takes a thing first goes by the words too
            self.__dict__["_poses"] = self._timed(lambda point, last: max(about(point) - later, last + 1e-3 if last else 0.0))
        begins, ends = (0.0, 0.0) if self._cued else _script().times(self)
        slow = (ends - begins) / self.seconds if self.seconds and ends > begins else 1.0
        when.comes(play, later, 1.0 if abs(slow - 1.0) < 1e-6 else slow, None if self._cued else self._paced(begins, ends))
        self._rig._means(self._poses, when, self._how)

    def _paced(self, begins: float, ends: float) -> tuple | None:
        """Where it doesn't go evenly, by its own rate or a group's: the play's second at one of its own, and its own at one of the play's (`holding.When`)."""
        if (got := _script().pace(self)) is None and self.rate_func is linear:
            return None
        at, share = got or ((lambda p: begins + (ends - begins) * p), (lambda t: min(max((t - begins) / (ends - begins), 0.0), 1.0)))
        shares = np.linspace(0, 1, 513)
        goes = np.maximum.accumulate([self._told_at(float(p)) for p in shares])

        def comes(t: float) -> float:
            k = int(np.searchsorted(goes, t - 1e-9))
            if k > 512:
                return at(1.0) + t - goes[-1]
            return at(float(shares[k] - (goes[k] - t) / (goes[k] - goes[k - 1]) / 512) if k else 0.0)

        return comes, lambda t: self._told_at(share(t))

    def _starts_here(self, state) -> None:
        """The script has come to where the act starts (`ScriptState`): what stands where every pose of it has it is no part of it,
        and another play may move that."""
        if (left := self._rig._on_its_way(self, state)) != self._how.get("left", frozenset()):
            self.__dict__["_how"] = {**self._how, "left": left}
            self._work_out(self._start)
            self._moves()
        if (when := self._how.get("when")) is None:
            return self._learns()
        others = [(x, w, over, at) for x, over, at, _ in state.acts_with(self) if isinstance(x, Act) and (w := x._how.get("when")) is not None]
        when.begins(w for _, w, over, _ in others if over)
        for x, w, over, at in others:  # who has what this one takes comes first
            if not over and not w.begun and at < 1e-6 and self._rig._takes_from(self._poses, when, w):
                state.begins_with(x)
        self.__dict__["_others"] = [x for x, over, *_ in state.acts_with(self) if not over]
        for x, over, at, _ in state.acts_with(self):  # where a walk goes from is known as it begins
            if isinstance(x, Walk) and not over and at < 1e-6 and not x._known:
                state.begins_with(x)
        self._learns()
        beside = [self, *(x for x, _, over, _ in others if not over)]
        for _ in range(4 * len(beside)):  # each round has one more taking of the play right, in their order
            if not (late := [x for x in beside if x._how["when"].begun and x._how["when"].stale()]):
                break
            for x in late:
                x._learns(x._start)

    def _learns(self, stand: Pose | None = None) -> None:
        """Where the figure stands as the act begins, or that it stood so, `stand`."""
        poses, when = [m.pose for m in self._moments], self._how.get("when")
        if stand is None and (stand := self._rig._elsewhere(self._start, poses)) is None and when is not None and self._by_hands():
            stand = self._rig._starts(poses)
        if stand is not None:
            self._work_out(stand)
            self._moves()
        elif any(_on_a_thing(c) for p in self._poses.values() for c in p):
            self._moves()  # it may have walked round what it rests on since the act was made
        if (tried := getattr(self._rig._itself if isinstance(self._rig, Posable) else None, "_found_by", None)):
            for side in [k for k, by in tried.items() if by is self]:
                tried[side] = None
        said = self._rig._all_said()
        # Where its hands are now goes into the ways themselves: another act, made before this one or after it, may have put them on points
        # that this one's poses don't name, and they come from those.
        hands = {c[0] for c in self._start if c[1] == "reach"}
        if places := [c for c in said if is_place(c[1]) and c[0] in hands]:
            stand = self._rig._pose_of(places)
            if any(abs(v - self._start.get(c, 0.0)) > 1e-12 for c, v in stand.items()):
                self._work_out(Pose({**self._start, **stand}, self._start.of, self._start.figure))
        at = {c: float(now([current_value(said[c])], "an act")[0]) for c in (*self._ways, *self._stay) if c in said and not self._new(c)}
        self._off = {c: v - self._start.get(c, 0.0) for c, v in at.items() if abs(v - self._start.get(c, 0.0)) > 1e-12}
        self._take({c for c in self._stay if c in self._off})
        self.__dict__["_known"] = True
        self._settles_elbows()
        from .misses import misses

        self.__dict__["_short"] = misses(self)  # and how it is then, where all that plays beside it is known

    def _beside(self, second: float) -> dict:
        """What walks and other acts of its play have made of their values by a second of it: of its own figure, and of one whose hand it goes to."""
        out, when = {}, self._how.get("when")
        others = self.__dict__.get("_others", ()) if when is not None and when.play is not None else ()
        for x in others:
            if hasattr(x, "_values_at") and (share := _gone(x, when.seconds(second))) > 0:
                out |= {t.node.read("value", 0).owner: v for t, v in x._values_at(share).items()}
            if isinstance(x, Walk) and (went := x._rig._itself._went) is not None:
                (x0, y0, z0), (x1, y1, z1) = x._rig._itself._gone_now(), x._goes_over((self, *others), when.seconds(second))
                out |= {t.node.read("value", i).owner: v for t, i, v in ((went[0], 0, x0 + x1), (went[0], 1, y0 + y1), (went[1], 0, z0 + z1))}
        return out

    def _values_at(self, share: float) -> dict:
        """Its controls and what they are at a share of its time."""
        said, t = self._rig._all_said(), self._told_at(share)
        return {said[c]: float(w(np.array([t]))[0]) for c, w in self._ways.items() if c in said}

    def _settles_elbows(self) -> None:
        """How its elbows go, where the hands' ways alone have them go badly (`elbows`)."""
        from .elbows import SAYS, sides

        for c in [c for c in self._going if c[1] in SAYS]:
            del self._going[c]
        if ways := sides(self):
            said = self._rig._all_said()
            self._start._says.update({c: float(now([current_value(said[c])], "an act")[0]) if c in said else 0.0 for c in ways})
            self._gets(ways)
            self._moves()

    def _gets(self, ways: dict) -> None:
        self._going.update(ways)
        self.__dict__.update(_ways={**self._ways, **ways}, _table=None)

    def _has_played(self) -> None:
        """The script has come past the play that the act is in: a hand that stopped short as all else was before is said to if it does as all is now, or if that was known of its own moment."""
        others = self.__dict__.pop("_others", None)
        if short := self.__dict__.pop("_short", None):
            from .misses import misses, warn

            known = {k: v for k, v in short.items() if v.sure}
            warn(self, known | (misses(self, unsure) if (unsure := short.keys() - known.keys()) else {}))
        if getattr(self._rig, "_shoves", None):
            from .shoved import comes_past

            comes_past(self)

    def _second(self, share):
        """The second of its ways at a share of a play that all of it has to come to rest in: it goes through the last of them faster, from the last
        moment before the end that leaves them half the time they take; one with a `run_time` of its own goes all through at one pace."""
        given, takes = self._given, self._whole
        if given is None:
            return share * takes
        t = share * given
        if takes <= given + 1e-9:
            return X.minimum(t, takes) if isinstance(t, X.Expr) else min(t, takes)
        since = max((m for m in self._poses if m < max(self._poses) and given - m >= .5 * (takes - m)), default=0.0)
        more = (takes - since) / (given - since) - 1.0
        return t + more * (X.maximum(t - since, 0.0) if isinstance(t, X.Expr) else max(t - since, 0.0))

    def _told_at(self, share: float) -> float:
        """The second of its ways at a share of its play, over 1 for what of them goes on after that (`_goes_on`)."""
        return min(share * self.seconds, self._whole) if self.rate_func is linear else float(self._second(float(self.alpha(min(share, 1.0)))))

    def _take(self, stays) -> None:
        """The controls it moves: those that go anywhere in it, and of the ones that stand all the while these."""
        self.__dict__.update(_ways={**self._going, **{c: w for c, w in self._stay.items() if c in stays}}, _table=None)

    def _plan(self, compiler) -> None:
        self._time_words(compiler)
        if not self._known:  # in a timeline written as one: what something else may move is taken along
            said = self._rig._all_said()
            self._take({c for c, w in self._stay.items() if (t := said.get(c)) is not None and (
                "_moves" in t.__dict__ or t.node.base("value")[0] != w.values[0])})

    def _time_words(self, compiler) -> None:
        """The words' times are known: the ways through the poses go by them."""
        if not self._cued:
            return
        from palladion.narration.narration import NarrationCue

        frame, second = int(compiler.core.frame), FLICKS_PER_SECOND
        begins, ends = (compiler.solved_frame(self, at) * frame for at in ("start", "end"))

        def at(point, last: float) -> float:
            if isinstance(point, NarrationCue):
                flicks = compiler.solved_frame(compiler.own(point.narration), "start") * frame + point.offset
            else:
                flicks = compiler.solved_frame(point.item, point.which) * frame
            t = float(Fraction(int(flicks) - begins, second) + (Fraction(compiler.after(point), second) if point._shares else Fraction(point.later)))
            if t < -.5 * frame / second:
                raise ValueError(f"{point!r} comes {-t:.2f} seconds before the act begins")
            return max(t, 0.0)

        was = self._poses
        self.__dict__["_poses"] = poses = self._timed(at)  # what the compile finds out, and no edit of a script's
        if self._known and "when" in self._how and self._by_hands() and len(was) == len(poses) and max(abs(a - b) for a, b in zip(was, poses)) < 1e-3:
            self.__dict__["_poses"] = was  # what stood round it as it took things is known no more, and it was right about when
        else:
            from .elbows import timed

            elbows = timed(self._going, sorted(was), sorted(poses))
            self._work_out(self._start)
            self._gets(elbows)
        lasts = (ends - begins) / second  # a whole number of frames
        self.__dict__.update({"seconds": lasts, "_given": lasts})

    def _work_out(self, start: Pose) -> None:
        """The way of each control, those that are anywhere other than where it began (`_going`) and those that stand (`_stay`), which
        something played before the act may yet have moved."""
        if (when := self._how.get("when")) is not None:
            when.anew()
        ways = {c: w for c, w in self._rig._ways_through(self._says_now(), start, begins=self._begins, **self._how).items() if self._rig._has(c)}
        self.__dict__["_start"] = start
        # What a pose at 0 says holds from the first frame, and of where a hand is, what shows nothing as the act begins is at once where it is
        # needed next (`places.through`): neither goes anywhere, and both are other than they were.
        going = {c: w for c, w in ways.items() if np.any(w.values != w.values[0]) or getattr(w, "lifts", False) or w.values[0] != start.get(c, self._at_rest(c))}
        whole = max([self._ends, *(float(w.times[-1]) for w in going.values())])
        last = float(max(self._poses))
        seconds = max(self._ends, last) or whole or 1.0
        kept = {} if "_ways" not in self.__dict__ else {c for c in self._ways if c not in self._going}
        self.__dict__.update(_going=going, _stay={c: w for c, w in ways.items() if c not in going}, seconds=seconds, _whole=max(whole, seconds))
        self._take(kept)

    def _at_rest(self, c) -> float:
        return self._rig._at_rest(c) if c[0] == "holds" else self._rig._controls.value_at_rest(c)

    def _new(self, c) -> bool:
        """Whether a control is of where a hand is that was at no place as the act was made: it has nowhere to come from."""
        return (is_place(c[1]) and c[1] != "reach" and not self._start.get((c[0], "reach"), 0.0) or
                is_rest(c[1]) and c[1] != "rests" and not self._start.get((c[0], "rests"), 0.0))

    def _at_once(self, c) -> bool:
        """Whether a control is where the act has it from its first frame, wherever something else has left it."""
        first = self._says_now().get(0, {})
        return self._new(c) or c in first or is_place(c[1]) and (c[0], "reach") in first

    def _handles(self) -> list:
        return [self.mobjects[0], *(self._rig._value(c) for c in self._ways)]

    def _written(self) -> list:
        """The values it surely moves: beside a play of others it stands apart (`ScriptState._in_order`)."""
        return [self._rig._value(c) for c in self._going]

    def _spoken_of(self) -> list:
        """And those that it moves where something else has by then: none that nothing was ever said of, which asking would make."""
        said = self._rig._all_said()
        return [*self._written(), *(said[c] for c in self._stay if c in said)]

    def changes(self) -> list[Change]:
        rig, out = self._rig, []
        if not self._ways:
            return out
        said = self._says()
        lands = self._second(_ends_at(self))
        for i, (c, w) in enumerate(self._ways.items()):
            began, (leaves, first) = self._start.get(c, self._at_rest(c)), getattr(w, "first", None) or (0.0, max([1e-3, *w.times[1:2]]))
            leaves = min(leaves, max(self.seconds - 1e-3, 0.0))
            first = max(min(float(first), self.seconds), leaves + 1e-3) - leaves
            new = self._at_once(c)
            left = 0.0 if new else self._off.get(c, 0.0) * float(1 - _smooth((lands - leaves) / first))

            def at(t, cur, i=i, w=w, began=began, leaves=leaves, first=first, new=new):
                """At the second `t` of its ways, from the current value; None: nothing is left of that."""
                v = said(w, t, i)
                off = 0.0 if new or cur is None else cur[0] - began  # what something else has made of it by then, gone by the first pose
                if not (isinstance(off, float) and off == 0):
                    u = X.clip((t - leaves) / first, 0.0, 1.0)
                    v = v + off * (1 - u * u * (3 - 2 * u))
                return v, 0.0

            on = self._goes_on(at, w)
            there = float(w(max(lands, _rests(w)) if on is not None and on.until > 1 else lands)) + left, 0.0
            out.append(Change(rig._value(c).node, "value", lambda p, cur, at=at: at(self._second(self.alpha(p)), cur), goes_on=on, takes=not new,
                              finish=on and (lambda _, there=there: there), destination=there))
        return out

    def _goes_on(self, at, w) -> GoesOn | None:
        """A way at its own pace, through the act's end and after it until it rests."""
        if self.rate_func is not linear:
            return None
        long, rests = self.seconds, _rests(w)
        late = np.linspace(long, rests, max(math.ceil((rests - long) * RATE), 1) + 1) if rests > long + 1e-6 else ()
        until = rests / long if len(late) and np.abs(w(late) - w(rests)).max() > 1e-9 else 1.0
        whole = max(self._whole, rests)
        return GoesOn(lambda p, cur: at(X.minimum(p * long, whole) if isinstance(p, X.Expr) else min(p * long, whole), cur), until)

    def _stands_at_once(self) -> list:
        """The values that a pose at 0 has stand where they are thought to be already, `(node, property, value)`: said, though nothing of the act moves them."""
        said = self._rig._all_said()  # nothing has moved what has never been said
        return [(said[c].node, "value", (float(w.values[0]), 0.0)) for c, w in self._stay.items() if c in said and c not in self._ways and self._at_once(c)]

    def _says(self):
        """What a way comes to at a second of the act, `(way, second, its number)`: as its figure says it, or by a table of all of them."""
        rig, apart = self._rig, [_jumps(w) for w in self._ways.values()]

        def said(w, t, i):
            if (v := rig._value_of(w, t)) is not None:
                return v
            jumps, rest = apart[i]
            if self._table is None and rest is not None:
                at = np.linspace(0, self._whole, math.ceil(self._whole * RATE) + 1)
                self.__dict__["_table"] = X.SampledTable(0.0, self._whole, np.stack([0.0 * at if r is None else r(at) for _, r in apart], axis=1))
            v = switched(t, *jumps) if jumps else 0.0
            return v if rest is None else X.sampled(self._table, t, i) + v

        return said


def _rests(way) -> float:
    """The second by which a way has come to rest: its last moment, or one after that at which it does by itself, which the act isn't said to take."""
    return float(getattr(way, "rests", way.times[-1]))


def _on_a_thing(c) -> bool:
    """Whether a control is by how much a part rests on some thing."""
    return isinstance(c[1], tuple) and c[1][0] == "against" and isinstance(c[1][1], Against)  # and not of a solid figure (`places.is_rest`)


def _figure(of):
    return of if isinstance(of, Posable) else _Number(of)


def _said(rig, poses, fps: float) -> list[_Said]:
    """An act's poses as they are told, those of a list each at its own moment."""
    if isinstance(fps, bool) or not isinstance(fps, (int, float)) or not 0 < fps < math.inf:
        raise ValueError(f"fps: how many frames a second a list of poses is told in, not {fps!r}")
    out = []
    for n, (at, says) in enumerate(({0: poses} if isinstance(poses, list) else poses).items()):
        begins, t = _moment(at)
        run = says if isinstance(says, list) else [says]
        if says is run and (begins is not None or not run):
            raise ValueError(f"an act's list of poses, each held for some frames, has one at least and begins at one moment, not at {at!r}")
        gone = 0
        for p in run:
            frames = 0
            if says is run:
                p, frames = p if isinstance(p, tuple) and len(p) == 2 else (p, 2)
                if isinstance(frames, bool) or not isinstance(frames, (int, float, np.integer, np.floating)) or not frames > 0:
                    raise ValueError(f"in an act's list a pose is held for a number of frames, `(\"hits\", 3)`, not for {frames!r}")
            try:
                p = p if isinstance(p, Pose) else rig.pose(p)
                rig._mine(p)
            except (KeyError, TypeError, ValueError) as e:
                e.add_note(f"in the pose that the act has at {at!r}")
                raise
            out.append(_Said(t + float(gone / fps) if gone else t, p, begins, float(frames / fps), n))
            gone += frames
    _hurries(rig, out)
    return rig._spelled(out)


class HurriedWarning(UserWarning):
    """The way to a pose of an act begins later than its author said, for a part is still on its way to the one before."""


def _hurries(rig, said: list) -> None:
    """Says so of each pair of moments whose way begins before what it names has come where an earlier pose has it: no still says that it took less time."""
    them = sorted((m for m in said if not isinstance(m.at, _Anchor)), key=lambda m: float(m.at))
    was, out, last = {}, {}, {}  # `was`: by what a pose names, when it was last said and what
    for m in them:
        t, begins = float(m.at), None if m.begins is None or isinstance(m.begins, _Anchor) else float(m.begins)
        says: dict = {}
        for c, v in m.pose.items():  # where something goes and what is looked at is said as a whole
            says.setdefault((c[0], ...) if c[0] == GAZE or is_place(c[1]) or isinstance(c[1], tuple) and c[1][0] == "on" else c, {})[c] = v
        for name, v in says.items():
            u, had = was.get(name, (0.0, v))
            if begins is not None and u - begins > max(.1, .15 * (t - begins)) and had != v:
                out.setdefault((begins, t), {})[str(name[0])], last[begins, t] = u, max(u, last.get((begins, t), 0.0))
            was[name] = t, v
    for (begins, t), parts in out.items():
        u = last[begins, t]
        names = " and ".join(repr(n) for n in parts)
        warnings.warn_explicit(HurriedWarning(
            f"{rig!r}: the way to the pose at {t:g} s is to begin at {begins:g} s, while {names} {'is' if len(parts) == 1 else 'are'} still on the way to the pose at {u:g} s. So it begins "
            f"there and takes {t - u:.2g} s, not {t - begins:.2g}: begin it at {u:g} s or later, have the earlier pose there sooner, or leave {names} out of one of the two"),
            HurriedWarning, *X.call_site())


def _until_the_next(them: list) -> list[tuple]:
    """An act's poses, each with its second, and how long it is held: a list goes on until the next moment that is said, and no further."""
    begins: dict = {}
    for t, m in them:
        begins[m.of] = min(begins.get(m.of, t), t)
    out = []
    for t, m in them:
        until = min((b for b in begins.values() if b > begins[m.of]), default=math.inf) if m.stays else math.inf
        if t < until - 1e-9:
            out.append((t, m, min(m.stays, until - t)))
    return out


def _apart(a: _Anchor, b: _Anchor) -> float | None:
    """How many seconds one point of the timeline comes after another, where that is known: of words of one narration, or of one item's edge."""
    from palladion.narration.narration import NarrationCue

    if isinstance(a, NarrationCue) and isinstance(b, NarrationCue) and a.narration is b.narration and None not in (a.offset, b.offset):
        return (b.offset - a.offset) / FLICKS_PER_SECOND + float(b.later - a.later)
    if isinstance(a, TimePoint) and isinstance(b, TimePoint) and (a.item, a.which) == (b.item, b.which):
        return float(b.later - a.later)
    return None


def _jumps(way) -> tuple:
    """What of a way changes at once, `(moments, values)` for `switched`, and the way without that; None for one that there isn't."""
    if type(way) is Way:
        x, y = way.times, way.values
        go = y[1:] - y[:-1]
        jumps = (np.abs(x[1:] - x[:-1] - STEP) < .5 * STEP) & (go != 0)
        if not jumps.any():
            return None, way
        if np.all(jumps | (go == 0)):
            return (x[1:][jumps], [y[0], *y[1:][jumps]]), None
        far = np.concatenate([[0.0], np.cumsum(go * jumps)])
        return (x[1:][jumps], [0.0, *far[1:][jumps]]), Way(x, y - far, _slopes(x, y - far))
    at = way.jumps if hasattr(way, "jumps") else way.times[1:][np.abs(np.diff(way.times) - STEP) < .5 * STEP]
    if not len(at):
        return None, way
    far = np.cumsum([0.0, *(way(at) - way(at - STEP))])
    if not np.any(far):
        return None, way
    return (at, far.tolist()), lambda t: way(t) - far[np.searchsorted(at - .5 * STEP, t, side="right")]


def _moment(t) -> tuple:
    """A pose's moment, with before it when the way to it begins, or None where that isn't said."""
    if not isinstance(t, tuple):
        return None, t
    if len(t) != 2 or not all(isinstance(v, (_Anchor, int, float, np.integer, np.floating)) for v in t):
        raise ValueError(f"an act's moment is a number of seconds, or a pair of when the way to a pose begins and when it is there, `(5.2, 6.4)`, not {t!r}")
    if not any(isinstance(v, _Anchor) for v in t) and not 0 <= t[0] <= t[1]:
        raise ValueError(f"an act's moment {t!r}: the way to a pose begins before it is there, and not before the act")
    if isinstance(t[0], _Anchor) and not isinstance(t[1], _Anchor):
        raise ValueError(f"an act's moment {t!r}: a way that begins at a word ends at one too, `voice.cue(\"bye\") + .3`")
    return t


def _ends_at(item) -> float:
    """How far a play has come when it ends: all the way, but for a rate function that stops short."""
    return float(item.alpha(1.0))


class Walk(Animation):
    """Walks to a place, `to=` a point or an object, or `by=` a distance (below 0 to the left). A foot on the ground does not
    slide, whatever the distance, the time or the ease. `mood`: a way of walking by name ("tired", "proud", "sneaky", "run", ...), so much
    of one or several, `{"tired": .4, "sneaky": .3}`, or a `Gait`, and in a list one after the other, `["sneaky", "run"]`; `stand="easy"`: it comes to stand at ease on one leg, and not as it was drawn; `stride=`, `bounce=`, `lean=`, `swing=` and any
    other number of a `Gait` change it, and `push` says the whole of it louder (above 1) or quieter. `ground`: the ground's height at a
    place x of the figure's own space, or a function plotted there. Where its own place goes by a value, on a cart or in a boat, it walks on that.

    `facing`: "left" or "right", the side it looks to; away from where it goes it walks backward (`Gait.backward`), as one drawn from the side does to its other side. One that is
    drawn from the front goes a short way with side steps, facing us, and from two legs' length on in the steps of one seen from the side; `facing="us"` or "right" says which.

    `along=go`, another figure's `go = P.Walk(mom, to=door)`, in the same play: it goes as far and as fast as that one, `late` seconds after it, in steps of its own; faster than it can walk, it runs.
    Two that set out together with the same steps don't keep step: the second is a little later, unless `late` says by how much, 0 for in step.

    A figure with two pairs of legs or more, drawn from the side (`P.Rig(profile="right")`), goes on all of them: by "walk", "trot",
    "canter", "gallop", "bound", by the moods above, or by a `Paces` and its numbers.

    It is over when both her feet stand, after the time its steps take or `run_time`; her arms and her back come to rest after that, under whatever
    comes next. With a `rate_func` of its own all of that is in it. A walk is added to
    the pose, so she walks and waves; while her feet are on the ground it is the walk that has her legs. One walk begins
    where the one before it ended, or broke off.

    **A solid figure** (`P.Figure`) walks over the ground of the scene: `to=` a place or a thing, before which it stops with room for its knees (`before=` says how far from its
    middle), `through=` places on the way, which then is a curve. It turns to where it goes, on the spot first where that is behind it, and at last to what it is `facing=`; with
    `facing=` alone it turns where it stands, and `to=chair, facing="away"` has it stand before the chair with its back to it, to sit down there. `by=` is straight ahead, below 0 backward. `ground`: the ground's height at a place of the scene, `lambda x, y: ...`.
    One on wheels, one that hops, flies or crawls goes by what its card says in `[goes]` (`figures.going`), and `through=` and `to=` have heights where it flies.
    One that walks and has wings (`scene.creature(..., wings=2)`) flies where a place on its way is higher or lower than it stands, or with `flies=True`, and lands at the last.
    Heights are the scene's; a place that is said without one has the `ground`'s, or on the way of one with wings is flown over as high as these need."""

    _SETS_VALUES = True
    _known = False

    def __new__(cls, rig=None, *args, **more):
        solid = getattr(rig, "_walk", None)  # one with bones in the round has a walk of its own (`figures.walking`)
        return super().__new__(cls) if solid is None or isinstance(rig, Rig) else solid(*args, **more)

    def __init__(self, rig: Rig, to=None, *, by: float | None = None, mood: str | Mapping[str, float] | G.Gait | Paces | Sequence = "usual", push: float = 1.0, stand=..., first: str | None = None,
                 ground=None, facing: str | None = None, along: "Walk | None" = None, late: float | None = None, run_time=None, rate_func=linear, key: str | None = None, **gait):
        if not isinstance(rig, Rig):
            raise TypeError(f"a walk is a rig's, not a {type(rig).__name__}'s")
        if along is not None and (not isinstance(along, Walk) or along._rig is rig):
            raise TypeError(f"along: the walk of another drawn figure that this one goes along with, `go = P.Walk(mom, to=door)` and `P.Walk(girl, along=go)`, not {along!r}")
        if along is not None and (to is not None or by is not None or run_time is not None):
            raise ValueError("a walk `along` another's goes where that one does and takes as long: `to`, `by` and `run_time` are that one's")
        if along is None and (to is None) == (by is None):
            raise ValueError("a walk goes `to` a place or `by` a distance: say one of them")
        if late is not None and not 0 <= late < math.inf:
            raise ValueError(f"late: so many seconds after it is played it sets off, not {late!r}")
        ways, kind = (PACES, Paces) if isinstance(rig.limbs, Legs) else (G.GAITS, G.Gait)
        if isinstance(mood, (list, tuple)) and not mood:
            raise ValueError("mood: a list of ways of walking, one after the other, names one at least")
        how = [self._manner(m, ways, kind) for m in (mood if isinstance(mood, (list, tuple)) else [mood])]
        if odd := set(gait) - {f.name for f in dataclasses.fields(kind)}:
            raise TypeError(f"Walk({sorted(odd)[0]}=...): a walk takes to, by, facing, along, late, mood, push, stand, first, ground, run_time, rate_func and {_list(f.name for f in dataclasses.fields(kind))}")
        how = [(h if push == 1 else h.pushed(push)).but(**gait) for h in how]
        if kind is Paces and (facing not in (None, "right" if rig.limbs.s > 0 else "left") or stand not in (..., None, "drawn")):
            raise ValueError("a figure on four legs goes the way it was drawn to look, and stands as it was drawn: " +
                             ("leave out stand=, and set a pose where it stops" if stand not in (..., None, "drawn") else "leave out facing=, and turn it by `flip(P.UP)`"))
        if along is not None:
            pass  # as that one goes (`_goes_along`)
        elif by is None:
            p = to.get_center() if isinstance(to, Mobject) else as_point(to, "Walk.to")
            to = float(rig._inwards(p, captured=False)[0]) - rig.skeleton.rest[rig.skeleton.root][0]
        else:  # told in the scene, of a figure of any size
            by = float(by) * self._across(rig)
        if isinstance(stand, str):
            if stand not in STANDS:
                raise ValueError(f"no way of standing is called {stand!r}: there are {_list(STANDS)}")
            stand = STANDS[stand]
        self._goes, self._how, self._ground = (to, by), how, ground
        self._more = {"first": first, "facing": facing} | ({} if stand is ... else {"stand": stand})
        self._lands, self._eased = 1.0 if rate_func is linear else float(rate_func(1.0)), rate_func is not linear
        self._rig, self._gait, self._along, self._late, self._apart_by, self._made = rig, gait, along, late, (late or 0.0 if along is None else 0.0, 0.0), None
        last = rig._walks[-1] if rig._walks else None
        # One made before the last one has been played goes on from where that will end.
        self._begin(last._after() if last is not None and not last._known else self._stands())
        rig._walks.append(self)
        if ground is not None:  # what hangs down to it is told how high it is by the walk
            rig._unsettled = True
        for n in self._moving:
            rig._step(n)
        super().__init__(rig, run_time=self.seconds if run_time is None else run_time, rate_func=rate_func, key=key)
        self.suspend_mobject_updating = False
        self.__dict__["_made"] = self.length if run_time is None else None

    @staticmethod
    def _across(rig) -> float:
        """How far a unit of the scene's x is in the figure's own space."""
        return float(rig._inwards((1.0, 0.0), captured=False)[0] - rig._inwards((0.0, 0.0), captured=False)[0])

    @staticmethod
    def _manner(mood, ways: Mapping, kind: type):
        """A way of walking by its name, or by so much of several."""
        shares = {mood: 1.0} if isinstance(mood, str) else mood if isinstance(mood, Mapping) else {}
        for name in shares:
            if name not in ways:
                import difflib

                near = difflib.get_close_matches(name, ways, 3) if isinstance(name, str) else ()
                raise ValueError(f"no way of walking is called {name!r}: " + (f"did you mean {_list(near)}?" if near else f"there are {_list(ways)}"))
        if shares:
            return blend([(ways["usual"], 1 - sum(shares.values())), *((ways[n], share) for n, share in shares.items())])
        if not isinstance(mood, kind):
            raise TypeError(f"mood: this figure goes on {'four legs, by a `Paces`' if kind is Paces else 'two legs, by a `Gait`'}, not by a {type(mood).__name__}")
        return mood

    def _goes_aside(self, by: float) -> bool:
        """Whether it goes with side steps: where that is said, and a figure drawn from the front that has not far to go, or goes along with one that does."""
        facing, rig = self._more["facing"], self._rig
        if facing is not None or rig.skeleton.profile or isinstance(rig.limbs, Legs):
            return facing == "us"
        lead = self._along
        return abs(by) <= NEAR * rig.limbs.leg if lead is None or lead._rig.skeleton.profile else lead._aside

    def _by_step(self, how: list, by: float) -> list:
        """How it goes, as its legs are told it: on two, of several ways one after the other, a gait for each step, backward where it looks away from where it goes."""
        if isinstance(self._rig.limbs, Legs) or self._aside:
            return how
        leg, looks = self._rig.limbs.leg, {"right": 1, "left": -1}.get(self._more["facing"], self._rig.skeleton.profile)
        if looks * by < 0:
            how = [h.backward().but(**self._gait) for h in how]
        return by_step(how, leg, self._rig._sole or G.sole_of(leg), abs(by))

    def _stands(self) -> dict:
        """The figure's walking numbers at this line of the script."""
        steps = self._rig._steps
        return self._rig.limbs.still() | dict(zip(steps, now([current_value(t) for t in steps.values()], "a walk").tolist()))

    def _begin(self, row: dict) -> None:
        """Works the walk out from where its numbers `row` have the figure: at the end of another walk, as it was drawn, or in the
        middle of steps that broke off."""
        rig, how, keeps, (to, by) = self._rig, self._how, None, self._goes
        before = next((w for w in reversed(rig._walks) if w is not self and w._ends_so(row)), None)
        off = before is None and not _same(row, rig.limbs.still())
        at = before.far if before is not None else row["x"] if off else 0.0
        if self._along is not None:
            how, by, keeps = self._goes_along()
        elif by is None:
            by = to - at
        self.__dict__["_aside"] = self._goes_aside(by)
        how, more = self._by_step(how, by), self._more | ({"facing": "us"} if self._aside else {})
        if before is not None:
            walk = before._walk.then(by, how, **more)
        else:
            walk = Going(rig.limbs, by, how, ground=self._ground, row=row if off else None, first=more["first"]) if isinstance(rig.limbs, Legs) else \
                G.Walk(rig.skeleton, by, how, sole=rig._sole, ground=self._ground, begins=None, row=row if off else None, **more)
        # `far`: how far the figure is then from where it was drawn, along the ground.
        self.__dict__.update(_walk=walk, _sets_off=walk.stops[-2], _was=row, _broke_off=off, far=float(walk.parts[-1].falls[-1]), steps=walk.parts[-1].steps, _keeps=keeps,
                             _takes=frozenset(before._late_ones) if before is not None else frozenset())
        self._work_out()

    def _goes_along(self) -> tuple[list, float, tuple]:
        """The same beside another who walks: in which manner, how far, and how far it is to be at which seconds."""
        lead, rig = self._along, self._rig
        self.__dict__["_with"] = lead._rows
        t, x = lead._goes_by_time()
        far = (x - x[0]) * (self._across(rig) / self._across(lead._rig))
        by, leg = float(far[-1]), rig.limbs.leg
        if abs(by) < .05 * leg:
            raise ValueError(f"along: beside {lead._rig!r} it has nowhere to go: that one stays where it is")
        gone = np.maximum.accumulate(far * math.copysign(1, by))
        here = np.r_[True, np.diff(gone) > 1e-7 * gone[-1]]
        fast = np.gradient(gone, t)
        fast = gone[-1] / (float((fast > .3 * fast.max()).sum()) * t[1]) / leg  # legs a second, while it goes
        if self._goes_aside(by):  # every second step closes the feet
            fast *= 2 * (h := self._how[0]).stride * h.pace / ((to := h.aside()).stride * to.pace)
        how = [as_fast(h, fast, told=self._gait) for h in self._how]
        return how, by, (gone[here], t[here] + (LATE if self._late is None else self._late))

    def _goes_by_time(self) -> tuple[np.ndarray, np.ndarray]:
        """How far it has gone in its own space at so many seconds of its play, and after that until it rests."""
        whole = self.length[1] if self.length[0] == "fixed" else self.seconds
        p = np.linspace(0.0, 1.0 / self._stood, max(math.ceil(whole / self._stood * 60), 2) + 1)
        return p * whole, self._row("x", p) if "x" in self._rows else np.full(len(p), self._was["x"])

    def _set_apart(self, together: list) -> bool:
        """Of walks that set out together, each with as many steps a second, every one after the first sets out so much later. Whether it goes otherwise than it was worked out to."""
        waits = 0.0 if self._along is not None or self._late is None else self._late, 0.0
        if self._along is None and self._late is None:
            beat = self._beat()
            alike = [w for w in together if isinstance(w, Animation) and hasattr(w, "_beat") and w._along is None and w._late is None and abs(w._beat() / beat - 1) < ALIKE]
            later = [(k * GOLDEN) % 1.0 * beat for k in range(len(alike))]
            mine = later[next(k for k, w in enumerate(alike) if w is self)]
            waits = mine, 0.0 if self._made is not None else max(later) - mine
        if waits == self._apart_by:
            return False
        self.__dict__["_apart_by"] = waits
        return True

    def _beat(self) -> float:
        """The seconds that a step of it takes, or a round, as long as it isn't set apart from another."""
        whole = self.length[1] if self._made is None and self.length[0] == "fixed" else self.seconds - sum(self._apart_by)
        return whole / self._walk.parts[-1].closed

    def _goes_over(self, beside, until: float = math.inf) -> tuple:
        """How far one that is seen from several sides goes over the paper by a second of the walk's play, frame by frame as the film has it: to where it is turned just then, which acts `beside`
        the walk may say. Across, up, and on its feet alone."""
        state, rig, turn = _script(), self._rig._itself, (TURN, "view")
        (begins, ends), rate = state.times(self), float(state._scene().frame_rate)
        rests = ends if self._eased else begins + (ends - begins) / self._stood
        at = np.arange(math.ceil(begins * rate - 1e-6), math.ceil(min(rests, until) * rate - 1e-6) + 1) / rate
        if not len(at) or "x" not in self._rows:
            return 0.0, 0.0, 0.0
        looks, x = np.full(len(at), float(now([rig._turned_to()], "a turn")[0])), self._row("x", [_gone(self, float(t)) for t in at])
        turned = sorted((a for a in beside if isinstance(a, Act) and a._rig is rig and turn in a._ways), key=lambda a: state.times(a)[0])
        for k, a in enumerate(turned):
            goes = np.array([_gone(a, float(t)) for t in at])
            looks = np.where((goes > 0) | (k == 0), [a._values_at(float(g))[rig._said[turn]] for g in goes], looks)
        on = rig.skeleton.profile * np.diff(x, prepend=self._was["x"])
        return float((on * np.sin(looks)).sum()), float((-DOWN * on * np.cos(looks)).sum()), float(x[-1] - self._was["x"])

    def _in_play(self, play: int, later: float, about) -> None:
        """The script has come to the play of it, and works out when all of that begins (`ScriptState.played`)."""

    def _has_played(self) -> None:
        """The script has come past the walk: how far it took one that is seen from several sides."""
        others, rig = self.__dict__.pop("_others", ()), self._rig._itself
        if rig._views is not None:
            rig._walked[id(_script()), id(self)] = self._goes_over(others)

    def _starts_here(self, state) -> None:
        """The script has come to where the walk starts (`ScriptState`)."""
        self.__dict__["_others"] = [x for x, over, *_ in state.acts_with(self) if not over]
        if self._along is not None and not self._along._known:  # whichever of the two is said first
            self._along._starts_here(state)
        apart, row = self._set_apart(state.together(self)), self._stands()
        if apart or not self._as_planned(row):
            self._again(row)
            may = self is state._play or type(state._play) in (Parallel, Sequential) and any(x is self for x in state._play.items)
            if may and self._made is not None and self.length == self._made and self._until is None:  # it is as long as its steps take from there
                self.__dict__.update(length=(length := ("fixed", self.seconds)), _made=length)
        self.__dict__["_known"] = True

    def _as_planned(self, row: dict) -> bool:
        return _same(row, self._was) and (self._along is None or self._with is self._along._rows)

    def _again(self, row: dict) -> None:
        self._begin(row)
        for n in self._moving:
            self._rig._step(n)
        self._rig._settle()

    def _plan(self, compiler) -> None:
        """In a timeline written as one the walks before it are known only now."""
        if self._known:
            return
        rig, latest = self._rig, None
        if self._along is not None:
            compiler.plan(self._along)
        row = rig.limbs.still() | {n: float(t.node.base("value")[0]) for n, t in rig._steps.items()}
        others = [w for w in rig._walks if w is not self and w.mobjects[0] is self.mobjects[0] and id(w) in compiler.intervals]
        if others and id(self) in compiler.intervals:
            mine = compiler.solved_frame(self, "start")
            before = [(at, i) for i, w in enumerate(others) if (at := compiler.solved_frame(w, "start")) < mine]
            latest = others[max(before)[1]] if before else None
        if latest is not None:
            compiler.plan(latest)
            row = latest._after()
        if not self._as_planned(row):
            self._again(row)

    def _after(self) -> dict:
        """The figure's walking numbers when it has been played."""
        return self._was | {n: float(np.interp(self._lands, np.linspace(0, 1, len(v)), v)) for n, v in self._rows.items()}

    def _work_out(self) -> None:
        """The walk's numbers from its first step to its rest, evenly in time."""
        part = self._walk.parts[-1]
        along = np.linspace(0, part.end, round(part.end * G.ROWS) + 1)
        at, (wait, rests) = part.seconds(along), self._apart_by
        if self._keeps is not None:
            x = self._walk.rows(self._sets_off + along)["x"]
            at, wait = G.in_time(along, np.abs(x - x[0]), at, self._keeps, part.steps, 0.0, (len(along) - 1) / part.end)
        stands = wait + float(np.interp(part.closed, along, at)) + rests
        whole = max(wait + float(at[-1]), stands)
        t = np.linspace(0, whole, math.ceil(whole * RATE) + 1)
        q = np.interp(t - wait, at, along)
        rows = self._walk.rows(self._sets_off + q)
        # The pose has her legs before the walk, and after it where she stands as she was drawn; the feet stand through both.
        rests = min(part.closed + .9, part.end)
        take, give = _smooth(q / .25), _smooth((rests - q) / (rests - part.closed)) if part.b.drawn else 1.0
        rows["held"] = (self._was["held"] + (1 - self._was["held"]) * take) * give
        if self._broke_off:  # what its first step takes on from the one it broke off in
            rows = {n: v if n == "held" else v + (self._was[n] - v[0]) * (1 - _smooth(q / .7)) for n, v in rows.items()}
        moving = {n: v for n, v in rows.items() if np.ptp(v) > 1e-12 or abs(v[0] - self._was[n]) > 1e-12}
        # Both feet stand: from there on (`_stood`, a share of the whole) arms, back and weight come to rest by themselves.
        stood = 1.0 if self._eased else stands / whole
        late = {n for n, v in moving.items() if np.ptp(v[int(stood * (len(v) - 1)):]) > 1e-9} if stood < 1 else ()
        self.__dict__.update(_rows=moving, _moving=tuple(moving), _table=None, _end={n: float(v[-1]) for n, v in rows.items()}, _stood=stood, _late_ones=late, seconds=whole * stood,
                             _fades={n: 1 - _smooth(q / wide) for n, wide in (("held", .25), ("", .7))} if self._takes else {})

    def _values_at(self, share: float) -> dict:
        """Its numbers and what they are at a share of its time."""
        return {self._rig._step(n): float(self._row(n, share)) for n in self._rows}

    def _row(self, n: str, share):
        """One of its numbers at a share of its time, or at several."""
        row = self._rows[n]
        return np.interp(np.vectorize(self.alpha)(share) if self._eased else np.multiply(share, self._stood), np.linspace(0, 1, len(row)), row)

    def _ends_so(self, row: dict) -> bool:
        return all(abs(row[n] - v) < 1e-6 for n, v in self._end.items())

    def _written(self) -> list:
        return self._handles()[1:]

    def _handles(self) -> list:
        rig = self.mobjects[0]
        return [rig, *(rig._step(n) for n in self._moving)]

    def changes(self) -> list[Change]:
        rig, out = self.mobjects[0], []
        if self._table is None:
            self.__dict__["_table"] = X.SampledTable(0.0, 1.0, np.stack([*self._rows.values(), *self._fades.values()], axis=1))
        after, stood = self._after(), self._stood
        for i, n in enumerate(self._moving):
            takes = n in self._takes  # the walk before it is still coming to rest there

            def at(s, cur, i=i, was=self._was[n], fades=len(self._moving) + (n != "held") if takes else None):
                v = X.sampled(self._table, s, i)
                return (v if fades is None or cur is None else v + (cur[0] - was) * X.sampled(self._table, s, fades)), 0.0

            on = None if self._eased else GoesOn(lambda p, cur, at=at: at(p * stood, cur), 1 / stood if n in self._late_ones else 1.0)
            there = after[n], 0.0
            out.append(Change(rig._step(n).node, "value", lambda p, cur, at=at: at(self.alpha(p), cur), destination=there, goes_on=on, takes=takes,
                              finish=on and (lambda _, there=there: there)))
        return out


def _gone(x, second: float) -> float:
    """How much of an act's or a walk's own time has gone by a second of the play that the script has come to; over 1 for what comes to rest after it (`GoesOn`)."""
    share = _script().gone(x, second)
    if share < 1 or x.rate_func is not linear:
        return share
    begins, ends = _script().times(x)
    return max((second - begins) / (ends - begins), 1.0) if ends > begins else 1.0


def by_step(how: list, leg: float, sole, far: float) -> list:
    """Of several ways of going on two legs, one after the other, a gait for each step of a way so `far`; of one, that one."""
    if len(how) == 1:
        return how
    steps: list = []
    while True:
        steps = [over(how, (k + .5) / (len(steps) + 1)) for k in range(len(steps) + 1)]
        long = leg * sum(g.stride for g in steps)
        # A step ends on the foot that the next one leaves, so it goes no farther than that one's gait lets the legs reach.
        fits = all(leg * g.stride * far / long <= G.farthest(on, leg, sole) for g, on in zip(steps, [*steps[1:], steps[-1]]) if on.double >= 0)
        if long >= far - .5 * leg * how[-1].stride and fits or long > 2 * far + leg * steps[0].stride:
            return steps


def _same(a: dict, b: dict) -> bool:
    return all(abs(a[n] - v) < 1e-9 for n, v in b.items())


def _smooth(u):
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


__all__ = ["Act", "Walk"]
