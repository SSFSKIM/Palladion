"""`P.Readout`: words and numbers on one line that stands still while the numbers change.

A number that follows a value is as wide as the digits it shows, so a line that holds one and is
centred on what it draws moves with every digit. A readout keeps for each number the room of the
widest value its `value_range` allows and is that room itself: what is placed by it, and what it is
placed by, is a box that no value changes.

The room has one source. Its corners are a path of the line's own node that nothing draws
(`rooms.Room`), so the engine's box of the line, and of whatever holds it, is the room in every read it
answers (`.live`, `.always`, `.animate`); a read in Python gives the same corners (`_point_groups`)."""

from __future__ import annotations

import re
import weakref
from dataclasses import replace

import numpy as np

from palladion.core import Group as _CoreGroup
from palladion.core import Tracker
from palladion.expr import Expr
from palladion.glyphs.structure import ask_structure
from palladion.mobject.baseline import MIDDLE
from palladion.mobject.copying import LATER, SHADOW, in_copy
from palladion.mobject.frame import Placed, frame_of
from palladion.mobject.handle import Mobject, is_taken, is_view
from palladion.mobject.membership import held, looking, owner_of
from palladion.mobject.owner import Owner
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import fold, is_expr
from palladion.tex.following import FEATURES
from palladion.tex.mathtex import EM_PER_FONT_SIZE as EQUATION_EM
from palladion.tex.numbers import DecimalNumber
from palladion.text import Text
from palladion.text.text import EM_PER_FONT_SIZE, _typeface, spacing_of
from palladion.theme.colors import WHITE
from palladion.theme.constants import DL, UR
from palladion.theme.text import NORMAL

from .fitting import _scene_scale
from .rooms import Room, corners

SPACE, TOUCH = .28, .07  # of an em: between two parts, and where the words written end without a space
EQUATION = .9  # of an equation's size: words that look as large


class Readout(Owner):
    """Words and numbers on one line, on one baseline, that stands still while the numbers change.

        angle = P.DecimalNumber(theta.value, num_decimal_places=0, value_range=(0, 180))
        line = P.Readout("angle ", angle, "°, of ", P.Integer(180), "°", font_size=36)
        line.next_to(plot, P.DOWN)         # or page.area("note").place(line)
        line.always.next_to(dot, P.UP)     # moves with the dot, and does not shake

    The parts are words, given as strings; numbers (`P.DecimalNumber`, `P.Integer`); and any other
    text, equation or drawing. The words are written as in one sentence: where a string begins or
    ends with a space there is a space, and where it does not, the parts touch.

    A number that follows a value states how far it goes, `value_range=(low, high)`: the line keeps
    the room of its widest value and is placed by that room. Its digits have one width, so the number
    and what comes after it move only where the count of its digits changes. `readout[0]`, `readout[1]`, ...
    are the parts, each animated by itself; to change a value animate the tracker it reads.

    Words, numbers and units are of one piece: a number has the face and the size of the words, but for what it was
    given of its own, `font=` or `font_size=`. A `font_size` of its own means what it means outside the line, as large as
    `P.MathTex` of it, which looks smaller than words of the same: leave it out for one size. The words take `font`,
    `weight` and `slant` as `P.Text` does, and are of `font_size` or, without it, as large as the first number, equation
    or text that has a size of its own. A number whose
    unit only an equation can write keeps the look of an equation, and so do all where the line has no words.
    `letter_spacing=.05` sets the whole line apart, its numbers too, but for one that says its own. `color` is the line's: the
    words', and that of each number and equation that is given none (is white)."""

    _VECTOR = True
    KEEPS_ROOM = True  # its box is the room its numbers are kept, whatever they show

    def __init__(self, *parts, font_size: float | None = None, color=None, key: str | None = None, **text) -> None:
        if not parts:
            raise ValueError('P.Readout needs its parts: P.Readout("speed ", P.DecimalNumber(v.value, value_range=(0, 9)))')
        for p in parts:
            _check(p)
        apart = spacing_of(text.get("letter_spacing", 0))
        size = font_size or next((_size_beside(p) * (_scene_scale(p) or 1.) for p in sorted(
            (p for p in parts if isinstance(p, Typeset)), key=lambda p: not _says_size(p))), 48)
        words = _words_of(parts, text)
        for n in parts:
            if isinstance(n, DecimalNumber):
                n._set_among_words(*_as_words(n, words, font_size, size))
        written = [p if isinstance(p, Mobject) or not p.strip() else
                   Text(p.strip(), font_size=size, color=color, **text) for p in parts]
        if color is not None:
            for p in parts:
                if isinstance(p, Typeset):
                    _colour(p, color)
        for p in parts:
            if isinstance(p, DecimalNumber):
                p._space_out(apart)
        lines = [_Line(m) for m in written if isinstance(m, Mobject)]
        em = max(line.em for line in lines) or size * EM_PER_FONT_SIZE
        right, boxes, space, apart = None, [], _space(written), apart * size * EM_PER_FONT_SIZE
        for k, line in _with_lines(parts, lines):
            if right is not None:
                spaced = _spaced(parts, last, k)
                right += (space if spaced else TOUCH) * em + apart * (1 + spaced)  # a space is a letter too
            boxes.append(line.put(0. if right is None else right, em))
            right, last = boxes[-1][2], k
        a = np.array(boxes)
        x0, y0, x1, y1 = a[:, 0].min(), a[:, 1].min(), a[:, 2].max(), a[:, 3].max()
        middle = np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.])
        self._base = -middle[1]  # of its line, in its own coordinates
        members = [line.mob for line in lines]
        lacks, self._gaps = 0., _Gaps()
        for line in lines:  # what comes after a number of fewer digits than it has room for closes up to it
            line.mob.shift((lacks - middle[0], -middle[1], 0.))
            if line.lacks is not None:
                now, most = line.lacks
                gap = Tracker(label="gap")
                gap.value = (now, 0.)
                self._gaps.most[gap] = most
                lacks = lacks + gap.read("value", 0)
        self._room = Room()
        self._room._parents[id(self)] = weakref.ref(self)
        super().__init__(_CoreGroup(key=key, type_name="Readout"), *members)
        self._keep()

    # -- the room --------------------------------------------------------------------------
    def _placed_members(self) -> list:
        return [*self._submobjects, self._room]

    def _copied(self) -> None:
        super()._copied()
        self._room._parents[id(self)] = weakref.ref(self)
        self._played = SHADOW[0] > 0
        if self._gaps.most and LATER and LATER[-1] is not None:
            LATER[-1].append(self)

    def _complete_copy(self, memo: dict) -> None:
        """In a copy an author makes, whose numbers have values of their own: so are the places of what comes after them."""
        first, self._gaps = self._gaps, _Gaps()
        for gap, most in first.most.items():
            memo[id(gap)] = own = Tracker(label="gap")
            own.value = in_copy(gap.base("value"), memo)
            self._gaps.most[own] = most

    def _still_edited(self) -> bool:
        return not (is_taken(self) or self.__dict__.get("_played"))

    def _keep(self) -> None:
        """Writes the room the parts need now into the path that holds it."""
        if self._still_edited():
            self._room.hold(self._needed())

    def _has_own_points(self) -> bool:
        return False  # what it draws is its parts, each written and revealed by itself

    def _hand_over(self) -> None:
        super()._hand_over()
        self._keep()

    def _taken_with(self) -> list:
        self._keep()
        return [*super()._taken_with(), self._room]

    def _needed(self) -> np.ndarray:
        """The box, left, bottom, right, top, in its own coordinates, of all its parts can draw:
        each number as wide as it can be, and what comes after it where the widest and where the
        narrowest value leaves it."""
        ends = []
        for part in held(self):
            if part is self._room:
                continue
            if _follows(part):
                room = part.__dict__.get("_kept_room")
                if room is None:
                    raise ValueError(f"P.Readout: {part!r} changes and was added to a line that is made: give the "
                                     "line all its numbers as it is made, P.Readout(\"words \", number, ...)")
                groups = part._typeset_frame().map_groups([(corners(*room), (None, None, None))])
            elif part._owns_members() and not part.RIGID:
                groups = part._drawn_groups(False, placed=True)
            else:
                groups = part._placed_local_groups(False)
            for points, moved in groups:
                if len(points):
                    for least in (False, True):
                        by = [self._where(v, least) for v in moved]
                        ends += [(points.min(axis=0) + by)[:2], (points.max(axis=0) + by)[:2]]
        if not ends:
            return np.zeros(4)
        return np.concatenate([np.min(ends, axis=0), np.max(ends, axis=0)]).astype(float)

    def _where(self, v, least: bool) -> float:
        """An offset of a part as every number shows its widest value, or (`least`) its narrowest."""
        if v is None:
            return 0.
        most = self._gaps.most
        from palladion.plot.regions import at_base

        def value(node, prop):
            return (most[node] if least else 0., 0.) if node in most else node.current(prop)

        try:
            return float(at_base(v, "P.Readout", value))
        except (NotImplementedError, ValueError) as e:
            raise ValueError("P.Readout: a part was placed by what another object draws (`.live`), so the room of the "
                             f"line is not known: place the whole line, or that part outside it ({e})") from None

    def _moved_out(self) -> bool:
        """Whether a play has taken a part of it out of the room it was made with or edited to."""
        needed = self._needed()
        if self._still_edited():
            self._room.hold(needed)
        kept = self._room.box
        return bool(max(*(kept - needed)[:2], *(needed - kept)[2:]) > 1e-9)

    def _line_base(self) -> float:
        return float(self._base)

    # Its box is read through these three alike (`plot.regions.MovingRegion` has the contract): the
    # room's corners, where its node is drawn, and what is drawn out of it since a play moved a part by itself.
    def _point_groups(self, anchors: bool) -> list:
        if self._moved_out():
            return self._drawn_groups(anchors, placed=True)
        return frame_of(self).map_groups([(corners(*self._room.box), (None, None, None))])

    def _placed_local_groups(self, anchors: bool) -> list:
        return self._point_groups(anchors)

    def _base_box(self, which: str):
        ends = []
        for at, moving in self._point_groups(which == "anchor"):
            if isinstance(at, Placed):  # turned or sized by a value: only that it has a box is asked of this
                at = at.points
            if len(at):
                by = np.array([_at_start(v) for v in moving])
                ends += [at.min(axis=0) + by, at.max(axis=0) + by]
        return np.min(ends, axis=0).tolist(), np.max(ends, axis=0).tolist()


class _Gaps:
    """For each store of what a number of a line lacks of its widest value: the most it lacks. A copy of
    the line that nothing draws shares them, as the places of its parts read them."""

    def __init__(self) -> None:
        self.most: dict = {}


def _at_start(v) -> float:
    from palladion.plot.regions import at_base

    try:
        return 0. if v is None else float(at_base(v, "Readout"))
    except (NotImplementedError, ValueError):  # what it is placed by is read as the frame is drawn
        return 0.


def _words_of(parts, text: dict) -> dict | None:
    """The face of the line's words, as a number takes it: of its strings, or of the first text in it; None without either."""
    said = text if any(isinstance(p, str) and p.strip() for p in parts) or text.keys() & {"font", "weight", "slant"} else \
        next((p._face_given for p in parts if isinstance(p, Text)), None)
    return None if said is None else dict(font=_typeface(said.get("font") or ""), weight=said.get("weight") or NORMAL,
                                          slant=said.get("slant") or NORMAL, features=FEATURES)


def _says_size(p) -> bool:
    """Whether a part has a size of its own: a number has one that was given or changed."""
    return not isinstance(p, DecimalNumber) or p._size_given or (_scene_scale(p) or 1.) != 1.


def _size_beside(p) -> float:
    """The font size of words as large as `p`, but for its scale: digits of a text's font stand higher than an equation's
    of the same em."""
    em = p.node.style.font_size
    return (em if p._KIND == "text" else EQUATION * em) / EM_PER_FONT_SIZE


def _as_words(n, words: dict | None, given: float | None, size: float) -> tuple[float | None, dict | None]:
    """The size and the face that a number of the line gets, None for what it keeps: the words' `size`, and its own where it
    has one, by which it stays as large as it looks alone."""
    face = n._face_among_words(words)
    if face is None and n._KIND != "text":  # an equation
        if n._size_given or not given and _says_size(n):
            return None, None
        return (given if given and words is None else size * EM_PER_FONT_SIZE / EQUATION / EQUATION_EM), None
    if given:
        return (_size_beside(n) if n._size_given else given), face
    return (_size_beside(n) if _says_size(n) else size), face


_SERIF = re.compile('(font-family: ")?(Noto Serif|Palladion Text)("; letter-spacing: [^;]*)?')


def _space(parts) -> float:
    """The room between two parts, in ems, its letters not set apart: of a face for code, what a space of its own leaves."""
    words = next((p for p in parts if isinstance(p, Text)), None)
    if words is None or _SERIF.fullmatch(words.node.style.font_family):
        return SPACE
    a, b = ask_structure(replace(words._request(), source="n n")).items
    return b.ink[0] - a.ink[2] - 2 * words.letter_spacing


def _colour(p, color) -> None:
    """Gives a number, an equation or a text the line's colour, but for what of it has a colour of its own."""
    white = [m for m in p.get_family() if not any(map(is_expr, c := m.get_color())) and c == WHITE]
    if len(white) == len(p.get_family()):
        p.set_color(color)
    else:
        for m in white:
            m.set_color(color, family=False)


def _with_lines(parts, lines):
    """The parts that draw something (a string of spaces does not), each with its index and line."""
    it = iter(lines)
    for k, p in enumerate(parts):
        if isinstance(p, Mobject) or p.strip():
            yield k, next(it)


def _spaced(parts, last: int, k: int) -> bool:
    """Whether there is a space between two parts, by the strings that meet there."""
    before, after = parts[last], parts[k]
    if k - last > 1 or not isinstance(before, str) and not isinstance(after, str):
        return True  # a string of spaces is between them, or none says
    return (isinstance(before, str) and before[-1:].isspace()) or (isinstance(after, str) and after[:1].isspace())


def _check(p) -> None:
    if isinstance(p, str):
        return
    if isinstance(p, Expr) or not isinstance(p, Mobject):
        raise TypeError(f"P.Readout: {'a value that changes' if isinstance(p, Expr) else repr(p)} is not a part of a line: "
                        "words are strings, and a number is P.DecimalNumber(value, value_range=(low, high)) or "
                        "P.Integer(...)")
    if is_view(p) or owner_of(p) is not None:
        raise ValueError(f"P.Readout: {p!r} already has its place in something else: give the line one of its own")
    if _follows(p) and p.value_range is None:
        raise ValueError("P.Readout: a number that changes says how far it goes, so that what follows it can stand "
                         "still: P.DecimalNumber(value, value_range=(low, high))")


def _follows(p) -> bool:
    return isinstance(p, DecimalNumber) and p.value_tracker is not None


class _Line:
    """One part where it was made: its room (left, bottom, right, top) and its baseline's height."""

    def __init__(self, mob):
        self.mob, self.em, self.base, self.lacks = mob, 0., None, None  # `lacks`: of its room, now and at most
        if isinstance(mob, Typeset):
            scale = _scene_scale(mob)
            if scale is None:
                raise ValueError(f"P.Readout: {mob!r} is turned or stretched: turn the readout, not a part of it")
            self.em = mob.node.style.font_size * scale
        if _follows(mob):
            room, now, least = mob._keep_room()
            mob._kept_room, room = room, scale * np.array(room)
            self.lacks = scale * now - room[2], scale * least - room[2]
            x, self.base = self._drawn(0.)
            self.room = room + [x, self.base, x, self.base]
        else:
            with looking():
                self.room = np.array([*mob.get_corner(DL)[:2], *mob.get_corner(UR)[:2]], dtype=float)
            if isinstance(mob, Typeset):
                self.base = self._drawn(mob._digits_bottom() if isinstance(mob, DecimalNumber) else 0.)[1]

    def _drawn(self, y: float) -> tuple[float, float]:
        """Where a point on the left of the part's own coordinates is, in the scene."""
        (at, moving), = self.mob._typeset_frame().map_groups([(np.array([[0., y, 0.]]), (None, None, None))])
        return tuple(float(fold(at[0, k] if moving[k] is None else at[0, k] + moving[k])) for k in (0, 1))

    def put(self, x: float, em: float) -> np.ndarray:
        """Its left edge at `x` and its baseline at 0; the room it takes there."""
        base = (self.room[1] + self.room[3]) / 2 - MIDDLE * em if self.base is None else self.base
        by = np.array([x - self.room[0], -base])
        self.mob.shift(np.array([*by, 0.]))
        return self.room + [*by, *by]


__all__ = ["Readout"]
