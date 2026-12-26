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

import hashlib
import marshal
import queue
import threading
from concurrent.futures import ThreadPoolExecutor
from typing import NamedTuple

from palladion import files
from palladion.client import Client, DaemonError, JobFailed, MeasureStatus, ProtocolError, measure_item
from palladion.expr import call_site
from palladion.mobject.typeset import TypesetMeasureError, TypesetRequest, _grid_batch
from palladion.ir.diagnostics import DiagnosticError
from palladion.glyphs.structure import Item, Structure, SyntaxNode, from_measure
from palladion.glyphs.vector import VectorProvider, VectorRefused

# The build's code for each status of the typesetting library (cpp/daemon/jobs `code_of`).
CODES = {MeasureStatus.CONVERT: "TYPESET_CONVERT", MeasureStatus.COMPILE: "TYPESET_COMPILE",
         MeasureStatus.LIMIT: "TYPESET_LIMIT", MeasureStatus.GLYPH: "TYPESET_GLYPH",
         MeasureStatus.INTERNAL: "TYPESET_INTERNAL"}


def _layout_failed(error):
    """Keep the scene script's report and status even for reads before run()."""
    site = call_site()
    cause = error if isinstance(error, DaemonError) else DaemonError(str(error))
    raise TypesetMeasureError(f"{site[0]}:{site[1]}: could not measure the layout: {error}", site=site) from cause


class DaemonMeasure(VectorProvider):
    """`ink_box(request)` and `structure(request)`, for a math request and a text request
    alike, through `connect()`, a callable returning a connected client. One measurement at a time: the client is not for use
    from several threads at once (its replies would cross), and a scene may measure from any
    thread. With `measured` (a `Measured`), what an earlier run of the script asked the same
    daemon build is answered from there."""

    def __init__(self, connect, measured=None):
        self._connect = connect
        self._measured = measured
        self._lock = threading.Lock()
        self._layout_wire = None

    def ink_box(self, request) -> tuple[float, float, float, float]:
        kept, name = self._kept(request, False)
        if name is not None and (ink := kept.get(name)) is not None:
            return ink
        ink = self._ink(request)
        if name is not None:
            kept.put(name, ink)
        return ink

    def _kept(self, request, structure):
        """The kept answers and `request`'s name among them; None for a request that is not kept."""
        if self._measured is None or _wire_key(request) is None:
            return None, None
        r = request
        return self._open(request), (r.kind, r.source, r.font_family, r.weight, r.italic, r.environment, r.markers,
                                     structure)

    def _ink(self, request) -> tuple[float, float, float, float]:
        grid = _grid_batch(self, self._grid_index) if type(self) is DaemonMeasure else None
        key = _wire_key(request) if grid is not None else None
        if key is None or key not in grid.chunk_of:
            return self._measure(request).ink
        chunk = grid.chunks[grid.chunk_of[key]]
        if key not in grid.replies:
            # A chunk is asked for by its first read, which reports what it raises.
            grid.replies.update(zip(chunk, self._send(request, [measure_item(r) for r in chunk]), strict=True))
        return self._checked(request, grid.replies[key]).ink

    def _grid_index(self, rows):
        """A grid's distinct canonical cell requests in chunks of at most 64 (and bounded
        payload), none sent yet. Replies are em, not transformed boxes, and each is checked
        at its own read so a bad cell reports its own site."""
        from palladion.tex.mathtex import MathTex, SingleStringMathTex, Tex
        from palladion.text import Text

        unique = {}
        for row in rows:
            for cell in row:
                if type(cell) not in (Text, MathTex, SingleStringMathTex, Tex):
                    continue
                ink = cell.__dict__.get("_ink")
                if cell.__dict__.get("_external_tex") or (ink is not None and cell._ink_current(ink)):
                    continue
                key = _wire_key(cell._request())
                if key is not None:
                    unique[key] = None
        keys = list(unique)
        chunks = [keys[i:i + 64] for i in range(0, len(keys), 64)]
        return _GridIndex(chunks, {k: i for i, c in enumerate(chunks) for k in c}, {})

    def _prepare_layout(self, request, nodes):
        """The daemon build id covers its linked typesetter. Do not reuse
        even the same tree across builds or protocol revisions."""
        from palladion.client import layout, protocol
        from palladion.layout.projection import project, projection_key

        # Reuse the last serialization, not its answer. Even on a hit we
        # check the connected engine and protocol before looking up a reply.
        key = projection_key(request, nodes)
        last = self._layout_wire
        if key is not None and last is not None and key == last[0]:
            wire, indices = last[1]
        else:
            wire, indices = project(request, nodes)
            self._layout_wire = None if key is None else (key, (wire, indices))
        try:
            with self._lock:
                build_id = self._connect().build_id
        except (OSError, ProtocolError, DaemonError) as e:
            _layout_failed(e)
        return layout.LayoutQuery(indices, layout.encode(indices), wire, protocol.protocol_id(), build_id)

    def layout_boxes(self, request):
        """The solved boxes of the static wire produced by _prepare_layout."""
        from palladion.client import BuildMismatch, layout, protocol
        from palladion.ir.diagnostics import registry
        from palladion.layout.measure import LayoutResult

        try:
            with self._lock:
                client = self._connect()
                if (client.build_id, protocol.protocol_id()) != (request.build_id, request.protocol_id):
                    raise BuildMismatch("the layout provider changed during measurement; rebuild the scene "
                                        "with one matching client and daemon")
                kept, name = self._measured, None
                if kept is not None:
                    name = "layout", request.protocol_id, hashlib.blake2b(
                        hashlib.blake2b(request.payload).digest() + request.wire, digest_size=32).digest()
                    if (known := kept.open(request.build_id).get(name)) is not None:
                        return LayoutResult(known[0], dict(known[1]))
                # The daemon ends a typesetting call after 60 s and says what it was setting: this
                # is for a hang elsewhere, so it comes later.
                files.hand(client, request.wire)
                reply = client.call("layout_boxes", request.payload, (request.wire,), deadline=150)
            boxes, inks, errors = layout.decode(reply.payload, request.nodes)
        except (OSError, ProtocolError, DaemonError) as e:
            _layout_failed(e)
        if errors:
            d = errors[0]
            if d["code"] not in registry():
                _layout_failed(DaemonError(f"unknown layout diagnostic {d['code']}: {d['message']}"))
            site = (d["file"], d["line"]) if d.get("file") and d.get("line") else call_site()
            raise DiagnosticError(d["code"], d["message"], *site)
        if name is not None:
            kept.put(name, (tuple(boxes), tuple(inks.items())))
        return LayoutResult(tuple(boxes), inks)

    def structure(self, request):
        """A request's Structure (C3 AD9), an equation's or a text's, converted on V6's side
        of the seam (`palladion.glyphs.structure.from_measure`). A text is set on one line,
        as the build sets a text no layout width reaches."""
        kept, name = self._kept(request, True)
        if name is not None and (plain := kept.get(name)) is not None:
            items, syntax = marshal.loads(plain)
            return Structure(tuple([Item(*i) for i in items]), tuple([SyntaxNode(*n) for n in syntax]))
        answer = from_measure(self._measure(request, structure=True).structure)
        if name is not None:
            kept.put(name, marshal.dumps((
                [(i.source, i.node, i.ink, i.origin, i.rule, i.glyph, i.font, i.shape, i.rectangle, i.line)
                 for i in answer.items],
                [(n.parent, n.start, n.end, n.kind) for n in answer.syntax])))
        return answer

    def _measure(self, request, structure: bool = False):
        if request.kind in ("math", "tex") and request.engine != "typst":
            raise DiagnosticError("TYPESET_INVALID", f'engine="{request.engine}" is not built in Phase 1\'s '
                                  "foundation, so the build refuses it; use the default engine", *call_site())
        [m] = self._send(request, [measure_item(request, structure)])
        return self._checked(request, m)

    @staticmethod
    def _checked(request, m):
        if not m.ok:
            from palladion.tex.source import as_written

            raise DiagnosticError(CODES.get(m.status, "TYPESET_INVALID"),
                                  f"{request.kind} {as_written(request.source)!r}: {m.message}", *call_site())
        return m

    def _send(self, request, items):
        def ask(client):
            files.hand(client, "".join(getattr(i, "font", None) or "" for i in items).encode())
            return client.measure(items)

        return self._through(request, ask)

    def _open(self, request):
        return self._through(request, lambda client: self._measured.open(client.build_id))

    def _through(self, request, ask):
        return self._call(ask, f"measuring {request.kind} {request.source!r}")

    def _call(self, ask, what):
        try:
            with self._lock:
                return ask(self._connect())
        except (OSError, ProtocolError) as e:  # the daemon could not be started or reached, or its reply not read
            raise DaemonError(f"{what} through the daemon failed: {e}") from e

    def _vector(self, name, args, options):
        try:
            return self._call(lambda client: getattr(client, name)(*args, **options), name)
        except JobFailed as e:
            raise VectorRefused(e.message) from None

    @property
    def build_id(self) -> str:
        with self._lock:
            return self._connect().build_id

    def _side_by_side(self, ask, of):
        """Over connections of their own: the daemon does as many such jobs at once as its machine has processors for."""
        if (several := min(len(of), _AT_ONCE)) < 2:
            return super()._side_by_side(ask, of)
        with self._lock:
            c = self._connect()
        free, clients = queue.SimpleQueue(), [Client(roots=c.roots, daemon=c.daemon, socket=c.socket, daemon_args=c.daemon_args,
                                                     report=c.report, no_edit=c.no_edit) for _ in range(several)]

        def one(x):
            provider = free.get()
            try:
                return ask(provider, x)
            finally:
                free.put(provider)

        for client in clients:
            free.put(DaemonMeasure(client.connect))
        try:
            with ThreadPoolExecutor(several) as pool:
                return list(pool.map(one, of))
        finally:
            for client in clients:
                client.close()


_AT_ONCE = 8  # palladiond's most (job_queue.cpp processors_here)


class _GridIndex(NamedTuple):
    chunks: list
    chunk_of: dict
    replies: dict


def _wire_key(r):
    """`r` as a request of exact built-in types the client encodes as they are, or None:
    a malformed, unsupported, external or oversized request (or one only equal to such a
    request, as 400.0 is to 400) is measured on its own. `measure_item` reads only these
    fields, so the key is what is asked."""
    if type(r) is not TypesetRequest:
        return None
    strings = (r.kind, r.source, r.engine, r.font_family, r.environment)
    if not all(type(v) is str for v in strings) or type(r.weight) is not int or type(r.italic) is not bool:
        return None
    if type(r.markers) is not tuple or not all(type(m) is int and 0 <= m < 2**32 for m in r.markers):
        return None
    if r.engine != "typst" or r.kind not in ("math", "text", "tex") or not 0 <= r.weight < 2**16:
        return None
    try:
        size = sum(len(v.encode()) for v in strings) + 4 * len(r.markers)
    except UnicodeEncodeError:
        return None
    return r if size <= 4096 else None


__all__ = ["DaemonMeasure"]
