"""A text whose letters are nodes of their own, in a container that gives it a width.

The build sets such a text again at its width, and cannot give the letters it was handed
their places on the new lines. So the SDK ends the lines itself, where the build's own
setting of the text ends them, and the wire gives the text to the container inside a plain
group, which the build lays out as a box on the lines it has. Both hold for the wire alone:
the author's tree and the text's source stay as they are."""

from __future__ import annotations

import contextlib
from dataclasses import replace

import numpy as np

from palladion.core import Glyph
from palladion.core import Group as _CoreGroup
from palladion.core import Text as _CoreText
from palladion.core import scene as _core_scene
from palladion.glyphs.structure import ask_structure
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import authored
from palladion.mobject.membership import is_item_group, owner_of
from palladion.mobject.typeset import MeasureProviderUnset, measure_provider

from . import breaking, measure
from .projection import letter_placed
from .reach import width_reaches

_CLOSE = 2e-3  # of an em: two settings of one text agree this well when their lines are the same


def lettered(node) -> bool:
    return isinstance(node, _CoreText) and any(isinstance(c, Glyph) for c in node.children)


def _refusal(text, giver: str, why: str) -> DiagnosticError:
    return DiagnosticError(
        "LAYOUT_UNSUPPORTED",
        f"{text._typeset_label()} is drawn letter by letter (an animation or an edit of its letters, or a morph from "
        f"or into it), in a container where {giver} sets its lines, and {why}", *text.node.site)


def _source(container, text, giver: str) -> str:
    """The text of `text` with a line end wherever the build ends a line of it, at the width
    `giver` gives it; refused, naming it, where that is not known."""
    node = text.node
    if getattr(text, "ONE_LINE", False):
        return node.source
    scale = measure.uniform_scale(measure.measured_linear(node))
    if scale is None:
        raise _refusal(text, giver, "it is turned or stretched: write its line ends in it (\\n) and leave its "
                                    "width out")
    if any(letter_placed(c) for c in node.children if isinstance(c, Glyph)):
        raise _refusal(text, giver, "a letter of it was moved or sized before the timeline, which its lines are then "
                                    "not measured with: move that letter with `.animate`, or put the text in a "
                                    "container with no width")
    if not measure.flowing(node):
        raise _refusal(text, giver, "it is out of the flow until a pose, so its lines are not known before it: write "
                                    "its line ends in it (\\n) and put it in a container with no width")
    box = measure.solve(container, f"the lines of {text._typeset_label()}")[id(node)]
    em = node.style.font_size
    st = text._structure if text._glyphs is not None else text._ask_structure()
    found = breaking.words(st, node.source)
    source = bytearray(node.source.encode())
    for k in breaking.wrap(st, found, (box.x1 - box.x0) / (scale * em) + _CLOSE):
        source[found[k][1]] = ord("\n")
    source = source.decode()
    drawn = measure.placed_ink(text)
    ours = ask_structure(replace(text._request(), source=source)).ink
    if drawn is not None and np.max(np.abs(np.divide(drawn, em) - ours)) > _CLOSE:
        raise _refusal(text, giver, "its letters cannot be given those lines: write the line ends in the text itself "
                                    "(\\n), each line short enough for the container")
    return source


def wrapped(text) -> str | None:
    """The source of `text` on the lines its container's width sets it on, None where no width
    reaches it or its lines are not known."""
    giver = width_reaches(text)
    if giver is None:
        return None
    try:
        return _source(owner_of(text), text, giver)
    except DiagnosticError:
        return None


def own_lines(scene):
    """A `WIRE_CHECKS` entry: writes each such text on its own lines, in a group, and returns
    what puts the scene back."""
    found = _found(scene)
    if not found:
        return None
    undo = contextlib.ExitStack()
    groups: dict[int, _CoreGroup] = {}
    try:
        for container, i, node, source in found:
            group = groups[id(node)] = _group(container, node)
            undo.callback(_put_back, container, i, node, node.source, node.layout_item)
            container.children[i], node.parent = group, group
            node.source, node.layout_item = source, None
        undo.callback(setattr, scene, "_layout_poses", scene._layout_poses)
        scene._layout_poses = [replace(p, sets=tuple((groups.get(id(n), n), *rest) for n, *rest in p.sets))
                               for p in scene._layout_poses]
    except BaseException:
        undo.close()
        raise
    return undo.close


def _found(scene) -> list:
    """`(container, index, node, source)` of each such text, all measured before any is written."""
    out, stack = [], [scene.root]
    while stack:
        container = stack.pop()
        stack.extend(container.children)
        if container.KIND not in measure._CONTAINERS or not any(map(lettered, container.children)):
            continue
        owner = container.__dict__.get("_palladion_owner")
        handles = {} if owner is None or is_item_group(owner) else {id(n): h for h, n in owner._held_items()}
        for i, node in enumerate(container.children):
            text = handles.get(id(node)) if lettered(node) else None
            giver = None if text is None else width_reaches(text)
            if giver is None:
                continue
            try:
                measure_provider()
            except MeasureProviderUnset:
                continue  # nothing to measure with: the build says what it cannot do
            out.append((container, i, node, _source(owner, text, giver)))
    return out


def _group(container, node):
    """The item that stands for text `node`: its layout members, its offset from its slot and
    its place in the paint order."""
    group = _CoreGroup(type_name="TextLines")
    group.site, group.parent, group.layout_item = node.site, container, node.layout_item
    group.translation, group.z_index = authored(node, "translation"), authored(node, "z_index")
    group.children.append(node)
    return group


def _put_back(container, i, node, source, item) -> None:
    container.children[i], node.parent = node, container
    node.source, node.layout_item = source, item


_core_scene.WIRE_CHECKS.append(own_lines)
