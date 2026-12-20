"""The measure provider `palladion.run` installs (C1 FD3's first talk with the daemon; C3 Z4).

A typeset handle (`MathTex`, `Text`) asks its provider for its ink box at first need
(`palladion.mobject.typeset`). This provider uses the run's client to batch nearby
requests for table and matrix cells and returns the reply's ink box: em, y up from the first
baseline, which is the node's own coordinates at the identity transform, since the build
draws the library's outlines times the font size with no offset. After placement only the
handle keeps its box, and the daemon caches measurements by content under the cache root.

The request is the one the build's typeset stage makes for the same node: a math source
alone, or a text source with its family, weight and slant; an external-TeX engine, which
the build refuses, is refused here too. A status other than success is the build's
diagnostic for it, raised at the author's line.
"""

from __future__ import annotations

import threading

from palladion.client import DaemonError, MeasureStatus, ProtocolError, measure_item
from palladion.expr import call_site
from palladion.mobject.typeset import _grid_batch
from palladion.ir.diagnostics import DiagnosticError
from palladion.glyphs.structure import from_measure

# The build's code for each status of the typesetting library (cpp/daemon/jobs `code_of`).
CODES = {MeasureStatus.CONVERT: "TYPESET_CONVERT", MeasureStatus.COMPILE: "TYPESET_COMPILE",
         MeasureStatus.LIMIT: "TYPESET_LIMIT", MeasureStatus.GLYPH: "TYPESET_GLYPH",
         MeasureStatus.INTERNAL: "TYPESET_INTERNAL"}


class DaemonMeasure:
    """`ink_box(request)` and `structure(request)`, for a math request and a text request
    alike, through `connect()`, a callable returning a connected client. One measurement at a time: the client is not for use
    from several threads at once (its replies would cross), and a scene may measure from any
    thread."""

    def __init__(self, connect):
        self._connect = connect
        self._lock = threading.Lock()

    def ink_box(self, request) -> tuple[float, float, float, float]:
        replies = _grid_batch(self, self._grid_replies, request)
        if replies and request in replies:
            return self._checked(request, replies[request]).ink
        return self._measure(request).ink

    def _grid_replies(self, rows, first):
        """Share measurements in em, not transformed boxes. Validate each
        reply at its actual read so a bad cell still reports its own site."""
        from palladion.tex.mathtex import MathTex, SingleStringMathTex, Tex
        from palladion.text import Text

        unique = {}
        for row in rows:
            for cell in row:
                if type(cell) not in (Text, MathTex, SingleStringMathTex, Tex):
                    continue
                if cell.__dict__.get("_ink") is not None or cell.__dict__.get("_external_tex"):
                    continue
                r = cell._request()
                # Keep large inputs on their own; bound both item count
                # and payload per job.
                size = len(r.source) + len(r.font_family) + len(r.environment) + len(r.markers)
                if r.engine == "typst" and size <= 4096:
                    unique[r] = None
        requests = list(unique)
        replies = {}
        for i in range(0, len(requests), 64):
            chunk = requests[i:i + 64]
            try:
                items = self._send(first, [measure_item(r) for r in chunk])
            except (ValueError, TypeError, OverflowError):
                # The client could not encode a member. Individual reads
                # recover the offending source instead of blaming 'first'.
                continue
            replies.update(zip(chunk, items, strict=True))
        return replies

    def structure(self, request):
        """A request's Structure (C3 AD9), an equation's or a text's, converted on V6's side
        of the seam (`palladion.glyphs.structure.from_measure`). A text is set on one line,
        as the build sets a text no layout width reaches."""
        return from_measure(self._measure(request, structure=True).structure)

    def _measure(self, request, structure: bool = False):
        if request.kind in ("math", "tex") and request.engine != "typst":
            raise DiagnosticError("TYPESET_INVALID", f'engine="{request.engine}" is not built in Phase 1\'s '
                                  "foundation, so the build refuses it; use the default engine", *call_site())
        [m] = self._send(request, [measure_item(request, structure)])
        return self._checked(request, m)

    @staticmethod
    def _checked(request, m):
        if not m.ok:
            raise DiagnosticError(CODES.get(m.status, "TYPESET_INVALID"),
                                  f"{request.kind} {request.source!r}: {m.message}", *call_site())
        return m

    def _send(self, request, items):
        try:
            with self._lock:
                return self._connect().measure(items)
        except (OSError, ProtocolError) as e:  # the daemon could not be started or reached, or its reply not read
            raise DaemonError(f"measuring {request.kind} {request.source!r} through the daemon failed: {e}") from e


__all__ = ["DaemonMeasure"]
