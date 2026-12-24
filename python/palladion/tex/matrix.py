"""`Matrix`, `DecimalMatrix`, `IntegerMatrix`, `MobjectMatrix` and `get_det_text` (C3 AD2, AD11; V6 M3).

Ported from `manim/mobject/matrix.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file), operation for operation: each entry is made by
`element_to_mobject` (an equation by default, a `DecimalNumber` or `Integer` for the
number matrices, the author's own mobject for `MobjectMatrix`), its
`element_alignment_corner` put at row `i`, column `j` of a grid `v_buff` by `h_buff`
apart; the brackets are equations of the source Manim writes (`\\left[` over an empty
array one row taller than every 0.5977 units of the entries' height, closed by
`\\right.`), typeset by the library as any equation is, stretched together to the
entries' height plus `bracket_v_buff` above and below, and put `bracket_h_buff` beside
them; then the whole is centred. Placement is Manim's arithmetic on the typeset boxes. An entry that
changes and says how far (`value_range`) is placed by the room of its widest value (`layout/rooms.py`,
`as_large`) and keeps the edge the entries are aligned by.

A matrix, as every table, is a collection (AD2): it has no node, and `get_rows()` and
`get_columns()` are collections over the same entries, so an entry is in a row and a
column at once, and editing through either is editing the entry, in scene coordinates.
Generated pieces are keyed from the matrix's key (Z4): entry `(i, j)` is
`child_key("entry.<i>.<j>")` (from 1, as a table's positions count), the brackets
`"left_bracket"` and `"right_bracket"`. `element_to_mobject` is passed the entry's key
when its signature takes one (a parameter named `key`, or `**kwargs`), and is otherwise
called as Manim calls it, its result left as it is: nothing is keyed after it is made.
`get_det_text` returns new, unkeyed mobjects, as a copy is: they are the author's to
place and key.

Under an owner (Z4), the rule of `members_frame.py`: a matrix lives in the frame of the
innermost owner its entries share. Its arrangement, brackets and centring are Manim's
arithmetic in that frame, and the brackets are drawn in it (`add_as_drawn`), so a matrix
of entries drawn under an owner is the unowned one's, mapped by the owner. Its entries
stay where the owner draws them; put the matrix under that owner with
`add_as_drawn(owner, matrix)` (the kernel's, `palladion.mobject.membership`),
which keeps the brackets where they are drawn. A plain `owner.add(matrix)` places the
brackets in the owner's frame, by the kernel's design, so they move with its transform
while the entries stay; given to a scene beside the owner, the brackets are drawn on the
scene and the entries with the owner.

Differences from Manim 0.20.1, named: `get_det_text`'s parentheses are two equations,
each scaled and stretched to the matrix's height, where Manim's are the two parts of
`MathTex("(", ")")` stretched together: the same wherever the two have one height and
centre, as TeX's do (measured on the pinned release: 0.498132 high each), and a part of
an equation cannot go on screen without its equation (Z4), which Manim's collection of
the two parts would need; `element_to_mobject_config` and `bracket_config`
default to a fresh dict per matrix (Manim shares one between instances and never writes
it, so nothing differs); a matrix's own style keywords (`color=`, ...) are taken as
Manim's `VMobject` takes them and, as there, reach no entry, since the entries are added
after them.
"""

from __future__ import annotations

import inspect
import itertools as it

import numpy as np

from palladion.mobject.typeset import _grid_measurements
from palladion.mobject import VGroup
from palladion.mobject.handle import is_view
from palladion.theme.constants import DOWN, DR, LEFT, MED_SMALL_BUFF, RIGHT

from .mathtex import MathTex, Tex
from palladion.mobject.membership import add_as_drawn

from .members_frame import MembersFrame
from .numbers import DecimalNumber, Integer

# Manim's: the height per row of a LaTeX array with default settings.
BRACKET_HEIGHT = 0.5977


def key_for(constructor, key: str | None, /, *args, **kwargs) -> dict:
    """`{"key": key}` when `constructor`'s signature binds the call it is for (`args` and
    `kwargs`, what the call site will pass) together with `key=key`, else nothing (Z4: a
    piece is keyed when it is made, or not at all); an author's own `key` among `kwargs`
    is the call site's to pass, so nothing is generated. A converter whose positional parameter
    is named `key` is so given its item and no key. Recorded, not handled: a callable whose
    signature reads `(*args, **kwargs)` but refuses keywords (`operator.itemgetter`) is
    given the key and raises; nothing retries after a `TypeError`."""
    if key is None or "key" in kwargs:
        return {}
    try:
        sig = inspect.signature(constructor)
    except (TypeError, ValueError):  # no signature to read (a builtin): called as Manim calls it
        return {}
    try:
        sig.bind(*args, **kwargs, key=key)
    except TypeError:
        return {}
    return {"key": key}


def refuse_on_view(handle, method: str, what: str, how: str) -> None:
    """Refuses `method` called on a view (`.animate`, `.live`, `at_start`) of a table, a
    matrix or a brace label: `.live` and `at_start` record no edit, and `.animate`
    records no `what` (a change of members, not a value of progress); `how` is what
    to write instead."""
    if is_view(handle):
        raise TypeError(f"`{method}` through a view of {handle._real!r}: `.live` and `at_start` record no edit, and "
                        f"`.animate` records no {what}: {how}")


def backgrounds_how(color: str | None = None) -> str:
    """The rewrite of `add_background_to_entries` named when a view refuses it."""
    return ("add the backgrounds before the timeline names it (an equation, a `Text` or a shape takes one), "
            f"or make each with `BackgroundRectangle(entry{'' if color is None else f', color={color}'})`, drawn "
            "above what is behind it and "
            "below the entry (a z_index between theirs), and introduce it with `FadeIn`")
_NONE = object()  # an entry that had no `background_rectangle`


def add_backgrounds(entries, **kwargs) -> None:
    """Each entry's `add_background_rectangle(**kwargs)`, all or none: when an entry
    refuses, the entries done before it are put back as they were (the rectangle taken
    out, `background_rectangle` as it was) and the refusal is raised unchanged."""
    done = []
    try:
        for mob in entries:
            had = mob.__dict__.get("background_rectangle", _NONE)
            mob.add_background_rectangle(**kwargs)
            done.append((mob, had))
    except BaseException:
        for mob, had in reversed(done):
            mob.remove(mob.background_rectangle)
            if had is _NONE:
                del mob.background_rectangle
            else:
                mob.background_rectangle = had
        raise


class KeyedGroup(VGroup):
    """A collection that carries a key for the pieces it makes (`child_key`). Its style
    keywords go to the kernel's own setters on itself only (`set_style`, `set_color`,
    `z_index`), which refuse what they do not take; it has no members yet then, so they
    reach none, as Manim's `VMobject` keywords reach no submobject added later."""

    def __init__(self, *, key: str | None = None, color=None, z_index=None, **style) -> None:
        self._key = key
        super().__init__()
        if z_index is not None:
            self.z_index = z_index
        if color is not None:
            self.set_color(color, family=False)
        self.set_style(**style, family=False)

    @property
    def key(self) -> str | None:
        return self._key

    def _copied(self) -> None:
        """A copy is unkeyed, as a node's copy is: what it makes is not the original's."""
        self._key = None
        super()._copied()

    def child_key(self, role: str) -> str | None:
        return None if self._key is None else f"{self._key}.{role}"


class Matrix(KeyedGroup):
    """Manim's `Matrix`: entries on a grid between two brackets.

        P.Matrix([["1", "*"], ["-", "2"]], element_alignment_corner=P.ORIGIN)

    As in Manim the entries of a column end at one line and stand on one level, which suits numbers;
    `element_alignment_corner=ORIGIN` centres them. A number that changes and has a `value_range` keeps
    the room of its widest value, in a `MobjectMatrix` or a `DecimalMatrix`."""

    # One object made of pieces (V8's protocol): a layout container refuses it as an item until
    # it has a node of its own, rather than laying its pieces out as separate items.
    ONE_OBJECT = True

    def __init__(self, matrix, v_buff: float = 0.8, h_buff: float = 1.3, bracket_h_buff: float = MED_SMALL_BUFF,
                 bracket_v_buff: float = MED_SMALL_BUFF, add_background_rectangles_to_entries: bool = False,
                 include_background_rectangle: bool = False, element_to_mobject=MathTex,
                 element_to_mobject_config: dict | None = None, element_alignment_corner=DR, left_bracket: str = "[",
                 right_bracket: str = "]", stretch_brackets: bool = True, bracket_config: dict | None = None, *,
                 key: str | None = None, **kwargs) -> None:
        self.v_buff = v_buff
        self.h_buff = h_buff
        self.bracket_h_buff = bracket_h_buff
        self.bracket_v_buff = bracket_v_buff
        self.add_background_rectangles_to_entries = add_background_rectangles_to_entries
        self.include_background_rectangle = include_background_rectangle
        self.element_to_mobject = element_to_mobject
        self.element_to_mobject_config = {} if element_to_mobject_config is None else element_to_mobject_config
        self.element_alignment_corner = element_alignment_corner
        self.left_bracket = left_bracket
        self.right_bracket = right_bracket
        self.stretch_brackets = stretch_brackets
        super().__init__(key=key, **kwargs)
        mob_matrix = self._matrix_to_mob_matrix(matrix)
        with _grid_measurements(mob_matrix):
            self._organize_mob_matrix(mob_matrix)
        self.elements = VGroup(*it.chain(*mob_matrix))
        self.add(self.elements)
        self._add_brackets(self.left_bracket, self.right_bracket, **({} if bracket_config is None else bracket_config))
        self._center()
        self.mob_matrix = mob_matrix
        if self.add_background_rectangles_to_entries:
            for mob in self.elements:
                mob.add_background_rectangle()
        if self.include_background_rectangle:
            self.add_background_rectangle()

    def _matrix_to_mob_matrix(self, matrix) -> list[list]:
        return [[self._convert(item, self.child_key(f"entry.{i + 1}.{j + 1}")) for j, item in enumerate(row)]
                for i, row in enumerate(matrix)]

    def _convert(self, item, key):
        config = self.element_to_mobject_config
        return self.element_to_mobject(item, **{**key_for(self.element_to_mobject, key, item, **config), **config})

    def _organize_mob_matrix(self, matrix: list[list]):
        from palladion.layout.rooms import as_large

        frame = MembersFrame([m for row in matrix for m in row])
        corner = np.asarray(self.element_alignment_corner, dtype=float)
        rooms = [[as_large(m, corner[0]) if frame.scene else m for m in row] for row in matrix]
        columns = self._column_places(matrix, rooms, corner)
        for i, row in enumerate(matrix):
            for j, mob in enumerate(row):
                target = i * self.v_buff * DOWN + columns[j] * RIGHT
                if (room := rooms[i][j]) is not mob:
                    mob.shift(target - room.get_critical_point(corner))
                elif frame.scene:
                    mob.move_to(target, corner)
                else:  # Manim's move_to, in the frame the entries share
                    mob.shift(frame.shift_in_scene(target - frame.critical(mob, corner)))
        return self

    def _column_places(self, matrix, rooms, corner) -> list:
        """Manim's columns, `h_buff` apart; further where an entry that changes needs it at its widest."""
        n = max(map(len, matrix), default=0)
        places = [j * self.h_buff for j in range(n)]
        for j in range(1, n):
            pairs = [(row[j - 1], row[j]) for row in rooms if len(row) > j]
            if any(a is not m for row, own in zip(rooms, matrix, strict=True)
                   for a, m in zip(row[j - 1:j + 1], own[j - 1:j + 1], strict=True)):
                right = max(a.get_right()[0] - a.get_critical_point(corner)[0] for a, _ in pairs)
                left = max(b.get_critical_point(corner)[0] - b.get_left()[0] for _, b in pairs)
                more = right + left + MED_SMALL_BUFF - (places[j] - places[j - 1])
                if more > 0:
                    places[j:] = [x + more for x in places[j:]]
        return places

    def _center(self) -> None:
        """Manim's `center()`, in the frame the entries share."""
        frame = MembersFrame([self.elements])
        if frame.scene:
            self.center()
        else:
            self.shift(frame.shift_in_scene(-frame.critical(self, np.zeros(3))))

    def _add_brackets(self, left: str = "[", right: str = "]", **kwargs):
        """Manim's brackets: an equation each, of an empty array as many rows tall as the
        entries need, stretched together to their height and put beside them."""
        from palladion.layout.rooms import as_large

        frame = MembersFrame([self.elements])  # the scene's unless the entries share an owner
        beside = VGroup(*map(as_large, self.elements)) if frame.scene else self  # all that the entries can show
        height = frame.length(beside, 1)
        n = int(height / BRACKET_HEIGHT) + 1
        empty_tex_array = "".join([r"\begin{array}{c}", *n * [r"\quad \\"], r"\end{array}"])
        tex_left = "".join([r"\left" + left, empty_tex_array, r"\right."])
        tex_right = "".join([r"\left.", empty_tex_array, r"\right" + right])
        l_bracket = MathTex(tex_left, **{"key": self.child_key("left_bracket"), **kwargs})
        r_bracket = MathTex(tex_right, **{"key": self.child_key("right_bracket"), **kwargs})
        bracket_pair = VGroup(l_bracket, r_bracket)
        if self.stretch_brackets:
            bracket_pair.stretch_to_fit_height(height + 2 * self.bracket_v_buff)
        if frame.scene:
            l_bracket.next_to(beside, LEFT, self.bracket_h_buff)
            r_bracket.next_to(beside, RIGHT, self.bracket_h_buff)
        else:  # detached, the brackets' own coordinates are the frame's
            l_bracket.next_to(frame.critical(self, LEFT), LEFT, self.bracket_h_buff)
            r_bracket.next_to(frame.critical(self, RIGHT), RIGHT, self.bracket_h_buff)
            frame.to_scene(l_bracket)
            frame.to_scene(r_bracket)
        self.brackets = bracket_pair
        add_as_drawn(self, l_bracket, r_bracket)
        return self

    def _slot_selection(self, members) -> VGroup:
        group = VGroup(*members)
        group._slot_owner = self.elements
        return group

    def get_columns(self) -> VGroup:
        """Each column as a collection of its entries, left to right."""
        return VGroup(*(self._slot_selection(row[i] for row in self.mob_matrix)
                        for i in range(len(self.mob_matrix[0]))))

    def set_column_colors(self, *colors):
        for color, column in zip(colors, self.get_columns(), strict=False):
            column.set_color(color)
        return self

    def get_rows(self) -> VGroup:
        """Each row as a collection of its entries, top to bottom."""
        return VGroup(*(self._slot_selection(row) for row in self.mob_matrix))

    def set_row_colors(self, *colors):
        for color, row in zip(colors, self.get_rows(), strict=False):
            row.set_color(color)
        return self

    def add_background_to_entries(self):
        """Manim's, all or none: an entry refusing leaves every entry as it was."""
        refuse_on_view(self, "add_background_to_entries", "change of members (a rectangle per entry)",
                       backgrounds_how())
        add_backgrounds(self.get_entries())
        return self

    def get_mob_matrix(self) -> list[list]:
        return self.mob_matrix

    def get_entries(self) -> VGroup:
        return self.elements

    def get_brackets(self) -> VGroup:
        return self.brackets


class DecimalMatrix(Matrix):
    """A matrix of `DecimalNumber`s, one decimal place by default."""

    def __init__(self, matrix, element_to_mobject=DecimalNumber, element_to_mobject_config: dict | None = None,
                 **kwargs) -> None:
        if element_to_mobject_config is None:
            element_to_mobject_config = {"num_decimal_places": 1}
        super().__init__(matrix, element_to_mobject=element_to_mobject,
                         element_to_mobject_config=element_to_mobject_config, **kwargs)


class IntegerMatrix(Matrix):
    """A matrix of `Integer`s."""

    def __init__(self, matrix, element_to_mobject=Integer, **kwargs) -> None:
        super().__init__(matrix, element_to_mobject=element_to_mobject, **kwargs)


class MobjectMatrix(Matrix):
    """A matrix of the author's mobjects, as they are."""

    def __init__(self, matrix, element_to_mobject=lambda m: m, **kwargs) -> None:
        super().__init__(matrix, element_to_mobject=element_to_mobject, **kwargs)


def get_det_text(matrix, determinant=None, background_rect: bool = False, initial_scale_factor: float = 2) -> VGroup:
    """Manim's: "det" and parentheses around `matrix`, and "= determinant" when given:
    a collection of new, unkeyed equations."""
    l_paren, r_paren = MathTex("("), MathTex(")")
    for paren in (l_paren, r_paren):
        paren.scale(initial_scale_factor)
        paren.stretch_to_fit_height(matrix.height)
    l_paren.next_to(matrix, LEFT, buff=0.1)
    r_paren.next_to(matrix, RIGHT, buff=0.1)
    det = Tex("det")
    det.scale(initial_scale_factor)
    det.next_to(l_paren, LEFT, buff=0.1)
    if background_rect:
        det.add_background_rectangle()
    det_text = VGroup(det, l_paren, r_paren)
    if determinant is not None:
        eq = MathTex("=")
        eq.next_to(r_paren, RIGHT, buff=0.1)
        result = MathTex(str(determinant))
        result.next_to(eq, RIGHT, buff=0.2)
        det_text.add(eq, result)
    return det_text


__all__ = ["Matrix", "DecimalMatrix", "IntegerMatrix", "MobjectMatrix", "get_det_text"]
