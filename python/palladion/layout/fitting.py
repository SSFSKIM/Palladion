"""Placing and fitting an object in an area (`Area.place`; the fit rule of
docs/doperpowers/specs/2026-12-22-c3-adaptive-layout-design.md).

What is placed stays an ordinary object. An equation that breaks keeps its source and its
glyphs, whose own places move (`breaking.set_lines`), so its terms pair with its one-line
form in a morph. A text that breaks has the spaces there turned into line ends, which moves
no letter's place in its source; one whose letters are already in use has them moved to
where those lines put them. Type gets smaller by the object's own scale.

A misfit is kept on the object and placing goes on: the build that draws it stops with
every misfit of the scene in one report (`refuse_misfits`).
"""

from __future__ import annotations

import warnings
from dataclasses import dataclass, replace
from typing import NamedTuple

import numpy as np

from palladion.expr import call_site
from palladion.mobject.frame import authored, frame_of, mul
from palladion.mobject.handle import Mobject, _guard_edit, is_view
from palladion.mobject.membership import members_now, owner_of, reachable, scene_linear, to_scene
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import is_expr

from . import breaking, measure

SMALLEST = 0.85  # type is set no smaller than this, of the size its author gave it
_SLACK = 1e-4  # units: the measurements' own roundoff
_ANY = [False]  # whether this process has met a misfit: a build walks its objects for them only then


class AreaFitWarning(UserWarning):
    """Something was made smaller to fit its area."""


@dataclass(frozen=True)
class Misfit:
    """What an object placed in an area lacks. `needs` is the type scale at which it fits,
    None where no type allowed is small enough."""

    area: int  # which area: two may have one name
    call: str  # how its author asks for the area, with a type scale to fill in
    site: tuple[str, int]
    message: str
    needs: float | None


class _Setting(NamedTuple):
    """One way to set a typeset, at the size its author gave it: on which lines (None: as it
    is; an equation's or a paragraph's `breaking.Lines`; a text's source with its line
    ends), and how large that is, in units."""

    lines: object
    width: float
    height: float


def label(mob) -> str:
    source = (getattr(mob, "text", None) or getattr(mob, "tex_string", None)) if isinstance(mob, Typeset) else None
    if source is None:
        key = getattr(mob, "key", None)
        return type(mob).__name__ + (f" {key!r}" if key is not None else "")
    source = " ".join(source.split())
    return f"{type(mob).__name__} '{source if len(source) <= 60 else source[:57] + '...'}'"  # TeX as its author wrote it


# -- one text or equation ------------------------------------------------------------------
class _Type:
    """A text or an equation being fitted: the ways it can be set, and the setting of one."""

    def __init__(self, mob: Typeset, breaks=None):
        from palladion.tex.mathtex import SingleStringMathTex
        from palladion.tex.numbers import DecimalNumber
        from palladion.text import Text

        self.mob = mob
        self.natural()
        above, M = scene_linear(mob), frame_of(mob).M
        self.scale = measure.uniform_scale(M if above is None else above @ M)
        self.em = mob.node.style.font_size * (self.scale or 1.0)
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
        self._atoms = self._found = None
        self._measured: dict[str, _Setting] = {}

    def natural(self) -> None:
        """Takes off what an earlier placement did to it."""
        mob = self.mob
        done = mob.__dict__.pop("_area_fit", None)
        if done is None:
            return
        scale, moves, text = done
        for i, dx, dy in moves:
            frame_of(mob._glyphs[i]).edit(np.identity(3), None, (-dx, -dy, 0.0))
        if text is not None:
            mob.text = mob.node.source = text
        self._rescale(1 / scale)

    def _rescale(self, k: float) -> None:
        # About its own origin: a layout's slot places that point, and a scale about any
        # other would move it off.
        if k != 1:
            self.mob.node.scale = tuple(mul(v, k) for v in authored(self.mob.node, "scale"))

    def _structure(self):
        return self.mob._structure if self.mob._glyphs is not None else self.mob._ask_structure()

    def settings(self, width: float) -> list[_Setting]:
        """The ways to set it in `width`, the better first; where none is that narrow, the
        narrowest."""
        whole = self._whole()
        if self.kind is None or (self.breaks is None and whole.width <= width + _SLACK):
            return [whole]
        return getattr(self, f"_{self.kind}")(width) or [whole]

    def _whole(self) -> _Setting:
        """Unbroken, or as its author broke it."""
        if not self.plain:
            return _Setting(None, float(self.mob.width), float(self.mob.height))
        x0, y0, x1, y1 = self.mob.ink_box()
        return _Setting(None, (x1 - x0) * self.scale, (y1 - y0) * self.scale)

    def _equation(self, width: float) -> list[_Setting]:
        source = self.mob.node.source
        if self._atoms is None:
            self._atoms = breaking.atoms_of(self._structure(), source)
        atoms = self._atoms
        if self.breaks is not None:
            starts = breaking.stated(atoms, source, self.breaks)
            if isinstance(starts, str):
                raise ValueError(f"place({label(self.mob)}, breaks={self.breaks!r}): no line can begin at {starts!r}: "
                                 "each entry is the TeX a line begins with, in order from left to right, outside "
                                 "every fraction, root, script and braced group")
            return [self._on(breaking.set_lines(atoms, starts))]
        choices = [breaking.choose(atoms, width / self.em, few=few) for few in (False, True)]
        if None in choices:
            choices = [[i for i, a in enumerate(atoms) if i and a.rank is not None]]
        return [self._on(breaking.set_lines(atoms, starts)) for starts in choices if starts]

    def _on(self, lines: breaking.Lines) -> _Setting:
        return _Setting(lines, lines.width * self.em, lines.height * self.em)

    def _wrapped(self, width: float):
        """Its words, and which of them start a line in `width`."""
        if self._found is None:
            st = self._structure()
            self._found = st, breaking.words(st, self.mob.node.source)
        st, found = self._found
        return st, found, breaking.wrap(st, found, width / self.em)

    def _text(self, width: float) -> list[_Setting]:
        _, found, starts = self._wrapped(width)
        source = bytearray(self.mob.text.encode())
        for k in starts:
            source[found[k][1]] = ord("\n")
        source = source.decode()
        if starts and source not in self._measured:
            x0, y0, x1, y1 = self._broken(source).ink
            self._measured[source] = _Setting(source, (x1 - x0) * self.em, (y1 - y0) * self.em)
        return [self._measured[source]] if starts else []

    def _broken(self, source: str):
        """The structure of the text with `source` in place of its own."""
        from palladion.glyphs.structure import ask_structure

        return ask_structure(replace(self.mob._request(), source=source))

    def _paragraph(self, width: float) -> list[_Setting]:
        st, found, starts = self._wrapped(width)
        if not starts or any(it.line for it in st.items):  # on several lines already: its environment's
            return []
        edges = [0, *(found[k][0] for k in starts), len(st.items)]
        atoms = [breaking.atom_of(st, list(range(a, b))) for a, b in zip(edges, edges[1:])]
        return [self._on(breaking.set_lines(atoms, list(range(1, len(atoms))), indent=0.0, leading=0.0))]

    def set(self, lines, scale: float) -> None:
        """Sets it on `lines` (a `_Setting`'s), its type at `scale` of its author's size."""
        mob, moves, text = self.mob, [], None
        if isinstance(lines, str) and mob._glyphs is None:
            text = mob.text
            mob.text = mob.node.source = lines
        elif isinstance(lines, str):
            moves = [(i, b.origin[0] - a.origin[0], b.origin[1] - a.origin[1]) for i, (a, b) in
                     enumerate(zip(mob._structure.items, self._broken(lines).items, strict=True))]
        elif lines is not None:
            mob._declare()
            moves = [(i, dx, dy) for items, dx, dy in lines.lines for i in items]
        em = mob.node.style.font_size
        moves = tuple((i, float(dx * em), float(dy * em)) for i, dx, dy in moves if dx or dy)
        for i, dx, dy in moves:
            frame_of(mob._glyphs[i]).edit(np.identity(3), None, (dx, dy, 0.0))
        self._rescale(scale)
        mob._area_fit = (scale, moves, text)


def _moved(glyph) -> bool:
    f = frame_of(glyph)
    return bool(np.any(f.M != np.identity(3))) or any(is_expr(v) or v != 0 for v in f.t)


# -- what is fitted ------------------------------------------------------------------------
class _One:
    """A text or an equation on its own."""

    def __init__(self, mob, area, breaks):
        self.type, self.area, self.name = _Type(mob, breaks), area, label(mob)
        self._chosen: dict[float, _Setting] = {}

    def lacks(self, scale: float) -> str | None:
        """What is too large at this type scale, None where it fits."""
        width, height = self.area.width, self.area.height
        settings = self.type.settings(width / scale)
        said = [_over(s.width * scale, s.height * scale, width, height) for s in settings]
        at = said.index(None) if None in said else 0
        self._chosen[scale] = settings[at]
        return said[at]

    def set(self, scale: float) -> None:
        self.type.set(self._chosen[scale].lines, scale)


class _Drawing:
    """Anything else that holds type: it is scaled whole, as its type is."""

    def __init__(self, mob, area):
        self.mob, self.area, self.name = mob, area, label(mob)
        _unscale(mob)
        self.size = float(mob.width), float(mob.height)

    def lacks(self, scale: float) -> str | None:
        return _over(self.size[0] * scale, self.size[1] * scale, self.area.width, self.area.height)

    def set(self, scale: float) -> None:
        _scale(self.mob, scale)


class _Stack:
    """A finished `Flex` or `Grid`: the width is the area's, its texts and equations are
    fitted to the room their containers give them, and the daemon's layout says whether the
    whole fits."""

    def __init__(self, mob, area):
        self.mob, self.area, self.name = mob, area, label(mob)
        self.k = measure.uniform_scale(frame_of(mob).M)
        if self.k is None:
            raise ValueError(f"place({self.name}): a turned or stretched container cannot take the area's width: "
                             "place it first, then turn it")
        mob._guard(f"the size of {self.name} in its area")
        if mob.node.width is None or mob.__dict__.get("_area_width"):
            mob.layout(width=area.width / self.k)
            mob._area_width = True
        self.types: list[tuple[_Type, float | None]] = []
        self.drawings: list = []
        self._collect(mob, measure._length(mob.node, "width"))

    def _collect(self, box, width: float | None) -> None:
        """The type in container `box`, `width` wide, with the room each may take: a column's
        own less its padding; None in a row, whose items share it, and in a grid's cells,
        which the tracks size."""
        from .containers import Flex

        node = box.node
        inner = None
        if width is not None and isinstance(box, Flex) and measure._NAMES["direction"][node.direction] == "column":
            inner = width - 2 * (measure._length(node, "padding") or 0.0)
        for item, item_node in box._held_items():
            if not measure.flowing(item_node):
                continue
            stated = (item_node.layout_item or {}).get("width")
            room = inner if stated is None else measure._length(item_node, "width", stated)
            if measure.is_container(item):
                own = measure._length(item.node, "width")
                self._collect(item, room if own is None else own)
            elif isinstance(item, Typeset):
                self.types.append((_Type(item), room))
            elif _has_type(item):
                _unscale(item, self._origin(box, item))
                self.drawings.append((box, item))

    @staticmethod
    def _origin(box, item):
        """Where its slot in `box` puts the origin of an item that is several nodes."""
        (p, _off), = to_scene(box._group_of(item) or item, [(np.zeros((1, 3)), (None, None, None))])
        return p[0]

    def lacks(self, scale: float) -> str | None:
        self.set(scale)
        boxes = measure.solve(self.mob, f"the size of {self.name} in its area")
        x0, y0, x1, y1 = boxes[id(self.mob.node)][:4]
        return (_over((x1 - x0) * self.k, (y1 - y0) * self.k, self.area.width, self.area.height)
                or self._spills(self.mob, boxes))

    def _spills(self, box, boxes) -> str | None:
        """What sticks out of its container, by name."""
        outer = box._own_box(boxes[id(box.node)])
        for item, node in box._held_items():
            if not measure.flowing(node):
                continue
            inner = boxes[id(node)][:4]
            for axis, what in ((0, "wide"), (1, "high")):
                over = max(outer[axis] - inner[axis], inner[axis + 2] - outer[axis + 2]) * self.k
                if over > _SLACK:
                    return (f"too small for {label(item)} in it, {(inner[axis + 2] - inner[axis]) * self.k:.2f} {what} "
                            f"where there is {(outer[axis + 2] - outer[axis]) * self.k:.2f}")
            if measure.is_container(item) and (said := self._spills(item, boxes)):
                return said
        return None

    def set(self, scale: float) -> None:
        for t, room in self.types:
            t.natural()
            broken = room is not None and t.kind in ("equation", "paragraph")  # a text breaks in its slot, by the build
            t.set(t.settings(room / scale)[0].lines if broken else None, scale)
        for box, item in self.drawings:
            at = self._origin(box, item)
            _unscale(item, at)
            _scale(item, scale, at)


def _over(w: float, h: float, width: float, height: float) -> str | None:
    said = [f"{size:.2f} {what} where there is {room:.2f} ({size - room:.2f} too much)"
            for size, what, room in ((w, "wide", width), (h, "high", height)) if size > room + _SLACK]
    return " and ".join(said) if said else None


def _unscale(mob, about=None) -> None:
    k = mob.__dict__.pop("_area_scale", 1.0)
    if k != 1:
        mob.scale(1 / k, **({} if about is None else {"about_point": about}))


def _scale(mob, k: float, about=None) -> None:
    if k != 1:
        mob.scale(k, **({} if about is None else {"about_point": about}))
    mob._area_scale = k


def _has_type(mob) -> bool:
    return any(isinstance(h, Typeset) or isinstance(getattr(h, "_equation", None), Typeset)
               for h in reachable([mob]))


# -- the placement -------------------------------------------------------------------------
def place(area, mob, align, breaks):
    """`Area.place`."""
    from .containers import _Container, _ItemGroup

    if not isinstance(mob, Mobject) or is_view(mob):
        raise TypeError(f"place takes one object, not {mob!r}: a stack the area sets out is "
                        "`P.Flex(..., direction=\"column\")`, a group kept as it stands `P.VGroup(...)`")
    owner = owner_of(mob)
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
    _guard_edit(mob)
    mob.__dict__.pop("_area_misfit", None)
    site = call_site()
    if isinstance(mob, Typeset):
        _fit(area, mob, _One(mob, area, breaks), site)
    elif breaks:
        raise ValueError(f"place({label(mob)}, breaks=...): only an equation breaks where it is told: place the "
                         "equation itself")
    elif isinstance(mob, _Container):
        _fit(area, mob, _Stack(mob, area), site)
    elif _has_type(mob):
        _fit(area, mob, _Drawing(mob, area), site)
    else:
        _fit_picture(area, mob, site)
    side = np.array([direction[0], direction[1], 0.0])
    at = mob.get_critical_point(side)
    mob.shift([(area.x0 + area.x1 + side[0] * area.width) / 2 - at[0],
               (area.y0 + area.y1 + side[1] * area.height) / 2 - at[1], 0.0])
    return mob


def _fit_picture(area, mob, site) -> None:
    """A shape or an image: made smaller, whole, until it is inside."""
    _unscale(mob)
    w, h = float(mob.width), float(mob.height)
    if _over(w, h, area.width, area.height):
        k = min(room / size for room, size in ((area.width, w), (area.height, h)) if size > 0)
        _scale(mob, k)
        _warn(site, f"{label(mob)}, {w:.2f} by {h:.2f}, is drawn at {k:.2f} of its size to fit {area._label()}, "
                    f"{area.width:.2f} by {area.height:.2f}")


def _fit(area, mob, job, site) -> None:
    """Sets type at the area's type scale, or, where it has none yet, at the largest that
    fits, which is the area's from then on."""
    fixed = area.type_scale
    scale = 1.0 if fixed is None else fixed
    lacks = job.lacks(scale)
    needs = scale
    if lacks is not None:
        smaller = (n / 100 for n in range(round(scale * 100) - 1, round(SMALLEST * 100) - 1, -1))
        needs = next((s for s in smaller if job.lacks(s) is None), None)
    if lacks is None or (fixed is None and needs is not None):
        job.set(needs)
        if fixed is None:
            area.type_scale = needs
            area._settled_by = f"{job.name} at {_at(site)}"
            if lacks is not None:
                _warn(site, f"{job.name} is {lacks}, so type in {area._label()} is set at {needs:g} of its size, this "
                            "object's and every later one's")
        return
    if needs is not None:
        by = "stated for it" if area._settled_by is None else f"settled by {area._settled_by}"
        lacks += f" at the area's type scale, {scale:g}, {by}; it fits at {needs:g}"
    elif scale > SMALLEST:
        lacks = f"{job.lacks(SMALLEST)} at type scale {SMALLEST:g}, the smallest"
    else:
        lacks += f" at type scale {scale:g}"
    job.set(scale)
    _ANY[0] = True
    mob._area_misfit = Misfit(id(area), area._call(), site, f"{job.name} in {area._label()} is {lacks}", needs)


def _at(site) -> str:
    return f"{site[0].rsplit('/', 1)[-1]}:{site[1]}"


def _warn(site, message: str) -> None:
    warnings.warn_explicit(AreaFitWarning(message), AreaFitWarning, *site)


# -- the report ----------------------------------------------------------------------------
def refuse_misfits(handles) -> None:
    """Stops the build of a scene that draws `handles` when something among them did not fit
    the area it was placed in, with every such misfit in one report."""
    if not _ANY[0]:
        return
    found: dict[Misfit, None] = {}
    drawn: dict[int, Mobject] = {}
    stack = list(handles)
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
    if not found:
        return
    from palladion.ir.diagnostics import DiagnosticError

    misfits = sorted(found, key=lambda m: m.site)
    several = len(misfits) > 1
    lines = [f"{len(misfits)} object{'s do' if several else ' does'} not fit {'their areas' if several else 'its area'}."]
    lines += [f"  {_at(m.site)}: {m.message}." for m in misfits]
    for area in dict.fromkeys(m.area for m in misfits):
        mine = [m for m in misfits if m.area == area]
        if all(m.needs is not None for m in mine):
            lines.append(f"  Everything placed there fits with `{mine[0].call.format(min(m.needs for m in mine))}`.")
    raise DiagnosticError("AREA_MISFIT", "\n".join(lines) + "\n ", *misfits[0].site)


__all__ = ["AreaFitWarning", "Misfit", "SMALLEST", "place", "refuse_misfits"]
