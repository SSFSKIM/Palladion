"""What a measure provider answers beside sizes (C2): the parts of an SVG file, a picture as shapes, and
operations on filled shapes, by the daemon (`palladion.runner.measure.DaemonMeasure`) or by `pld-measure`
(`palladion.glyphs.structure.TypesetToolProvider`), with equal answers.

    from palladion.mobject.typeset import measure_provider
    picture = measure_provider().import_svg(file.read_bytes(), name=str(file), height=3)
    made = measure_provider().shape("difference", [Path(verbs, points), Path(verbs, points)])

`palladion.client.vector` has the types. A failure is raised at the author's line: a DiagnosticError
SVG_UNREADABLE, PICTURE_UNREADABLE or SHAPE_OP_FAILED; ValueError for a request that says nothing that could be done.
"""

from __future__ import annotations

from collections.abc import Sequence
from typing import TYPE_CHECKING

from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError

if TYPE_CHECKING:
    from palladion.client.vector import Path, Shape, SvgPicture


class VectorProvider:
    """`_vector(name, args, options)` calls the function of that name, of a client or of the tool, and
    returns its answer, or raises `VectorRefused` with the message the job failed with."""

    def _vector(self, name: str, args: tuple, options: dict):
        raise NotImplementedError

    def import_svg(self, file: bytes, *, name: str = "the SVG", width: float | None = None,
                   height: float | None = None) -> SvgPicture:
        """`palladion.client.Client.import_svg`; `name` is what a message calls the file."""
        return self._asked("import_svg", f"{name}: ", (file,), {"width": width, "height": height})

    build_id = ""  # of the engine that answers, where it can say: what it gives may then be kept

    def import_svgs(self, files: Sequence[bytes]) -> list[SvgPicture | Exception]:
        """`import_svg` of each, side by side where the provider can; what one of them can't be read for in its place."""
        def one(provider, file):
            try:
                return provider._vector("import_svg", (file,), {"width": None, "height": 1})
            except VectorRefused as e:
                return e

        return self._side_by_side(one, files)

    def _side_by_side(self, ask, of: Sequence) -> list:
        """`ask(a provider, x)` for each x of `of`."""
        return [ask(self, x) for x in of]

    def trace_picture(self, file: bytes, labels: bytes | None = None, *, name: str = "the picture", **how) -> bytes:
        """`palladion.client.Client.trace_picture`; `name` is what a message calls the picture."""
        return self._asked("trace_picture", f"{name}: ", (file, labels), how)

    def shape(self, op: str, paths: Sequence[Path], *, distance: float = 0.0, join: str = "round",
              miter_limit: float = 4.0, radii: float | Sequence[float] = ()) -> Shape:
        """`palladion.client.Client.shape`."""
        return self._asked("shape", "", (op, paths), {"distance": distance, "join": join, "miter_limit": miter_limit,
                                                      "radii": radii})

    def _asked(self, name, about, args, options):
        try:
            return self._vector(name, args, options)
        except VectorRefused as e:
            code, _, why = str(e).partition(": ")
            if code in ("SVG_UNREADABLE", "PICTURE_UNREADABLE", "SHAPE_OP_FAILED"):
                raise DiagnosticError(code, about + why, *call_site()) from None
            raise ValueError(about + why if code == name else str(e)) from None


class VectorRefused(Exception):
    """A job's own refusal, in its words."""


__all__ = ["VectorProvider", "VectorRefused"]
