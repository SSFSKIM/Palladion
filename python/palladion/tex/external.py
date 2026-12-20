"""The external engine: a locked page supplies both Python measurements and final paths.

A concrete read only consults the lock. Compilation belongs to the build
or an explicit materialize_tex, never a placement query. The page is read
again at hand-over: an earlier measurement cannot silently become a
different drawing, even when the author copied it between scenes.
"""

from __future__ import annotations

import functools
import hashlib
import itertools
import re
import struct
from dataclasses import dataclass
from pathlib import Path

from palladion.core import Glyph, Path as OutlinePath, invocation
from palladion.expr import call_site
from palladion.glyphs.structure import Item, Structure
from palladion.ir.diagnostics import DiagnosticError
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.codes import MaterializerError, PROJECT_NOT_FOUND
from palladion_materializer.formats import find_project, tex_key

from . import tex_lock
from .dvi_svg import Outline, decode

_PREAMBLE = "\\documentclass[preview]{standalone}\n\\usepackage{amsmath,amssymb}"
_BP_PER_EM = 10 * 72 / 72.27  # dvisvgm uses PostScript points for the 10 pt reference em


def _marked(eq):
    source = eq._source.source.encode()
    ranges = {}
    pieces = []

    def start(name, span):
        ranges[name] = (span.start, span.end)
        pieces.append(r'\special{dvisvgm:raw <g id="' + name + '">}')

    end = r"\special{dvisvgm:raw </g>}"
    cursor = 0
    for i, span in enumerate(eq._resolution.part_spans):
        start(f"part{i}", span)
        for j, (text, sub) in enumerate(eq._resolution.isolated[i]):
            pieces.append(source[cursor:sub.start].decode())
            # In x^2 the next token is the entire exponent. A special
            # cannot be that token: group just the isolated atom with it.
            script = (source[:sub.start].rstrip().endswith((b"^", b"_"))
                      and re.fullmatch(r"[^\s{}\\]|\\(?:[a-zA-Z]+|.)", text))
            if script:
                pieces.append("{")
            start(f"piece{i}.{j}", sub)
            pieces.extend((source[sub.start:sub.end].decode(), end))
            if script:
                pieces.append("}")
            cursor = sub.end
        pieces.extend((source[cursor:span.end].decode(), end))
        cursor = span.end
    return "".join(pieces), ranges


def request(eq):
    source, groups = _marked(eq)
    env = eq.tex_environment
    wrapper = r"\begin{" + env + "}\n%s\n" + r"\end{" + env.split("}", 1)[0] + "}" if env else "%s"
    preamble = eq.tex_template or _PREAMBLE
    if not isinstance(preamble, str):
        raise TypeError("external tex_template is a LaTeX preamble string")
    if r"\documentclass" not in preamble:
        preamble = _PREAMBLE + "\n" + preamble
    return tex_lock.make_request(source, preamble, wrapper), groups


def _shape(outline):
    # Identity independent of glyph position and dvisvgm's document-local ids.
    h = hashlib.sha256(bytes(outline.verbs))
    x0, y0 = outline.origin
    for x, y in outline.points:
        h.update(struct.pack("<qq", round((x - x0) * 1e6), round((y - y0) * 1e6)))
    return h.digest()


@dataclass(frozen=True)
class Page:
    data: bytes
    outlines: tuple[Outline, ...]
    structure: Structure
    offset: tuple[float, float]

    @classmethod
    def read(cls, data, groups):
        outlines = decode(data)
        if not outlines:
            raise ValueError("the external TeX page has no ink")
        # Remove the document origin before emitting float geometry.
        x, y = outlines[0].origin
        items = []
        for o in outlines:
            span = next((groups[g] for g in reversed(o.groups) if g in groups), None)
            if span is None:
                raise ValueError("external TeX ink outside the declared parts")
            box = None if o.ink is None else tuple((v - d) / _BP_PER_EM for v, d in zip(o.ink, (x, y, x, y)))
            # Ordinary paths pivot about local zero. Keep their points and the
            # editable glyph boxes in exactly that same equation-local frame.
            items.append(Item(span, None, box, rule=o.rule, shape=_shape(o), rectangle=o.rule))
        # The DVI already gave us shipping order. Inferring it again
        # from geometry swaps, for example, an x and its superscript.
        structure = Structure(tuple(items))
        object.__setattr__(structure, "_order", tuple(range(len(items))))
        return cls(data, outlines, structure, (x, y))

    @functools.cached_property
    def indices(self):
        return {key: i for i, key in enumerate(self.structure.keys())}

    def path(self, equation, node):
        if isinstance(node, Glyph):
            index = self.indices[(*node.source_range, node.ordinal)]
            shapes = (self.outlines[index],)
        elif any(isinstance(child, Glyph) for child in equation.children):
            return None  # a group: measure the children that now draw the ink
        else:
            shapes = self.outlines
        scale = equation.style.font_size / _BP_PER_EM
        verbs = tuple(itertools.chain.from_iterable(o.verbs for o in shapes))
        x, y = self.offset
        points = [((u - x) * scale, (v - y) * scale) for o in shapes for u, v in o.points]
        path = OutlinePath(verbs, points)
        if isinstance(node, Glyph):
            path.trim_mode = node.trim_mode
        return path


def _cold(eq, site, reason):
    return DiagnosticError("UNMATERIALIZED_EXTERNAL_TEX",
                           f'MathTex(engine="tex") {eq.tex_string!r}: {reason}. '
                           'Bind it with scene.materialize_tex(eq) before measuring, or use eq.live.get_width() '
                           'and build the project with latex and dvisvgm.', *site)


def page(eq):
    eq._check_external()
    found = vars(eq.node).get("_tex_page")
    scope = invocation.build_scope.get()
    if scope is not None:
        # The equation need never reach hand-over: its width alone may size a
        # different object. Check it in this build even if a copy brought ink.
        root = scope.blob_root or scope.scene.blob_store.root
        if found is None or scope.tex_pages.get(eq.node) != root.absolute():
            bind_scene(scope.scene, [eq], compile_missing=False, site=call_site())
    elif found is None:
        script = invocation.scene_script()
        if script is None:
            raise _cold(eq, call_site(), "no scene lock selected")
        bind([eq], script, BlobStore.default(), compile_missing=False, site=call_site())
    return eq.node._tex_page


def bind(equations, script, store, *, compile_missing, site=None, scope=None):
    if not equations:
        return
    eq = equations[0]
    lock_dir = Path(script).with_suffix(".lock")
    try:
        project = find_project(script)
        records = [(e, *request(e)) for e in equations]
        # A single compiler request can serve different source ranges
        # (isolating the 2 in x^2 or x^{2}). Share ink, not provenance.
        spans = {tex_key(req): tuple(groups.items()) for _, req, groups in records}

        @functools.cache
        def read(data, markers):
            return Page.read(data, dict(markers))

        def validate(key, data):
            return read(data, spans[key])

        if compile_missing:
            files = tex_lock.materialize(lock_dir, store, project.id, Path(script).stem,
                                         [req for _, req, _ in records], validate=validate)
        else:
            files = {tex_key(req): tex_lock.lookup(lock_dir, store, req) for _, req, _ in records}
        for eq, req, groups in records:
            key = tex_key(req)
            data = files[key]
            if data is None:
                raise _cold(eq, site or eq.node.site, "the scene lock has no such equation")
            used = vars(eq.node).get("_tex_page")
            if used is not None and used.data != data:
                raise DiagnosticError("TYPESET_INVALID", "the locked external equation changed after measurement; "
                                      "rebuild the scene from its source", *eq.node.site)
            eq.node._tex_page = read(data, tuple(groups.items()))
            if scope is not None:
                scope.tex_pages[eq.node] = store.root.absolute()
            eq._finish_external()
    except MaterializerError as error:
        if error.code == PROJECT_NOT_FOUND:
            raise _cold(eq, site or eq.node.site, str(error)) from error
        raise DiagnosticError(error.code, str(error), *(site or eq.node.site)) from error
    except tex_lock.TexUnavailable as error:
        raise _cold(eq, site or eq.node.site, str(error)) from error
    except (tex_lock.TexFailure, ValueError) as error:
        raise DiagnosticError("TYPESET_INVALID", f"external TeX: {error}", *(site or eq.node.site)) from error


def prepare(scene, handles, *, for_build):
    from palladion.mobject.membership import owner_of

    equations, seen = [], set()
    stack = handles[::-1]
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        # Like scene._emitted, include the whole subtree emitted above a
        # timeline-only member, even siblings the timeline never names.
        owner = owner_of(m) if getattr(m, "node", None) is not None else None
        if owner is not None:
            stack.append(owner)
        if vars(m).get("_external_tex"):
            equations.append(m)
        # A lazy selection already names the equation. Asking for its
        # placed members here would need the very page we are collecting.
        if (eq := vars(m).get("_equation")) is not None:
            stack.append(eq)
            if vars(m).get("_lazy"):
                continue
        stack.extend(m._placed_members()[::-1])
    if equations:
        bind_scene(scene, equations, compile_missing=for_build)


def bind_scene(scene, equations, *, compile_missing, site=None):
    scope = invocation.build_scope.get()
    if scope is not None and scope.scene is not scene:
        scope = None
    lock, store = scene._lock_sources()
    if scope is not None and scope.script is not None:
        own = scope.script.with_suffix(".lock")
        if (scene._explicit_lock or scene._lock_read) and own.resolve() != lock.resolve():
            raise DiagnosticError("PROJECT_MISMATCH", f"scene.lock_dir is {lock}, not {own}", *call_site())
        lock = own
    if scope is not None and scope.blob_root is not None:
        store = BlobStore(scope.blob_root)
    bind(equations, lock.with_suffix(".py"), store, compile_missing=compile_missing, site=site, scope=scope)
    scene._lock_sources_read(lock, store)
