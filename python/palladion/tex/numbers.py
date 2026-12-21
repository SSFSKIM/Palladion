"""`DecimalNumber`, `Integer` and `Variable` (C3 AD3, AD9, AD10; V6 M2).

Ported from `manim/mobject/text/numbers.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file): the signatures, the formatting options and the
arrangement (`arrangement.py`), with the digits computed by `digits.py`.

**A constant number** is one equation node whose source is its string, a glyph node
per character (each in its own group, so its own item), each translated from where
the build set it to where Manim's arrangement puts its ink box: Manim arranges ink
boxes with its own buff and aligns bottoms, which is not where a typesetter sets
digits, so a number is never one whole node. Its members are its characters (the
ellipsis and the unit one member each, `unit_sign` the unit), as Manim's are.
`set_value(number)` rebuilds the characters under the same node and keeps the critical
point of `edge_to_fix` where it was; as in Manim, what was added to the number is
dropped, and the new glyphs take the number's own paint.

**A number given an expression** (a tracker's value, time, a runtime input, any F64
`Expr`) is a following number (`following.py`): one equation whose composed source holds
every glyph its slots can show, typeset once at build, and one glyph node per slot that
draws the item its `Choice` selects where its `Translation` puts it, both expressions over
`Tracker` registers. Its value is its value tracker (`value_tracker`), the one key of the
value: `set_value` before the timeline writes the tracker's base, every animation of the
value writes the tracker (`ChangeDecimalToValue`, `ChangingDecimal`, the tracker's own
`.animate.set_value`; the number's `.animate.set_value` is refused; a constant subject becomes a following number at the author's line), and `get_value()`
reads it. Given to the constructor, the expression stands for Manim's number made at the
value it starts from (every read at its base value, time at the scene's start) and set to the
value at every frame by an updater (`add_updater(lambda m: m.set_value(f()))`): the number is
made at that value and keeps the critical point of `edge_to_fix` where it was made, as
Manim's `set_value` does and as `set_value(expr)` on a constant does. Its members are its
slots, in reading order (not Manim's characters of the current string). A plain read of its
box answers the value as it stands now, as a placement Manim makes when the scene is written
reads the number it made (`VGroup(label, number).move_to(p)` does not follow the value); its
`.live` box, and its own box in a placement that follows something (under `always`, or
against a `.live` view or a point that varies), follow the value. Where Python cannot evaluate
the start (a run-time input, another node's geometry), the value is laid out about the
origin at every frame and its box reads follow the value. A read of one slot, a turn or
scale of one, a selection by TeX or term, `font_size`, a copy, a layout container's
placement (in its flow, or beneath a group item in it: at a static read of its tree and at
the hand-over, since the build would lay out every glyph the slots can show) and a
background rectangle are refused by name.

**A constant number in a layout container** is measured by the build as its equation's
typeset box, which starts at the number's origin with the digits where the typesetter
set them, not where the arrangement draws them. So while it is a container's item it
takes the room of what it draws (`_Room`): its source ends in a space that makes the
typeset box as wide as the arrangement, and its translation sets the digits down in that
box, on the equation's baseline; both come off when it leaves. A unit the arrangement
lifts off the line (Manim stands it on the digits' line, descender and all) fits no such
box and is refused in the flow. Beneath a group item (a table's cell) its translation is
the author's, so it is refused only where the equation's box would change the group's.

Named differences from Manim 0.20.1:
- a number keeps its turn and stretch across value changes: the new value is laid out
  in the number's own coordinates, where Manim rebuilds it upright and sizes it by
  its height;
- `value_range=(lo, hi)` declares what a number that follows a value can show
  (default |v| < 10^6, negatives included, fewer integer slots where the decimal places
  leave fewer than six of the 15), widened to a constant `set_value` and to the ends of an
  animation of the value that are numbers; outside it, the number shows a comparison
  sign with all nines, or with the smallest value (`digits.py`). A constant shows its
  own digits, up to 15 with the decimal places;
- `mob_class` other than `MathTex` (Manim's `Text` digits), complex values and NaN or
  infinite values are not available, nor is `set_value` on a number made with
  `include_background_rectangle` (Manim makes the new rectangle in the same rebuild,
  which here would join its one change of the tree). The constructor option is Manim's,
  quirk included: its constructor paints the family after adding the rectangle, so the
  rectangle takes the number's paint (white and opaque by default).

Recorded and not fixed (review of M2):
- after a character is moved (`d[2].shift(UP)`), Manim's `set_value` reads a larger
  font size off the enlarged family and sets the new value larger; here the new value
  keeps the size the number has;
- an `np.float32` value has its sign decided in binary64, where Manim rounds in
  float32 (`np.float32(-0.05)` at one place: "0.1" there, "-0.1" here);
- an expression-valued offset given to a character is lost by `set_value`, which reads
  the family's constant points;
- the edge `set_value` keeps is kept in x and y, not in depth: with a member added
  toward the camera, Manim keeps the edge at that depth, and here it is at 0;
- a selection that is not one of an equation's parts, copied or unpickled alongside its
  equation, does not take the copy's later whole-equation paint on its own reported
  record, as the original's selections take the original's (the copied glyphs it
  selects are painted);
- a `set_value` reached again from inside its own rebuild (a subclass's `_place`
  calling it) breaks the rebuild's guard; no author's code reaches it.
"""

from __future__ import annotations

import math
import numbers
from typing import NamedTuple

import numpy as np

from palladion.core import Glyph
from palladion.expr import Expr, Type, call_site
from palladion.glyphs.typeset import _restore, _snapshot
from palladion.mobject.placement import OWN_READS_LIVE
from palladion.mobject.collection import VGroup
from palladion.mobject.frame import add, authored, frame_of
from palladion.mobject.handle import is_taken, is_view, settling, take_with
from palladion.mobject.tracker import ValueTracker
from palladion.theme.constants import DEFAULT_FONT_SIZE, LEFT, RIGHT

from .arrangement import GLYPHS, lay_out
from .digits import (EXPRESSIONS, MAX_DIGITS, NUMBERS, NumberFormat, check_range, digits_needed, rounded,
                     slots_for_range)
from .following import CHOICE, TEXT, TrackerRegisters, compose, group
from .mathtex import MathTex, SingleStringMathTex, _part_finder
from .parts import TexGlyph, TexSelection
from .resolution import resolve
from .source import Source

_NAN_BOX = (math.nan, math.nan)
_OFF_LINE = 0.06  # em: how far a layout may set a number's digits off its equation's baseline to fit a unit


class _Room(NamedTuple):
    """What a constant number's arrangement needs of a layout, in the number's own
    coordinates (units): `ink`, the box `(x0, y0, x1, y1)` its glyphs are drawn in; `raw`,
    one that holds its equation's typeset box; `offset`, the move that sets `ink` down in the
    typeset box widened by `strut`, the TeX that ends its source; and whether it `fits`
    that box's height."""

    ink: tuple[float, float, float, float]
    raw: tuple[float, float, float, float]
    offset: tuple[float, float]
    strut: str
    fits: bool

    def centre(self) -> np.ndarray:
        x0, y0, x1, y1 = self.ink
        return np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.0])


def _room(ink, raw, em: float, baseline: float) -> _Room:
    """The room for `ink` in an equation whose ink is `raw`; `baseline` is the vertical
    move that puts the digits back on the equation's."""
    strut = ((ink[2] - ink[0]) - (raw[2] - raw[0])) / em
    dy = max(raw[1] - ink[1], min(raw[3] - ink[3], baseline))  # inside the equation's height
    fits = ink[3] + dy <= raw[3] + 1e-9 and abs(dy - baseline) <= _OFF_LINE * em
    # The provider reports no advance: a side bearing is under a tenth of an em.
    return _Room(ink, (0.0, raw[1], raw[2] + 0.1 * em, raw[3]), (raw[0] - ink[0], dy),
                 f"\\hspace{{{strut:.9f}em}}", fits)


# A glyph node's paint, which a number's own paint sets on every glyph.
_PAINT_KEYS = frozenset(("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width",
                         "z_index", "sheen_factor", "sheen_direction"))


def _constant(value):
    """The number a value is, or None for an expression that varies (time, a runtime
    input, a read, a parameter). A value is a real number (Python's or NumPy's) or a
    numeric expression; anything else is refused by name."""
    if isinstance(value, Expr):
        if value.type != Type.F64:
            raise TypeError(f"a number shows a numeric value, not a boolean expression ({value!r}): give "
                            "where(condition, a, b)")
        if value.has_time or value.has_runtime_input or value.has_param or value.has_loop:
            return None
        return float(value)
    if isinstance(value, (complex, np.complexfloating)):
        raise NotImplementedError("a complex DecimalNumber (two digit fields and i) is not available yet")
    if not isinstance(value, (numbers.Real, np.integer, np.floating, np.bool_)):
        raise TypeError(f"a number shows a real number or a numeric expression, not a {type(value).__name__} "
                        f"({value!r})")
    return float(value)


def _text(p) -> str:
    """The TeX of a shown glyph (`arrangement.Placed`)."""
    if p.role == "digit":
        return str(int(p.state))
    if p.role in ("sign", "mark"):
        return TEXT[p.role, p.state]
    return TEXT[p.role]


def _arranged(glyphs) -> dict:
    """What each glyph's node states, its paint aside, by its index: an animation of the
    value refuses a glyph edited on its own since (`_animated`)."""
    return {g.index: repr({k: v for k, v in g.node.stated_properties().items() if k not in _PAINT_KEYS})
            for g in glyphs}


_PAINTS = ("get_fill_color", "get_fill_opacity", "get_stroke_color", "get_stroke_width", "get_stroke_opacity")


class _Follow:
    """The following form's state (`following.py`): its format and composed source,
    the value tracker its first register reads, the anchor its layout keeps (None:
    Manim's constructor, centred on the origin at every frame) with `edge_to_fix`, and,
    once declared, its registers, its layout and its nodes."""

    def __init__(self, fmt: NumberFormat, value: ValueTracker, anchor, edge):
        self.fmt, self.value, self.anchor, self.edge = fmt, value, anchor, tuple(float(c) for c in edge)
        self.composition = compose(fmt)
        self.registers: list = []
        self.layout = None
        self.nodes: list = []
        self.read = False  # whether its box was read (a widening would leave the read behind)


def _base_shown(follow: _Follow, node) -> bool:
    """Whether a slot draws at its number's base value: True when that value varies."""
    base = follow.value.node.base("value")[0]
    if not isinstance(base, float):
        return True
    shown = follow.__dict__.setdefault("_shown", {})
    if base not in shown:
        layout = lay_out(NUMBERS, base, follow.fmt, dict.fromkeys(GLYPHS, (0.0, 0.0)), buff=0.0)
        shown[base] = {(p.role, p.slot) for p in layout.placed if p.shown}
    return (node.role, node.slot) in shown[base]


class _SlotGlyph(TexGlyph):
    """One glyph node of a following number (`following.ChoiceEncoding`): it names its
    items (choice 0 its own key, the rest `alternates`) and draws the one its `Choice`
    selects, where its `Translation` puts it. What it draws changes with the value, so a
    read of it alone is refused: read the number, whose box follows the value."""

    def __init__(self, equation, index: int, item, key, alternates, slot):
        super().__init__(equation, index, item, key)
        self.node.alternates = tuple((int(a), int(b), int(o)) for a, b, o in alternates)
        self.slot = slot  # its `following.ChoiceNode`

    def __repr__(self) -> str:
        where = "" if self.slot.slot < 0 else f" {self.slot.slot}"
        return f"<{type(self).__name__} {self.index} ({self.slot.role}{where}) of {type(self._equation).__name__}>"

    def _refuse_read(self):
        raise NotImplementedError(
            f"{self!r}: a slot of a number that follows a value draws what the value chooses, so where it is and "
            "how wide changes with the value: read the whole number (its box follows the value), or make a constant "
            "DecimalNumber of the value to read one character")

    def _point_groups(self, anchors: bool) -> list:
        self._refuse_read()

    def _ink_groups(self, anchors: bool) -> list:
        self._refuse_read()

    def _local_groups(self) -> list:
        self._refuse_read()

    def _affine_own(self, func, L, about) -> None:
        raise NotImplementedError(f"{self!r}: a slot's turn or scale is about the item it chooses, which changes with "
                                  "the value: scale or turn the whole number")

    def _shift_own(self, v) -> None:
        raise NotImplementedError(f"{self!r}: a slot moved on its own leaves the number's box, which follows the "
                                  "value, where the slot was: move the whole number")

    def _has_own_points(self) -> bool:
        return self.item.ink is not None and _base_shown(self._equation._follow, self.slot)

    def _reveal(self, start, end) -> list:
        """A per-glyph reveal trims the slots the base value shows: refused where that value
        is an expression, whose slots shown change from frame to frame."""
        base = self._equation._follow.value.node.base("value")[0]
        if not isinstance(base, float):
            raise NotImplementedError(
                f"{self!r}: a per-glyph reveal of a number whose value follows {base!r} would stagger over slots "
                "that show and hide as the value changes: reveal it with FadeIn, or reveal a constant number")
        return super()._reveal(start, end)

    def _drawn_keys(self, memo: dict | None = None) -> list:
        return [self._equation._glyph_key(self.index)] if self._has_own_points() else []

    def get_num_points(self) -> int:
        return 4 if self._has_own_points() else 0


class DecimalNumber(SingleStringMathTex):
    """Manim's `DecimalNumber`: a number shown with `num_decimal_places` places. One made
    with `include_background_rectangle=True` refuses `set_value`: make a new number instead."""

    _PARTS = True

    def __init__(self, number: float = 0, num_decimal_places: int = 2, mob_class=MathTex, include_sign: bool = False,
                 group_with_commas: bool = True, digit_buff_per_font_unit: float = 0.001, show_ellipsis: bool = False,
                 unit: str | None = None, unit_buff_per_font_unit: float = 0,
                 include_background_rectangle: bool = False, edge_to_fix=LEFT, font_size: float = DEFAULT_FONT_SIZE,
                 stroke_width: float = 0, fill_opacity: float = 1.0, *, value_range=None, **kwargs):
        if mob_class not in (MathTex, SingleStringMathTex):
            raise NotImplementedError(f"DecimalNumber(mob_class={getattr(mob_class, '__name__', mob_class)}): digits "
                                      "set as text are not available yet; the digits are MathTex")
        self.num_decimal_places = num_decimal_places
        self.mob_class = mob_class
        self.include_sign = include_sign
        self.group_with_commas = group_with_commas
        self.digit_buff_per_font_unit = digit_buff_per_font_unit
        self.show_ellipsis = show_ellipsis
        self.unit = unit
        self.unit_buff_per_font_unit = unit_buff_per_font_unit
        self.include_background_rectangle = include_background_rectangle
        self.edge_to_fix = edge_to_fix
        self.value_range = check_range(value_range)  # its slots are computed only for a value that follows
        self._font_size = font_size
        number, value = self._value_of(number)
        self.number = number
        self._follow = None
        if value is None:  # a value that varies: the following form, laid out as Manim's constructor at every frame
            if include_background_rectangle:
                raise NotImplementedError(
                    f"{type(self).__name__} of an expression with include_background_rectangle: a rectangle that "
                    "follows the number's box is not built yet; give the number a constant value, or put a "
                    "BackgroundRectangle of the widest value behind it")
            sized = next((k for k in ("width", "height") if kwargs.get(k) is not None), None)
            if sized is not None:
                raise NotImplementedError(
                    f"{type(self).__name__} of an expression with {sized}=: its {sized} changes with the value; give "
                    f"font_size=, or scale it after it is made")
            start = self._start_value(number)
            if start is not None:
                # Manim's form this stands for: the number made at the value it starts from, then
                # `set_value` of the value at every frame, which keeps the critical point of
                # `edge_to_fix` where the constructor put it (`DecimalNumber.set_value`,
                # manim/mobject/text/numbers.py): the constant, placed, becomes the following
                # number with that edge kept, as `set_value(expr)` makes it.
                shown = self._shown(start)
                self.number = start
                self._setup([group(t) for _, t in shown], "", None, font_size=font_size, stroke_width=stroke_width,
                            fill_opacity=fill_opacity, **kwargs)
                self._waive_centring()
                self._place(start, shown, None)
                self._become_following(ValueTracker(number), ())
                self.number = number
                return
            # A start Python cannot evaluate (a run-time input, another node's geometry): laid out
            # about the origin at every frame, Manim's constructor at each value.
            follow = _Follow(self._following_format(), ValueTracker(number), None, (-1.0, 0.0, 0.0))
            self._PARTS = False  # its members are its glyph nodes, one per slot
            self._setup([follow.composition.source], "", None, font_size=font_size, stroke_width=stroke_width,
                        fill_opacity=fill_opacity, **kwargs)
            self._waive_centring()
            self._follow = follow
            self._declare()
            return
        shown = self._shown(value)
        self._setup([group(t) for _, t in shown], "", None, font_size=font_size, stroke_width=stroke_width,
                    fill_opacity=fill_opacity, **kwargs)
        self._waive_centring()  # the glyphs are placed where Manim's constructor puts them
        self._place(value, shown, None)
        if include_background_rectangle:
            self.add_background_rectangle()
            # Manim's constructor then paints its whole family (`init_colors`), the rectangle
            # included: in the pinned release the rectangle takes the number's paint (white,
            # opaque by default), kept as Manim does it.
            rect = self.background_rectangle
            rect.set_fill(self.get_fill_color(), self.get_fill_opacity(), family=False)
            rect.set_stroke(self.get_stroke_color(), self.get_stroke_width(), self.get_stroke_opacity(), family=False)

    # -- the value ----------------------------------------------------------------------------
    def _format(self, int_slots: int, negatives: bool, unit: bool = True) -> NumberFormat:
        return NumberFormat(places=self.num_decimal_places, int_slots=int_slots, negatives=negatives,
                            include_sign=self.include_sign, group_with_commas=self.group_with_commas,
                            show_ellipsis=self.show_ellipsis, unit=self.unit if unit else None)

    def _start_value(self, number) -> float | None:
        """The value an expression starts from (every read at its base value, time at the
        scene's start), the value Manim's number is made at; None where Python cannot evaluate
        it (a run-time input, another node's geometry) or it is not one this number shows as a
        constant (not finite, or more digits than a number holds)."""
        from palladion.plot.regions import at_base

        try:
            v = float(at_base(number, f"{type(self).__name__} following {number!r}"))
        except (NotImplementedError, ValueError, TypeError, ArithmeticError, RecursionError):
            return None  # an expression deeper than Python's evaluation reaches: the following form keeps it
        if not math.isfinite(v) or digits_needed(v, self.num_decimal_places) + self.num_decimal_places > MAX_DIGITS:
            return None
        return v

    def _value_of(self, number) -> tuple:
        """`(number, value)`: what the number holds (as given; a constant expression
        folded to its number, root I1's concrete read) and the float it shows; `value` is
        None for an expression that varies, which the following form shows."""
        value = _constant(number)
        if value is None:
            return number, None
        if not math.isfinite(value):
            raise ValueError(f"{type(self).__name__} shows a finite number, not {value!r}")
        return (value if isinstance(number, Expr) else number), value

    def _covers(self, cover) -> bool:
        """Whether the following form's slots show every constant of `cover`."""
        need, have = self._following_format(cover), self._follow.fmt
        return need.int_slots <= have.int_slots and (have.negatives or not need.negatives)

    def _following_format(self, cover=(), at_least: NumberFormat | None = None) -> NumberFormat:
        """The format of the following form: the slots `value_range` declares (default
        |v| < 10^6 with negatives, fewer integer slots where the decimal places leave fewer
        than six of the 15), widened to show each constant of `cover` (an
        animation's ends) and to hold `at_least`'s."""
        int_slots, negatives = slots_for_range(self.value_range, self.num_decimal_places)
        if self.value_range is None:  # the default range gives way to many decimal places
            int_slots = max(1, min(int_slots, MAX_DIGITS - self.num_decimal_places))
        if at_least is not None:
            int_slots, negatives = max(int_slots, at_least.int_slots), negatives or at_least.negatives
        for c in cover:
            int_slots = max(int_slots, digits_needed(c, self.num_decimal_places))
            negatives = negatives or rounded(NUMBERS, c, self.num_decimal_places)[1]
        if int_slots + self.num_decimal_places > MAX_DIGITS:
            raise ValueError(f"{type(self).__name__} that follows a value over {self.value_range or 'its range'}"
                             + (f" and {list(cover)}" if cover else "") + f" at {self.num_decimal_places} decimal "
                             f"places needs {int_slots + self.num_decimal_places} digits; a number shows at most "
                             f"{MAX_DIGITS}, where its digits are exact: narrow value_range or num_decimal_places")
        return self._format(int_slots, negatives)

    # -- the following form (`following.py`) -------------------------------------------------
    @property
    def value_tracker(self) -> ValueTracker | None:
        """The one key of a following number's value: the tracker whose `value`
        (component 0) every slot follows. `set_value` before the timeline, every animation
        of the value (`ChangeDecimalToValue`, `ChangingDecimal`, the tracker's own
        `.animate.set_value`) and a step's `set_value` write it, and `get_value()` reads it. None for a constant number."""
        follow = self.__dict__.get("_follow")
        return None if follow is None else follow.value

    def _declare(self, *, foreign: bool = True, before_members=None) -> None:
        """A following number declares one glyph node per slot (`following.ChoiceEncoding`):
        all its items are named, each once, as a node's key or one of its alternates. A
        constant number declares a node per item, as every equation does."""
        follow = self.__dict__.get("_follow")
        if follow is None:
            return super()._declare(foreign=foreign, before_members=before_members)
        if self._glyphs is not None:
            return
        self._check_source()
        structure = self._ask_structure()
        keys = structure.keys()
        regs = TrackerRegisters()
        buff, gap = self._buffs()
        encoded, layout = CHOICE.encode(follow.fmt, follow.composition, structure, follow.value.get_value(),
                                        em=self.node.style.font_size, buff=buff, unit_gap=gap, anchor=follow.anchor,
                                        edge=follow.edge, store=regs)
        glyphs = []
        for j, (n, _, _) in enumerate(encoded):
            first = n.items[0][1]
            glyphs.append(_SlotGlyph(self, j, structure.items[first], keys[first],
                                     [keys[i] for _, i in n.items[1:]], n))
        self._structure, self._glyphs = structure, glyphs
        try:
            if before_members is not None:
                before_members()
            with settling():
                self._set_members(glyphs + ([m for m in self._submobjects if not self._is_own(m)] if foreign else []))
            for g, (_, choice, (tx, ty)) in zip(glyphs, encoded, strict=True):
                g.match_style(self, family=False)  # a slot's paint is the number's, as a character's is
                if choice is not None:
                    g.node.choice = choice
                frame_of(g).edit(np.identity(3), None, [tx, ty, 0.0])
            take_with(self, *glyphs, follow.value)
        except BaseException:
            self._structure, self._glyphs = None, None
            raise
        follow.registers, follow.layout, follow.nodes = regs.trackers, layout, [n for n, _, _ in encoded]
        self._settle_own_paint()
        self._arranged = _arranged(glyphs)

    def _taken_with(self) -> list:
        """A following number's value tracker is the timeline's with it: a base edit of the
        value after the timeline took the number would show from the first frame."""
        follow = self.__dict__.get("_follow")
        return [*super()._taken_with(), *(() if follow is None else (follow.value,))]

    def __getstate__(self):
        if self.__dict__.get("_follow") is not None:
            raise TypeError(f"{type(self).__name__} following {self._describe()}: a number that follows a value is "
                            "not saved: its slots read registers and a value tracker the scene shares; save the scene "
                            "script, or a constant DecimalNumber")
        return super().__getstate__()

    def _display_order(self, structure) -> tuple[int, ...]:
        if self.__dict__.get("_follow") is not None:
            return tuple(range(len(self._glyphs or ())))  # its slots, in reading order
        return super()._display_order(structure)

    def _in_display_order(self, indices) -> list[int]:
        if self.__dict__.get("_follow") is not None:
            return sorted(indices)
        return super()._in_display_order(indices)

    def _refuse_following(self, what: str) -> None:
        if self.__dict__.get("_follow") is not None:
            raise NotImplementedError(
                f"{type(self).__name__} following {self._describe()}: {what} is not available on a number that "
                "follows a value, whose glyphs are its slots and show what the value chooses; make a constant "
                "DecimalNumber of the value for that")

    def select_tex(self, tex: str, occurrence: int | None = None):
        self._refuse_following(f"select_tex({tex!r})")
        return super().select_tex(tex, occurrence)

    def select_term(self, term: str, occurrence: int | None = None):
        self._refuse_following(f"select_term({term!r})")
        return super().select_term(term, occurrence)

    def _copy_refusal(self) -> str | None:
        if self.__dict__.get("_follow") is not None:
            return (f"{type(self).__name__} following {self._describe()}: a copy would follow the same value tracker, "
                    "so an animation of the original's value would move the copy's digits too")
        return None

    def _copied(self) -> None:
        super()._copied()
        if why := self._copy_refusal():
            raise NotImplementedError(why + ": make a second number of the same value "
                                      "(DecimalNumber(number.get_value()))")

    def _following_box(self) -> tuple:
        """`(left, right, bottom, top)` of the following number, in its own coordinates:
        Manim's box over the glyphs the value shows, as expressions of the registers."""
        self._declare()
        return self._follow.layout.box

    def _ink_box(self):
        if self.__dict__.get("_follow") is not None:
            raise self._unplaceable("a layout container")
        return super()._ink_box()

    def _unplaceable(self, container: str) -> NotImplementedError:
        """The refusal of a following number as a layout item of `container` (named)."""
        return NotImplementedError(
            f"{type(self).__name__} following {self._describe()}: it follows a value, so its ink changes with the "
            f"value, and {container} would lay it out (as an item, or inside a group item) as one box over every "
            "character it can show, not the box of the value shown: a layout cannot place it at build. Place it "
            "by the container instead with next_to or move_to, which follow the value (`number.next_to(row, "
            "RIGHT)`), or take the item holding it out of the flow (`row.layout(item, in_flow=False)`); a number "
            "of one value (`DecimalNumber(3.25)`) is an item like any other")

    def _check_layout_item(self, container) -> None:
        if self.__dict__.get("_follow") is not None:
            from palladion.layout.measure import label

            raise self._unplaceable(label(container))
        if self._in_container():
            from palladion.layout.measure import flowing

            self._posed_in = not flowing(self.node)  # asked of one out of the flow only as a pose brings it in
            self._typeset_frame()  # its source and place as an item, before the layout reads them
            if not self._layout_room().fits:
                raise self._off_the_line(container)

    def _hand_over(self) -> None:
        """A number a layout would measure as what it does not draw is refused here, read or
        not (`_check_layout_item`)."""
        self.__dict__.pop("_posed_in", None)  # the last build's poses
        super()._hand_over()
        from palladion.layout.measure import laid_out_by

        container = laid_out_by(self.node)
        if container is not None:
            self._check_layout_item(container)

    def _off_the_line(self, container) -> NotImplementedError:
        from palladion.layout.measure import label

        shown = self.tex_string if self.unit is None else self.unit
        return NotImplementedError(
            f"{type(self).__name__} showing {self._describe()}: its unit {shown!r} stands on the digits' line as "
            f"Manim arranges it, which lifts it out of the height {label(container)} gives the number: give the unit "
            f"as its own item beside the number (`Flex(number, MathTex({shown!r}), align=\"baseline\")`), or place "
            "the number by the container instead with next_to")

    def _layout_room(self):
        return None if self.__dict__.get("_follow") is not None else self.__dict__.get("_room")

    def _typeset_source(self) -> str:
        return super()._typeset_source() + self.__dict__.get("_strut", "")

    def _seat(self, room: _Room | None) -> None:
        """Sets the number down in `room`, or (None) back about its own origin, under what
        the author's moves add: only its translation and the end of its source change, so
        what was read of its glyphs still holds.

        The author's offset is where its centre went from where its value put it
        (`_drift`: a value set with an edge kept moves the centre, and is no move of the
        author's), so scaling or turning it about its centre leaves it in its slot, as it
        leaves an equation, which is centred on its origin."""
        was, offset = self.__dict__.get("_seated"), None if room is None else room.offset
        if offset != was:
            M, home = frame_of(self).M, self._room.centre()
            v = np.zeros(3)
            for at, sign in ((was, -1), (offset, 1)):
                if at is not None:
                    v += sign * (M @ (np.array([*at, 0.0]) + home) - self._drift)
            t = authored(self.node, "translation")  # beneath any clips, which start from it
            self.node.translation = tuple(add(t[i], v[i]) for i in range(3))
            self._seated = offset
        strut = "" if room is None else room.strut
        if strut != self.__dict__.get("_strut", ""):
            self._strut = strut
            self.node.source = self._typeset_source()

    def _copy_companions(self) -> list:
        if self._in_container():
            self._typeset_frame()  # seated before its node is copied: a copy taken out keeps that place
        return super()._copy_companions()

    def _copied_out(self, out: bool) -> None:
        """Copied out of its container, the place it had in its slot is the copy's own."""
        if out:
            self._copied_seat, self._seated = self.__dict__.get("_seated"), None
        else:
            self._seated = self.__dict__.pop("_copied_seat", None)

    def _uncentre(self) -> None:
        """In a container's slot, takes the room its digits need (`_Room`). Out of the flow it
        has no slot (unless a pose gives it one) and stands where the author put it."""
        from palladion.layout.measure import flowing

        super()._uncentre()
        if (room := self._layout_room()) is not None:
            self._seat(room if flowing(self.node) or self.__dict__.get("_posed_in") else None)

    def _center_on_ink(self) -> None:
        """Outside one, stands where Manim's constructor and the author put it."""
        self._seat(None)
        super()._center_on_ink()

    def _point_groups(self, anchors: bool) -> list:
        """A following number's extent: its box at its value as it stands now (every read at
        its base value), as a placement made when the scene is written reads Manim's number
        (`VGroup(label, number).move_to(p)` places by the box of the value it was made at).
        Read at each instant (the registers') where its own reads are live, in a placement
        that follows something (`OWN_READS_LIVE`: under `always`, or against a `.live` view or
        a point that varies), as Manim's updater re-reads it each frame, and where Python
        cannot evaluate the value at its start; in a stepped bake's call, at the frame's values.
        `.live` reads its box at each instant.
        What was added to it is read as on any equation."""
        if self.__dict__.get("_follow") is None:
            return super()._point_groups(anchors)
        l, r, b, t = self._following_box()
        now = None
        if not OWN_READS_LIVE.get():  # in a stepped bake's call, `at_base` reads the frame's values
            from palladion.plot.regions import at_base

            try:
                now = tuple(float(c) for c in at_base((l, r, b, t), f"{type(self).__name__} following "
                                                                    f"{self._describe()}"))
            except (NotImplementedError, ValueError, TypeError, ArithmeticError, RecursionError):
                now = None  # a value Python cannot evaluate at its start (or too deep for it): the box at each instant
        if now is None:
            # Its box at each instant was read, as expressions of its registers: a later widening,
            # which replaces them, would leave that read behind.
            self._follow.read = True
        else:
            l, r, b, t = now
        corners = []
        for x, y in ((l, b), (r, b), (r, t), (l, t)):
            a = np.zeros((1, 3))
            a[0, 0], a[0, 1] = (x if isinstance(x, float) else 0.0), (y if isinstance(y, float) else 0.0)
            corners.append((a, (None if isinstance(x, float) else x, None if isinstance(y, float) else y, None)))
        self._refuse_turned(self._typeset_frame().M)  # a turned box is not the box of the turned glyphs
        groups = self._typeset_frame().map_groups(corners)
        for h in self._foreign():
            if (h._owns_members() and not h.RIGID) or h._carries():
                groups = groups + self._read_member(h, anchors)
        return groups

    def _constant_format(self, value: float, unit: bool = True) -> NumberFormat:
        places = self.num_decimal_places
        need = digits_needed(value, places)
        if need + places > MAX_DIGITS:
            raise ValueError(f"{value!r} at {places} decimal places is {need + places} digits; a number shows at most "
                             f"{MAX_DIGITS}, where its digits are exact")
        return self._format(need, True, unit)

    def _buffs(self) -> tuple[float, float]:
        """Manim's: the digits' buff and the unit's gap, at the font size it was made at."""
        f = self._font_size
        return self.digit_buff_per_font_unit * f, (self.unit_buff_per_font_unit + self.digit_buff_per_font_unit) * f

    def _shown(self, value: float) -> list[tuple[str, str]]:
        """Each glyph Manim makes for `value`, in order, as its role and its TeX: each
        shown character, the ellipsis, the unit."""
        layout = lay_out(NUMBERS, value, self._constant_format(value), dict.fromkeys(GLYPHS, (0.0, 0.0)), buff=0.0)
        return [(p.role, self.unit if p.role == "unit" else _text(p)) for p in layout.placed if p.shown]

    def _place(self, value: float, shown: list[tuple[str, str]], anchor, *, foreign: bool = True) -> None:
        """Declares the glyphs and moves each character's ink box to where Manim's
        arrangement puts it: at the origin (`anchor` None) or with the critical point
        of `edge_to_fix` at `anchor`, in the number's own coordinates. A unit with no ink
        (`unit=""`, a space) takes no place, as in Manim, where it has no points. What
        can fail (the provider, a character's paint, one drawn with no ink) fails before
        the glyphs are settled into the tree; `foreign=False` drops what was added (`set_value`)."""
        plans: list = []

        def prepare() -> None:  # on the new parts, before they are in the tree
            for part, (_, text) in zip(self._parts, shown, strict=True):
                part.tex_string = text
                # Manim's characters are mobjects its init_colors paints (unlike an equation's parts): a
                # character's own paint is the number's, after the constructor and after set_value.
                part.match_style(self, family=False)
            plans.append(self._arrange(value, shown, anchor))

        self._declare(foreign=foreign, before_members=prepare)
        for part, offset in plans[0]:
            for g in part.submobjects:
                frame_of(g).edit(np.identity(3), None, offset)
        role = {id(part): r for part, (r, _) in zip(self._parts, shown, strict=True)}
        baseline = next(-offset[1] for part, offset in plans[0] if role[id(part)] == "digit")
        pts = np.vstack([a for g in self._glyphs if g.item.ink is not None for a, _ in g._local_groups()])
        em = self.node.style.font_size
        was, M = self.__dict__.get("_room"), frame_of(self).M
        self._room = _room((*pts.min(axis=0)[:2].tolist(), *pts.max(axis=0)[:2].tolist()),
                           tuple(c * em for c in self._structure.ink), em, baseline)
        moved = M @ (self._room.centre() - (0.0 if was is None else was.centre()))
        self._drift = self.__dict__.get("_drift", 0.0) + moved
        # What each glyph's node states once arranged, its paint aside: an animation of the
        # value refuses a glyph edited on its own since (`_animated`).
        self._arranged = _arranged(self._glyphs)
        self.unit_sign = self._parts[-1] if self.unit is not None else None
        _, _, b, t = self._own_box()
        self._initial_height = t - b  # Manim's `initial_height`, taken when the characters are arranged

    @property
    def font_size(self) -> float:
        """Manim's `DecimalNumber.font_size`: the size it was made at times its height now
        over its height when its characters were last arranged (at construction and at
        each `set_value`, whose font-size setter then keeps the old size, as Manim's
        does); setting it scales about the centre. Not available on a following number,
        whose height changes with the value: scale it."""
        if self.__dict__.get("_follow") is not None:
            raise NotImplementedError(f"{type(self).__name__} following {self._describe()}: font_size is Manim's "
                                      "height over the height when made, and this number's height changes with the "
                                      "value: give font_size= when making it, or scale it (number.scale(f))")
        if self._initial_height == 0:
            raise ValueError(f"{type(self).__name__} has no height, so it has no font size to read (Manim divides "
                             "by its height when made)")
        return self._font_size * float(self.height) / self._initial_height

    @font_size.setter
    def font_size(self, value) -> None:
        if value <= 0:
            raise ValueError("font_size must be greater than 0.")
        self.scale(value / self.font_size)

    def _arrange(self, value: float, shown: list[tuple[str, str]], anchor) -> list:
        """Each drawn character and the offset that moves its ink box where Manim's
        arrangement puts it; reads the glyphs, changes nothing."""
        em = self.node.style.font_size
        inks = []
        for part, (role, text) in zip(self._parts, shown, strict=True):
            boxes = [g.item.ink for g in part.submobjects if g.item.ink is not None]
            if not boxes and role != "unit":
                raise ValueError(f"{type(self).__name__}: the typesetter drew nothing for {text!r}")
            inks.append((min(b[0] for b in boxes) * em, min(b[1] for b in boxes) * em,
                         max(b[2] for b in boxes) * em, max(b[3] for b in boxes) * em) if boxes else None)
        drawn = [(part, (role, text), ink) for part, (role, text), ink in zip(self._parts, shown, inks, strict=True)
                 if ink is not None]
        measured = dict.fromkeys(GLYPHS, _NAN_BOX)  # a glyph this value does not show is never measured
        for _, (role, text), ink in drawn:
            key = role if role in ("dots", "unit") else text
            if math.isnan(measured[key][0]):
                measured[key] = (ink[2] - ink[0], ink[3] - ink[1])
        buff, gap = self._buffs()
        fmt = self._constant_format(value, unit=self.unit is not None and inks[-1] is not None)
        layout = lay_out(NUMBERS, value, fmt, measured, buff=buff, unit_gap=gap, anchor=anchor, edge=self.edge_to_fix)
        placed = [p for p in layout.placed if p.shown]
        return [(part, [p.x - ink[0], p.y - ink[1], 0.0]) for (part, _, ink), p in zip(drawn, placed, strict=True)]

    def _own_box(self) -> tuple[float, float, float, float]:
        """The box of its family as it stands, in its own coordinates: its glyphs and what
        was added to it (Manim's `set_value` reads the whole family's edge)."""
        groups = [g for gl in self._glyphs if gl.item.ink is not None for g in gl._local_groups()]
        for h in self._foreign():  # what was added, drawn in its coordinates (`_read_member` less the map)
            self._member_read(h)
            if h._owns_members() and not h.RIGID:
                groups += h._drawn_groups(True)
            elif h._carries():
                groups += h._point_groups(True)
        pts = np.vstack([a for a, _ in groups]).astype(float)
        return float(pts[:, 0].min()), float(pts[:, 0].max()), float(pts[:, 1].min()), float(pts[:, 1].max())

    def _describe(self) -> str:
        return repr(self.number)

    def set_value(self, number):
        """Shows `number` from now on, keeping the critical point of `edge_to_fix`
        where it is; the number keeps its size, turn and stretch. What was added to it is
        dropped, as in Manim.

        Its glyphs and parts are replaced, so nothing else may hold one of them: a group,
        an owner or another equation holding an old glyph or part (`VGroup(d[0])`,
        `InWorld(d, d[0][0])`) is refused before anything changes; take it out first. A
        selection by TeX or by term is not replaced: wherever it is held, it selects
        again in the new value (and holds nothing where the new value has no match), and
        a list already taken from its `submobjects` holds what it selects.

        Everything that can fail is checked before its one change of the tree, on the
        new parts while they are detached; the change of the tree is then made at once.
        Only that change can still refuse (an owner above it, or the conversion of what
        was added as it leaves), and then the number is put back as it was."""
        if is_view(self):
            raise NotImplementedError(
                f"{type(self._real).__name__} showing {self._real._describe()}: `set_value` through a view (`.animate`, "
                "`.live`, `at_start`): a change of the value on the timeline is ChangeDecimalToValue(number, v) (or "
                "ChangingDecimal); Manim's `.animate.set_value` morphs the old glyphs' shapes into the new ones, which "
                "is not built")
        # Once the timeline has taken the number, or a part, glyph or selection of it, a
        # new base value would show from the first frame.
        taken = next((h for h in (self, *self._companions(), *(self._glyphs or ())) if is_taken(h)), None)
        if taken is not None:
            raise NotImplementedError(
                f"{type(self).__name__} showing {self._describe()}: its value is set after the timeline took "
                f"{'it' if taken is self else repr(taken)}, which would show the new value from the first frame: "
                "change it on the timeline (ChangeDecimalToValue(number, v), or ChangingDecimal), or set its value "
                "before the timeline names it")
        if self.__dict__.get("_follow") is not None:  # the value tracker's base
            if is_taken(self._follow.value):
                raise NotImplementedError(
                    f"{type(self).__name__} showing {self._describe()}: its value is set after the timeline took its "
                    "value tracker, which would show the new value from the first frame: change it on the timeline "
                    "(ChangeDecimalToValue(number, v)), or set it before the timeline names the tracker")
            number, value = self._value_of(number)
            if value is not None and not self._covers((value,)):
                self._become_following(None, (value,))
            self._follow.value.set_value(number if value is None else value)
            self.number = number
            return self
        # What was added to the number is dropped with the old characters: not one the
        # timeline has taken, which would then never be on screen. Each handle answers for
        # what is taken with it (an added equation's parts, declared or not).
        dropped = next((h for a in self._submobjects if not self._is_own(a) for m in a.get_family()
                        for h in (m, *m._taken_with()) if is_taken(h)), None)
        if dropped is not None:
            raise ValueError(
                f"{type(self).__name__} showing {self._describe()}: set_value drops what was added to the number, "
                f"as Manim's does, and the timeline has taken {dropped!r}: set the value before the timeline names "
                "it, or keep it beside the number in a VGroup")
        # Manim makes a new rectangle around the new characters in the same rebuild, which
        # here would have to join the one change of the tree (not built yet).
        if self.include_background_rectangle:
            raise NotImplementedError(f"{type(self).__name__}.set_value with include_background_rectangle: the new "
                                      "rectangle around the new characters is not built yet; make a new number instead")
        number, value = self._value_of(number)
        if value is None:  # an expression that varies: the following form, the edge kept
            self._become_following(ValueTracker(number), ())
            self.number = number
            return self
        self._refuse_other_holders()
        l, r, b, t = self._own_box()
        e = self.edge_to_fix
        anchor = (l if e[0] < 0 else r if e[0] > 0 else (l + r) / 2, b if e[1] < 0 else t if e[1] > 0 else (b + t) / 2)
        self._check_source()
        shown = self._shown(value)
        parts = [group(t) for _, t in shown]
        saved = _snapshot(self)  # the handle and its node, for a refusal of the change of the tree itself
        old = self._revision
        try:
            with self._rebuilding():  # its glyphs are replaced as a set, the one route by which they leave
                self._revision = old + 1
                self.number = number
                self._source = Source(parts, "")
                self._strut = ""  # a layout asks for the new digits' room when it next measures it
                self._resolution = resolve(self._source, ())
                self.node.source = self._source.source
                self.__dict__.pop("_ink", None)
                self._structure, self._glyphs = None, None
                replaced = self._parts
                self._parts = [TexSelection(self, _part_finder(i), tex_string=s, what=f"part {i} {s!r}")
                               for i, s in enumerate(parts)]
                self.tex_strings = parts
                self.tex_string = self._source.author
                # What was added is dropped in the same settlement, as Manim rebuilds its family.
                self._place(value, shown, anchor, foreign=False)
        except BaseException:
            _restore(saved)
            self._fresh_revision(old, old + 2)
            self._select_again()  # one that selected in the refused value selects in the restored one
            raise
        for part in replaced:
            # It selects nothing any more: whatever still holds it (an attribute an animation's
            # view copies) finds no member to read, and a read of it says it was replaced.
            part.__dict__["_lazy"] = True
        self._select_again()
        return self

    def _become_following(self, tracker: ValueTracker | None, cover, *, what: str | None = None) -> None:
        """Rebuilds the number in the following form, its value `tracker`'s (None: the
        tracker it has, or a new one holding the constant it shows), with slots for
        `value_range` and every constant of `cover`. A constant number keeps the critical
        point of `edge_to_fix` where it is, as `set_value` does; a following one keeps its
        anchor. Everything that can fail is checked before the one change of the tree, and
        a refusal of that change puts the number back as it was. With `what` (an animation
        of the value, at its line) the rebuild must not change what shows before then
        (`_refuse_visible_change`)."""
        follow = self.__dict__.get("_follow")
        if self.include_background_rectangle:
            raise NotImplementedError(f"{type(self).__name__} with include_background_rectangle: a rectangle that "
                                      "follows the number's box is not built yet; make the number without it and put "
                                      "a BackgroundRectangle of the widest value behind it")
        if what is not None or follow is not None:
            self._refuse_visible_change(what or "a value outside its slots")
        self._refuse_other_holders()
        live = [sel for sel in self._companions() if not any(sel is p for p in self._parts)]
        if live:
            raise NotImplementedError(
                f"{type(self).__name__} showing {self._describe()}: {live[0]!r} selects characters of it, and a "
                "number that follows a value has slots, not characters: drop the selection (select from a constant "
                "DecimalNumber of the value)")
        self._check_source()
        if follow is not None:
            if follow.read:
                raise NotImplementedError(
                    f"{type(self).__name__} following {self._describe()}: {list(cover)} needs more slots than its "
                    "range, and its box was read already (a placement next to it would keep the narrower box): give "
                    "value_range= covering every value when making it")
            if is_taken(follow.value):
                raise NotImplementedError(
                    f"{type(self).__name__} following {self._describe()}: {list(cover)} needs more slots than its "
                    "range, and the timeline took its value tracker: give value_range= covering every value when "
                    "making it")
            anchor, edge = follow.anchor, follow.edge
            tracker = follow.value if tracker is None else tracker
            cover = (*cover, *(c for c in (follow.value.node.base("value")[0],) if isinstance(c, float)))
        else:
            l, r, b, t = self._own_box()
            e = self.edge_to_fix
            anchor = (l if e[0] < 0 else r if e[0] > 0 else (l + r) / 2,
                      b if e[1] < 0 else t if e[1] > 0 else (b + t) / 2)
            edge = e
            current = float(self.number)
            cover = (*cover, current)
            tracker = ValueTracker(current) if tracker is None else tracker
        fmt = self._following_format(cover, None if follow is None else follow.fmt)
        saved = _snapshot(self)
        old = self._revision
        replaced = self._parts
        try:
            with self._rebuilding():
                self._revision = old + 1
                self._follow = _Follow(fmt, tracker, anchor, edge)
                self._PARTS = False
                self._source = Source([self._follow.composition.source], "")
                self._strut = ""
                self._resolution = resolve(self._source, ())
                self.node.source = self._source.source
                self.__dict__.pop("_ink", None)
                self._structure, self._glyphs = None, None
                self._parts = []
                self.tex_strings = [self._source.source]
                self.tex_string = self._source.author
                self.unit_sign = None
                self._declare(foreign=False)
        except BaseException:
            _restore(saved)
            self._fresh_revision(old, old + 2)
            if self.__dict__.get("_follow") is None:
                self._select_again()
            raise
        for part in replaced:
            part.__dict__["_lazy"] = True

    def _refuse_visible_change(self, what: str) -> None:
        """Refuses a rebuild that would change what shows before `what` (an animation of
        the value, or a value outside the slots) plays: something added to the number, a
        character or slot moved, turned, scaled or painted on its own (the new glyphs take
        the number's paint and place)."""
        where = f"{type(self).__name__} showing {self._describe()}: {what} rebuilds its glyphs, as Manim's set_value " \
                "does, "
        if self.include_background_rectangle:
            raise NotImplementedError(where + "and a rectangle that follows the number's box is not built yet "
                                      "(include_background_rectangle): make the number without it and put a "
                                      "BackgroundRectangle of the widest value behind it")
        if self._foreign():
            raise NotImplementedError(where + f"which drops what was added to it ({self._foreign()[0]!r}): keep that "
                                      "beside the number in a VGroup")
        arranged = self.__dict__.get("_arranged", {})
        own = [getattr(self, k)() for k in _PAINTS]
        for g in self._glyphs or ():
            props = g.node.stated_properties()
            if repr({k: v for k, v in props.items() if k not in _PAINT_KEYS}) != arranged.get(g.index):
                raise NotImplementedError(where + f"and {g!r} was moved, turned or scaled on its own after it was "
                                          "made: edit the whole number, or the glyph after the animation")
            if [repr(getattr(g, k)()) for k in _PAINTS] != [repr(v) for v in own]:
                raise NotImplementedError(where + f"and {g!r} is painted apart from the number: the new glyphs take "
                                          "the number's paint; paint the whole number, or the glyph after the "
                                          "animation")

    def _animated(self, what: str, cover=()) -> ValueTracker:
        """The value tracker an animation of the value writes (`what`, at the author's
        line), the number made a following one first if it is a constant. That is allowed
        after the timeline took the number, since it shows the same value until the
        animation starts: refused where the rebuild would change what shows before then
        (Manim rebuilds the characters when the animation starts). An item that named an
        old glyph or part is refused at the hand-over. Refused, too, on a number whose
        value follows a live expression, which would hold that value over the animation's."""
        from palladion.timeline.composition import _reads_live

        follow = self.__dict__.get("_follow")
        if follow is not None:
            base = follow.value.node.base("value")[0]
            if isinstance(base, Expr) and (_reads_live([base]) or base.has_runtime_input):
                raise NotImplementedError(
                    f"{type(self).__name__} following {base!r}: {what} would change a value that follows an "
                    "expression at every frame, which holds over it: animate the tracker the expression reads, or "
                    "make the number of a ValueTracker's value and animate that")
            if not self._covers(cover):
                self._become_following(None, cover, what=what)
            return self._follow.value
        self._become_following(None, cover, what=what)
        return self._follow.value

    def _select_again(self) -> None:
        """Every live selection by a query that last selected in another source resolves
        in the source as it is now, so a list taken from its `submobjects` holds what it
        selects. One current already is left alone (a query never read is not evaluated)."""
        for ref in list(self._registry().refs.values()):
            sel = ref()
            if sel is not None and sel._requery is not None and sel.__dict__.get("_revision") != self._revision:
                sel._submobjects

    def _fresh_revision(self, old: int, fresh: int) -> None:
        """A revision number is never reused: the restored source takes a fresh one, so a
        selection that resolved during the refused change resolves again; a selection
        current at `old` (its parts among them) is current at `fresh`."""
        self._revision = fresh
        for ref in list(self._registry().refs.values()):
            sel = ref()
            if sel is not None and sel.__dict__.get("_revision") == old:
                sel.__dict__["_revision"] = fresh

    def _refuse_other_holders(self) -> None:
        """Refuses, before anything changes, a holder of one of its glyphs or parts other
        than itself and its own selections: `set_value` replaces them all."""
        what = f"{type(self).__name__} {self.tex_string!r}"
        for h in [*(self._glyphs or ()), *self._parts]:
            for ref in list(h._parents.values()):
                p = ref()
                if p is None or p is self or (isinstance(p, TexSelection) and p._equation is self):
                    continue
                if any(m is h for m in p._submobjects):
                    raise ValueError(f"{what}: {h!r} is held by the {type(p).__name__}, and set_value replaces the "
                                     f"number's glyphs and parts: take it out of the {type(p).__name__} first, then "
                                     "set the value (a selection by TeX, select_tex, follows the new value)")

    def get_value(self):
        """The value it shows: a constant's number; a following number's value tracker,
        read (an expression the engine evaluates at each instant; through `.animate`, its
        value when the animation starts)."""
        real = self._real if is_view(self) else self
        follow = real.__dict__.get("_follow")
        if follow is None:
            return self.number
        return (self._vs.view(follow.value) if is_view(self) else follow.value).get_value()

    def increment_value(self, delta_t: float = 1) -> None:
        """Manim's `set_value(get_value() + delta_t)`; of a following number, from its
        value tracker's base (rounded as `get_value` rounds it), never from a read of
        itself."""
        follow = self.__dict__.get("_follow")
        if follow is None or is_view(self):
            self.set_value(self.get_value() + delta_t)
            return
        base = follow.value.node.base("value")[0]
        if isinstance(self, Integer):
            base = self._rounded(base)
        self.set_value(base + delta_t)

    def _get_num_string(self, number) -> str:
        _, value = self._value_of(number)
        layout = lay_out(NUMBERS, value, self._constant_format(value), dict.fromkeys(GLYPHS, (0.0, 0.0)), buff=0.0)
        return "".join(_text(p) for p in layout.placed if p.shown and p.role not in ("dots", "unit"))


class Integer(DecimalNumber):
    """Manim's `Integer`: a `DecimalNumber` with no decimal places."""

    def __init__(self, number: float = 0, num_decimal_places: int = 0, **kwargs):
        super().__init__(number=number, num_decimal_places=num_decimal_places, **kwargs)

    def get_value(self) -> int:
        """Manim's `int(np.round(value))`; of a following number, the same rounding of
        its value tracker's read, as an expression."""
        return self._rounded(super().get_value())

    @staticmethod
    def _rounded(v):
        if isinstance(v, Expr):
            n, minus = rounded(EXPRESSIONS, v, 0)
            return EXPRESSIONS.sel(minus, -n, n)
        return int(np.round(v))


class Variable(VGroup):
    """Manim's `Variable`: `label = value`, the label a `MathTex` when given as a
    string, an "=" added to it, the value placed to its right. `tracker` is a
    `ValueTracker` of `var`, and the value is a number that follows it with its left
    edge kept, as Manim's updater keeps it: `variable.tracker.animate.set_value(5)`
    counts the value up. The tracker is the value's own value tracker
    (`variable.value.value_tracker`), so an animation or `set_value` of the value moves
    the tracker too (in Manim the tracker's updater overrides them). Style keywords are
    accepted and, as in Manim, change nothing that is drawn."""

    def __init__(self, var: float, label, var_type=DecimalNumber, num_decimal_places: int = 2, **kwargs):
        super().__init__()
        if var_type not in (DecimalNumber, Integer):
            raise TypeError(f"Variable's var_type is DecimalNumber or Integer, not {var_type!r}")
        # The value first: a value that is refused leaves the caller's label untouched.
        start = _constant(var)
        start = 0.0 if start is None else start
        if not math.isfinite(start):
            raise ValueError(f"Variable shows a finite number, not {start!r}")
        value = DecimalNumber(start, num_decimal_places=num_decimal_places) if var_type is DecimalNumber \
            else Integer(start)
        self.tracker = ValueTracker(var)
        self.value = value
        self.label = MathTex(label) if isinstance(label, str) else label
        equals = MathTex("=").next_to(self.label, RIGHT)
        self.label.add(equals)
        self.value.next_to(self.label, RIGHT)
        # Manim's `value.add_updater(lambda v: v.set_value(tracker.get_value()))`: the left
        # edge where the constructor put it, the value the tracker's.
        try:
            self.value._become_following(self.tracker, ())
        except BaseException:
            self.label.remove(equals)  # the caller's label as it was
            raise
        self.value.number = self.tracker.get_value()
        self.add(self.label, self.value)


__all__ = ["DecimalNumber", "Integer", "Variable"]
