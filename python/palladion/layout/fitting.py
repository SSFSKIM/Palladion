"""Placing and fitting an object in an area (`Area.place`; the fit rule of
docs/doperpowers/specs/2026-12-22-c3-adaptive-layout-design.md).

What is placed stays an ordinary object. An equation that breaks keeps its source and its
glyphs, whose own places move (`breaking.set_lines`), so its terms pair with its one-line
form in a morph. A text that breaks has the spaces there turned into line ends, which moves
no letter's place in its source, so its letters stay the objects they were. Type gets
smaller by the object's own scale. Every length here is as it is drawn, in the scene.

A misfit is kept on the object and placing goes on: the build that draws it stops with
every misfit of the scene in one report (`refuse_misfits`). A placement that is refused
leaves the one before it, and its misfit, as they were.
"""

from __future__ import annotations

import itertools
import math
import warnings
import weakref
from collections import Counter
from dataclasses import dataclass, replace
from functools import partial
from typing import NamedTuple

import numpy as np

from palladion.expr import call_site
from palladion.mobject.collection import Group
from palladion.mobject.frame import authored, frame_of, matmul3, mul
from palladion.mobject.handle import Mobject, _guard_edit, is_view
from palladion.mobject.membership import item_group, members_now, owner_of, reachable, scene_linear, to_scene
from palladion.mobject.placement import put
from palladion.mobject.plain_reads import placing
from palladion.mobject.together import standing
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import is_expr
from palladion.theme.constants import DL, UR

from . import breaking, measure, members

SMALLEST = 0.85  # type is set no smaller than this, of the size its author gave it
_SLACK = 1e-4  # units: the measurements' own roundoff
_PLACED = itertools.count()
_MISFITS = weakref.WeakSet()  # those some object still has: a build walks its objects for them only then


class AreaFitWarning(UserWarning):
    """Something was made smaller to fit its area."""


@dataclass(frozen=True)
class Misfit:
    """What an object placed in an area lacks. `needs` is the type scale at which it fits,
    None where no type allowed is small enough."""

    placed: int  # which placement: two may read alike, and a copy keeps its original's
    area: int  # which area: two may have one name
    call: str  # how its author asks for the area, with a type scale to fill in
    site: tuple[str, int]
    message: str
    needs: float | None


class _Whole:
    """What holds an object that did not fit, for its members: they may be shown and it dropped, and
    a handle knows the ones it is a member of only weakly. No copy of a member copies it."""

    __slots__ = ("mob",)

    def __init__(self, mob):
        self.mob = mob


class _Setting(NamedTuple):
    """One way to set a typeset, at the size its author gave it: on which lines (None: as it
    is; an equation's or a paragraph's `breaking.Lines`; a text's source with its line
    ends), and how large that is, in units."""

    lines: object
    width: float
    height: float


class _Done(NamedTuple):
    """What fitting did to a typeset (its `_area_fit`), so that it can be taken off again."""

    scale: float
    moves: tuple[tuple[int, float, float], ...]  # glyphs of an equation, and how far each went
    text: str | None  # a text's source as its author wrote it, where its lines are others


def label(mob) -> str:
    if _is_live(mob):  # its source is every character it can show
        key = getattr(mob, "key", None)
        return type(mob).__name__ + (f" {key!r}" if key is not None else " that follows a value")
    source = (getattr(mob, "text", None) or getattr(mob, "tex_string", None)) if isinstance(mob, Typeset) else None
    if source is None:
        key = getattr(mob, "key", None)
        if key is None and is_group(mob):
            return members.collection(mob)
        return type(mob).__name__ + (f" {key!r}" if key is not None else "")
    source = " ".join(source.split())
    return f"{type(mob).__name__} '{source if len(source) <= 60 else source[:57] + '...'}'"  # TeX as its author wrote it


def _scene_scale(mob) -> float | None:
    """How large a unit of `mob`'s own coordinates is drawn; None where it is turned or stretched."""
    above, M = scene_linear(mob), frame_of(mob).M
    return measure.uniform_scale(M if above is None else matmul3(above, M))


# -- what fitting changes ------------------------------------------------------------------
# A typeset has one state, its own: its source, its glyphs, its scale. Fitting changes that
# state and notes on the object what it did, so that placing it again begins by undoing it.
def _apply(mob, done: _Done, source: str | None) -> None:
    if source is not None:
        _set_source(mob, source)
    if done.moves:
        mob._declare()
    for i, dx, dy in done.moves:
        frame_of(mob._glyphs[i]).edit(np.identity(3), None, (dx, dy, 0.0))
    _rescale(mob, done.scale)
    mob._area_fit = done


def _take_off(mob) -> None:
    done = mob.__dict__.pop("_area_fit", None)
    if done is None:
        return
    for i, dx, dy in done.moves:
        frame_of(mob._glyphs[i]).edit(np.identity(3), None, (-dx, -dy, 0.0))
    if done.text is not None:
        _set_source(mob, done.text)
    _rescale(mob, 1 / done.scale)


def _set_source(mob, source: str) -> None:
    """Sets a text on the lines of `source`, which differs from its own only in which of its
    spaces are line ends: its letters stay the same objects, each where the new lines have it."""
    mob.text = mob.node.source = source
    if mob._glyphs is None:
        return mob._space_lines()
    mob._structure = mob._ask_structure()
    for glyph, item in zip(mob._glyphs, mob._structure.items, strict=True):
        glyph.item, glyph._typeset_from = item, source
    mob._space_lines()


def _rescale(mob, k: float) -> None:
    # About its own origin: a layout's slot places that point, and a scale about any
    # other would move it off.
    if k != 1:
        mob.node.scale = tuple(mul(v, k) for v in authored(mob.node, "scale"))


def _put_back(mob):
    """What gives a typeset the state it has now: its lines, its size and its place."""
    done = mob.__dict__.get("_area_fit")
    source = mob.node.source if done is not None and done.text is not None else None
    scale, translation = authored(mob.node, "scale"), authored(mob.node, "translation")
    centring, centred = mob._correction_now(), mob.__dict__.get("_centred_ink")

    def put_back() -> None:
        _take_off(mob)
        if done is not None:
            _apply(mob, done, source)
        mob.node.scale, mob.node.translation = scale, translation
        if centring is not None:
            mob._correction, mob._centred_ink = (centring, mob._mark()), centred

    return put_back


def _scale_to(mob, k: float, about=None) -> None:
    """Draws `mob`, no typeset, at `k` of the size its author gave it."""
    now = mob.__dict__.pop("_area_scale", 1.0)
    if k != now:
        mob.scale(k / now, **({} if about is None else {"about_point": about}))
    if k != 1:
        mob._area_scale = k


# -- one text or equation ------------------------------------------------------------------
class _Type:
    """A text or an equation being fitted: the ways it can be set, and the setting of one."""

    def __init__(self, mob: Typeset, undo: list, breaks=None):
        from palladion.tex.mathtex import SingleStringMathTex
        from palladion.tex.numbers import DecimalNumber
        from palladion.text import Text

        self.mob = mob
        undo.append(_put_back(mob))
        _take_off(mob)
        self.scale = _scene_scale(mob)
        self.em = mob.node.style.font_size * (self.scale or 1.0)  # as it is drawn, as every length here is
        self.kind = why = None  # `kind`: what breaks it into lines
        if self.scale is None:
            why = "it is turned or stretched"
        elif mob._glyphs is not None and any(_moved(g) for g in mob._glyphs):
            why = "parts of it were moved"
        elif isinstance(mob, DecimalNumber):
            why = "it is a number"
        elif mob._foreign():
            why = "it holds other objects"
        elif isinstance(mob, Text):
            self.kind = "text"
        elif isinstance(mob, SingleStringMathTex) and not mob.__dict__.get("_external_tex"):
            self.kind = "paragraph" if mob._PARAGRAPH else "equation"
        else:
            why = "LaTeX set it, which reports no syntax to break at"
        self.plain = self.kind is not None  # its extent is its typeset ink
        if breaks and self.kind != "equation":
            raise ValueError(f"place({label(mob)}, breaks={breaks!r}): {why or f'a {self.kind} breaks between words'}, "
                             "so it takes no `breaks`")
        self.breaks = breaks or None
        if breaks is not None and not breaks:  # False, or no break stated: one line
            self.kind = None
        self._atoms = self._found = self._one_line = None
        self._measured: dict[str, _Setting] = {}

    def _structure(self):
        return self.mob._structure if self.mob._glyphs is not None else self.mob._ask_structure()

    def fit(self, width: float, height: float = float("inf")) -> _Setting | None:
        """The best way to set it within `width` and `height`; None where there is none."""
        whole = self._whole()
        if self.kind is None or (self.breaks is None and whole.width <= width + _SLACK):
            s = whole  # which no breaking is lower than
        else:
            s = getattr(self, f"_{self.kind}")(width, height)
        return s if s is not None and s.width <= width + _SLACK and s.height <= height + _SLACK else None

    def nearest(self, width: float) -> _Setting:
        """How it is set where nothing fits: within `width` if it can be, else its narrowest."""
        s = self.fit(width)
        if s is None and self.kind is not None:
            s = getattr(self, f"_{self.kind}")(width, None)
        return s or self._whole()

    def lowest(self, width: float) -> _Setting | None:
        """The way within `width` that is least high; None where there is no choice."""
        if self.kind != "equation" or self.breaks is not None or self._whole().width <= width + _SLACK:
            return None
        least = breaking.least_height(self._atoms_of(), width / self.em)
        return None if least is None else self._equation(width, least * self.em)

    def _whole(self) -> _Setting:
        """Unbroken, or as its author broke it."""
        if not self.plain:
            x0, y0, x1, y1 = _kept_room(self.mob)
            return _Setting(None, x1 - x0, y1 - y0)
        x0, y0, x1, y1 = self.mob.ink_box()
        more = self.mob._taller(self.mob.text) if self.kind == "text" else 0.0
        return _Setting(None, (x1 - x0) * self.scale, (y1 - y0 + more) * self.scale)

    def _atoms_of(self) -> list[breaking.Atom]:
        if self._atoms is None:
            self._atoms = breaking.atoms_of(self._structure(), self.mob.node.source)
        return self._atoms

    # Each kind's best setting in a width and a height; `height` None: its narrowest.
    def _equation(self, width: float, height: float | None) -> _Setting | None:
        atoms, source = self._atoms_of(), self.mob.node.source
        if self.breaks is not None:
            starts = breaking.stated(atoms, source, self.breaks)
            if isinstance(starts, str):
                raise ValueError(f"place({label(self.mob)}, breaks={self.breaks!r}): no line can begin at {starts!r}: "
                                 "each entry is the TeX a line begins with, in order from left to right, outside "
                                 "every fraction, root, script and braced group")
        elif height is None:
            starts = [i for i, a in enumerate(atoms) if i and a.rank is not None]
        else:
            starts = breaking.choose(atoms, width / self.em, height / self.em)
        return self._on(breaking.set_lines(atoms, starts)) if starts else None

    def _on(self, lines: breaking.Lines) -> _Setting:
        return _Setting(lines, lines.width * self.em, lines.height * self.em)

    def _wrapped(self, st, width: float):
        """The words of `st`, and which of them start a line in `width`."""
        if self._found is None:
            self._found = breaking.words(st, self.mob.node.source)
        return self._found, breaking.wrap(st, self._found, width / self.em)

    def _text(self, width: float, _height) -> _Setting | None:
        found, starts = self._wrapped(self._structure(), width)
        source = bytearray(self.mob.text.encode())
        for k in starts:
            source[found[k][1]] = ord("\n")
        source = source.decode()
        if starts and source not in self._measured:
            from palladion.glyphs.structure import ask_structure

            x0, y0, x1, y1 = ask_structure(replace(self.mob._request(), source=source)).ink
            self._measured[source] = _Setting(source, (x1 - x0) * self.em,
                                              (y1 - y0) * self.em + self.mob._taller(source) * self.scale)
        return self._measured[source] if starts else None

    def _paragraph(self, width: float, _height) -> _Setting | None:
        now, st = self._structure(), self._unwrapped()
        found, starts = self._wrapped(st, width)
        if not starts or any(it.line for it in st.items):  # rows its author wrote, or its minipage's
            return None
        edges = [0, *(found[k][0] for k in starts), len(st.items)]
        atoms = [breaking.atom_of(st, list(range(a, b))) for a, b in zip(edges, edges[1:])]
        lines = breaking.set_lines(atoms, list(range(1, len(atoms))), indent=0.0, leading=0.0)
        if st is not now:  # from where LaTeX's own lines have each glyph
            lines = lines._replace(lines=tuple(
                breaking.Line((i,), a.origin[0] + dx - b.origin[0], a.origin[1] + dy - b.origin[1])
                for items, dx, dy in lines.lines for i in items for a, b in [(st.items[i], now.items[i])]))
        return self._on(lines)

    def _unwrapped(self):
        """Its structure with no line but its author's. LaTeX breaks a paragraph at its page's
        width whatever the area, so one that long is measured again on a page with no end."""
        from palladion.glyphs.structure import ask_structure

        st = self._structure()
        if any(it.line for it in st.items) and not self.mob.node.environment.startswith("minipage"):
            if self._one_line is None:
                self._one_line = ask_structure(replace(self.mob._request(), environment="minipage}{16000pt}"))
            st = self._one_line
        return st

    def set(self, lines, scale: float) -> None:
        """Sets it on `lines` (a `_Setting`'s), its type at `scale` of its author's size."""
        em = self.mob.node.style.font_size
        moves = () if lines is None or isinstance(lines, str) else tuple(
            (i, float(dx * em), float(dy * em)) for items, dx, dy in lines.lines for i in items if dx or dy)
        text = isinstance(lines, str)
        _take_off(self.mob)
        _apply(self.mob, _Done(scale, moves, self.mob.text if text else None), lines if text else None)


def _moved(glyph) -> bool:
    f, line = frame_of(glyph), (0.0, getattr(glyph, "_dropped", 0.0), 0.0)  # with its line, by its text's line_spacing
    return bool(np.any(f.M != np.identity(3))) or any(is_expr(v) or abs(v - d) > 1e-12 * abs(d)
                                                      for v, d in zip(f.t, line, strict=True))


# -- what is fitted ------------------------------------------------------------------------
# Each has `lacks(scale)`, what is too large with its type at that scale (None where it fits),
# `set(scale)`, for a scale asked about before, `typed`, whether it holds type, `nudge`,
# how far it is moved in from where its extent puts it, and `advice`, what to write in place of
# what `lacks` last named.
class _One:
    """A text or an equation on its own."""

    typed, nudge, advice = True, 0.0, ""

    def __init__(self, mob, area, undo, breaks):
        self.type, self.area, self.name = _Type(mob, undo, breaks), area, label(mob) + _at_widest(mob)
        self._chosen: dict[float, _Setting] = {}

    def lacks(self, scale: float) -> str | None:
        width, height = self.area.width, self.area.height
        s = self.type.fit(width / scale, height / scale) or self.type.nearest(width / scale)
        self._chosen[scale] = s
        return _over(s.width * scale, s.height * scale, width, height)

    def set(self, scale: float) -> None:
        self.type.set(self._chosen[scale].lines, scale)


class _Drawing:
    """Anything else that holds type: it is scaled whole, as its type is."""

    typed, nudge, advice = True, 0.0, ""

    def __init__(self, mob, area, undo):
        self.mob, self.area, self.name = mob, area, label(mob) + _at_widest(mob)
        undo.append(partial(_scale_to, mob, mob.__dict__.get("_area_scale", 1.0)))
        _scale_to(mob, 1.0)
        x0, y0, x1, y1 = _kept_room(mob)
        self.size = x1 - x0, y1 - y0
        if self.size[0] > area.width + _SLACK:
            self.advice = keeps_its_lines(mob, area.width)

    def lacks(self, scale: float) -> str | None:
        return _over(self.size[0] * scale, self.size[1] * scale, self.area.width, self.area.height)

    def set(self, scale: float) -> None:
        _scale_to(self.mob, scale)


class _Stack:
    """A finished `Flex` or `Grid`: the width is the area's, its texts and equations are
    fitted to the room their containers give them, and the daemon's layout says where each
    item is then drawn: every one inside the area, and none larger than its own slot."""

    def __init__(self, mob, area, side, undo):
        self.mob, self.area, self.side, self.name = mob, area, side, label(mob)
        k = _scene_scale(mob)
        if k is None:
            raise ValueError(f"place({self.name}): a turned or stretched container cannot take the area's width: "
                             "place it first, then turn it")
        self.subject = f"the size of {self.name} in its area"
        mob._refit()
        mob._guard(self.subject)
        measure.solve(mob, self.subject)  # what the layout refuses is refused before anything changes
        if mob.node.width is None or mob.__dict__.get("_area_width"):
            undo.append(partial(self._set_width, mob.node.width, mob.__dict__.get("_area_width", False)))
            self._set_width(area.width / k, True)
        self.stated: list = []  # the nodes of the items with type whose height is stated
        self.cells: dict = {}  # the size of the cells of each item in tracks of a stated size
        self.types: list[tuple[_Type, float | None]] = []
        self.drawings: list = []
        self._collect(mob, measure._length(mob.node, "width") * k, undo)
        self.typed = bool(self.types or self.drawings)
        self.nudge = np.zeros(3)
        self._chosen: dict[float, tuple[list, np.ndarray]] = {}

    def _set_width(self, width, areas: bool) -> None:
        self.mob.layout(width=width[0] if isinstance(width, tuple) else width)
        self.mob._area_width = areas

    def _collect(self, box, width: float | None, undo: list) -> None:
        """The type in container `box`, `width` wide as drawn, with the room each may take: a
        column's own less its padding; None in a row, whose items share it, and in a grid's
        cells, which the tracks size."""
        from .containers import Flex

        node, k = box.node, _scene_scale(box) or 1.0
        inner = None
        if not isinstance(box, Flex):
            self.cells |= measure.fixed_cells(box)
        if width is not None and isinstance(box, Flex) and measure._NAMES["direction"][node.direction] == "column":
            inner = width - 2 * k * (measure._length(node, "padding") or 0.0)
        for item, item_node in box._held_items():
            if not measure.flowing(item_node):
                continue
            said = item_node.layout_item or {}
            stated = said.get("width")
            if (said.get("height"), said.get("basis")) != (None, None) and not measure.is_container(item) and _has_type(item):
                self.stated.append(item_node)
            room = inner if stated is None else k * measure._length(item_node, "width", stated)
            if measure.is_container(item):
                own = measure._length(item.node, "width")
                self._collect(item, room if own is None else own * (_scene_scale(item) or 1.0), undo)
            elif isinstance(item, Typeset):
                self.types.append((_Type(item, undo), room))
            elif _has_type(item):
                undo.append(partial(self._scale_item, box, item, item.__dict__.get("_area_scale", 1.0)))
                self._scale_item(box, item, 1.0)
                self.drawings.append((box, item))

    @staticmethod
    def _scale_item(box, item, k: float) -> None:
        """Scales an item that is several nodes about where its slot in `box` puts its origin."""
        (p, _off), = to_scene(box._group_of(item) or item, [(np.zeros((1, 3)), (None, None, None))])
        _scale_to(item, k, p[0])

    def lacks(self, scale: float) -> str | None:
        # A text breaks in its slot, by the build.
        chosen = [t.nearest(room / scale) if room is not None and t.kind in ("equation", "paragraph") else None
                  for t, room in self.types]
        while True:
            self._put(chosen, scale)
            said, nudge, high = self._misses()
            lower = self._lower(chosen, scale, high) if high > _SLACK else None
            if lower is None:
                break
            chosen = lower
        self._chosen[scale] = chosen, nudge
        return said

    def set(self, scale: float) -> None:
        chosen, self.nudge = self._chosen[scale]
        self._put(chosen, scale)

    def _put(self, chosen: list, scale: float) -> None:
        for (t, _), s in zip(self.types, chosen, strict=True):
            t.set(s and s.lines, scale)
        for box, item in self.drawings:
            self._scale_item(box, item, scale)

    def _lower(self, chosen: list, scale: float, high: float) -> list | None:
        """The equations broken again so as to take `high` less in all, the highest first, or as
        much of that as they can; None where none can be lower."""
        chosen, before = list(chosen), chosen
        for i in sorted((i for i, s in enumerate(chosen) if s is not None), key=lambda i: -chosen[i].height):
            (t, room), now = self.types[i], chosen[i]
            s = t.fit(room / scale, now.height - high / scale) or t.lowest(room / scale)
            if s is not None and s.height < now.height - _SLACK:
                chosen[i], high = s, high - (now.height - s.height) * scale
            if high <= 0:
                break
        return None if chosen == before else chosen

    def _misses(self) -> tuple[str | None, np.ndarray, float]:
        """What does not fit, by name; the move that brings the ink inside, where one can; and
        how much too high the whole is."""
        self.advice = ""
        boxes = measure.solve(self.mob, self.subject)
        x0, y0, x1, y1 = (v * _scene_scale(self.mob) for v in boxes[id(self.mob.node)][:4])
        drawn: list = []  # (item, lower left, upper right)
        heights = measure.content_heights(self.mob, self.stated, self.subject) if self.stated else {}
        said, high = self._walk(self.mob, boxes, heights, drawn)
        said = _over(x1 - x0, y1 - y0, self.area.width, self.area.height) or said
        high = max(high, y1 - y0 - self.area.height)
        nudge = np.zeros(3)
        if not drawn:
            return said, nudge, high
        # Where the stack is placed, its letters may pass the edge of their line.
        at = _against(self.area, self.side, self.mob)[:2]
        edges = np.array([[self.area.x0, self.area.y0], [self.area.x1, self.area.y1]])
        low, top = (f([d[i] for d in drawn], axis=0) + at for f, i in ((np.min, 1), (np.max, 2)))
        inside = np.where(low < edges[0], edges[0] - low, np.minimum(edges[1] - top, 0.0))
        nudge[:2] = np.where(top - low <= edges[1] - edges[0] + _SLACK, inside, 0.0)
        high = max(high, float(top[1] - low[1]) - self.area.height)
        past = [(over, item, side, hi[axis] - lo[axis], edges[1][axis] - edges[0][axis], what)
                for item, lo, hi in drawn for axis, what, sides in ((0, "wide", ("left", "right")),
                                                                    (1, "high", ("bottom", "top")))
                for over, side in ((edges[0][axis] - lo[axis] - at[axis] - nudge[axis], sides[0]),
                                   (hi[axis] + at[axis] + nudge[axis] - edges[1][axis], sides[1])) if over > _SLACK]
        if said is None and past:
            over, item, side, size, room, what = max(past, key=lambda p: p[0])
            whole = float((top - low)[int(what == "high")])
            self.advice = keeps_its_lines(item, room) if what == "wide" else ""
            said = _small(item, size, room, what) or (
                f"too small for {label(item)} in it, which ends {over:.2f} past the area's {side}"
                + (f": what it draws is {whole:.2f} {what} where there is {room:.2f}" if whole > room + _SLACK else ""))
        return said, nudge, high

    def _walk(self, box, boxes, heights: dict, drawn: list) -> tuple[str | None, float]:
        """Adds what the items of `box` draw to `drawn`. Gives what is larger than its slot, or
        in a slot that sticks out of `box`, and by how much too high the first of these is."""
        k, outer = _scene_scale(box), box._own_box(boxes[id(box.node)])
        said, high = None, 0.0
        for item, node in box._held_items():
            if not measure.flowing(node):
                continue
            slot = boxes[id(node)][:4]
            ink = None if measure.is_container(item) else _ink(item)
            if ink is not None:
                drawn.append((item, *ink))
            for axis, what in ((0, "wide"), (1, "high")):
                size, room = (slot[axis + 2] - slot[axis]) * k, (outer[axis + 2] - outer[axis]) * k
                over = max(outer[axis] - slot[axis], slot[axis + 2] - outer[axis + 2]) * k
                needs = heights.get(id(node), 0.0) * k if axis else 0.0
                cell = self.cells.get(id(node), (None, None))[axis]
                if over <= _SLACK and needs > size + _SLACK:  # the height stated for it is not that of its lines
                    size, room, over = needs, size, needs - size
                elif over <= _SLACK and cell is not None and max(size, needs) > cell * k + _SLACK:
                    size, room = max(size, needs), cell * k
                    over = size - room
                elif ink is not None and over <= _SLACK and not _changed_by_plays(item):
                    # Letters reach a little past the line they stand on, and below and above it.
                    size, room = ink[1][axis] - ink[0][axis], size
                    free = 0.0 if not _has_type(item) else breaking.TOUCH * _em(item) if axis == 0 else float("inf")
                    over = size - room - free
                if over > _SLACK and said is None:
                    self.advice = keeps_its_lines(item, room) if what == "wide" else ""
                    said = _small(item, size, room, what) or \
                        f"too small for {label(item)} in it, which sticks out of its {type(box).__name__} by {over:.2f}"
                    high = over if axis else 0.0
            if measure.is_container(item):
                inner, more = self._walk(item, boxes, heights, drawn)
                if said is None:
                    said, high = inner, more
        return said, high


def _changed_by_plays(item) -> bool:
    """Whether a play has moved or scaled some of `item` since its layout gave it its slot, which then
    says nothing of the room it has: only the area does."""
    return any(h.node is not None and measure.changed_by_plays(h.node) for h in item.get_family())


def _ink(item):
    """The lower left and upper right corners, in the scene, of what `item` of a container draws
    where the layout puts it; None where it draws nothing, or only the build knows where."""
    try:
        groups = [g for g in item._boundary_groups() if len(g[0])]
    except NotImplementedError:  # it is turned, or its outline was bent
        return None
    if not groups or any(a.dtype == object or any(is_expr(v) for v in off) for a, off in groups):
        return None
    points = np.concatenate([a[:, :2] + [v or 0.0 for v in off[:2]] for a, off in groups]).astype(float)
    return points.min(axis=0), points.max(axis=0)


def _em(item) -> float:
    """The largest em of the type `item` holds, as drawn."""
    return max((h.node.style.font_size * (_scene_scale(h) or 1.0) for h in reachable([item]) if isinstance(h, Typeset)),
               default=0.0)


def _small(item, size: float, room: float, what: str) -> str | None:
    said = f"too small for {label(item)} in it, {size:.2f} {what} where there is {room:.2f}"
    return said if size > room + _SLACK else None


def is_group(mob) -> bool:
    """Whether `mob` is a group its author made (`VGroup`, `Group`), no object of a class of its own."""
    return isinstance(mob, Group) and not getattr(type(mob), "ONE_OBJECT", False)


def keeps_its_lines(mob, room: float) -> str:
    """What to write in place of `mob`, a group wider than `room`, where a text in it that is wider
    could have broken; "" for anything else."""
    from palladion.tex.numbers import DecimalNumber

    if not is_group(mob):
        return ""
    stack = members_now(mob)
    while stack:
        h = stack.pop()
        if isinstance(h, Typeset):
            if not isinstance(h, DecimalNumber) and float(h.width) > room + _SLACK:
                return ('. In a group a text keeps its lines: `P.Flex(*group, direction="column")` in its place breaks '
                        "each in the room there is")
        elif is_group(h):
            stack += members_now(h)
    return ""


def _over(w: float, h: float, width: float, height: float) -> str | None:
    said = [f"{size:.2f} {what} where there is {room:.2f} ({size - room:.2f} too much)"
            for size, what, room in ((w, "wide", width), (h, "high", height)) if size > room + _SLACK]
    return " and ".join(said) if said else None


def _has_type(mob) -> bool:
    return any(isinstance(h, Typeset) or isinstance(getattr(h, "_equation", None), Typeset)
               for h in reachable([mob]))


def _against(area, side, mob) -> np.ndarray:
    """The shift that puts `mob` against `side` of the area."""
    with placing(mob):
        at = np.array(standing(mob, mob.get_critical_point(side)), dtype=float)
    return np.array([(area.x0 + area.x1 + side[0] * area.width) / 2 - at[0],
                     (area.y0 + area.y1 + side[1] * area.height) / 2 - at[1], 0.0])


# -- numbers that follow a value -------------------------------------------------------------
def _is_live(mob) -> bool:
    """Whether it is a number that changes and that nothing keeps room for (a `Readout` does)."""
    from palladion.tex.numbers import DecimalNumber

    return (isinstance(mob, DecimalNumber) and mob.value_tracker is not None
            and not getattr(owner_of(mob), "KEEPS_ROOM", False))


def _live_numbers(mob) -> list:
    """The numbers in `mob` that change and say how far (`value_range`)."""
    return [h for h in mob.get_family() if _is_live(h) and h.value_range is not None]


def _at_widest(mob) -> str:
    return " at its widest" if _live_numbers(mob) else ""


def _box(mob, whole=None) -> np.ndarray:
    """Its left, bottom, right and top. A part of `whole` that follows another part of it is where its author put it."""
    with placing(mob):
        box = np.array([*mob.get_corner(DL)[:2], *mob.get_corner(UR)[:2]], dtype=object)
        return standing(whole or mob, box).astype(float)


def _grown(number) -> np.ndarray:
    """The box of the widest value a number can show: it grows away from the edge it keeps."""
    from .columns import _growths

    box = _box(number)
    for k in (0, 1):
        before, after = _growths(number, k)
        box[k] -= before
        box[k + 2] += after
    return box


def _kept_room(mob) -> np.ndarray:
    """The box `mob` needs, left, bottom, right, top: as it stands, with every number in it as
    wide as its range lets it be."""
    grown = [_grown(n) for n in _live_numbers(mob)]
    if not grown:
        return _box(mob)
    boxes = np.array([_box(mob), *grown])
    return np.concatenate([boxes[:, :2].min(axis=0), boxes[:, 2:].max(axis=0)])


def check_start(number, who: str) -> None:
    """Refuses a number whose value at the start only the build knows."""
    if number._start_value(number.get_value()) is None:  # `.live` of something: no box of it is a number
        raise ValueError(
            f"{who}: {label(number)} follows what another object draws (`.live`), so how wide "
            "it starts is not known here. Write the line as P.Readout(\"words \", P.DecimalNumber(value, "
            "value_range=(low, high)), \" words\"), which keeps the room of the widest value and stands still")


def _check_numbers(mob, site, who: str | None = None, is_live=_is_live) -> None:
    """Refuses a number that would grow over what stands beside it in `mob`, and says of one
    that gives no range that no room is kept for it."""
    from .ink import pieces

    live = [h for h in mob.get_family() if is_live(h)]
    if not live:
        return
    for n in live:
        check_start(n, who or f"place({label(mob)})")
    parts = pieces(mob)
    for n in parts:
        if not is_live(n):
            continue
        if n.value_range is None:
            _warn(site, f"{label(n)} changes, and room is kept only for the value it starts at: say how far it goes, "
                        "P.DecimalNumber(value, value_range=(low, high))")
            continue
        now, most = _box(n), _grown(n)
        for other in parts:
            if other is n:
                continue
            box = _grown(other) if is_live(other) and other.value_range is not None else _box(other, mob)
            if _overlap(most, box) and not _overlap(now, _box(other, mob)):
                raise ValueError(
                    f"{who or f'place({label(mob)})'}: {label(n)} is {now[2] - now[0]:.2f} wide and grows to {most[2] - most[0]:.2f} "
                    f"within its value_range={n.value_range}, over {label(other)} beside it. Put the number last in the "
                    "row, give its unit as unit=, keep its other edge (edge_to_fix=P.RIGHT), or write the line as "
                    "P.Readout(\"words \", number, \" words\"), which leaves the room")


def _overlap(a, b) -> bool:
    return bool(np.all(np.minimum(a[2:], b[2:]) - np.maximum(a[:2], b[:2]) > _SLACK))


# -- what moves -------------------------------------------------------------------------------
def _moving(mob, error) -> str | None:
    """Of `mob`, whose size `error` says cannot be read: which part follows what, and what to
    write; None where no part's edges follow a value."""
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.plot.functions import ParametricFunction

    from .ink import pieces

    if not (isinstance(error, DiagnosticError) and error.code == "TIME_VARYING_READ" or type(error) is TypeError):
        return None
    found = [(p, what) for p in pieces(mob) if not _is_live(p) and (what := _followed(p)) is not None]
    if not found:
        return None
    part, what = next(((p, w) for p, w in found if isinstance(p, ParametricFunction)), found[0])
    others = f", as {'does' if len(found) == 2 else 'do'} {len(found) - 1} more of its parts" if len(found) > 1 else ""
    said = (f"it follows {what}" if part is mob else f"{_made(part)} in it follows {what}{others}") + \
        ", so its edges move and there is no size to fit. "
    if isinstance(part, ParametricFunction):
        return said + ("Draw the axes in the area, `ax = P.Axes(..., within=area)`, and plot on them: the curve is then "
                       "in the area at every value")
    if isinstance(part, Typeset):
        return said + ("For words with a changing number place `P.Readout(\"speed \", P.DecimalNumber(x.value, "
                       "value_range=(0, 10)))`, which keeps the room of its widest value and stands still")
    return said + ("Place what stands still, `base = area.place(...)` (of a bar that grows, its full length), and then "
                   "make what moves from its edges, as `P.Dot(P.interpolate(base.get_left(), base.get_right(), x.value))`")


def _made(mob) -> str:
    """`mob` (or a node) by its kind, its key and the line that made it."""
    name, site = label(mob), getattr(getattr(mob, "node", mob), "site", None)
    return f"the {name.replace('Tracker', 'ValueTracker') if name.startswith('Tracker') else name}" + (
        f" of {_at(site)}" if site and site[1] > 0 else "")


def _followed(part) -> str | None:
    """What the edges of `part` follow, for its author; None where they stand still."""
    from palladion import expr as X
    from palladion.core import Tracker
    from palladion.expr import Expr
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject.membership import _OWNER
    from palladion.timeline.presence import _read_targets, _stated_exprs

    try:
        exprs = [v for v in (*part.get_corner(DL)[:2], *part.get_corner(UR)[:2]) if isinstance(v, Expr)]
    except (DiagnosticError, NotImplementedError, TypeError, ValueError):  # its points are the engine's at each frame
        exprs = _stated_exprs(part.node)
    if not exprs:
        return None
    for target in _read_targets(exprs):
        made = _made(getattr(target.node, _OWNER, None) or target.node)
        return made if isinstance(target.node, Tracker) else f"what {made} draws (`.live`)"
    return "the time" if any(leaf.op == X.Op.Time for e in exprs for leaf in X.leaves(e)) else "a value that changes"


# -- the placement -------------------------------------------------------------------------
def place(area, mob, align, breaks):
    """`Area.place`."""
    from .containers import _Container, _ItemGroup

    if not isinstance(mob, Mobject) or is_view(mob):
        raise TypeError(f"place takes one object, not {mob!r}: a stack the area sets out is "
                        "`P.Flex(..., direction=\"column\")`, a group kept as it stands `P.VGroup(...)`")
    owner = owner_of(mob) or item_group(mob)
    if isinstance(owner, (_Container, _ItemGroup)):
        raise ValueError(f"place({label(mob)}): it is an item of a container, which places it: place the container "
                         "in the area")
    if isinstance(breaks, str) or breaks is True:
        raise TypeError(f"breaks={breaks!r}: a list of the TeX each new line begins with, as `breaks=[\"= c\"]`, or "
                        "False for one line")
    if breaks:
        breaks = list(breaks)
    direction = np.asarray(align, dtype=float)
    if direction.shape != (3,) or not set(direction[:2]) <= {-1.0, 0.0, 1.0}:
        raise ValueError(f"align={align!r}: a corner or a side of the area (P.UL, P.LEFT, ...), or P.ORIGIN for its "
                         "centre")
    side = np.array([direction[0], direction[1], 0.0])
    if breaks and not isinstance(mob, Typeset):
        raise ValueError(f"place({label(mob)}, breaks=...): only an equation breaks where it is told: place the "
                         "equation itself")
    _guard_edit(mob)
    site = call_site()
    undo: list = []  # what puts back the placement before this one, if this one is refused
    try:
        undo += [put_back for n in _live_numbers(mob) if (put_back := n._set_evenly()) is not None]
        _check_numbers(mob, site)
        if isinstance(mob, Typeset):
            misfit, nudge = _fit(area, _One(mob, area, undo, breaks), site)
        elif isinstance(mob, _Container):
            misfit, nudge = _fit(area, _Stack(mob, area, side, undo), site)
        elif _has_type(mob):
            misfit, nudge = _fit(area, _Drawing(mob, area, undo), site)
        else:
            misfit, nudge = _fit_picture(area, mob, undo, site)
        by = _against(area, side, mob) + nudge
    except BaseException as e:
        for put_back in reversed(undo):
            put_back()
        if (said := _moving(mob, e)) is not None:
            raise ValueError(f"place({label(mob)}): {said}") from None
        raise
    mob.__dict__.pop("_area_misfit", None)
    if misfit is not None:
        _MISFITS.add(misfit)
        mob._area_misfit = misfit
        whole, stack = _Whole(mob), members_now(mob)
        while stack:
            h = stack.pop()
            h._area_whole = whole
            stack += members_now(h)
    mob.shift(by)
    if _live_numbers(mob):  # in from the edge its widest value would pass
        box = _kept_room(mob)
        edges = np.array([area.x0, area.y0, area.x1, area.y1])
        room = edges[2:] - edges[:2] - (box[2:] - box[:2])
        inside = np.where(box[:2] < edges[:2], edges[:2] - box[:2], np.minimum(edges[2:] - box[2:], 0.0))
        mob.shift(np.array([*np.where(room >= -_SLACK, inside, 0.0), 0.0]))
    put(mob)
    return mob


def _fit_picture(area, mob, undo, site):
    """A shape or an image: made smaller, whole, until it is inside."""
    undo.append(partial(_scale_to, mob, mob.__dict__.get("_area_scale", 1.0)))
    _scale_to(mob, 1.0)
    w, h = standing(mob, np.array([mob.width, mob.height], dtype=object)).astype(float).tolist()
    if _over(w, h, area.width, area.height):
        k = min(room / size for room, size in ((area.width, w), (area.height, h)) if size > 0)
        _scale_to(mob, k)
        _warn(site, f"{label(mob)}, {w:.2f} by {h:.2f}, is drawn at {k:.2f} of its size to fit {area._label()}, "
                    f"{area.width:.2f} by {area.height:.2f}")
    return None, 0.0


def _fit(area, job, site) -> tuple[Misfit | None, object]:
    """Sets type at the area's type scale, or, where it has none yet, at the largest that
    fits, which is the area's from then on. Gives the misfit, if it is one, and the job's nudge."""
    fixed = area.type_scale if job.typed else 1.0
    scale = 1.0 if fixed is None else fixed
    lacks = smallest = job.lacks(scale)
    advice = job.advice
    needs = scale if lacks is None else None
    if needs is None and job.typed:
        for percent in range(math.ceil(round(scale * 100, 6)) - 1, round(SMALLEST * 100) - 1, -1):
            if (smallest := job.lacks(percent / 100)) is None:
                needs = percent / 100
                break
    if lacks is None or (fixed is None and needs is not None):
        job.set(needs)
        if fixed is None:
            if lacks is not None:
                _warn(site, f"{job.name} is {lacks}, so type in {area._label()} is set at {needs:g} of its size, this "
                            f"object's and every later one's{advice}")
            area.type_scale = needs
            area._settled_by = f"{job.name} at {_at(site)}"
        return None, job.nudge
    if needs is not None:
        by = "stated for it" if area._settled_by is None else f"settled by {area._settled_by}"
        lacks += f" at the area's type scale, {scale:g}, {by}; it fits at {needs:g}"
    elif job.typed and scale > SMALLEST:
        lacks = f"{smallest} at type scale {SMALLEST:g}, the smallest"
    elif job.typed:
        lacks += f" at type scale {scale:g}"
    job.set(scale)
    return Misfit(next(_PLACED), id(area._whole()), area._call(), site, f"{job.name} in {area._label()} is {lacks}{advice}",
                  needs), job.nudge


def _at(site) -> str:
    return f"{site[0].rsplit('/', 1)[-1]}:{site[1]}"


def _warn(site, message: str) -> None:
    warnings.warn_explicit(AreaFitWarning(message), AreaFitWarning, *site)


# -- the report ----------------------------------------------------------------------------
def refuse_misfits(handles) -> None:
    """Stops the build of a scene that draws what `handles()` gives when something among it did
    not fit the area it was placed in, with every such misfit in one report."""
    if not _MISFITS:
        return
    found: dict[Misfit, None] = {}
    drawn: dict[int, Mobject] = {}
    stack = list(handles())
    while stack:  # as the handles stand, declaring nothing
        h = stack.pop()
        if id(h) not in drawn:
            drawn[id(h)] = h
            stack += members_now(h)
    seen: set[int] = set()
    stack = list(drawn.values())
    while stack:  # what is drawn, and what it is a part of
        h = stack.pop()
        if h is None or id(h) in seen:
            continue
        seen.add(id(h))
        if (m := h.__dict__.get("_area_misfit")) is not None:
            found[m] = None
        stack += [h.__dict__.get("_equation"), *(r() for r in h._parents.values())]
    if found:
        raise misfit_error(sorted(found, key=lambda m: m.site))


def misfit_error(misfits: list, more=()):
    """The report of what did not fit, and `more` lines of it."""
    from palladion.ir.diagnostics import DiagnosticError

    several = len(misfits) > 1
    alike = Counter((m.site, m.message) for m in misfits)
    lines = [f"{len(misfits)} object{'s do' if several else ' does'} not fit {'their areas' if several else 'its area'}."]
    lines += [f"  {_at(at)}: {message}{f', {n} times' if n > 1 else ''}." for (at, message), n in alike.items()]
    for area in dict.fromkeys(m.area for m in misfits):
        mine = [m for m in misfits if m.area == area]
        if all(m.needs is not None for m in mine):
            lines.append(f"  Everything placed there fits with `{mine[0].call.format(min(m.needs for m in mine))}`.")
    return DiagnosticError("AREA_MISFIT", "\n".join([*lines, *more]) + "\n ", *misfits[0].site)


__all__ = ["AreaFitWarning", "Misfit", "SMALLEST", "place", "refuse_misfits"]
