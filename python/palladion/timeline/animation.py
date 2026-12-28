"""Animations as values, and the timeline's groups (C3 AD5; owner V3).

An animation does nothing until it is a leaf of the scene's timeline:
`scene.timeline = Sequential(...)`, where `Sequential` and `Parallel` nest and
`Sequential.add(...)` appends. A leaf or group takes `.delay(s)`, which starts it `s` seconds
after it would otherwise start (`delays.py`), or `.at(point)`, and `.until(point)`:
a point is a narration cue, another item's `.start` or `.end`, either of them with
seconds added or taken (`cue + .5`), or seconds from the scene's start.

Length: `run_time=d` is fixed (whole frames when `d` is whole frames, else the window
of the frames either side of it); `run_time=(lo, hi)` is elastic and stretches to a
pinned successor (`hi=None` is unbounded). `Wait(d)` is a fixed hold, `Hold()` an
elastic one, and in a `Sequential` a child pinned with `.at` is preceded by an
implicit hold, so fixed content plays at its speed and then holds.

**The base class** (what `V5`'s animations are written on). An animation says two
things, both about handles and nodes, never about time:

- *presence* (AD5): `introduces()` (on screen from its start), `introduces_at_end()`
  (on screen from its end, each with the handle whose paint rank it takes, or None),
  `removes()` (off screen from its end), `replaces()` (at its start, one handle off
  screen and another on in its paint slot: a replacement in its source's) and
  `places()` (to the front or back of the paint order at its start);
- *change*: `changes()`, a list of `Change`: per node and property, the value as a
  function of the animation's linear progress `p` (an expression in [0, 1]) and of the
  property's current value when the animation starts (AD7). A value may read other
  nodes, captured at the start (`node.read(..., captured=True)`). `alpha(p, i, n)` is
  Manim's progress of the i-th of n members under the rate function and `lag_ratio`
  (`Animation.get_sub_alpha`). A change that is a tween also says so (`Change.tween`),
  so a lone leaf writes the clip the engine has the longest.

The compile (`compile.py`) turns a lone leaf's changes into clips over its interval and
a lagged group's into one clip per node and property over the group's (AD5, AD7). A clip
that is not a value of a property (a warp of a path's geometry, `compiler.warp`) is
written by `_write_clips(compiler, interval)` over the animation's own interval, a lagged
group's member included: the compile gives such a member an interval of its own at its
lag (`during`). An animation whose whole motion is not a value of progress (a spring,
baked at build) overrides `emit(compiler, interval)` instead, and cannot be a member of a
lagged group.
"""

from __future__ import annotations

import contextvars
import copy as _copy
import functools
import math
import numbers
from collections.abc import Callable
from dataclasses import dataclass
from fractions import Fraction

from palladion.compat import idioms
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import stepping as _stepping
from palladion.mobject.stepping import guard_score as _guard_score
from palladion.rate import linear, smooth
from palladion.mobject.handle import Mobject, family_nodes, take
from palladion.mobject.membership import HELD
from palladion.core import PLACING, Node
from palladion.mobject import edits
from palladion.mobject.plain_reads import SEQ

_IN_CALL = False
_stepping.register(globals())


def _refuse_played_edit() -> None:
    raise DiagnosticError("PLAY_SCRIPT_EDIT",
                          "Scene.play has already used this item to answer pose reads.", *call_site())


def _list_edit(method):
    def guarded(self, *args, **kwargs):
        _guard_score(f"timeline list ({method.__name__})")
        if self._played:
            _refuse_played_edit()
        return method(self, *args, **kwargs)

    return guarded


class _ScoreList(list):
    """Public score lists, including aliases saved before play or before a bake."""

    # A copy is a plain list, not another alias to the score. In particular
    # the updater tracer can probe copyability without replaying guarded writes.
    __copy__ = list.copy

    def __deepcopy__(self, memo):
        detached = memo[id(self)] = []
        detached.extend(_copy.deepcopy(item, memo) for item in self)
        return detached

    _played = False
    __setitem__ = _list_edit(list.__setitem__)
    __delitem__ = _list_edit(list.__delitem__)
    __iadd__ = _list_edit(list.__iadd__)
    __imul__ = _list_edit(list.__imul__)
    append = _list_edit(list.append)
    extend = _list_edit(list.extend)
    insert = _list_edit(list.insert)
    remove = _list_edit(list.remove)
    pop = _list_edit(list.pop)
    clear = _list_edit(list.clear)
    reverse = _list_edit(list.reverse)
    sort = _list_edit(list.sort)


class _Anchor:
    """A point of the timeline: `cue + .5` and `fade.end - .4` are the points that many
    seconds after and before it, and `walk.start + .3*(walk.end - walk.start)` is where three tenths of
    `walk` are over (`_Span`). Reading a new anchor is harmless; editing one retained by
    .at/.until is not."""

    _later = 0  # seconds after the word or the edge it names
    _shares = ()  # `(item, share)`: and that share of how long the item lasts

    @property
    def later(self):
        """How many seconds after the word or the edge it names it is."""
        return self._later + sum(share * _lasts(item)[0] for item, share in self._shares)

    def _reach(self, frame: int, took=None) -> tuple:
        """`later` in Flicks, the least and the most, as what it has a share of lasts whole frames of `frame` Flicks: any
        that its length may be put on, or as many seconds as `took` says."""
        from palladion.core import timing as T

        def whole(s) -> tuple:
            iv = T.make_interval(abs(s), frame=frame)
            ends = Fraction(iv.min, T.FLICKS_PER_SECOND), Fraction(iv.max, T.FLICKS_PER_SECOND)
            return ends if s >= 0 else (-ends[1], -ends[0])

        ends = [(Fraction(self.later if not self._shares else self._later),) * 2]
        for item, share in self._shares:
            ends.append(sorted(share * n for n in ((took(item),) * 2 if took is not None else _lasts(item, whole))))
        return tuple(T.to_flicks(sum(x)) for x in zip(*ends))

    def __add__(self, seconds):
        return self._moved(seconds, 1)

    __radd__ = __add__

    def __sub__(self, seconds):
        return self._moved(seconds, -1)

    def _moved(self, seconds, sign: int):
        if isinstance(seconds, _Span):
            return self._made(self._later + sign * seconds.later, (*self._shares, *((x, sign * k) for x, k in seconds.shares)))
        if sign < 0 and isinstance(self, TimePoint) and isinstance(seconds, TimePoint) and self.item is seconds.item is not None:
            whole = (self.which == "end") - (seconds.which == "end")
            return _Span((*(((self.item, Fraction(whole)),) if whole else ()), *self._shares, *((x, -k) for x, k in seconds._shares)),
                         self._later - seconds._later)
        if isinstance(seconds, _Anchor):
            raise TypeError(f"{self!r} {'+' if sign > 0 else '-'} {seconds!r}: only seconds are added to or taken from "
                            "a point of the timeline. The time between two points is not known until the scene is "
                            "built; to fill it, start an animation at one and end it at the other: "
                            "`x.animate(run_time=(0, None)).shift(UP).at(one).until(other)`")
        if isinstance(seconds, bool) or not isinstance(seconds, (int, float, Fraction)) or not math.isfinite(seconds):
            raise TypeError(f"{self!r} {'+' if sign > 0 else '-'} {seconds!r}: only a number of seconds is added to or "
                            "taken from a point of the timeline")
        return self._made(self._later + sign * Fraction(seconds), self._shares)

    def _made(self, later, shares):
        """This point `later` so much, and by `shares`: none or all of the time from a start is that start or that end itself."""
        made, each = _copy.copy(self), {}
        for item, share in shares:
            each[id(item)] = item, each.get(id(item), (item, 0))[1] + share
        if isinstance(self, TimePoint) and id(self.item) in each and (over := (self.which == "end") + each[id(self.item)][1]) in (0, 1):
            made.__dict__["which"] = "end" if over else "start"
            del each[id(self.item)]
        made.__dict__.update(_later=later, _shares=tuple(x for x in each.values() if x[1]))
        return made

    def _said(self, name: str) -> str:
        for item, share in self._shares:
            of = type(item).__name__
            name += f" {'+' if share > 0 else '-'} {abs(float(share)):g}*({of}.end - {of}.start)"
        return name if not self._later else f"{name} {'+' if self._later > 0 else '-'} {abs(float(self._later)):g}"

    def __setattr__(self, name, value):
        if name in self.__dict__:
            _guard_score(f"{type(self).__name__}.{name}")
        super().__setattr__(name, value)

    def __delattr__(self, name):
        _guard_score(f"{type(self).__name__}.{name}")
        super().__delattr__(name)


class _Span:
    """`walk.end - walk.start`, how long `walk` lasts, and a share of it: `.3*(walk.end - walk.start)`, which a point of the
    timeline is moved by."""

    def __init__(self, shares: tuple, later):
        self.shares, self.later = shares, later

    def __mul__(self, by):
        if isinstance(by, bool) or not isinstance(by, (int, float, Fraction)) or not math.isfinite(by):
            raise TypeError(f"{by!r} of the time between two points: a share of it is a number, `.3*(walk.end - walk.start)`")
        by = Fraction(by)
        return _Span(tuple((x, by * k) for x, k in self.shares), by * self.later)

    __rmul__ = __mul__

    def __truediv__(self, by):
        return self * (1 / Fraction(by)) if isinstance(by, (int, float, Fraction)) and by else NotImplemented

    def __repr__(self) -> str:
        return " + ".join([f"{float(k):g} of how long {type(x).__name__} lasts" for x, k in self.shares] + [f"{float(self.later):g} s"] * bool(self.later))


def _given(seconds) -> tuple:
    return Fraction(seconds), Fraction(seconds)


def _lasts(item, whole=_given) -> tuple:
    """How many seconds `item` lasts, the least and the most, where its lengths are numbers: `whole` says it of each."""
    from palladion.core.timing import FLICKS_PER_SECOND

    if isinstance(item, _Group):
        at = last = (Fraction(0),) * 2
        for x in vars(item).get("_as_written", (item.items,))[0]:  # with its delays as words, not as waits (`delays.settle`)
            if x._delay is None and x._at is not None or x._until is not None:
                raise _unknown(item, f"holds a {type(x).__name__} that waits for a moment of the timeline")
            if isinstance(x._delay, tuple):
                raise _unknown(item, f"holds a {type(x).__name__} whose delay stretches")
            last = tuple(max(n, sum(x)) for n, *x in zip(last, at, whole(x._delay or 0), _lasts(x, whole)))
            at = last if isinstance(item, Sequential) else at
        return last
    if getattr(item, "entry", None) is not None:
        return whole(Fraction(item.entry["media"]["duration_flicks"], FLICKS_PER_SECOND))
    if not hasattr(item, "length"):
        raise _unknown(item, "lasts as long as its words do, which have not been spoken yet")
    kind, seconds, *_ = item.length
    if kind != "fixed":
        raise _unknown(item, "stretches")
    return whole(seconds)


def _unknown(item, why: str) -> Exception:
    return ValueError(f"a share of the time from the start of a {type(item).__name__} to its end: it {why}, and how long it lasts is found "
                      "with the whole timeline. Give a number of seconds in place of the share, or give it a run_time= that is a "
                      "number")


class TimePoint(_Anchor):
    """The start or end of a timeline item, to anchor another item to."""

    def __init__(self, item, which: str):
        self.item, self.which = item, which

    def __repr__(self) -> str:
        return self._said(f"{type(self.item).__name__}.{self.which}")


_BOTH = ("{0}: `.at(...)` says the moment it starts, so it takes no `.delay(...)`; to start some seconds after that moment "
         "add them to it, `.at(x + s)`")


def told(point) -> None:
    """Notes on the item that `point` names that something other than an item of the timeline asks when it is, so that
    a frame's own timeline has it as the whole one has (`later.py`)."""
    item = getattr(point, "item", None) or getattr(point, "narration", None)
    if item is not None:
        item.__dict__["_told"] = True


def _seconds(v, what: str):
    if isinstance(v, bool) or not isinstance(v, (int, float, Fraction)):
        raise TypeError(f"{what}: seconds, not {type(v).__name__}")
    if not math.isfinite(v) or v < 0:
        raise ValueError(f"{what}: a finite number of seconds >= 0, got {v!r}")
    return v


def _length(run_time, what: str):
    """("fixed", d) or ("elastic", lo, hi); hi is None when unbounded."""
    if isinstance(run_time, tuple):
        if len(run_time) != 2:
            raise ValueError(f"{what}: an elastic run_time is (lo, hi)")
        lo = _seconds(run_time[0], what)
        hi = run_time[1]  # the unbounded sentinel is a number's: an expression is never compared
        unbounded = hi is None or isinstance(hi, numbers.Real) and not isinstance(hi, bool) and hi == math.inf
        hi = None if unbounded else _seconds(hi, what)
        if hi is not None and hi < lo:
            raise ValueError(f"{what}: run_time (lo, hi) needs lo <= hi, got {run_time!r}")
        return ("elastic", lo, hi)
    return ("fixed", _seconds(run_time, what))


def _pin(item, name: str, point, late):
    """Holds `item`'s start (`name` "at") or end ("until") to `point`, which it may miss by `late` seconds."""
    what = f"{type(item).__name__}.{name}"
    point = _point(point, item, what)
    if late is not None:
        _seconds(late, f"{what}(late=...)")
    for x, _ in getattr(point, "_shares", ()):
        if x is item:
            raise ValueError(f"{what}: an item cannot be anchored to itself")
        if "length" in vars(x):  # (one that is counted when it is first read is not read here)
            _lasts(x)
    setattr(item, f"_{name}", point)
    vars(item)["_waits"] = {**item._waits, name: (.5 if late is None else late, call_site())}
    return item


def _point(point, item, what: str):
    from palladion.narration.narration import NarrationCue

    if not isinstance(point, (TimePoint, NarrationCue)):
        if isinstance(point, Item):
            raise TypeError(f"{what}: a {type(point).__name__} is not a point in time; write its `.start` or its `.end`")
        _seconds(point, what)
    if isinstance(point, TimePoint) and point.item is item:
        raise ValueError(f"{what}: an item cannot be anchored to itself")
    return point


def _stamping(init):
    """`init` that gives the item its place in the making order when the outermost
    constructor of that item returns (`Item`)."""

    @functools.wraps(init)
    def __init__(self, /, *args, **kwargs):  # `self` positional-only: a keyword may be named "self" (`**extra`)
        if _IN_CALL and (call := _stepping.CALL.get()) is not None:
            call.refuse_item(self)  # before even the subclass's own constructor runs
        if _stepping.TRACING.traces:
            _guard_score(f"the timeline by making a {type(self).__name__}")
        d = self.__dict__
        outer = not d.get("_making")
        if outer:
            d["_making"] = True
        try:
            init(self, *args, **kwargs)
        finally:
            if outer:
                d.pop("_making", None)
        if outer:
            d["_made_seq"] = next(SEQ)
            edits.snapshot(self)

    __init__._stamps = True
    return __init__


_SCORE_LISTS = ("items", "animations", "timings")


class Item:
    """A node of the timeline tree: an animation, a narration, or a group. Each takes its
    place in the making order the script's base edits share (`_made_seq`, `mobject.edits`) when
    its construction ends, so an edit its own constructor makes is before it."""

    # What few items have, asked of every one: answered here, not by an exception (`Mobject._equation`).
    _native_beat = False
    _no_play = False  # whether it is what a script does between two plays (an updater put on or taken off, a `Do`)
    _reshapes = None  # the object whose family it leaves drawn otherwise (a `Transform`'s source)
    _delay = None
    _waits: dict = {}  # "at", "until" -> by how many seconds it may come after that moment, and the line that says so
    _layout_calls = None
    _called_off = False  # whether something later has all that it was to take off (a compile's: `takeover.Returns`)

    def _guard_recording(self, name: str) -> None:
        _guard_score(f"{type(self).__name__}.{name}")
        if "_play_site" in self.__dict__:
            _refuse_played_edit()

    def _mark_played(self, site) -> None:
        # Freeze in place: a saved list or bound list method is still this score's.
        self._play_site = site
        vars(self)["_play_seq"] = next(SEQ)
        for name in _SCORE_LISTS:
            values = self.__dict__.get(name)
            if isinstance(values, _ScoreList):
                values._played = True

    def _guard_write(self, name):
        if _IN_CALL or _stepping.TRACING.traces:
            _guard_score(f"{type(self).__name__}.{name.lstrip('_')}")
        # Every public parameter can affect the pose already replayed by
        # ScriptState. The anchors are the private storage of at()/until().
        # Compile-local results and projected operands go directly in vars(item).
        if "_play_site" in self.__dict__ and (not name.startswith("_") or name in ("_at", "_until", "_delay")):
            _refuse_played_edit()

    def __setattr__(self, name, value):
        self._guard_write(name)
        if name in _SCORE_LISTS and isinstance(value, list) and not isinstance(value, _ScoreList):
            value = _ScoreList(value)
        super().__setattr__(name, value)

    def __delattr__(self, name):
        self._guard_write(name)
        super().__delattr__(name)

    def __init__(self):
        self._at = None
        self._until = None
        self.site = call_site()

    def __init_subclass__(cls, **kwargs) -> None:
        super().__init_subclass__(**kwargs)
        init = cls.__dict__.get("__init__")
        if init is not None and not getattr(init, "_stamps", False):
            cls.__init__ = _stamping(init)

    def _prepare(self) -> None:
        """Asked of every item at the hand-over, after the scene's tree is settled and
        before any clip is written: what an item reads of its subjects' members it reads
        here, since no handle's members may change once the clips are being written
        (`handle.emitting`). Members an item needs declared (an equation's glyphs, which
        declaring asks a provider for) it names in `_members_needed`, which the hand-over
        declares before any item prepares; a declaration made here would come after an
        earlier item had prepared.
        Every item of the tree is asked, groups' and successions' members included, in
        authored order, under `settling()`, after every handle any item names in
        `_members_needed` is declared; it is asked again at each hand-over (a scene
        written twice), so what it keeps it computes afresh. It has no compiler: what an
        animation decides from the rest of the timeline it decides in
        `Animation._plan(compiler)`, which the compile asks after this."""

    def _said(self) -> list:
        """What it says of its objects that is no value of progress, from the moment it starts:
        `(what, object, value)`, where `what` is "z_index", "visible", "order" ("front", "back", "last": in
        front if it is on screen already, or `("under", another)` and `("over", another)`) or "foreground" (whether it is in
        it; None takes it off as `scene.remove` does: a member that is in it by itself stays)."""
        return self.__dict__.get("_says", ())

    def _members_needed(self) -> list:
        """The handles this item needs drawn by their members in this export: an equation
        or text it reveals or lags glyph by glyph. The hand-over declares each, and every
        handle it reaches that declares members when asked (`_resolve_for_view`), before
        any item prepares, so whether a typeset is drawn by its glyphs is decided once per
        export from what the whole timeline names, never by which item prepares first or
        by a read. Declaring stays (as a part access does); a handle declared already is
        left as it is. None by default."""
        return []

    def at(self, point, *, late=None):
        """Starts this item at `point`: a narration cue, another item's `.start` or
        `.end`, either with seconds added or taken (`cue + .5`, `fade.end - .4`), or
        seconds from the scene's start. Where what comes before it is still running
        then, it waits for that up to half a second, with a warning; late=0 requires
        the moment exactly, late=1 allows a second. Returns the item."""
        if self._delay is not None:
            raise ValueError(_BOTH.format(type(self).__name__))
        return _pin(self, "at", point, late)

    def delay(self, seconds):
        """Starts this item `seconds` after it would otherwise start: in a play or a
        `Parallel` after that one's start, in a `Sequential` after what stands before it has
        ended. Below zero, in a `Sequential`, it starts that long before those have ended.
        `(lo, hi)` is a wait that stretches, as a `run_time` does. Returns the item.

            scene.play(walk, P.FadeIn(note).delay(.8))
            P.Sequential(P.FadeOut(old), P.FadeIn(new).delay(-.3))
        """
        if self._at is not None:
            raise ValueError(_BOTH.format(type(self).__name__))
        what = f"{type(self).__name__}.delay"
        if isinstance(seconds, _Anchor):
            raise TypeError(f"{what}({seconds!r}): seconds, not a moment: `.at({seconds!r})` starts it there")
        if isinstance(seconds, tuple):
            _, *seconds = _length(seconds, what)
            seconds = tuple(seconds)
        else:
            _seconds(abs(seconds) if isinstance(seconds, (int, float, Fraction)) and not isinstance(seconds, bool) else seconds,
                     what)
        self._delay = seconds or None
        self._delay_site = call_site()
        return self

    def until(self, point, *, late=None):
        """Ends this item at `point` (as `at` takes it): elastic content stretches to it,
        fixed content must already end there. As with at(), it may end up to
        half a second late unless you set late=; never early. Returns the item."""
        return _pin(self, "until", point, late)

    def copy(self):
        """Manim's `copy`: an item with the same values and an identity of its own (so it
        is a second place on the timeline), acting on the same handles. A group's items
        are copied with it (a Sequential's or Parallel's items, an animation group's
        animations); an anchor (`at` or `until`) to an item inside the copied tree, or to
        a word of a narration inside it, points to that item's copy, and one to an item
        outside stays."""
        from palladion.narration.narration import NarrationCue

        made: dict[int, Item] = {}
        new = self._copy_tree(made)
        for it in made.values():
            for name in ("_at", "_until"):
                point = getattr(it, name)
                shares = tuple((made.get(id(x), x), k) for x, k in getattr(point, "_shares", ()))
                if isinstance(point, TimePoint) and id(point.item) in made:
                    setattr(it, name, TimePoint(made[id(point.item)], point.which)._made(point._later, shares))
                elif isinstance(point, NarrationCue) and id(point.narration) in made:
                    pin = point._made(point._later, shares)
                    pin.narration = made[id(point.narration)]
                    setattr(it, name, pin)
                elif shares:
                    setattr(it, name, point._made(point._later, shares))
        return new

    def _copy_tree(self, made: dict):
        if id(self) in made:  # reached twice (a wrapper's own copy of what it holds): one copy
            return made[id(self)]
        new = _copy.copy(self)
        new.__dict__.pop("_play_site", None)  # the copy has not played
        if self._delay is not None:
            new.__dict__["_at"] = None  # where a delay had put this one (`delays`)
        new._copy_of = self  # its provenance
        made[id(self)] = new
        held = self._stands_for()
        if held is not None:  # what a wrapper plays is copied with it, kept where it says (`_hold`)
            new._hold(held._copy_tree(made))
        return new

    @property
    def start(self) -> TimePoint:
        return TimePoint(self, "start")

    @property
    def end(self) -> TimePoint:
        return TimePoint(self, "end")

    def _handles(self) -> list:
        """The handles this item names (for the scene's tree and BASE_EDIT_AFTER_TIMELINE)."""
        return []

    def _turns_in_space(self) -> list:
        """The handles this item turns out of the picture's plane, for `spin.stand_apart`."""
        return []

    # -- an item that stands for what it holds ------------------------------------------
    def _stands_for(self) -> Item | None:
        """The item the compile plays in this one's place, or None (this item is itself):
        a wrapper that plays an animation or group it holds answers it (a speed change of
        a `Succession`). The compile and presence then treat this item as a stand-in, a
        copy of the answer with this item's length, anchors, key and line, and its rate
        function `_stand_in_rate(rate)`: its intervals, members, presence, suspension and
        hooks are the stand-in's (this item is asked no hook), and a pin to this item's
        start or end is one to the stand-in's (`played`). Whatever the answer holds the
        scene must reach through this item (`animations`), so the hand-over prepares it;
        a copy of this item holds a copy of it (`_hold`). Asked at each compile; None by
        default."""
        return None

    def _hold(self, held) -> None:
        """Keeps `held` where this item keeps what it stands for (`_stands_for`): `copy`
        asks it of the copy, with a copy of the answer, so the copy plays its own. A
        wrapper overrides it wherever it keeps the answer (`self.anim = held`,
        `self.animations = [held]`); one that computes the answer from its state keeps
        nothing (a no-op)."""
        raise NotImplementedError(f"{type(self).__name__} stands for an item it holds (_stands_for) and does not "
                                  "say where it keeps it: define _hold(self, held), which copy() asks with a copy "
                                  "of the held item, or the copy would share the held tree")

    def _stand_in_rate(self, rate):
        """The rate function what this item stands for plays with in its place
        (`_stands_for`), given `rate`, the one this item plays with: its own `rate_func`,
        or the one an outer wrapper gave it (so a wrapper inside a wrapper composes both).
        `rate` itself by default."""
        return rate

    def _taken(self) -> None:
        """This item joined a timeline tree: its handles' bases are the timeline's from now on."""
        take(self._handles(), self)


@dataclass(eq=False)
class Change:
    """What an animation does to one property of one node: `value(p, current)` gives
    its components at linear progress `p` (an expression in [0, 1]) from `current`,
    the property's components when the animation starts (AD7: its current value on the
    absolute layer). `tween`, when the change is one, is `(start, end, rate)` with
    `start` a value or `FROM_CURRENT`, for a lone leaf to write as a tween."""

    node: object
    prop: str
    value: Callable
    tween: tuple | None = None
    # A scale that is uneven in the scene's plane: right only while the node is not turned,
    # so the compile refuses it on a node another animation turns.
    stretches: bool = False
    # `finish(current)`, what Manim's `finish()` leaves, where it is not `value(1, current)`:
    # a group's (each member's own finish), which is not its progress 1 (under a rate
    # function that turns back, progress 1 is where it began). The clip ends on it.
    finish: Callable | None = None
    # A turn about OUT taken from the scene's coordinates (`.animate`'s lowering): right only
    # while the node is not turned out of the plane and, for a member, while no owner above
    # it is stretched unevenly, so the compile refuses it beside either. A clip of the
    # node's own angle is not one.
    from_scene: bool = False  # after finish: a Change's positional arguments stay as they were
    # The `.animate` chain that wrote it (its builder), None for any other: one chain orders
    # its owner and member edits itself, so the compile weighs only changes of two chains
    # against each other.
    chain: object = None
    # A scale uneven in depth alone (x and y even): right only while the node and what draws
    # it are not turned out of the plane, so the compile refuses it after a rotation writer;
    # a turn about OUT keeps it.
    deepens: bool = False
    # A turn about any axis taken from the scene's coordinates into those of the owners the node is drawn inside
    # (`mobject.spin`): right only while none of them is stretched unevenly, in depth included.
    rigid: bool = False
    # The animations whose changes this one composes (a lagged group's members that write
    # this property, at any depth), empty for an animation's own: who `Compiler.writers` names.
    by: tuple = ()
    # A recorded absolute target at full eased progress. Unlike the
    # interpolant, it doesn't require a known outgoing value at the cut.
    destination: tuple | None = None
    # It says what the property is to be (the turn and the size of a line whose ends are set), not by how much it
    # changes: a value it followed is let go, as a place is by a placement (`timeline.mapped`).
    places: bool = False
    # What says how a move goes with others of its node that overlap it (`timeline.moves`). The part of its clip's
    # progress that is its own: another member of its group can start later or end earlier.
    window: tuple = (0.0, 1.0)
    # It is a displacement, on top of what the moves before it give, whatever it reads: that stays as its clip found it.
    adds: bool = False
    # The writer (an animation) whose moves of this node stand still from this change's start, as far as they have come.
    stops: object = None
    # A turn written on `rotation` that is about OUT, of a node that lies untilted in untilted owners: it leaves the node
    # untilted, so what a tilt would refuse may come after it. And a lean that ends in the picture's plane.
    level: bool = False
    # What it is one property of (`mobject.form.Form`), where it is written at length if its node, or what that is drawn
    # inside, may be turned, stretched or leaned as the animation starts.
    form: object = None

    @property
    def silent(self) -> bool:
        """Whether it leaves its property alone as its form is written now."""
        return self.form is not None and self.form.silent(self.prop)
    # Expressions `places` ends on that go on following what they read, where any other argument of a move holds its end
    # value: where an object that follows a value is put back (`mobject.pose`).
    keeps: tuple = ()
    # It doesn't stop with the animation: how its value goes on until it rests, or the next clip of the property (`timeline.rests.GoesOn`),
    # on `finish`. `value` has all of it come to rest by progress 1, for whoever knows no after.
    goes_on: object = None
    # It goes from wherever the property is: `current` may go on moving, as what was before the animation has it.
    takes: bool = False
    # What the whole move does in the scene, `p -> (A, b, turn)` as `Form.at`, of one that has no form (`rig.together`).
    scene: object = None

    def of(self, value: Callable) -> Change:
        """This change with another `value`: `dataclasses.replace`, for one of every member. What goes on after it does so no more."""
        new = object.__new__(type(self))
        new.__dict__.update(self.__dict__, value=value, goes_on=None, takes=False)
        return new


TRANSFORM = frozenset(PLACING)


def moved(changes, item=None) -> dict:
    """The nodes that `changes` place: `id(node) -> (node, {property: change})`. Of the changes of `item`, a thing that goes along
    with something else that these move has left in `changes` what that doesn't do already (`rig.together.leave`)."""
    out = {}
    for c in changes:
        if c.prop in TRANSFORM:
            out.setdefault(id(c.node), (c.node, {}))[1][c.prop] = c
    if item is not None and HELD[0]:
        from palladion.rig.together import leave

        leave(item, changes, out)
    return out


class Animation(Item):
    """A leaf: a length, and what it does to its subjects over its interval.

    A constructor checks only that each subject is a handle (a core node is refused,
    naming `Mobject(node)`). Families are walked at the compile, never at the author's
    line: a family is live, so a member added after the animation is written is one of
    its subjects, and what an animation refuses about a family (a spring of several
    nodes) is refused when the scene is compiled, at the animation's line.
    """

    # What a second off an elastic length's preferred (its lower bound) costs in the
    # solve, relative to other leaves.
    weight = 1.0

    # The interval this animation's own progress runs over, assigned by the compile before
    # any `_plan`, `changes()` or `emit`: a leaf's, a Succession member's, and a lagged
    # group's member's that writes clips of its own (`_write_clips`). None for a member whose
    # changes are composed into its group's one clip (its progress is the group's, mapped).
    during = None

    # The class default is for stepped updaters and whether a
    # writer may temporarily override a binding. Holding *other* bindings requires
    # an explicit request on the instance (see _expression_hold_roots).
    suspend_mobject_updating = True

    # A placement effect (e.g. the compensating translation of a scale about the
    # centre) can travel with a follower instead of replacing its trajectory.
    _translation_offset = False
    # A native edit holds its map on these channels, not their values.
    _mapped_props = ()
    _takes_over = False  # it moves what follows a value too, though it suspends no updater

    def _local_translation(self, node) -> bool:
        """Whether this writer supplies a displacement from the subject's own pose."""
        return self._translation_offset

    def __init__(self, *mobjects, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 key: str | None = None):
        # An author's subclass whose behaviour is a Manim per-frame hook (`interpolate_mobject`,
        # ...) and that writes no clips of its own: a function of progress here (MANIM_IDIOM).
        idioms.hook_in_use(self, "Animation", unless=lambda cls: cls.emit is not Animation.emit)
        super().__init__()
        _handles_only(mobjects, type(self).__name__)
        self.mobjects = mobjects
        self.length = _length(run_time, f"{type(self).__name__}.run_time")
        self.rate_func = rate_func
        if isinstance(lag_ratio, bool) or not isinstance(lag_ratio, (int, float, Fraction)) \
                or not math.isfinite(lag_ratio):
            raise TypeError(f"{type(self).__name__}.lag_ratio: a finite number, not {lag_ratio!r}")
        self.lag_ratio = lag_ratio
        self.key = key

    @property
    def run_time(self):
        """The preferred length in seconds (an elastic length's lower bound)."""
        return self.length[1]

    @property
    def mobject(self):
        """Manim's one subject: the first of `mobjects` (None for a wait)."""
        return self.mobjects[0] if self.mobjects else None

    def set_rate_func(self, rate_func) -> Animation:
        self.rate_func = rate_func
        return self

    # Manim's `Animation.set_default` (ported from Manim CE 0.20.1, `animation/animation.py`;
    # licences beside this file): changes the defaults of a class's constructor; called
    # with nothing, restores them.
    def __init_subclass__(cls, **kwargs) -> None:
        super().__init_subclass__(**kwargs)
        cls._original__init__ = cls.__init__

    @classmethod
    def set_default(cls, **kwargs) -> None:
        _guard_score(f"{cls.__name__}.set_default")
        if kwargs:
            cls.__init__ = functools.partialmethod(cls.__init__, **kwargs)
        else:
            cls.__init__ = cls._original__init__

    # -- presence (AD5) --------------------------------------------------------------
    def introduces(self):
        """The handles this animation puts on screen at its start."""
        return ()

    def introduces_at_end(self):
        """`(handle, source)` pairs this animation puts on screen at its end, each taking
        `source`'s paint rank, or the top when `source` is None."""
        return ()

    def removes(self):
        """The handles this animation takes off screen at its end."""
        return ()

    def replaces(self):
        """`(handle, source)` pairs: at this animation's start `source` goes off screen and
        `handle` comes on in its paint slot (`ReplacementTransform`'s target, which looks as
        its source does then). A source drawn inside an
        owner (a part of an equation) leaves alone and the handle takes the outermost
        owner's slot, directly above it. Named difference: Manim's clean-up `scene.add`
        draws the target again on top of everything, while here a target drawn inside an
        owner keeps its owner's place in the paint order."""
        return ()

    def places(self):
        """`(handle, "front" | "back")` pairs this animation moves, at its start, to the top
        or the bottom of the paint order among nodes of its `z_index` (Manim's
        `bring_to_front` and `bring_to_back`)."""
        return ()

    def places_at_end(self):
        """`(handle, "front" | "back")` pairs this animation moves, at its end, to the top
        or the bottom of the paint order among nodes of its `z_index`: a clean-up's
        `scene.add` of a handle already on screen (Manim's `Scene.add` re-adds it on top),
        which `introduces_at_end` does not place. Only a node of the scene's own is placed,
        and only one on screen there or one this animation introduces at its end (the
        introduction and the placement are then one, the one asked for); one off screen is
        left alone. Named difference: Manim's `scene.add(part)`
        draws a part again on top of everything, while here a node drawn inside an owner (a
        part of an equation, an `InWorld` member, a laid-out item) keeps its owner's place
        in the paint order."""
        return ()

    # -- change (AD7) ------------------------------------------------------------------
    def subjects(self):
        """The nodes this animation acts on: its subjects' families' (a collection's members')."""
        return family_nodes(self.mobjects, type(self).__name__)

    def outermost_subjects(self):
        """The subjects no other subject holds (through settled node ancestry): what a clip
        of a property a node's subtree inherits (opacity) goes on, so a child selected
        beside its parent is not given the property twice. Placement walks geometry
        apart from this."""
        nodes = self.subjects()
        ids = {id(n) for n in nodes}

        def held(n) -> bool:
            p = n.parent
            while p is not None:
                if id(p) in ids:
                    return True
                p = p.parent
            return False

        return [n for n in nodes if not held(n)]
    def alpha(self, p, index: int = 0, count: int = 1):
        """Manim's progress of member `index` of `count` at linear progress `p`: the rate
        function of `p · ((count - 1) · lag_ratio + 1) - index · lag_ratio`
        (`Animation.get_sub_alpha`)."""
        lag = self.lag_ratio
        if count <= 1 or lag == 0:
            return self.rate_func(p)
        full = (count - 1) * lag + 1
        return self.rate_func(p * full - index * lag)

    def changes(self) -> list[Change]:
        """Per node and property, the value as a function of linear progress and the
        value at the start. A `Wait` changes nothing."""
        return []

    # -- the compile's hooks --------------------------------------------------------------
    def _plan(self, compiler) -> None:
        """Asked by the compile (`compile.py`) once the timeline's intervals exist and
        before any clip is written: what this animation decides from the rest of the
        timeline (whether another animation may change its subject while it plays,
        `compiler.may_change_during`) it decides here and keeps for `changes()` or
        `emit()`. Every animation of the tree is asked, each lagged group and each of its
        members, in authored order: a member's `changes()` is called by its group without
        the compiler, so this is where a member sees it. Asked again at each compile, so
        what it keeps it computes afresh. Not `Item._prepare()`, which runs at the
        hand-over without a compiler, for declarations (what a subject's members need
        from a provider). Does nothing by default."""

    def _check(self, compiler) -> None:
        """Asked by the compile after every animation's clips are written (and before
        presence and paint order): what this animation refuses about the timeline as
        written it refuses here, reading `compiler.writers`, `compiler.before` and
        `compiler.held`, raising at its own line. Every animation of the tree is asked,
        each lagged group and each of its members, in authored order. Does nothing by
        default."""

    def _check_placed(self, compiler) -> None:
        """Asked by the compile once presence has placed every node, on the tree the wire
        writes (after `never_on_screen`): what this animation refuses about where its
        nodes are it refuses here, raising at its own line. Asked as `_check` is. Does
        nothing by default."""

    def _write_clips(self, compiler, interval) -> None:
        """Writes this animation's clips that are not changes of a property (a warp:
        `compiler.warp(node, fn, during=interval)`) over `interval`, its own, on which its
        linear progress runs from 0 to 1. The base `emit` calls it after the changes; for
        a member of a lagged group the compile calls it on the member's own interval,
        placed at its lag, which needs the group (and any group holding it) linear and
        its run time its members' (else refused). Writes nothing by default."""

    def _writes_own_clips(self) -> bool:
        """Whether this animation writes clips of its own (`_write_clips` is overridden)."""
        return type(self)._write_clips is not Animation._write_clips

    def emit(self, compiler, interval) -> None:
        """Writes this animation's clips over `interval` (a core interval): by default
        its changes, a tween where one is, else a clip of progress and of the state at
        the start (AD7), then its own clips (`_write_clips`)."""
        changes = self.changes()
        if "carriers" in vars(compiler):
            changes = compiler.carriers.changes(self, changes)
        record = getattr(compiler, "_record_changes", None)
        if record is not None:
            record(self, changes)
        for c in changes:
            compiler.change(c, interval)
        self._write_clips(compiler, interval)

    def _handles(self) -> list:
        return list(self.mobjects)

    def _expression_hold_roots(self) -> list:
        """Subjects whose otherwise unwritten expressions are explicitly held."""
        return self._suspends_nodes() if self.__dict__.get("suspend_mobject_updating") else []

    def _suspends_nodes(self) -> list:
        """The nodes whose followed properties this animation suspends while it plays
        (Manim's `suspend_mobject_updating`, AD7): its subjects' families' when it suspends
        updating, else none. A group answers for its members (`AnimationGroup`); a wrapper
        that plays what it holds answers with what it holds (or stands for it,
        `_stands_for`). The compile adds what the nodes draw."""
        return list(self.subjects()) if self.suspend_mobject_updating else []

    def _grouped_mobjects(self) -> list:
        """The handles a group holding this animation gathers into its group (Manim's
        `AnimationGroup.group` of its members' `mobject`), whose updaters it suspends: its
        subjects, or the one Manim animates where that differs (`TransformFromCopy`'s target)."""
        return list(self.mobjects)

    def _groupable(self) -> bool:
        """Whether a lagged group can compose this animation's changes (its `emit` is the base's)."""
        return type(self).emit is Animation.emit


Animation._original__init__ = Animation.__init__


# The stand-ins of the compile running now (`played`): one per wrapper for the whole
# compile, so every part of it sees one item; None outside a compile.
_STAND_INS: contextvars.ContextVar = contextvars.ContextVar("stand_ins", default=None)


def manim_flags(item) -> tuple[bool, bool]:
    """Manim's `(is_introducer, is_remover)` for a timeline item: whether it brings its subject on, and whether it
    takes it off. A class of
    Manim's vocabulary (`palladion.animation`, a group of `ManimGroup`) carries Manim's
    keywords, which decide whatever else it introduces or removes (`FocusOn` introduces its
    dot and is no introducer, as Manim's). An item of the timeline's own vocabulary has
    none: it is an introducer where its start brings its own subject on (`introduces()`
    names `mobject`) and a remover where its end takes it off (`removes()`); a group of it
    is neither (Manim's `AnimationGroup`'s defaults), its members each classified alone."""
    from .composition import AnimationGroup

    flags = []
    for name, own in (("introducer", "introduces"), ("remover", "removes")):
        flag = getattr(item, name, None)
        if name == "remover" and item._called_off:
            flag = False
        if flag is not None:
            flags.append(bool(flag))
        elif isinstance(item, AnimationGroup) or not isinstance(item, Animation):
            flags.append(False)
        else:
            subject = item.mobject
            flags.append(subject is not None and any(h is subject for h in getattr(item, own)()))
    return flags[0], flags[1]


def played(item):
    """The item the compile plays in `item`'s place (`Item._stands_for`): `item` itself,
    or the stand-in of what it stands for, followed through a stand-in that stands for
    another. Within a compile each wrapper has one stand-in."""
    seen = 0
    cache = _STAND_INS.get()
    while isinstance(item, Item):
        got = cache.get(id(item)) if cache is not None else None
        if got is None:
            held = item._stands_for()
            got = (item, None if held is None else _stand_in(item, held))  # the wrapper kept alive with it
            if cache is not None:
                cache[id(item)] = got
        if got[1] is None:
            return item
        item = got[1]
        seen += 1
        if seen > 64:
            raise ValueError(f"{type(got[0]).__name__} stands for an item that stands for it again: a wrapper "
                             "holds what it plays, never itself")
    return item


def _stand_in(item, held):
    """A copy of `held` in `item`'s place: its length, anchors, key and line, and the rate
    function it gives (`Item._stand_in_rate`)."""
    stand = _copy.copy(held)
    stand.__dict__.pop("_play_site", None)  # a compile-local copy receives the wrapper's timing
    stand._copy_of = held
    if isinstance(item, Animation):  # a group of the timeline has no length or rate of its own
        stand.length = item.length
        stand.rate_func = item._stand_in_rate(item.rate_func)
    stand._at, stand._until = item._at, item._until
    vars(stand)["_waits"] = item._waits
    stand.key = item.key if getattr(item, "key", None) is not None else getattr(held, "key", None)
    stand.site = item.site
    return stand


def _handles_only(mobjects, what: str) -> None:
    """Refuses what is not a handle; an item names the handles it is given (`edits.name`)."""
    for m in mobjects:
        if not isinstance(m, Mobject):
            if isinstance(m, Node):
                raise TypeError(f"{what} takes handles, not core nodes: wrap it as Mobject(node)")
            raise TypeError(f"{what}: {type(m).__name__} is not a mobject")
    edits.name(mobjects)


# Manim's per-frame and lifecycle methods of an animation raise MANIM_IDIOM (compat/).
idioms.install(Animation, "Animation")


class _WaitConditionRefused(DiagnosticError, TypeError):
    """A Python predicate cannot control playback of a closed package."""


class Wait(Animation):
    """Advance by `run_time` seconds. Live expressions keep evaluating."""

    def __init__(self, run_time=1.0, *, key: str | None = None, stop_condition=None, **gone):
        idioms.refuse_arguments("Wait", gone)
        if stop_condition is not None:
            file, line = call_site()
            raise _WaitConditionRefused("MANIM_IDIOM", f"`Wait(stop_condition=...)`: {idioms.row('top', 'Wait').form}.",
                                        file, line)
        super().__init__(run_time=run_time, rate_func=linear, key=key)


class Hold(Animation):
    """An elastic hold: as long as its pinned successor needs, and free to be zero.
    It costs nothing, so elastic content beside it keeps its preferred length."""

    weight = 0.0

    def __init__(self, *, key: str | None = None):
        super().__init__(run_time=(0, None), rate_func=linear, key=key)


class _Group(Item):
    def __init__(self, *items, **manim_kwargs):
        if manim_kwargs:
            _refuse_group_arguments(type(self).__name__, manim_kwargs)
        super().__init__()
        self.items: list[Item] = []
        self._sites: list = []  # where each item was placed: the group's line, or its .add()'s
        self.add(*items)

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        items, sites = new.__dict__.pop("_as_written", (self.items, self._sites))  # before its delays were settled
        new.items = [it._copy_tree(made) for it in items]
        new._sites = list(sites)
        return new

    def _site_of(self, index: int):
        """Where item `index` was placed (the group's own site when its items were set
        otherwise than by the constructor or `add`)."""
        sites = getattr(self, "_sites", ())
        return sites[index] if len(sites) == len(self.items) else self.site

    def add(self, *items):
        """Appends `items`; returns the group."""
        _guard_score(f"{type(self).__name__}.add")
        for it in items:
            if not isinstance(it, Item):
                refuse_passage(it)
                raise TypeError(f"{type(self).__name__} holds animations, Sequential and Parallel, "
                                f"not {type(it).__name__}")
        self.items.extend(items)
        self._sites.extend([call_site()] * len(items))
        for it in items:
            _take_tree(it)
        return self


def refuse_passage(given) -> None:
    """Of a film's passage (`P.Dissolve`, `P.FadeThrough`) given where an animation is taken: what to write there."""
    if (said := getattr(type(given), "in_a_scene", None)) is not None:
        raise TypeError(f"{said}.")


class GroupArgumentRefused(DiagnosticError, TypeError):
    """Manim's play-level arguments given to a `Sequential` or `Parallel` (MANIM_IDIOM); a
    TypeError too, as any keyword the group does not take."""


# What each timeline group is in Manim's vocabulary: the animation group that takes the arguments.
_GROUP_FORMS = {"Parallel": "AnimationGroup", "Sequential": "Succession"}


def _refuse_group_arguments(name: str, kwargs: dict) -> None:
    """`Parallel(a, b, run_time=2)`: Manim's `play(a, b, run_time=2)` gives every animation of the
    play that run time; a timeline group takes no arguments. Its animation-group form scales its
    members (Manim's `AnimationGroup`: the group's run time over the members' own timings)."""
    known = ("run_time", "rate_func", "lag_ratio")
    unknown = sorted(k for k in kwargs if k not in known)
    if unknown:
        raise TypeError(f"{name}() got unexpected keyword argument(s) {unknown}: it takes animations and groups only")

    def shown(k):
        v = kwargs[k]
        return getattr(v, "__name__", None) or repr(v) if k == "rate_func" else repr(v)

    given = ", ".join(f"{k}={shown(k)}" for k in known if k in kwargs)
    if name == "Parallel":
        why = (f"a timeline group takes no arguments, and Manim's `play(a, b, {given})`, which it stands for, gives "
               "each animation of the play those arguments")
        own = f"`Parallel(FadeIn(a, {given}), FadeIn(b, {given}))`"
        plays = "together"
    else:
        why = "a timeline group takes no arguments: each item keeps its own run time and rate function"
        own = f"`Sequential(FadeIn(a, {given}), FadeIn(b, {given}))`"
        plays = "one after another"
    group = _GROUP_FORMS[name]
    file, line = call_site()
    raise GroupArgumentRefused(
        "MANIM_IDIOM",
        f"`{name}(..., {given})`: {why}. Write `{group}(..., {given})`, Manim's group that plays its animations "
        f"{plays} and scales their timings to its run time, or give each animation its own: {own}", file, line)


@functools.cache
def _states(cls: type, name: str) -> bool:
    """Whether a class of `cls`'s says what `name` is (`ChangeSpeed.animations`)."""
    return any(name in k.__dict__ for k in cls.__mro__)


def held(item) -> list:
    """What `item` holds, its `items` and then its `animations`. Most items hold neither, and asking them
    by `getattr` costs an exception each (`compat.idioms`)."""
    d, cls = getattr(item, "__dict__", {}), type(item)
    out = [*item.items] if "items" in d or _states(cls, "items") else []
    if "animations" in d or _states(cls, "animations"):
        out += item.animations
    return out


def played_again(item, seen: set | None = None, *, played: bool = True):
    """`item`, with a copy in the place of whatever in it has a place on the timeline already: an animation played a second
    time plays again. One held to a moment of the scene can't. `played` False: of a tree given as a whole, where what
    another scene played, which is given up for this one, has no place yet."""
    seen = set() if seen is None else seen
    if played and "_play_site" in item.__dict__ or id(item) in seen:
        if getattr(item, "placed_twice", None) is not None:  # a generated video, which says so itself
            return item
        new = item.copy()
        inside = {id(it) for it in _walk(new)}
        for it in _walk(new):
            vars(it)["_made_seq"] = next(SEQ)
            for name, point in (("at", it._at), ("until", it._until)):
                if point is not None and id(getattr(point, "item", None) or getattr(point, "narration", None)) not in inside:
                    what, (_, line) = type(it).__name__, it.site[:2]
                    raise ValueError(f"the {what} of line {line} has been played, and `.{name}(...)` holds it to one moment of "
                                     f"the scene. To play it again, hold a copy to another: `again = first.copy().{name}(...)`")
        return new
    seen.add(id(item))
    for name in _SCORE_LISTS:
        values = item.__dict__.get(name)
        for k, it in enumerate(values if isinstance(values, list) else ()):
            if isinstance(it, Item) and (new := played_again(it, seen, played=played)) is not it:
                list.__setitem__(values, k, new)
    return item


def _walk(item: Item) -> list:
    out = [item]
    for it in out:
        out += [c for c in held(it) if isinstance(c, Item)]
    return out


def _take_tree(item: Item) -> None:
    stack = [item]
    while stack:
        it = stack.pop()
        it._taken()
        stack.extend(held(it))


class Sequential(_Group):
    """Runs its items back to back."""


class Parallel(_Group):
    """Starts its items together; it ends with the one of the latest preferred end."""


__all__ = ["Item", "Animation", "Change", "TimePoint", "Wait", "Hold", "Sequential", "Parallel", "manim_flags", "played"]
