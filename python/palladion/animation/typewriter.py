"""Text typed and untyped (C3; Manim's `AddTextLetterByLetter`, `RemoveTextLetterByLetter`, `AddTextWordByWord`,
`TypeWithCursor` and `UntypeWithCursor`, `manim/animation/creation.py` of Manim CE 0.20.1; its licence beside this file).

A letter that has come is as it was made: its colour and its opacity are its own, where Manim's are opaque. A letter is hidden by
its own opacity in the engine, which its paint does not hold, so a text that was taken off is whole when it is put back.

The cursor stands in the text's coordinates, so it goes along a text that is turned or made larger as the letters do, and with one that
moves while it is typed. It is an object of its own and stays one: Manim makes it a member of the text."""

from __future__ import annotations

import math
import unicodedata
from bisect import bisect
from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.geometry.polygram import Rectangle
from palladion.glyphs.parts import TypesetGlyph
from palladion.glyphs.structure import ask_structure
from palladion.mobject.frame import add, inverse, mul
from palladion.mobject.lag import is_typeset, lag_units
from palladion.mobject.membership import to_scene
from palladion.rate import linear
from palladion.timeline.animation import TRANSFORM, Change, _handles_only, moved

from . import _direct as D
from ._base import ManimAnimation
from .creation import ShowIncreasingSubsets
from .fading import _as_it_was
from .reveal import declared, drawn_members


_MIDDLE = .27  # of a line, over its baseline, in ems


def _typed(subject, what: str) -> list[list[TypesetGlyph]]:
    """The letters of `subject` in the order they are read, each with the lines that are whole once it is there."""
    declared(subject)
    drawn = drawn_members(subject)
    for m in drawn:
        if not isinstance(m, TypesetGlyph):
            raise NotImplementedError(
                f"{what} types the letters of a text, and {subject!r} draws {m!r} as well: give it the text itself (of a "
                "Code its `code_lines`), or show the members of a group one after another by `ShowIncreasingSubsets(group)`")
    if not drawn:
        raise ValueError(f"{what}: there are no letters in {subject!r}")
    letters = [[m] for m in drawn if not _follows(m)]
    for line in (m for m in drawn if _follows(m)):
        a, b = line.item.source
        under = [own for own in letters if own[0]._equation is line._equation and a <= own[0].item.source[0] < b
                 and own[0].item.origin[1] == line.item.origin[1]]
        (under or letters)[-1].append(line)
    return letters


def _follows(glyph) -> bool:
    """Whether it is a line under or through a text's letters: a text's lines come after all of its letters."""
    return glyph.item.rule and not glyph._equation._structure.syntax


class AddTextLetterByLetter(ShowIncreasingSubsets):
    """Types `text`: its letters come one after another, `time_per_char` seconds each, and stay. `run_time` says how long all of
    it takes instead.

        scene.play(P.AddTextLetterByLetter(text, time_per_char=.05))

    `text` is a text, an equation, words of one (`text.select("this")`), or a group of them, typed in turn."""

    def __init__(self, text, suspend_mobject_updating: bool = False, int_func=np.ceil, rate_func=linear,
                 time_per_char: float = 0.1, run_time: float | None = None, reverse_rate_function: bool = False,
                 introducer: bool = True, *, remover: bool = False, lag_ratio: float = 0.0, name: str | None = None,
                 key: str | None = None):
        self._takes(text, (text,), suspend_mobject_updating=suspend_mobject_updating, int_func=int_func, rate_func=rate_func,
                    time_per_char=time_per_char, run_time=run_time, reverse_rate_function=reverse_rate_function,
                    introducer=introducer, remover=remover, lag_ratio=lag_ratio, name=name, key=key)

    def _takes(self, text, subjects, *, int_func, time_per_char: float, run_time, **more) -> None:
        _handles_only((text,), type(self).__name__)
        if not time_per_char > 0:
            raise ValueError(f"time_per_char is the seconds a letter takes, not {time_per_char!r}")
        self.time_per_char, self.int_func = time_per_char, int_func
        time = self._time(_typed(text, type(self).__name__))
        ManimAnimation.__init__(self, *subjects, run_time=time if run_time is None else run_time, **more)

    def _time(self, letters: list) -> float:
        return self.time_per_char * len(letters)

    def _members_needed(self) -> list:
        return [self.mobjects[0]]

    def _plan(self, compiler) -> None:
        for m in self.mobjects[0].get_family() if "shapes" in vars(compiler) else ():
            if compiler.shapes.last_of(m, self) is not None:
                raise NotImplementedError(
                    f"{type(self).__name__} of a text after a Transform of it, which wears the letters of the one it became: name "
                    "that one, `scene.play(P.ReplacementTransform(text, b))`, and type `b`")

    def _set_up(self) -> list:
        return _typed(self.mobjects[0], type(self).__name__)

    def _is_there(self, p, i: int, letters: list):
        """Whether letter `i` has come at progress `p`."""
        return i < self._count(p, len(letters))

    def changes(self) -> list[Change]:
        letters = self._ready()
        out = []
        for i, own in enumerate(letters):
            for glyph in own:
                base = glyph.node.base("opacity")
                out.append(Change(glyph.node, "opacity", lambda p, cur, i=i, base=base: (
                    X.where(self._is_there(p, i, letters), 1.0, 0.0) * base,), finish=_as_it_was if self.remover else None))
        return out

    def _check(self, compiler) -> None:
        ManimAnimation._check(self, compiler)


class RemoveTextLetterByLetter(AddTextLetterByLetter):
    """Takes `text` off letter by letter, the last one first, `time_per_char` seconds each."""

    def __init__(self, text, suspend_mobject_updating: bool = False, int_func=np.ceil, rate_func=linear,
                 time_per_char: float = 0.1, run_time: float | None = None, reverse_rate_function: bool = True,
                 introducer: bool = False, remover: bool = True, *, lag_ratio: float = 0.0, name: str | None = None,
                 key: str | None = None):
        super().__init__(text, suspend_mobject_updating, int_func, rate_func, time_per_char, run_time, reverse_rate_function,
                         introducer, remover=remover, lag_ratio=lag_ratio, name=name, key=key)


class AddTextWordByWord(AddTextLetterByLetter):
    """Shows `text` word by word: each comes whole, and the next one after the time it takes to read, `time_per_char` seconds a
    letter and a little more for a long word.

    Manim's says so too, and walks the letters."""

    def __init__(self, text, run_time: float | None = None, time_per_char: float = 0.06, *, rate_func=linear,
                 introducer: bool = True, remover: bool = False, reverse_rate_function: bool = False, lag_ratio: float = 0.0,
                 suspend_mobject_updating: bool = False, name: str | None = None, key: str | None = None):
        super().__init__(text, suspend_mobject_updating, np.ceil, rate_func, time_per_char, run_time, reverse_rate_function,
                         introducer, remover=remover, lag_ratio=lag_ratio, name=name, key=key)

    def _time(self, letters: list) -> float:
        return self._starts(letters)[1]

    def _starts(self, letters: list) -> tuple[list[float], float]:
        """When each letter comes, in seconds, and how long all of them take."""
        sizes = _word_sizes([own[0] for own in letters])
        starts, at = [], 0.0
        for n in sizes:
            starts += [at] * n
            at += self.time_per_char * n + .005 * n ** 1.5
        return starts, at

    def _set_up(self) -> list:
        letters = super()._set_up()
        self._comes = self._starts(letters)
        return letters

    def _is_there(self, p, i: int, letters: list):
        starts, whole = self._comes
        r = self.rate_func(p)
        return (1 - r if self.reverse_rate_function else r) >= starts[i] / whole


def _word_sizes(letters: list) -> list[int]:
    """How many letters each word of `letters` has, as they follow one another."""
    from palladion.layout.breaking import words

    first: dict[int, set] = {}  # a typeset -> the items its words begin with
    out, last = [], None
    for g in letters:
        eq = g._equation
        if id(eq) not in first:
            starts = sorted(i for i, _ in words(eq._structure, eq.node.source))
            first[id(eq)] = np.searchsorted(starts, range(len(eq._structure.items)), side="right")
        word = id(eq), first[id(eq)][g.index]
        if word == last:
            out[-1] += 1
        else:
            out.append(1)
        last = word
    return out


class TypeWithCursor(AddTextLetterByLetter):
    """Types `text` with `cursor` after its last letter.

        cursor = P.Rectangle(width=.05, height=.6, fill_color=P.WHITE, fill_opacity=1, stroke_width=0).move_to(text[0])
        scene.play(P.TypeWithCursor(text, cursor))
        scene.play(P.Blink(cursor, blinks=2))

    With no `cursor` it is a thin bar as high as a line of the text, in its colour: `typed.cursor`. It stands `buff` after the letter, and
    before the first one while there is none: on its left where the letter is of a script written from right to left. `keep_cursor_y`: it stays as high over the line it is at as it was put, from line to line
    of the text; False puts its middle at the middle of the letter. `leave_cursor_on=False` takes it off at the end."""

    _mapped_props = ("translation",)

    def __init__(self, text, cursor=None, buff: float = 0.1, keep_cursor_y: bool = True, leave_cursor_on: bool = True,
                 time_per_char: float = 0.1, reverse_rate_function: bool = False, introducer: bool = True, *,
                 suspend_mobject_updating: bool = False, int_func=np.ceil, rate_func=linear, run_time: float | None = None,
                 remover: bool = False, lag_ratio: float = 0.0, name: str | None = None, key: str | None = None):
        what = type(self).__name__
        _handles_only((text,) if cursor is None else (text, cursor), what)
        self.cursor = _bar(_one_text(_typed(text, what), what, text)) if cursor is None else cursor
        self._bar = cursor is None
        self.buff, self.keep_cursor_y, self.leave_cursor_on = buff, keep_cursor_y, leave_cursor_on
        self._takes(text, (text, self.cursor), suspend_mobject_updating=suspend_mobject_updating, int_func=int_func,
                    rate_func=rate_func, time_per_char=time_per_char, run_time=run_time,
                    reverse_rate_function=reverse_rate_function, introducer=introducer, remover=remover, lag_ratio=lag_ratio,
                    name=name, key=key)

    def introduces(self):
        return (*(self.mobjects if self.introducer else (self.cursor,)), *self.__dict__.get("_introduces_too", ()))

    def removes(self):
        return (*(self.mobjects[:1] if self.remover else ()), *(() if self.leave_cursor_on else (self.cursor,)))

    def _set_up(self) -> list:
        letters = super()._set_up()
        self._way = _Way(_one_text(letters, type(self).__name__, self.mobjects[0]), self.cursor, self.buff, self.keep_cursor_y,
                         self._bar)
        self._carried = [(n, f) for n, _, _, f in D.placed(self.cursor, type(self).__name__)]
        return letters

    def _plan(self, compiler) -> None:
        """Whether the text moves under the cursor while it is typed. What moves both moves the cursor itself."""
        super()._plan(compiler)
        self._follows = compiler.may_change_during(self._way.text.node, self) \
            and not any(compiler.may_change_during(n, self) for n, _ in self._carried)

    def changes(self) -> list[Change]:
        letters, away = self._ready(), self._way.away(self.__dict__.get("_follows", False))
        out = []
        for node, frame in self._carried:
            def value(p, cur, frame=frame):
                n = len(letters)
                k = X.minimum(X.maximum(self._count(p, n), 0.0), float(n))
                return tuple(add(c, d) for c, d in zip(cur, frame.vector(away(k)), strict=True))

            out.append(Change(node, "translation", value))
        self._moved = moved(out)
        return super().changes() + out

    def _check(self, compiler) -> None:
        super()._check(compiler)
        for own in self._ready():
            for prop in TRANSFORM:
                w = next((w for w in compiler.writers(own[0].node, prop) if w is not self and not compiler.before(self, w)), None)
                if w is not None:
                    raise NotImplementedError(
                        f"{type(self).__name__} at {self.site[0]}:{self.site[1]} sets the cursor after the letters where the text "
                        f"has them, and {type(w).__name__} moves {own[0]!r} from there: type a text whose letters stand in it, "
                        "or type this one without a cursor, `AddTextLetterByLetter(text)`")


class UntypeWithCursor(TypeWithCursor):
    """Takes `text` off letter by letter, the last one first, with `cursor` after the last one that is left. The cursor stays, before
    where the first letter was, unless `leave_cursor_on=False`."""

    def __init__(self, text, cursor=None, time_per_char: float = 0.1, reverse_rate_function: bool = True,
                 introducer: bool = False, remover: bool = True, *, buff: float = 0.1, keep_cursor_y: bool = True,
                 leave_cursor_on: bool = True, suspend_mobject_updating: bool = False, int_func=np.ceil, rate_func=linear,
                 run_time: float | None = None, lag_ratio: float = 0.0, name: str | None = None, key: str | None = None):
        super().__init__(text, cursor, buff, keep_cursor_y, leave_cursor_on, time_per_char, reverse_rate_function, introducer,
                         suspend_mobject_updating=suspend_mobject_updating, int_func=int_func, rate_func=rate_func,
                         run_time=run_time, remover=remover, lag_ratio=lag_ratio, name=name, key=key)


# -- the cursor -----------------------------------------------------------------------------------
def _one_text(letters: list, what: str, subject) -> list:
    """The letters, all of one text: the coordinates the cursor goes along in."""
    if any(own[0]._equation is not letters[0][0]._equation for own in letters):
        raise NotImplementedError(f"{what} takes its cursor along one text, and {subject!r} holds several: "
                                  f"`Succession(*({what}(t, cursor) for t in group))` types them in turn")
    return [own[0] for own in letters]


def _set(letters: list) -> tuple[list, list]:
    """The item of each letter as the picture has it, on the lines that a container's width sets its text on, and the number of
    that line."""
    from palladion.layout.lettered import wrapped
    from palladion.layout.reach import width_reaches

    text = letters[0]._equation
    request = text._request()
    source = wrapped(text) or request.source
    if source == letters[0]._typeset_from:
        if width_reaches(text) is not None and not getattr(text, "ONE_LINE", False) and wrapped(text) is None:
            text._letter_read()  # refuses: the lines are not known
        items = [g.item for g in letters]
    else:
        there = ask_structure(replace(request, source=source)).items
        items = [there[g.index] for g in letters]
    ends = [i for i, b in enumerate(source.encode()) if b == 10] if text._structure.syntax == () else []  # an equation is one line
    return items, [bisect(ends, it.source[0]) if it.source else 0 for it in items]


def _places(letters: list, items: list, lines: list) -> np.ndarray:
    """`_at` of each. The baseline is the one most letters of its line stand on: a figure raised in it takes no cursor up."""
    at = np.array([_at(g, it) for g, it in zip(letters, items, strict=True)])
    for n in set(lines):
        its = [i for i, line in enumerate(lines) if line == n]
        stand = [round(float(at[i, 4]), 6) for i in its]
        at[its, 4] = max(dict.fromkeys(stand), key=stand.count)
    return at


def _leftward(letters: list, items: list) -> list[bool]:
    """Which of the letters are written from right to left. A mark or a sign goes as the letter before it does."""
    said = letters[0]._typeset_from.encode()
    ways = [unicodedata.bidirectional(said[it.source[0]:it.source[1]].decode()[:1]) if it.source else "" for it in items]
    known = [w in ("R", "AL") if w in ("R", "AL", "L", "EN", "AN") else None for w in ways]
    out, last = [], next((k for k in known if k is not None), False)
    for k in known:
        last = last if k is None else k
        out.append(last)
    return out


def _at(glyph, it) -> np.ndarray:
    """Its ink's left, foot, right and head, and the baseline it stands on, in its text's coordinates. `it`: its item (`_set`)."""
    from palladion.mobject.frame import frame_of

    em, frame = glyph._em(), frame_of(glyph)
    o = np.array([it.origin[0] * em, it.origin[1] * em, 0.0])
    x0, y0, x1, y1 = (v * em for v in it.ink)
    (ink, _), = frame.map_groups([(np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]]) - o, (None, None, None))])
    ink = np.asarray(ink) + o
    (moved_to, _), = frame.map_groups([(np.zeros((1, 3)), (None, None, None))])
    base = moved_to[0][1] + o[1] if glyph._equation._structure.syntax == () else 0.0  # an equation is one line
    if ink.dtype == object:
        raise NotImplementedError(f"{glyph!r} is placed by a value that changes, and a cursor goes along letters that stand in "
                                  "their text: type it without one, `AddTextLetterByLetter(text)`")
    return np.array([*ink[:, :2].min(axis=0), *ink[:, :2].max(axis=0), base], dtype=float)


def _bar(letters: list) -> Rectangle:
    """A bar as high as a line of the text, before its first letter."""
    text, em = letters[0]._equation, letters[0]._em()
    items, on = _set(letters)
    x, base = _places(letters, items, on)[0, [2 if _leftward(letters, items)[0] else 0, 4]]
    lines = text.copy()  # where it stands now, which an animation may have moved
    (at, off), = to_scene(lines, lines._members_frame().map_groups(
        [(np.array([[x, base + _MIDDLE * em, 0.0], [x + 1, base + _MIDDLE * em, 0.0]]), (None, None, None))]))
    if at.dtype == object:
        raise NotImplementedError(f"{text!r} is turned or made larger by a value that changes, which a bar of its height does not "
                                  "follow: give a cursor of your own, `TypeWithCursor(text, cursor)`")
    way = at[1] - at[0]
    k = float(np.linalg.norm(way))
    bar = Rectangle(width=.06 * em, height=1.05 * em, stroke_width=0, fill_color=text.get_color(), fill_opacity=1)
    if any(o is not None for o in off):  # it follows a value: the bar comes to it as it is typed
        return bar.scale(k).rotate(math.atan2(way[1], way[0]))
    return bar.scale(k).rotate(math.atan2(way[1], way[0])).move_to(at[0])


class _Way:
    """Where the cursor stands after each letter, in the coordinates of the text it goes along."""

    def __init__(self, letters: list, cursor, buff: float, keep_y: bool, a_bar: bool):
        self.text, self.cursor, self.buff, self.keep_y = letters[0]._equation, cursor, buff, keep_y
        items, on = _set(letters)
        at, leftward = _places(letters, items, on), np.array(_leftward(letters, items))
        near, far = np.where(leftward, at[:, 2], at[:, 0]), np.where(leftward, at[:, 0], at[:, 2])
        across = np.concatenate([near[:1], far])
        up = np.concatenate([at[:1], at])
        up = up[:, 4] if keep_y else (up[:, 1] + up[:, 3]) / 2
        self.lines, self.over, self.a_bar = sorted({float(y) for y in at[:, 4]}), _MIDDLE * letters[0]._em(), a_bar
        self.leftward = leftward.any()  # after a letter written from the right the cursor is on its left
        way = np.concatenate([leftward[:1], leftward])
        self.table = X.SampledTable(0, len(letters), np.stack([across, up, way][:2 + self.leftward], axis=1).astype(float))

    def away(self, follows: bool):
        """`k -> ` how far from where the animation finds it the cursor is after `k` letters. `follows`: the text moves meanwhile."""
        turn, at = _world(self.text.node)
        back = inverse(turn)
        corners = _corners(self.cursor)
        ref = corners[0]
        # The cursor's corners in the text's coordinates: how far to the left it goes, and its middle across the line.
        own = [[_dot(row, [add(c, -o) for c, o in zip(p, at, strict=True)]) for row in back] for p in corners]
        left = _least([p[0] for p in own])
        right = mul(-1.0, _least([mul(-1.0, p[0]) for p in own])) if self.leftward else None
        middle = (_least([p[1] for p in own]) - _least([-p[1] for p in own])) * .5
        # The one of its lines that the cursor is at, by how far over it it is.
        over = self.over if self.a_bar else middle - self.lines[0]
        for line in self.lines[1:] if self.keep_y and not self.a_bar else ():
            over = X.where(abs(middle - line - self.over) < abs(over - self.over), middle - line, over)
        size = X.sqrt(_dot(turn[:, 0], turn[:, 0]))
        now, now_at = _world(self.text.node, captured=False) if follows else (turn, at)

        def away(k):
            x, y = (X.sampled(self.table, k, c) for c in (0, 1))
            gap = self.buff * X.minimum(k, 1.0) / size
            x = x + gap - left if right is None else X.where(X.sampled(self.table, k, 2) > .5, x - gap - right, x + gap - left)
            step = [x, (y + over if self.keep_y else y) - middle, 0.0]
            to = [add(a, b) for a, b in zip(own[0], step, strict=True)]
            return [add(add(_dot(row, to), t), -r) for row, t, r in zip(now, now_at, ref, strict=True)]

        return away


def _world(node, captured: bool = True) -> tuple:
    """What `node` is mapped to the scene by, as the animation finds it: its linear part, and where its origin is."""
    read = [[node.read_world(4 * col + row, captured=captured) for col in range(4)] for row in range(3)]
    return np.array([row[:3] for row in read], dtype=object), [row[3] for row in read]


def _dot(a, b):
    out = 0.0
    for x, y in zip(a, b, strict=True):
        if not (isinstance(y, float) and y == 0):
            out = add(out, x * y)
    return out


def _least(values: list):
    out = values[0]
    for v in values[1:]:
        out = X.minimum(out, v)
    return out


def _corners(cursor) -> list:
    """The corners of what `cursor` draws, in the scene, as the animation finds it: of its own outline where it is a path, and of its
    box, which turns with it, where it is a text or a picture."""
    out = []
    for m in [cursor] if is_typeset(cursor) else lag_units(cursor):
        turn, at = _world(m.node)
        points = getattr(m, "_pts", None)
        if points is not None and points.dtype != object and len(points):
            corners = _hull(points[:, :2])
        else:
            lo, hi = ([m.node.read_box("points", i + side, captured=True, frame=m.node) for i in range(2)] for side in (0, 3))
            corners = [(x, y) for x in (lo[0], hi[0]) for y in (lo[1], hi[1])]
        out += [[add(_dot(row[:2], c), t) for row, t in zip(turn, at, strict=True)] for c in corners]
    if not out:
        raise ValueError(f"the cursor {cursor!r} draws nothing")
    return out


def _hull(points: np.ndarray) -> list[tuple[float, float]]:
    """The corners of the smallest outline without dents about `points`."""
    points = sorted({(float(x), float(y)) for x, y in points})

    def side(run) -> list:
        out: list = []
        for x, y in run:
            while len(out) > 1 and (out[-1][0] - out[-2][0]) * (y - out[-2][1]) <= (out[-1][1] - out[-2][1]) * (x - out[-2][0]):
                out.pop()
            out.append((x, y))
        return out

    return [*side(points)[:-1], *side(points[::-1])[:-1]] if len(points) > 1 else points


__all__ = ["AddTextLetterByLetter", "AddTextWordByWord", "RemoveTextLetterByLetter", "TypeWithCursor", "UntypeWithCursor"]
