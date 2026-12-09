"""The measure provider `palladion.run` installs (C1 FD3's first talk with the daemon; C3 Z4).

A typeset handle (`MathTex`, `Text`) asks its provider for its ink box at first need
(`palladion.mobject.typeset`). This provider answers each question with one `measure`
job through the run's client and returns the reply's ink box: em, y up from the first
baseline, which is the node's own coordinates at the identity transform, since the build
draws the library's outlines times the font size with no offset. It keeps nothing: the
handle keeps its box, and the daemon caches measurements by content under the cache root.

The request is the one the build's typeset stage makes for the same node: a math source
alone, or a text source with its family, weight and slant; an external-TeX engine, which
the build refuses, is refused here too. A status other than success is the build's
diagnostic for it, raised at the author's line.
"""

from __future__ import annotations

import threading

from palladion.client import DaemonError, Math, MeasureStatus, ProtocolError, Text
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.glyphs.structure import from_measure

# The build's code for each status of the typesetting library (cpp/daemon/jobs `code_of`).
CODES = {MeasureStatus.CONVERT: "TYPESET_CONVERT", MeasureStatus.COMPILE: "TYPESET_COMPILE",
         MeasureStatus.LIMIT: "TYPESET_LIMIT", MeasureStatus.GLYPH: "TYPESET_GLYPH",
         MeasureStatus.INTERNAL: "TYPESET_INTERNAL"}


class DaemonMeasure:
    """`ink_box(request)`, and a math request's `structure(request)`, through `connect()`, a
    callable returning a connected client. One measurement at a time: the client is not for use
    from several threads at once (its replies would cross), and a scene may measure from any
    thread."""

    def __init__(self, connect):
        self._connect = connect
        self._lock = threading.Lock()

    def ink_box(self, request) -> tuple[float, float, float, float]:
        return self._measure(request).ink

    def structure(self, request):
        """A math request's Structure (C3 AD9), converted on V6's side of the seam."""
        if request.kind != "math":
            raise NotImplementedError(f"the daemon's structure of a {request.kind} request is not read yet: "
                                      "palladion.tex.TypesetToolProvider answers it")
        return from_measure(self._measure(request, structure=True).structure)

    def _measure(self, request, structure: bool = False):
        if request.kind == "math":
            if request.engine != "typst":
                raise DiagnosticError("TYPESET_INVALID", f'engine="{request.engine}" is not built in Phase 1\'s '
                                      "foundation, so the build refuses it; use the default engine", *call_site())
            item = Math(request.source, structure=structure)
        elif request.kind == "text":
            item = Text(request.source, font=request.font_family, weight=request.weight, italic=request.italic)
        else:
            raise ValueError(f"a measure request is math or text, not {request.kind!r}")
        try:
            with self._lock:
                [m] = self._connect().measure([item])
        except (OSError, ProtocolError) as e:  # the daemon could not be started or reached, or its reply not read
            raise DaemonError(f"measuring {request.kind} {request.source!r} through the daemon failed: {e}") from e
        if not m.ok:
            raise DiagnosticError(CODES.get(m.status, "TYPESET_INVALID"),
                                  f"{request.kind} {request.source!r}: {m.message}", *call_site())
        return m


__all__ = ["DaemonMeasure"]
