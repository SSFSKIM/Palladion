"""One finished layout tree as a static wire for the build's own layout stage.

The request owns the flow and the folded members. Its parallel nodes supply what a
box alone cannot: in particular all the controls of a turned path and each transform
down to the paths and typesets inside a Group. Never copy the author's node: even
Node.copy() keeps unrelated reads, references and decorations.
"""

from __future__ import annotations

from dataclasses import fields, replace

from palladion import core
from palladion.core.scene import _Emitter
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from .measure import FlexLayout, GridLayout, LayoutRequest, _base, label


def _identify(out, source):
    out.key, out.type_name, out.site = source.key, source.type_name, source.site


def _transform(out, source, *, inside=False):
    # An item's translation is added after placement. Below a Group it contributes
    # to the bounds. A property varying in even one component acts as unset.
    linear = ("rotation", "angle", "scale")
    for prop in (*linear, "translation") if inside else linear:
        if source.stored(prop) is not None and (value := _base(source, prop, (), refuse=True)):
            setattr(out, prop, value)


def _geometry(source, page=None):
    """One leaf payload and, for external TeX, the page supplying its glyphs."""
    if isinstance(source, core.Path):
        return core.Path(source.verbs, source.points), None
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
    if isinstance(source, core.Glyph) and page is not None:
        return page.path(source.parent, source), None
    if source.KIND in (fb.NodeKind.Group, fb.NodeKind.Tracker, fb.NodeKind.AudioStemNode, fb.NodeKind.Glyph):
        return core.Group(), None  # only a transform on the way to geometry
    raise TypeError(f"{label(source)} is not layout geometry")


def _leaf(source):
    out, page = _geometry(source)
    if isinstance(out, core.Text):
        # A direct Text item with Glyph children cannot be re-set at a width.
        # Keep those declarations for the stage's diagnostic, not their paint.
        for child in source.children:
            if isinstance(child, core.Glyph):
                alts = [((a, b), i) for a, b, i in child.alternates]
                glyph = core.Glyph(child.source_range, child.ordinal, alternates=alts)
                _identify(glyph, child)
                out.children.append(glyph)
    if isinstance(out, core.Group):
        stack = [(source, out, page)]
        while stack:
            original, parent, page = stack.pop()
            for child in original.children:
                if not child.children and (child.KIND in (fb.NodeKind.Tracker, fb.NodeKind.AudioStemNode)
                                           or (isinstance(child, core.Glyph) and page is None)):
                    continue
                projected, subpage = _geometry(child, page)
                _identify(projected, child)
                _transform(projected, child, inside=True)
                parent.children.append(projected)
                stack.append((child, projected, subpage))
    return out


def project(request: LayoutRequest, nodes: list[core.Node]) -> tuple[bytes, tuple[int, ...]]:
    """Return the wire and the wire index of each request node, in request order."""
    scene = core.Scene(fps=30, _register=False)
    scene.root.site = nodes[0].site
    scene.timeline = scene.beat(core.Flicks(scene.frame), site=scene.root.site)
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
        # Only the downward links are used by the emitter. No transaction joins,
        # parent cycles or links to the scene being authored.
        parent = scene.root if spec.parent is None else slots[spec.parent]
        parent.children.append(out)
        slots.append(out)

    # The SDK's scene-wide wire checks are for the author's build, not a query
    # inside that very build. Use the same serializer and its actual preorder.
    emitter = _Emitter(scene)
    wire = emitter._emit()
    return wire, tuple(emitter.node_index[id(n)] for n in slots)
