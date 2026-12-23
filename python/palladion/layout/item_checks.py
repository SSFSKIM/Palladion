"""What a finished container says of its items as the scene is handed over, before the build
lays them out (C3 AD11, "A collection given to a container"): an item whose room no layout can
know is refused at the line that made it, and a group whose members were never placed, or whose
text cannot break in the width there is, is warned of."""

from __future__ import annotations

import warnings

import numpy as np

from palladion.core.nodes import ExprPath, Path, _Path2D
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.membership import members_now
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import fold, is_expr

from . import measure, members
from .rooms import changing

_PLACE = ("translation", "rotation", "angle", "scale")


class GroupItemWarning(UserWarning):
    """A group given to a layout is drawn as it stands, which is not what it seems to be meant for."""


def check(container) -> None:
    for item, node in container._held_items():
        if measure.flowing(node):
            refuse_unmeasured(container, item)
            _refuse_growth(container, item)
    _warn_of_groups(container)


def _pieces(item):
    """`item` and what a layout measures in it: not the glyphs of a text or an equation, nor what
    stands in room of its own (a `Readout`)."""
    stack = [item]
    while stack:
        h = stack.pop()
        yield h
        if not isinstance(h, Typeset) and not getattr(h, "KEEPS_ROOM", False):
            stack += members_now(h)[::-1]


def refuse_unmeasured(container, item) -> None:
    group = container._group_of(item)
    for h in _pieces(item) if group is not None else [item]:
        n = h.node
        if n is None:
            continue
        curve = isinstance(n, _Path2D) and not isinstance(n, (Path, ExprPath))
        live = isinstance(n, ExprPath) or (group is not None and any(
            is_expr(fold(v)) for p in _PLACE for v in np.atleast_1d(np.array(measure.laid_out_base(n, p), dtype=object))))
        if not (curve or live):
            continue
        name = members.label(h) if h is item else f"{members.label(h)} in {members.label(item)}"
        where = f"{name}, an item of {members.label(container)}," if h is item else \
            f"{name}, which is one item of {members.label(container)},"
        raise DiagnosticError("LAYOUT_UNSUPPORTED", (
            f"{where} is a curve computed at every point, and a layout knows the room of no such curve. Draw a plot in "
            "an area of the page, its curves on axes made for it: `ax = P.Axes(..., within=page.area(\"plot\"))`"
            if curve else
            f"{where} follows a value, and a layout is solved once, so it cannot know the room it needs. Leave it out of "
            "the layout and place it by what the layout has placed, once that is finished: "
            "`P.Dot(line.get_start() + x.value * P.RIGHT)`, `label.always.next_to(dot)`"), *n.site)


def _refuse_growth(container, item) -> None:
    """Of an item that changes with a value: a number in it that grows over what stands beside it there."""
    if not getattr(group := container._group_of(item), "KEEPS_ROOM", False):
        return
    from .fitting import _check_numbers, label

    numbers = {id(h) for h in changing(item) if isinstance(h, Typeset)}
    with group.apart():
        _check_numbers(item, container.node.site, f"{label(item)}, an item of {measure.label(container.node)}",
                       lambda h: id(h) in numbers)


def _warn_of_groups(container) -> None:
    from .fitting import is_group, keeps_its_lines

    groups = [m for m in container._submobjects if is_group(m) and measure.flowing(container._item_node(m))]
    if not groups:
        return
    if len(container._submobjects) == 1 and _on_one_another(groups[0]):
        kind = type(container).__name__
        _warn(container, f"{members.label(groups[0])} is the one item of {members.label(container)}, and its members stand "
                         f"on one another: a layout keeps a group as it is. `P.{kind}(*group)` lays its members out")
    if container.node.width is None or container.__dict__.get("_area_width"):
        return
    try:
        boxes = measure.solve(container, f"the size of {members.label(container)}")
        k = measure.uniform_scale(measure.measured_linear(container.node))
        room = measure._length(container.node, "width") - 2 * (measure._length(container.node, "padding") or 0.0)
        for g in groups:
            b = boxes[id(container._item_node(g))]
            if k is not None and b.x1 - b.x0 > room + 1e-4 and (advice := keeps_its_lines(g, room * k)):
                _warn(container, f"{members.label(g)} is {b.x1 - b.x0:.2f} wide in {members.label(container)}, which has "
                                 f"{room:.2f} for it{advice}")
    except (TypeError, NotImplementedError):  # a layout that follows a value has no one width
        return


def _on_one_another(group) -> bool:
    """Whether its members were never placed: all about one point, two of them of one class."""
    inside = members_now(group)
    if len(inside) < 2 or len({type(m) for m in inside}) == len(inside):
        return False
    try:
        at = np.array([m.get_center() for m in inside], dtype=float)
    except Exception:  # one whose place Python cannot read was placed by something
        return False
    return bool(np.ptp(at, axis=0).max() < 1e-6)


def _warn(container, message: str) -> None:
    warnings.warn_explicit(GroupItemWarning(message), GroupItemWarning, *container.node.site)
