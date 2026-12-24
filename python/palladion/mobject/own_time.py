"""A layer's own time in an author's words: `delay`, `speed`, `loop`, `drawings`, `time` and `frames_held` (C2; the core's
`Node.own_time` and `Node.shown_frame`).

Each word is held by a tracker of its own beside the layer's node, so a line after a play, a `Do` and `.animate` change it as
they change any number. The last thing before the package is written, `lower` reads what those trackers hold over the film and
writes it as the two expressions, and the trackers go.

**What goes by it.** `frames_held` holds all of the layer, its place and size included: it is on the layer's own node. The
others are the time of what the layer *holds*: they are on a group between the layer and its members. So a walker that comes
round every 1.2 s still walks across the scene, fades in and turns when the script says so of the walker, and a play that
moves one of its parts counts in the walker's time. (Were the layer's own place in it, a loop would never get to the moment at
which the layer comes on.)

**A speed that changes** goes on from where the thing is, so the time shown is the sum of the speed so far; a change of the
others counts at once. Between the changes that sum is a line. While a speed eases from one to another it is a table, since
an ease is any function."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Group, Tracker
from palladion.core.nodes import ReadTarget
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr.containers import expressions, mapped
from palladion.ir import schema_fb as fb

from . import stepping as _stepping
from .making_order import SEQ
from .stepping import CALL
from .values import fold, is_expr

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

WORDS = {"delay": 0.0, "speed": 1.0, "loop": 0.0, "drawings": 0.0, "time": 0.0, "frames_held": 1.0}  # and what each is unsaid
_SOON = 1e-7  # seconds: far under a frame, and over what the sums round
_STEPS = 96  # at least, of the table of a speed that eases, some of them to each frame


class Word(Tracker):
    """What one word says of the layer whose node is `of`: a number, or below 0 the place, from 1, of one of `forms`, a formula
    of the time or a list of holds."""

    NAMES = ("of",)
    READS = True

    def __init__(self, of, word: str):
        super().__init__(label=word, type_name="OwnTime")
        self.of, self.word, self.forms = of, word, []
        self.like, self.unseen, self.at = None, False, 0  # what it was copied from, whether as a state of the script, at which line
        self.casts = "time"  # it lies beside the layer as a shadow does: no member of anything, and in no box
        self.value = (WORDS[word], 0.0)
        self.me = self

    def copied(self, made) -> None:
        """A copy goes on from what the plays before it have made of the first one's time."""
        from .copying import SHADOW

        self.like, self.me, self.unseen, self.at = self.me, self, SHADOW[0] > 0, next(SEQ)


# -- what an author says -------------------------------------------------------------------------------------------------------
def _taken(word: str, v):
    """`v` as an author gives it for `word`, as (a number or an expression, or None) and a form."""
    if word == "time":
        if v is None:
            return 0.0, None
        if callable(v) and not is_expr(v):
            v = v(X.time())
        v = fold(v)
        if isinstance(v, bool) or not isinstance(v, (int, float)) and not is_expr(v):
            raise TypeError(f"time= is a function of the scene's time in seconds that gives another (`lambda t: 3 * X.sin(t / 3)`), "
                            f"an expression, or a number to stand still at, not {type(v).__name__}")
        if not is_expr(v) and not math.isfinite(v):
            raise ValueError(f"time= is a finite number of seconds, not {v}")
        return None, X.lift(v)
    if word == "frames_held":
        if v is None:
            return 1.0, None
        holds = tuple(v) if isinstance(v, (list, tuple)) else (v,)
        if not holds or any(isinstance(h, bool) or is_expr(fold(h)) or float(h) != int(h) or h < 1 for h in holds):
            raise ValueError(f"frames_held= is how many frames each drawing is held, a whole number from 1, or a list of them that "
                             f"comes round, not {v!r}")
        return (float(holds[0]), None) if len(holds) == 1 else (None, tuple(int(h) for h in holds))
    if v is None:
        return WORDS[word], None
    v = fold(v)
    if isinstance(v, bool) or not isinstance(v, (int, float)) and not is_expr(v):
        raise TypeError(f"{word}= is a number, not {type(v).__name__}")
    if is_expr(v):
        if word != "delay":
            raise NotImplementedError(
                f"{word}= is a number, not a value that changes: " + ("the time shown would be the sum of it over the film. Say "
                "the time itself, `time=lambda t: ...`, or change the speed on the timeline, `x.animate.set(speed=...)`"
                if word == "speed" else f"change it at a line, `x.set({word}=...)`"))
        return v, None
    v = float(v)
    if not math.isfinite(v):
        raise ValueError(f"{word}= is a finite number, not {v}")
    if word == "loop" and v <= 0:
        raise ValueError(f"loop= is how many seconds a round takes, more than 0, not {v:g} (None ends it)")
    if word == "drawings" and (v < 1 or v != int(v)):
        raise ValueError(f"drawings= is how many pictures a round is held to, a whole number from 1, not {v:g} (None ends it)")
    return v, None


def say(h, changes: dict, later: bool) -> list:
    """Has the layer `h` say `changes` of its time, and gives what the trackers hold then, as (node, property, components).
    `later`: an animation says it, and what is there before stays."""
    said = {**h.__dict__.get("_said_time", {}), **changes}
    said = {w: v for w, v in said.items() if v is not None}
    if said.get("time") is not None and (beside := [w for w in ("delay", "speed", "loop", "drawings") if w in said]):
        raise ValueError(f"time= says all of {h!r}'s time, and {', '.join(f'{w}=' for w in beside)} beside it say it otherwise: "
                         f"write it in the formula, or end it, `x.set(time=None)`")
    if "drawings" in said and "loop" not in said:
        raise ValueError("drawings= is how many pictures a round is held to: say how long a round is, `loop=`, too; or how many "
                         "frames of the film each is held, `frames_held=`")
    taken = {w: _taken(w, v) for w, v in changes.items()}
    words, out = dict(h.__dict__.get("_own_time", {})), []
    for w, (number, form) in taken.items():
        if w not in words:
            if form is None and not is_expr(number) and number == WORDS[w]:
                continue
            words[w] = Word(h.node, w)
        if form is not None:
            words[w].forms = [*words[w].forms, form]
            number = -float(len(words[w].forms))
        out.append((words[w], "value", (number, 0.0)))
    h.__dict__["_said_time"] = said
    h.__dict__["_time_turns"] = later or h.__dict__.get("_time_turns", False)
    if len(words) != len(h.__dict__.get("_own_time", {})):
        h.__dict__["_own_time"] = words
        _lay(h)
    return out


def _lay(h) -> None:
    """Has the trackers placed beside the layer's node, by whoever places it."""
    from .handle import settling
    from .membership import follow

    mine = list(h.__dict__["_own_time"].values())
    ids = {id(n) for n in mine}
    h.__dict__["_laid_under"] = [*mine, *(n for n in h.__dict__.get("_laid_under", ()) if id(n) not in ids)]
    with settling():
        for p in [ref() for ref in h._parents.values()]:
            if p is not None:
                follow(p)


def restate(h, changes: dict) -> None:
    """Says of `h`, the state of a layer at a line of the script, what an animation has left it with."""
    from .effects import _put

    _put(say(h, changes, later=False))
    h.__dict__["_time_turns"] = True


def shown(h) -> bool:
    """Whether what the layer `h` holds is drawn at another time than the scene's."""
    return any(w != "frames_held" and v != WORDS[w] for w, v in h.__dict__.get("_said_time", {}).items())


def seen(h, part, groups: list) -> list:
    """`groups`, the points of `part` of the layer `h` with their offsets, as a line of the script reads them: what in them goes
    by the time goes by the layer's own. (What a play has made of a part is refused where the script asks,
    `ScriptState.answer`.)"""
    from . import plain_reads
    from .frame import Placed, Turned

    if plain_reads._OFF or not shown(h):
        return groups

    def held(a) -> tuple:
        """What in the points `a` can follow a value."""
        if not isinstance(a, Placed):
            return (a,)
        turn = (a.M.angle, a.M.quaternion) if isinstance(a.M, Turned) else ()
        return a.M, a.c, a.size, turn

    varying = [e for a, off in groups for e in expressions((held(a), off), []) if e.has_time]
    if not varying:
        return groups
    if h.__dict__.get("_time_turns"):
        raise NotImplementedError(f"where a part of {h!r} is follows the time, and the time {h!r} keeps for it changes in the film: "
                                  "read where it is drawn, `part.live.get_center()`, or say how it lies before the film")
    now, new = _now(h), {}
    reader = X.read(ReadTarget(part.node, "property", Group.visible.pid, 0, False))  # what is read in them is as the part sees it
    for e in varying:
        if X.holds(e, X.Op.Read, X.AT, X.SINCE):
            X.moments_made = True
            new[id(e)] = X.Expr(X.AT, e.type, (e, now, reader), 0.0, 0, X.call_site())
        else:
            new[id(e)], = X.replace_leaves([e], lambda x: now if x.op == X.Op.Time else None)
    out = []
    for a, off in groups:
        got = mapped(held(a), new)
        if isinstance(a, Placed):
            M, c, size, turn = got
            if turn:
                M = np.array(M, dtype=object).view(Turned)
                M.axis, (M.angle, M.quaternion) = a.M.axis, turn
            out.append((Placed(a.points, M, c, size), mapped(off, new)))
        else:
            out.append((got[0], mapped(off, new)))
    return out


def _now(h):
    """The time of what `h` holds, as nothing on the timeline changes it."""
    words = h.__dict__["_own_time"]
    said = {w: fold(words[w].base("value")[0]) if w in words else unsaid for w, unsaid in WORDS.items()}
    if said["time"]:
        return words["time"].forms[int(-said["time"]) - 1]
    e = _line(said["speed"], said["delay"])
    return _round(e, said["loop"], said["drawings"]) if said["loop"] else e


def _word(name: str, what: str) -> property:
    def get(self):
        return self.__dict__.get("_said_time", {}).get(name, {"delay": 0.0, "speed": 1.0, "frames_held": 1}.get(name))

    def put(self, value) -> None:
        self._say_time({name: value})

    return property(get, put, doc=what)


class OwnTimeMixin:
    """The words, of a layer: in its constructor, by `set(...)`, at a line after a play, by `P.Do(walker.set, speed=.5)`."""

    delay = _word("delay", "How many seconds later what it holds goes on.")
    speed = _word("speed", "How many times as fast it goes: `walker.animate.set(speed=0)` slows it to a stop. A speed that "
                           "changes goes on from where the thing is.")
    loop = _word("loop", "How many seconds a round takes, after which it begins again; None for one that doesn't.")
    drawings = _word("drawings", "How many pictures a round is held to, or None for as many as it takes.")
    time = _word("time", "Its time as a function of the scene's, in place of the four others: `lambda t: 3 * X.sin(t / 3)`.")
    frames_held = _word("frames_held", "How many frames of the film each drawing is held, its place included: 2 is on twos. A list "
                                       "of holds comes round.")

    def set(self, **kwargs):
        words = {w: kwargs.pop(w) for w in list(kwargs) if w in WORDS}
        if words:
            self._say_time(words)
        return super().set(**kwargs) if kwargs else self

    def _say_time(self, changes: dict) -> None:
        from .effects import _put
        from .handle import _guard_edit, is_view

        if _IN_CALL and CALL.get() is not None:
            raise NotImplementedError(f"an updater does not set the time of {self!r}: give it a formula, `time=lambda t: ...`")
        if is_view(self):
            self._cast_ends_at(say(self._real, changes, later=True), ("time", None, changes))
            return
        for w, v in changes.items():
            _taken(w, v)  # refused where it is written, before the film is asked
        _guard_edit(self)
        _put(say(self, changes, later=False))


# -- as the package has it -------------------------------------------------------------------------------------------------------
def lower(compiler) -> None:
    """Writes what the layers of the scene say of their time as `Node.own_time` and `Node.shown_frame`, and takes the trackers
    that held it out of the tree."""
    words: dict[int, dict] = {}
    stack = [compiler.core.root]
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        for c in n.children:
            if isinstance(c, Word):
                words.setdefault(id(c.of), {})[c.word] = c
    if not words:
        return
    from palladion.timeline.moments import _Moments

    film = _Film(compiler, _Moments(compiler))
    for said in words.values():
        node = next(iter(said.values())).of
        if (held := said.pop("frames_held", None)) is not None:
            node.shown_frame = film.holds(held)
        if said and (own := film.time(said)) is not None:
            inner = Group(type_name="OwnTime")
            inner.site = node.site
            mine = [c for c in node.children if c.group_part == fb.Part.Content]
            at = min((node.children.index(c) for c in mine), default=len(node.children))
            node.children[:] = [c for c in node.children if c.group_part != fb.Part.Content]
            node.children.insert(at, inner)
            inner.parent, inner.children = node, mine
            for c in mine:
                c.parent = inner
            inner.own_time = own
            film.come_and_go(node, inner)
            film.refuse_unreached(node, inner)
    stack = [compiler.core.root]
    while stack:
        n = stack.pop()
        if any(isinstance(c, Word) for c in n.children):
            n.children[:] = [c for c in n.children if not isinstance(c, Word)]
        stack.extend(n.children)


class _Film:
    """What the words hold over the film."""

    def __init__(self, compiler, moments):
        from palladion.core.reach import interval_frames

        self.compiler, self.moments, self.frame = compiler, moments, compiler.core.frame
        self.frames, self.length = ({}, 1) if compiler.root_item is None else \
            interval_frames(compiler.core, compiler.table_frames, compiler.known_frames)

    def _span(self, clip) -> tuple:
        start, end = self.frames[id(clip.interval)]
        return start * self.frame, end * self.frame

    # -- a word's changes ------------------------------------------------------------------------------------
    def _spans(self, word: Word) -> list:
        """The changes of `word` as (first Flick, last Flick, the line that makes it): of what it was copied from up to then,
        what the copy itself says, and its own."""
        own = [(*self._span(c), getattr(self.compiler.item_of.get(id(c.interval)), "_made_seq", 0)) for c in word.clips("value")]
        turn = self._turn(word)
        earlier = [] if turn is None else [*(x for x in self._spans(_like(word)) if x[2] < word.at), (turn, turn, word.at)]
        return [*earlier, *sorted(own)]

    def _turn(self, word: Word) -> int | None:
        """The Flick from which on a copy goes by its own word: what it was copied from has changed by then for the last time."""
        like = _like(word)
        return None if like is None else max((e for _, e, line in self._spans(like) if line < word.at), default=None)

    def _value(self, word: Word, flicks: int, side: str = "now"):
        """What `word` holds from an instant on, or (`side` "left") just before it: a number, or the expression of a delay that
        follows one."""
        from palladion.timeline.moments import _When

        self.moments.reader = word  # it changes in the time around the layer
        turn = self._turn(word)
        if turn is not None and (flicks < turn or flicks == turn and side == "left"):
            return self._value(_like(word), flicks, side)
        return fold(self.moments.property(word, "value", 0, _When(flicks / FLICKS_PER_SECOND, flicks, side)))

    def _steps(self, word: Word) -> list:
        """What a word that changes at once holds, as (from which Flick, the number)."""
        out = [(0, self._value(word, 0, "left"))]
        for start, end, _ in self._spans(word):
            if (v := self._value(word, end)) != out[-1][1]:
                out.append((start, v))
        return out

    # -- the frame shown ----------------------------------------------------------------------------------------
    def holds(self, word: Word):
        """`shown_frame`, None where every frame shows its own. A drawing is held from the frame on at which that was said."""
        k = X.param(0)
        pieces = []
        for flicks, n in self._steps(word):
            first = flicks // self.frame
            of = word.forms[int(-n) - 1] if n < 0 else (int(n),)
            pieces.append((first, k if of == (1,) else _held(k - first, of) + first if first else _held(k, of)))
        out = pieces[-1][1]
        for (_, e), (until, _) in zip(pieces[-2::-1], pieces[:0:-1], strict=True):
            out = X.where(k < until, e, out)
        return None if out is k else out

    # -- the time shown -----------------------------------------------------------------------------------------------
    def time(self, said: dict):
        """`own_time`, None where it is the scene's."""
        steps = {w: self._steps(said[w]) for w in ("loop", "drawings", "time") if w in said}
        sums = self._sums(said.get("speed"), said.get("delay"))
        out = until = None
        for t in sorted({t for s in (*steps.values(), sums) for t, _ in s}, reverse=True):
            form, loop, drawings = (_at(steps[w], t) if w in steps else 0.0 for w in ("time", "loop", "drawings"))
            e = said["time"].forms[int(-form) - 1] if form else _at(sums, t)
            e = _round(e, loop, drawings) if loop and not form else e
            out = e if out is None else X.where(X.time() < until / FLICKS_PER_SECOND - _SOON, e, out)
            until = t
        return None if out is X.time() else out

    def _sums(self, speed: Word | None, delay: Word | None) -> list:
        """The time shown but for the rounds, as (from which Flick, an expression of the scene's time)."""
        now, second = X.time(), 1 / FLICKS_PER_SECOND
        spans = [x[:2] for w in (speed, delay) if w is not None for x in self._spans(w)]
        turn = max((t for w in (speed, delay) if w is not None and (t := self._turn(w)) is not None), default=None)

        def reader(word, unsaid: float):
            if word is None:
                return lambda t, side="now": unsaid
            if turn is None or _like(word) is not None:
                return lambda t, side="now": self._value(word, t, side)
            # A copy says it, of what never did: it counts from where the copy takes over.
            return lambda t, side="now": unsaid if t < turn or t == turn and side == "left" else self._value(word, t, side)

        pace, lag = reader(speed, 1.0), reader(delay, 0.0)
        if not spans:
            return [(0, _line(pace(0), 0.0 if delay is None else fold(delay.base("value")[0])))]
        marks = sorted({0, *(t for x in spans for t in x)})
        if delay is not None and _follows(delay):
            raise NotImplementedError("a delay that follows a value, of a thing whose delay or speed also changes on the timeline: say "
                                      "its time itself, `time=lambda t: ...`")
        out, shown = [], -pace(0, "left") * lag(0, "left")
        for a, b in zip(marks, [*marks[1:], None], strict=True):
            shown -= pace(a) * (lag(a) - lag(a, "left"))
            if b is None or not any(s < b and e > a for s, e in spans):
                s = pace(a)
                start = shown - s * a * second
                out.append((a, (now if s == 1 else s * now) + start if s else X.const(shown)))
                shown += 0.0 if b is None else s * (b - a) * second
                continue
            frames = (b - a) // self.frame  # it changes over whole ones, so what a frame shows is on the table
            steps = frames * math.ceil(_STEPS / frames)
            table, step = [shown], (b - a) / steps
            for k in range(steps):
                first, middle, last = (round(a + step * (k + j / 2)) for j in range(3))
                side = "left" if last == b else "now"
                mean = (pace(first) + 4 * pace(middle) + pace(last, side)) / 6  # Simpson's rule
                table.append(table[-1] + mean * (step * second - (lag(last, side) - lag(first))))
            shown = table[-1]
            out.append((a, X.sampled(X.SampledTable(a * second, b * second, table), now)))
        return out

    # -- when its parts are there -----------------------------------------------------------------------------------------
    def come_and_go(self, node, inner) -> None:
        """Takes from the parts under `inner` when they come and go with the layer: presence says it of each, in the film's time,
        and the layer's own node says it for them. What is left is what a part does by itself while the layer is there."""
        whole = self._presence(node)
        if whole is None:
            return
        base, steps, *_ = whole
        there, on = [], 0 if base else None  # the frames the layer is there, as (from, until)
        for frame, v, _ in steps:
            if v and on is None:
                on = frame
            elif not v and on is not None:
                there, on = [*there, (on, frame)], None
        there += [(on, math.inf)] if on is not None else []
        stack = list(inner.children)
        while stack:
            n = stack.pop()
            stack.extend(n.children)
            if (own := self._presence(n)) is None:
                continue
            base, steps, carrier, prop = own
            now, kept = None, []
            for (a, v, clip), (b, *_) in zip([(-1, base, None), *steps], [*steps, (math.inf,)], strict=True):
                if v != now and any(a < end and b > start for start, end in there):
                    if now is not None:
                        kept.append(clip)
                    else:
                        base = v
                    now = v
            for _, _, clip in steps:
                if not any(clip is k for k in kept):
                    carrier.drop_clip(clip)
            setattr(carrier, prop, base if now is not None else 1.0)

    def _presence(self, n) -> tuple | None:
        """Whether `n` is there from the start and from which frames on it is or isn't, as (that, [(frame, whether, clip)], the
        node that holds it, by which property): itself, or where the author's own `visible` follows something a tracker that
        `presence_target` made. None where nothing says it, or something else than such steps does."""
        carrier, prop, base = n, "visible", n.base("visible")
        if is_expr(base):
            made = {id(t) for t in self.compiler.__dict__.get("presence_trackers", ()) if t.label.startswith("presence of ")}
            carrier = next((r.node for r in X.reads_in([base]) if id(r.node) in made), None)
            if carrier is None:
                return None
            prop, base = "value", fold(carrier.base("value")[0])
        clips = carrier.clips(prop)
        if any(c.kind != "tween" or c.start != c.end or is_expr(c.end[0]) for c in clips) or n.keeps_time() and carrier is not n:
            return None
        steps = sorted(((self.frames[id(c.interval)][0], c.end[0] != 0, c) for c in clips), key=lambda s: s[0])
        return base != 0, steps, carrier, prop

    # -- what no frame would show ----------------------------------------------------------------------------------------
    def refuse_unreached(self, node, inner) -> None:
        """Refuses a change of a part that the thing's own time never comes to, since it begins again before."""
        clips, stack = [], list(inner.children)
        while stack:
            n = stack.pop()
            stack.extend(() if n.keeps_time() else n.children)
            clips += [(self._span(c)[0], c, n) for c in n.clips()]
        clips = [c for c in clips if c[0] > 0]
        if not clips or X.holds(inner.own_time, X.Op.Read, X.AT, X.SINCE):
            return
        from palladion.core.reach import _at as at_time
        from palladion.ir.diagnostics import DiagnosticError

        start, clip, part = max(clips, key=lambda c: c[0])
        end = max(self.length, 1) * self.frame
        many = max(1, min(end // self.frame, 2000))
        last = max(at_time(inner.own_time, end * k / many / FLICKS_PER_SECOND) or 0.0 for k in range(many + 1))
        if start / FLICKS_PER_SECOND <= last + end / many / FLICKS_PER_SECOND:
            return
        from palladion.mobject.membership import _label

        raise DiagnosticError(
            "OWN_TIME_NOT_REACHED",
            f"{clip.prop.name} of {_label(part)} changes at {start / FLICKS_PER_SECOND:g} s of the time that {_label(node)} keeps for what "
            f"it holds, which never goes past {last:.4g} s", *clip.site[:2])


def _like(word: Word) -> Word | None:
    """What `word` was copied from, past the states of the script, which no film shows."""
    like = word.like
    while like is not None and like.unseen:
        like = like.like
    return like


def _line(speed: float, delay):
    t = X.time() if not is_expr(delay) and delay == 0 else X.time() - delay
    return t if speed == 1 else speed * t


def _follows(word: Word) -> bool:
    """Whether `word` is, at any time, a value that changes by itself."""
    said = [word.base("value"), *(v for c in word.clips("value") for v in (c.end, c.expr))]
    return any(is_expr(fold(x)) and fold(x).has_time for v in said if isinstance(v, tuple) for x in v) or \
        (like := _like(word)) is not None and _follows(like)


def _at(steps: list, t: int):
    return next(v for start, v in reversed(steps) if start <= t)


def _held(k, holds: tuple):
    """The frame at which the drawing began that is shown at frame `k`, each held as long as `holds` says, over and over."""
    whole = sum(holds)
    first = whole * X.floor(k / whole)
    start, begun = 0.0, 0
    for h in holds[:-1]:
        begun += h
        start = X.where(k - first < begun, start, float(begun))
    return first if len(holds) == 1 else first + start


def _round(e, loop: float, drawings: float):
    """`e` brought round every `loop` seconds, held to `drawings` pictures. A time that is short of a new round or a new drawing
    by no more than what the sums round is at it."""
    into = X.mod(e + _SOON, loop)
    return X.floor(into * (drawings / loop)) * (loop / drawings) if drawings else into - _SOON
