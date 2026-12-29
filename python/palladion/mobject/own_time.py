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

**Motion blur of one thing** (`set_motion_blur`) is a matter of time too: the film's shutter is open and all else holds still within
each frame (`_hold_the_rest`).

**A speed that changes** goes on from where the thing is, so the time shown is the sum of the speed so far; a change of the
others counts at once. Between the changes that sum is a line. While a speed eases from one to another it is a table, since
an ease is any function."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import FormLamp, FormLight, Group, Tracker
from palladion.core.fields import SampledField
from palladion.core.nodes import ExprPath, Path, SoftPicture, _Paint
from palladion.core.tables import Copies, Lines, Table, worked_out
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr.containers import expressions, mapped
from palladion.ir import schema_fb as fb

from . import stepping as _stepping
from .making_order import SEQ
from .stepping import CALL
from .values import fold, is_expr

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

WORDS = {"delay": 0.0, "speed": 1.0, "loop": 0.0, "drawings": 0.0, "time": 0.0, "frames_held": 0.0}  # and what each is unsaid
_REST = {"translation": (0.0, 0.0, 0.0), "rotation": (0.0, 0.0, 0.0, 1.0), "angle": (0.0,), "skew": (0.0, 0.0, 0.0), "scale": (1.0, 1.0, 1.0)}  # of a node that is as its holder is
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
    if word == "frames_held":  # unsaid, it is held as the layer around it is
        if v is None:
            return WORDS[word], None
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


def restate(h, changes: dict, of) -> None:
    """Says of `h`, the state of the layer `of` at a line of the script, what an animation has left it with."""
    from .effects import _put

    _put(say(h, changes, later=False))
    for w, word in h.__dict__.get("_own_time", {}).items():
        if word.like is None and w in of.__dict__.get("_own_time", {}):  # said since that state was made
            word.like, word.unseen = of.__dict__["_own_time"][w].me, True


def shown(h) -> bool:
    """Whether what the layer `h` holds is drawn at another time than the layer itself is."""
    said = {w: fold(v) for w, v in h.__dict__.get("_said_time", {}).items() if w not in ("time", "frames_held")}
    return h.time is not None or any(is_expr(v) or v != WORDS[w] for w, v in said.items())


# Where a part is, as a line of the script reads it, is an expression, which goes on to be read wherever the line puts it. What
# in it goes by the time goes by the time at which the layers above the part draw it. Each layer on the way up says so, of what
# it holds (`seen`) and then of all of it (`held`), by `expr.DRAWN`. What that time is, is worked out once the timeline is
# solved and what the words say over the film is known, for whoever reads it then: to another part of the layer it is the time
# they share (`moments._Moments._drawn`).

def seen(h, part, groups: list) -> list:
    """`groups`, the points of `part` of the layer `h` with their offsets, as a line of the script reads them: what in them goes
    by the time goes by the layer's own. (What a play has made of a part is refused where the script asks,
    `ScriptState.answer`.)"""
    return _drawn(h, groups, 1) if shown(h) else groups


def held(h, groups: list) -> list:
    """`groups`, points in the layer `h` where the layer lies, as a line of the script reads them: a drawing of it is held for
    some frames, its place included."""
    return _drawn(h, groups, 0) if "frames_held" in h.__dict__.get("_own_time", {}) else groups


def _drawn(h, groups: list, inside: int) -> list:
    from . import plain_reads

    varying = [] if plain_reads._OFF else [e for a, off in groups for e in expressions((_follows_values(a), off), []) if e.has_time]
    if not varying:
        return groups
    X.moments_made = True
    now, layer = X.time(), _keeper(h)

    def time(t):
        return X.Expr(X.DRAWN, t.type, (t,), 0.0, inside, layer)

    done, stack = {}, [(e, False) for e in varying]
    while stack:
        x, ready = stack.pop()
        if id(x) in done:
            continue
        if x.op == X.DRAWN and not x.index:  # a layer in this one is held: all is, first, and the innermost counts
            done[id(x)] = time(x) if inside else x
        elif x is now:
            done[id(x)] = time(x)
        elif x.op == X.Op.Read or x.op == X.AT and len(x.args) == 2:  # as a part sees it, or saw it a moment ago
            done[id(x)] = X.Expr(X.AT, x.type, (x, time(now), time(now)), 0.0, 0, x.owner if x.op == X.AT else X.call_site())
        elif not x.has_time:
            done[id(x)] = x
        elif not ready:
            stack += [(x, True), *((a, False) for a in (x.args[1:2] if x.op == X.AT else x.args))]
        else:
            args = (x.args[0], done[id(x.args[1])], x.args[2]) if x.op == X.AT else tuple(done[id(a)] for a in x.args)
            done[id(x)] = X.Expr(x.op, x.type, args, x.value, x.index, x.owner)
    return _given(groups, done)


class Keeper(NamedTuple):
    """A layer that keeps time of its own, as `expr.DRAWN` names it: its node, and the words that say the time."""

    node: object
    words: tuple

    def time(self, inside: int):
        """What the words say, of a layer that the film doesn't hold, so that nothing there changes them: `Node.own_time`
        (`inside`) or `Node.shown_frame`, or None."""
        said = {w.word: (w, fold(w.base("value")[0])) for w in self.words}

        def at(name: str):
            return said[name][1] if name in said else WORDS[name]

        def form(name: str):
            return said[name][0].forms[round(-at(name)) - 1]

        if not inside:
            n = at("frames_held")
            return None if not n else _held(X.param(0), form("frames_held") if n < 0 else (round(n),))
        e = form("time") if at("time") else _line(at("speed"), at("delay"))
        return _round(e, at("loop"), at("drawings")) if at("loop") and not at("time") else e


def _keeper(h) -> Keeper:
    """The layer that `h` is, or that it is the state of at a line of the script: the one the film shows."""
    words = []
    for word in h.__dict__["_own_time"].values():
        while word.unseen and word.like is not None:
            word = word.like
        words.append(word)
    return Keeper(words[0].of, tuple(words))


def _follows_values(a) -> tuple:
    """What in the points `a` of a group, or in the matrix of an edit, can follow a value."""
    from .frame import Placed, Turned

    M = a.M if isinstance(a, Placed) else a
    turn = (M.angle, M.quaternion) if isinstance(M, Turned) else ()
    return (M, turn, a.c, a.size) if isinstance(a, Placed) else (M, turn)


def _given(groups: list, new: dict) -> list:
    """`groups` with the expression `new[id(e)]` for each `e` in them that changes."""
    from .frame import Placed, Turned

    out = []
    for a, off in groups:
        was = a.M if isinstance(a, Placed) else a
        M, turn, *place = mapped(_follows_values(a), new)
        if turn and M is not was:
            M = M.view(Turned)
            M.axis, (M.angle, M.quaternion) = was.axis, turn
        out.append((Placed(a.points, M, *place) if place else M, mapped(off, new)))
    return out


def of_copies(e, memo: dict):
    """The expression `e` as a copy holds it: the layers it is drawn in are their copies, where they were copied with it
    (`copying.rebind_reads`)."""
    done, stack = {}, [(e, False)]
    while stack:
        x, ready = stack.pop()
        if id(x) in done:
            continue
        if not x.args:
            done[id(x)] = x
        elif not ready:
            stack += [(x, True), *((a, False) for a in x.args)]
        else:
            args, owner = tuple(done[id(a)] for a in x.args), x.owner
            if x.op == X.DRAWN and id(owner.node) in memo:
                owner = Keeper(memo[id(owner.node)], tuple(memo.get(id(w), w) for w in owner.words))
            same = owner is x.owner and all(a is b for a, b in zip(args, x.args, strict=True))
            done[id(x)] = x if same else X.Expr(x.op, x.type, args, x.value, x.index, owner)
    return done[id(e)]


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
    _words(compiler)
    _hold_the_rest(compiler.core)


def _hold_the_rest(core) -> None:
    """Where something is smeared along its own movement (`Node.smears`), the shutter is open for the whole picture (`Scene.shutter_angle`, by which
    a run draws it), so all that moves and isn't in it nor holds it is drawn as it is when the frame begins. One whose shutter is open for less than
    another's goes through its frame by that much.

    That is said in the scene's time, outside whatever keeps another, and it is of where a thing is drawn: a group or a layer that moves takes along what
    it holds, so what isn't smeared in it stands where that was when the frame began (`_drawn_at`)."""
    smeared, stack = [], [core.root]
    while stack:
        n = stack.pop()
        if n.shown_frame is not None:  # held through the shutter with all it holds
            continue
        if n.smears:
            smeared.append(n)
        else:
            stack.extend(n.children)
    core.shutter_angle = angle = max((n.smears for n in smeared), default=0)
    if not smeared:
        return
    t, long = X.time(), int(core.frame) / FLICKS_PER_SECOND
    around = {id(m) for n in smeared for m in _above(n)}
    timed: dict[int, tuple] = {}
    for n in smeared:
        outer = next((m for m in _above(n) if m.own_time is not None), n)
        said, by = timed.setdefault(id(outer), (n.smears, n))
        if said != n.smears:
            raise NotImplementedError(f"motion blur by {said:g} and by {n.smears:g} degrees in one layer that has a time of its own (delay=, speed=, loop=, time=): "
                                      f"say the same of both, made at {by.site[0]}:{by.site[1]} and {n.site[0]}:{n.site[1]}")
        if by is n and said < angle:
            share = said / angle - 1.0
            around |= _drawn_at(outer, own_time=t + share * (t - long * X.floor(t / long + _SOON)))
    stack = [core.root]
    while stack:
        for c in list(stack.pop().children):
            if id(c) in around or _shows_another(c):
                stack.append(c)
            elif not (c.smears or c.casts is not None or isinstance(c, (Tracker, _Paint)) or _never_seen(c)):
                _drawn_at(c, shown_frame=X.param(0))
    if any(said < angle for said, _ in timed.values()):
        _bring_in(core.root)


def _above(n) -> list:
    """What holds it in the scene, the outermost first."""
    out = []
    while (n := n.parent) is not None and n.parent is not None:
        out.append(n)
    return out[::-1]


def _drawn_at(node, **when) -> set[int]:
    """Has `node` drawn as it is at another time than the picture's, `shown_frame=` or `own_time=`, and where what holds it was then. For that it goes
    into groups that lead out of the coordinates of what holds it, by its turns and sizes now, and into them again, by those at that time: what a node
    reads it reads at its own time. Gives the ids of those groups, none where nothing that holds it moves."""
    above = [m for m in _above(node) if m.type_name != "View"]  # a camera that moves smears all there is
    first = next((k for k, m in enumerate(above) if _goes(m)), None)
    if node.group_part == fb.Part.Clip:  # an outline, which nothing goes round: it goes with what holds it
        first = None
    if first is None or not all(map(_leads_back, above[first:])) or any(m.keeps_time() for m in above):
        if node.own_time is None and node.shown_frame is None and _changes(node):
            for name, e in when.items():
                setattr(node, name, e)
        elif "own_time" in when and node.group_part != fb.Part.Clip:
            group = _around_it(node)
            group.own_time = when["own_time"]
            return {id(group)}
        return set()
    made, moving = [], above[first:]
    for m in moving:  # the innermost is the first to be left, so each goes round those before it
        x, y, z = (m.read("translation", k) for k in range(3))
        out = [Group(type_name="Back")]
        out[0].translation = (-x, -y, -z)
        if _states(m, "rotation"):
            a, b, c, w = (m.read("rotation", k) for k in range(4))
            out.append(Group(type_name="Back"))
            out[-1].rotation = (-a, -b, -c, w)
        if _states(m, "angle"):
            out.append(Group(type_name="Back"))
            out[-1].angle = -m.read("angle")
        if _states(m, "scale"):
            out.append(Group(type_name="Back"))
            out[-1].scale = tuple(1.0 / X.where(v * v > 1e-18, v, 1e-9) for v in (m.read("scale", k) for k in range(3)))  # it may grow from nothing
        made = [*out[::-1], *made]
    for m in moving:
        there = Group(type_name="There")
        for name, count in (("translation", 3), ("rotation", 4), ("angle", 1), ("scale", 3)):
            if _states(m, name):
                setattr(there, name, tuple(m.read(name, k) for k in range(count)) if count > 1 else m.read(name))
        made.append(there)
    for name, e in when.items():
        setattr(made[-len(moving)], name, e)
    for group in reversed(made):
        _around_it(node, group)
        node = group
    return {id(g) for g in made}


def _around_it(node, group=None) -> Group:
    """Puts a group round a node, in its place among its siblings and in its part in what holds them (a mask), which is the outermost one's."""
    group, parent = group or Group(type_name="Shutter"), node.parent
    group.site, group.group_part, group.parent, group.children = node.site, node.group_part, parent, [node]
    node.group_part = fb.Part.Content
    parent.children[next(k for k, c in enumerate(parent.children) if c is node)] = group
    node.parent = group
    node.give(group, ("z_index", "paint_rank"))
    return group


def _numbers(node, prop: str) -> tuple:
    v = node.base(prop)
    return v if isinstance(v, tuple) else (v,)


def _states(node, prop: str, rest: tuple | None = None) -> bool:
    """Whether a property of `node` is ever another than `rest`, or where unsaid than nothing."""
    return bool(node.clips(prop)) or any(is_expr(x) or x != r for x, r in zip(_numbers(node, prop), rest or _REST[prop], strict=True))


def _goes(node) -> bool:
    """Whether its place, turn or size ever changes."""
    return any(node.clips(p) or any(map(is_expr, _numbers(node, p))) for p in _REST)


def _leads_back(node) -> bool:
    """Whether what a node holds can be led out of its coordinates: it is a group, no layout places it or what it holds, and it doesn't stand where
    something that it holds does."""
    if node.KIND != fb.NodeKind.Group or node.parent.KIND in (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer) or _states(node, "skew"):
        return False
    from palladion.timeline.presence import _read_targets, _stated_exprs

    def held(n) -> list:
        clips = [v for c in n.clips() for x in (c.start, c.end, c.rate, *c.expr) for v in (x if isinstance(x, tuple) else (x,))]
        return [v for v in (*_stated_exprs(n), *clips) if is_expr(v)]

    seen, stack = set(), [n for r in _read_targets(held(node)) if not r.captured and (r.node is not node or r.channel != "property") for n in (r.node,)]
    while stack:
        n = stack.pop()
        if id(n) in seen:
            continue
        seen.add(id(n))
        up = n
        while up is not None:
            if up is node:
                return False
            up = up.parent
        stack += [r.node for r in _read_targets(held(n)) if not r.captured]
        stack += [m for m in _above(n) if id(m) not in seen]
    return True


def _never_seen(node) -> bool:
    """Whether it is a path that is transparent all along, as a figure's joint: something smeared may go by where it is."""
    return isinstance(node, (Path, ExprPath)) and not node.children and not any(
        _states(node, p, (0.0,)) for p in ("fill_opacity", "stroke_opacity"))


def _shows_another(node) -> bool:
    """Whether it draws a picture of something that lies outside of it, a shadow on the ground: that is drawn as it stands, at no other time."""
    inside, pictures, stack = set(), [], [node]
    while stack:
        n = stack.pop()
        inside.add(id(n))
        pictures += [n.source] if isinstance(n, SoftPicture) else []
        stack.extend(n.children)
    return any(id(p) not in inside for p in pictures)


def _changes(node) -> bool:
    from palladion.timeline.presence import _stated_exprs

    stack = [node]
    while stack:
        n = stack.pop()
        if n.clips() or n.keeps_time() or _stated_exprs(n):
            return True
        stack.extend(n.children)
    return False


def _said(compiler) -> dict[int, dict]:
    """What the layers of the scene say of their time: by the id of a layer's node, its words."""
    words: dict[int, dict] = {}
    stack = [compiler.core.root]
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        for c in n.children:
            if isinstance(c, Word):
                words.setdefault(id(c.of), {})[c.word] = c
    return words


def first_seen(compiler, node, solved) -> int | None:
    """The moment, in the time that the layers around `node` keep for it, at which it is first seen, in Flicks: None where none of
    them keeps any, or it is never seen. A layer that is later (`delay=`) shows that moment for so long, and one that goes round
    begins with its round. Before `lower`."""
    from palladion.core import timing as T
    from palladion.core.reach import _at as at_time
    from palladion.timeline.moments import _Moments
    from palladion.timeline.trails import entrance

    words, around, n = _said(compiler), [], node  # (a layer, what it says, what of it holds `node`), the innermost first
    while words and n.parent is not None:
        said = {w: c for w, c in words.get(id(n.parent), {}).items() if w != "frames_held"}
        if said and n.group_part == fb.Part.Content:  # a mask is at the time around the layer, as `lower` has it
            around.append((n.parent, said, n))
        n = n.parent
    if not around or (seen := entrance(compiler, node, solved)) is None:
        return None
    film, first = _Film(compiler, _Moments(compiler)), None
    for k, (layer, said, _) in enumerate(reversed(around)):
        came = entrance(compiler, layer, solved)[1] * film.frame
        now = came if first is None else first
        inner = around[-k - 2][0] if k + 1 < len(around) else node
        by_itself = entrance(compiler, inner, solved)[1] * film.frame
        if by_itself > came:  # a part that comes later does so in the layer's time (`_Film.come_and_go`)
            first = by_itself
            continue
        if "loop" in said and _at(film._steps(said["loop"]), now):
            first = 0
            continue
        e = film.time({w: c for w, c in said.items() if w not in ("delay", "loop", "drawings")})
        got = None if e is None else at_time(e, now / T.FLICKS_PER_SECOND)
        first = now if got is None else round(got * T.FLICKS_PER_SECOND)
    return first


def _words(compiler) -> None:
    words = _said(compiler)
    if not words:
        return
    from palladion.timeline.moments import _Moments

    film = _Film(compiler, _Moments(compiler))
    compiler.__dict__["_keepers"] = words.keys()
    for said in words.values():  # a layer before those in it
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
    _bring_in(compiler.core.root)


def _bring_in(root) -> None:
    """A value stands on the scene, and is had at the scene's time. One that follows a part of a layer, and that a part of the
    layer follows in turn, is of the layer's time as both are, and goes into the layer: what the angles of a figure's joints make
    of its drawing. So does a lamp that follows a part and lights another, since nobody sees the lamp."""
    from palladion.timeline.presence import _read_targets, _reads_in_scene, _stated_exprs

    layers: dict[int, tuple] = {}  # id(node) -> the nodes with time of their own that it is in, the outermost first
    known: dict[int, tuple] = {}  # id(value) -> it, the values it follows, and the ids of the layers that hold what else it follows

    def value(n):
        """`n`, where that is a value or in a lamp, and in no layer: what would go into one."""
        while n.parent is not None and n.parent is not root:
            n = n.parent
        return n if n is not root and (isinstance(n, Tracker) or any(isinstance(c, FormLamp) for c in n.children)) else None

    def reading(n) -> list:
        """The nodes that `n` is as it is by, at its own time. A table's formulas are had at the time of who reads its rows."""
        if isinstance(n, Table):
            own = [e for _, es in n.authored_exprs() for e in es]
        else:
            own = [e for e in _stated_exprs(n) if e is not n.shown_frame and e is not n.own_time]
        own += [x for c in n.clips() for v in (c.start, c.end, c.rate, *c.expr) for x in (v if isinstance(v, tuple) else (v,)) if is_expr(x)]
        tables, formulas = worked_out(own, [n.table] if isinstance(n, (Copies, Lines)) and n.table is not None else ())
        lamp = [n.lamp] if isinstance(n, FormLight) else []
        rows = [t for t in tables if not isinstance(t, SampledField)]  # a read of a field has its moment by it
        return [*(r.node for r in _read_targets([*own, *formulas])), *rows, *lamp]

    asked, stack = [], [(root, ())]
    while stack:
        n, around = stack.pop()
        layers[id(n)] = at = (*around, n) if n.keeps_time() else around
        if at is not around and around:  # what says its time is of the time around it
            asked += ((m, around) for m in _said_by(n))
        if at:
            asked += ((r, at) for r in reading(n))
        stack += ((c, at) for c in n.children)

    followed: dict[int, set] = {}  # id(value) -> the ids of the layers in which something follows it
    by: dict[int, list] = {}  # id(value) -> the values that follow it
    while asked:
        n, at = asked.pop()
        if (n := value(n)) is None:
            continue
        if id(n) not in known:
            of = reading(n) if isinstance(n, Table) else [r.node for r in _reads_in_scene(n, ())]
            values = [v for m in of if (v := value(m)) is not None and v is not n]
            known[id(n)] = n, values, {id(d) for m in of for d in layers.get(id(m), ())}
        new = {id(d) for d in at} - followed.setdefault(id(n), set())
        if new:
            followed[id(n)] |= new
            for v in known[id(n)][1]:
                by.setdefault(id(v), []).append(n)
                asked.append((v, at))
    stack = [n for n, _, goes in known.values() if goes]
    while stack:
        n = stack.pop()
        for m in by.get(id(n), ()):
            if not known[id(n)][2] <= known[id(m)][2]:
                known[id(m)][2].update(known[id(n)][2])
                stack.append(m)
    ways = {id(at[-1]): at for at in layers.values() if at}
    scenes: dict[int, Group] = {}
    for n, _, goes in known.values():
        both = [ways[d] for d in goes & followed[id(n)]]
        if not both:
            continue
        layer = max(both, key=len)[-1]
        if n.parent is not None:
            root.children[:] = [c for c in root.children if c is not n]
            n.parent = None
        if not isinstance(n, Tracker):  # it has a place, which stays what it is
            if id(layer) not in scenes:
                scenes[id(layer)] = _around(layer)
            layer = scenes[id(layer)]
        layer.add(n)


def _said_by(n) -> list:
    """The nodes that the time of `n` reads."""
    from palladion.timeline.presence import _read_targets

    return [r.node for r in _read_targets([e for e in (n.shown_frame, n.own_time) if e is not None])]


def _around(layer) -> Group:
    """A group in `layer`, at its time, in the scene's coordinates."""
    def some(v):  # of a layer that grows from nothing
        return X.where(v * v > 1e-18, v, 1e-9)

    a, b, c, d, deep, x, y = (layer.read_world(k) for k in (0, 1, 4, 5, 10, 12, 13))
    wide = some(X.sqrt(a * a + b * b))
    size, turn = Group(type_name="Around"), Group(type_name="Around")
    size.scale = (1 / wide, wide / some(a * d - b * c), 1 / some(deep))
    turn.angle = -X.atan2(b, a)
    turn.translation = (-(a * x + b * y) / wide, (b * x - a * y) / wide, 0.0)
    layer.add(size)
    size.add(turn)
    return turn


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
        """What `word` holds from an instant on, or (`side`, as `moments._When` has it) just before it, or once the lines there
        have said it and before a play that starts there: a number, or the expression of a delay that follows one."""
        from palladion.timeline.moments import _When

        self.moments.reader = word  # it changes in the time around the layer
        turn = self._turn(word)
        if turn is not None and (flicks < turn or flicks == turn and side == "left"):
            return self._value(_like(word), flicks, side)
        return fold(self.moments.property(word, "value", 0, _When(flicks / FLICKS_PER_SECOND, flicks, side)))

    def _steps(self, word: Word) -> list:
        """What a word that changes at once holds, as (from which Flick, the number). A play counts from its start as it ends,
        before a line there says something else."""
        out = [(0, self._value(word, 0, "left"))]
        for start, end, _ in self._spans(word):
            if (v := self._value(word, end, "left" if end > start else "capture")) != out[-1][1]:
                out.append((start, v))
        return out

    # -- the frame shown ----------------------------------------------------------------------------------------
    def holds(self, word: Word):
        """`shown_frame`, None where every frame shows its own. A drawing is held from the frame on at which that was said, and
        where nothing is, as in the layer around."""
        k, around = X.param(0), word.of.parent
        while around is not None and around.shown_frame is None:
            around = around.parent
        unsaid = k if around is None else around.shown_frame
        pieces = []
        for flicks, n in self._steps(word):
            first = flicks // self.frame
            of = word.forms[round(-n) - 1] if n < 0 else (round(n),)
            pieces.append((first, unsaid if not n else k if of == (1,) else _held(k - first, of) + first if first else _held(k, of)))
        out = pieces[-1][1]
        for (_, e), (until, _) in zip(pieces[-2::-1], pieces[:0:-1], strict=True):
            out = X.where(k < until, e, out)
        return None if out is k and around is None else out

    # -- the time shown -----------------------------------------------------------------------------------------------
    def time(self, said: dict):
        """`own_time`, None where it is the scene's."""
        steps = {w: self._steps(said[w]) for w in ("loop", "drawings", "time") if w in said}
        sums = self._sums(said.get("speed"), said.get("delay"))
        out = until = None
        for t in sorted({t for s in (*steps.values(), sums) for t, _ in s}, reverse=True):
            form, loop, drawings = (_at(steps[w], t) if w in steps else 0.0 for w in ("time", "loop", "drawings"))
            e = said["time"].forms[round(-form) - 1] if form else _at(sums, t)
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
        if not clips or X.holds(inner.own_time, X.Op.Read, *X.MOMENTS):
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
