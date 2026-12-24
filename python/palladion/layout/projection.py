"""One finished layout tree as a static wire for the build's own layout stage.

The request owns the flow and the folded members. Its parallel nodes supply what a
box alone cannot: in particular all the controls of a turned path and each transform
down to the paths and typesets inside a Group. Never copy the author's node: even
Node.copy() keeps unrelated reads, references and decorations.
"""

from __future__ import annotations

from dataclasses import fields, replace

from palladion import core
from palladion.core.nodes import _Paint
from palladion.core.scene import layout_wire
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from .measure import FlexLayout, GridLayout, LayoutRequest, _affine, _base, _measured, _planar_identity, label, laid_out_path


def _identify(out, source):
    out.key, out.type_name, out.site = source.key, source.type_name, source.site


def _components(source, *, inside=False):
    # An item's translation is added after placement. Below a Group it contributes
    # to the bounds. A property varying in even one component acts as unset.
    for prop in (*core.LINEAR, "translation") if inside else core.LINEAR:
        if source.stored(prop) is not None and (value := _base(source, prop, (), refuse=True)):
            yield prop, value


def _transform(out, source, *, inside=False):
    for prop, value in _components(source, inside=inside):
        setattr(out, prop, value)


def projection_key(request: LayoutRequest, nodes: list[core.Node]):
    """The inputs of a simple projection, never a substitute for the reply key.

    LayoutRequest already captures the folded container and item members.
    Keep the source controls (not their AABB), each authored transform and
    the provenance too. For subtrees, locked pages and text with declared
    glyphs, let the serializer itself account for the extra inputs.
    """
    inputs = []
    for spec, source in zip(request.nodes, nodes, strict=True):
        if spec.container is not None:
            payload = None
        elif isinstance(source, core.Path):
            # Raw byte comparisons are valid for the core's own array
            # formats; let Path validate and normalize any other inputs.
            verbs, points = laid_out_path(source)
            if getattr(verbs, "dtype", None) != "uint8" or getattr(points, "dtype", None) != "float64":
                return None
            payload = (verbs.tobytes(), points.tobytes())
        elif isinstance(source, core.Text) and not source.children:
            payload = (source.source, source.style)
        elif isinstance(source, core.Equation) and source.engine == fb.TexEngine.Typst and not source.children:
            if vars(source).get("_tex_page") is not None:
                return None
            payload = (source.source, source.style, source.mode, source.environment, tuple(source.markers))
        else:
            return None
        linear = tuple(_components(source)) if spec.parent is not None else ()
        inputs.append((source.KIND, source.key, source.type_name, tuple(source.site), linear, payload))
    return request, tuple(inputs)


def _geometry(source, page=None):
    """One leaf payload and, for external TeX, the page supplying its glyphs."""
    if isinstance(source, core.Path):
        return core.Path(*laid_out_path(source)), None
    if isinstance(source, core.Text):
        return core.Text(source.source, style=source.style), None
    if isinstance(source, core.Equation):
        locked = vars(source).get("_tex_page")
        if locked is not None:
            # Same lowering as core.scene._Emitter.kind. Keep even the lazy glyph
            # index local to the query: no mutation of a bound author's page.
            page = replace(locked)
            return page.path(source, source) or core.Group(), page
        if source.engine == fb.TexEngine.Tex:
            raise DiagnosticError("UNMATERIALIZED_EXTERNAL_TEX",
                                  f"{label(source)} needs its locked external TeX page for layout; "
                                  "call scene.materialize_tex(eq) before measuring", *source.site)
        mode = "math" if source.mode == fb.EquationMode.Math else "paragraph"
        return core.Equation(source.source, style=source.style, mode=mode, environment=source.environment,
                             markers=source.markers), None
    if isinstance(source, core.Glyph):
        if page is not None:
            return page.path(source.parent, source), None
        alts = [((a, b), i) for a, b, i in source.alternates]
        return core.Glyph(source.source_range, source.ordinal, alternates=alts), None
    if source.KIND in (fb.NodeKind.Group, fb.NodeKind.Tracker, fb.NodeKind.AudioStemNode):
        return core.Group(), None  # only a transform on the way to geometry
    raise TypeError(f"{label(source)} is not layout geometry")


def letter_placed(glyph) -> bool:
    # The stage reads Choice only for a line with a placed glyph. In particular
    # an unplaced line may be animated by choices that read the scene.
    a = _affine(glyph)
    return not _planar_identity(a) or a[2][0] != 0 or a[2][1] != 0 or a[2][3] != 0


def _leaf(source):
    out, page = _geometry(source)
    # A Group measures its whole subtree. A direct typeset item needs only
    # its glyphs: both for their placement and for the re-wrapping check.
    if isinstance(out, core.Text) and getattr(getattr(source, "_palladion_owner", None), "ONE_LINE", False):
        line, out = out, core.Group()  # what the wire gives the build (`lettered.own_lines`): no width sets it again
        _identify(line, source)
        out.children.append(line)
        _beneath(source, line, page, False)
        return out
    group = isinstance(out, core.Group)
    if isinstance(out, core.Text) and not any(letter_placed(c) for c in source.children if isinstance(c, core.Glyph)):
        return out  # letters that stand where the text sets them change nothing, and hold no lines of a width
    if group or isinstance(out, (core.Text, core.Equation)):
        _beneath(source, out, page, group)
    return out


def still_group(source, skip):
    """A Group of what is beneath `source`, without the nodes `skip` (ids), for the stage to measure."""
    out = core.Group()
    _identify(out, source)
    _beneath(source, out, None, True, skip)
    return out


def _beneath(source, out, page, group, skip=frozenset()) -> None:
    stack = [(source, out, page)]
    while stack:
        original, parent, page = stack.pop()
        choices = []
        for child in original.children:
            if id(child) in skip or not group and not isinstance(child, core.Glyph):
                continue
            if child.casts is not None or isinstance(child, _Paint):  # what paints a shape, or a shape casts, has no extent
                continue
            child = _measured(child)
            if not child.children and child.KIND in (fb.NodeKind.Tracker, fb.NodeKind.AudioStemNode):
                continue
            projected, subpage = _geometry(child, page)
            _identify(projected, child)
            _transform(projected, child, inside=True)
            parent.children.append(projected)
            if isinstance(projected, core.Glyph) and child.stored("choice") is not None:
                choices.append((child, projected))
            if group and child.children:
                stack.append((child, projected, subpage))
        if choices and any(letter_placed(c) for c in parent.children if isinstance(c, core.Glyph)):
            for child, glyph in choices:
                if choice := _base(child, "choice", (), refuse=True):
                    glyph.choice = choice[0]


def project(request: LayoutRequest, nodes: list[core.Node]) -> tuple[bytes, tuple[int, ...]]:
    """Return the wire and the wire index of each request node, in request order."""
    slots = []
    for spec, source in zip(request.nodes, nodes, strict=True):
        if isinstance(spec.container, FlexLayout):
            out = core.Flex(**vars(spec.container))
        elif isinstance(spec.container, GridLayout):
            out = core.Grid(**vars(spec.container))
        else:
            out = _leaf(source)
        _identify(out, source)
        if spec.item is not None:
            out.set_layout_item(**{f.name: v for f in fields(spec.item)
                                   if (v := getattr(spec.item, f.name)) != f.default})
        if spec.parent is not None:
            _transform(out, source)
            slots[spec.parent].children.append(out)
        slots.append(out)
    return layout_wire(slots)
