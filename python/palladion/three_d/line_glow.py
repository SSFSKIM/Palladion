"""The glow of a line in space (`P.Glow`, `mobject/effects.py`): the engine's own, `Lines.glow` (C12).

It is what a stroke's glow is in 2D, and light: what stands before the line hides it place by place, and it goes with its line, fades
with it and is drawn on with it. What an author says of one is held by trackers below the line's node, two for its colour, encoded,
and one for its size and strength, so each animates like any property; `tie_glow` writes how the node follows from them.

A node of lines has one glow. Where a line has several, or goes from its own colour to one that is said, each further one is of a
copy of the line below it, of which nothing is drawn but its glow; and a line that its glow turns white has a white one over it, as
a drawing has in 2D, so that its own colour stays its author's to animate."""

from __future__ import annotations

from palladion import expr as X
from palladion.core import Lines, Tracker
from palladion.expr import call_site
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import LiveColor, srgb_to_linear

from .emission import _SHOWN, light, lights

_FOLLOWS = "stroke_width", "trim_start", "trim_end", "motion_blur"
_GLOWS = "glow_size", "glow_strength", "glow_color"


def glow_of(source, spec, share: int, fixed: tuple):
    from palladion.mobject.effects import _WHITE, Cast, _values

    if spec is not None and spec.mix != "srgb":
        raise DiagnosticError("SOLID_INVALID", f"a glow that mixes in {spec.mix!r}, on a line in space: it is light there, and lights add "
                              "as they do", *call_site(), fix="Leave mix= out; strength= and size= make it brighter and wider.")
    held = [Tracker(label="glow") for _ in range(1 if share == _WHITE else 3)]
    for t in held:
        t.casts = "glow"
    source.add(*held)
    cast = Cast("glow", tuple(held[1:2]), held[0], held[2] if share != _WHITE else None, share, fixed)
    for n, prop, v in _values(cast, spec):
        setattr(n, prop, (v[0], 0.0) if n is cast.lengths else v)
    return cast


def _own(node) -> tuple:
    return tuple(node.read("stroke_color" if node.domain == _SHOWN else "emission", k) for k in range(3))


def _said(node, cast) -> tuple:
    """The colour that `cast` states, as the line's own is said: of a light as bright as that is."""
    enc = LiveColor((*(cast.draws[0].read("value", k) for k in range(2)), cast.offset.read("value", 0)))
    if node.domain == _SHOWN:
        return tuple(enc)
    held = lights(node)  # there where a play changes it, or it follows a value
    strength = held[2].read("value") if held else light(node)[1]
    return tuple(c * strength for c in srgb_to_linear(enc))


def _like(node, line, covers: bool, colour=(0.0, 0.0, 0.0)) -> None:
    """Has `line`, below `node`, be where that is and as much of it."""
    line.table, line.by, line.site = node.table, dict(node.by), node.site
    for name in ("dots", "closed", "width_in", "cap", "most_smear", "domain", "smears"):
        setattr(line, name, getattr(node, name))
    line.covers = covers
    for name in _FOLLOWS:
        setattr(line, name, node.read(name))
    if node.domain == _SHOWN:
        line.stroke_color, line.stroke_opacity = colour, node.read("stroke_opacity")
    else:
        line.emission = colour


def _shine(node, cast, colour, own=fb.LineGlow.Own) -> None:
    node.glow = own if colour is None else fb.LineGlow.Stated
    if colour is not None:
        node.glow_color = colour
    node.glow_size, node.glow_strength = cast.lengths.read("value", 0), cast.lengths.read("value", 1)


def _dark(node) -> None:
    """Takes what a glow has written: what it read may be gone."""
    node.glow = fb.LineGlow.None_
    if stated := {k: v for k, v in node.stated_properties().items() if k in _GLOWS}:
        node.replace_stated_properties({k: v for k, v in node.stated_properties().items() if k not in stated})


def tie_glow(h, casts) -> None:
    """Writes how the glow of `h` follows from its numbers and from the line."""
    from palladion.mobject.effects import _WHITE

    node, white = h.node, next((c for c in casts if c.share == _WHITE), None)
    first, *more = sorted((c for c in casts if c.share != _WHITE), key=lambda c: c.fixed[0]) or [None]  # one in its own colour first
    _dark(node)
    if first is not None:
        _shine(node, first, _said(node, first) if first.fixed[0] else None)
    beside = [n for n in node.children if isinstance(n, Lines) and n.casts == "glow"]
    count = len(more) + (white is not None)
    for n in beside[count:]:
        node.children.remove(n)
        n.parent = None
    while len(beside) < count:
        beside.append(Lines(node.table, place=node.by["place"], type_name="Glow"))
        beside[-1].casts = "glow"
        node.add(beside[-1])
    for n, cast in zip(beside, more, strict=False):
        stated = cast.fixed[0]
        _like(node, n, False, *(() if stated else (_own(node),)))
        _dark(n)
        _shine(n, cast, _said(node, cast) if stated else None, own=fb.LineGlow.Alone)
    if white is None:
        return
    over, much = beside[count - 1], X.minimum(X.maximum(white.lengths.read("value", 1), 0.0), 1.0)
    _dark(over)
    if node.domain == _SHOWN:
        _like(node, over, node.covers, (1.0, 1.0, 1.0))
        over.stroke_opacity = node.read("stroke_opacity") * much
    else:  # as a solid that glows (`air.tie_glow`): what it adds to the line's own light
        from .air import _HOT

        _like(node, over, False, tuple(much * (_HOT[0] * c + _HOT[1]) for c in _own(node)))
