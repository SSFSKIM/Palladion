"""`measure` without the daemon (C1 K3.i): the typesetting tool's provider asks `pld-measure`
(cpp/daemon/core/src/pld_measure.cpp), which answers a measure request with the job's own
code and no cache: the same library call, the same structure, and each item's shape
signature and rectangle flag from the one function that writes an item's outline for the
build. The request is this client's `encode_measure`; the reply is decoded by its
`decode_measure`, so a measurement here is what `Client.measure` returns for the same items.

The tool also gives what the reply does not carry: each structured item's glyph id and font
(the library's outline table), None for a shape or a glyph assembly.
"""

from __future__ import annotations

import json
import os
import struct
import subprocess
from collections.abc import Sequence
from pathlib import Path
from typing import TYPE_CHECKING, NamedTuple

from .client import REPO, Math, Measurement, TexParagraph, Text, decode_measure, encode_measure
from .protocol import ProtocolError

if TYPE_CHECKING:
    from . import vector

TOOL_ENV = "PALLADION_TYPESET_TOOL"

Face = tuple[int | None, str | None]


class ToolError(RuntimeError):
    """pld-measure failed: what the daemon's `measure` would fail the job with."""


class Measured(NamedTuple):
    """One item's answer: its measurement, as the daemon's `measure` gives it; the faces of its
    structure's items, in order (None when it has no structure); and, when asked, each item's
    outline resource as the build writes it (the bytes its signature hashes) with the item's
    transform (a, b, c, d, e, f), for evidence over a corpus."""

    measurement: Measurement
    faces: list[Face] | None
    outlines: list[tuple[bytes, tuple[float, ...]]] | None = None


def default_tool() -> Path:
    """$PALLADION_TYPESET_TOOL, else the release build's pld-measure in this source tree."""
    env = os.environ.get(TOOL_ENV)
    return Path(env) if env else REPO / "build" / "release" / "bin" / "pld-measure"


def measure(items: Sequence[Math | Text | TexParagraph], exe: str | os.PathLike | None = None, *,
            outlines: bool = False) -> list[Measured]:
    """Each item's answer (`Measured`). Raises ToolError when the tool fails (the job's own
    refusals: the library refusing the batch, a structure it refuses, a structured reply past
    what one daemon message can carry), naming what it said; ProtocolError when its output is
    not a reply to `items`."""
    argv = [os.fspath(exe or default_tool())] + (["--outlines"] if outlines else [])
    if any("sha256:" in (getattr(i, "font", None) or "") for i in items):  # an author's font file, from the default store
        from palladion_materializer.blobstore import blob_root

        argv += ["--blobs", os.fspath(blob_root(None))]
    run = subprocess.run(argv, input=encode_measure(items), capture_output=True)
    if run.returncode != 0:
        said = run.stderr.decode(errors="replace").strip()[:4000]
        raise ToolError(f"{argv[0]} exited with status {run.returncode}: {said or 'nothing on stderr'} (the tool "
                        f"is pld-measure; ${TOOL_ENV} names it)")
    out = run.stdout
    if len(out) < 4:
        raise ProtocolError("pld-measure wrote no reply")
    (size,) = struct.unpack_from("<I", out)
    if len(out) < 4 + size:
        raise ProtocolError(f"pld-measure's reply is {len(out) - 4} bytes of {size}")
    measured = decode_measure(out[4:4 + size])
    try:
        side = json.loads(out[4 + size:])
        faces = side["faces"]
        shapes = side["outlines"] if outlines else [None] * len(faces)
    except (ValueError, KeyError, TypeError) as e:
        raise ProtocolError(f"pld-measure's side line is not its JSON: {e}") from None
    if not (len(measured) == len(faces) == len(shapes) == len(items)):
        raise ProtocolError(f"pld-measure answered {len(measured)} results and {len(faces)} faces for {len(items)} items")
    answer = []
    for m, f, o in zip(measured, faces, shapes):
        n = len(m.structure.items) if m.structure is not None else None
        if (f is None) != (n is None) or (f is not None and len(f) != n) or (outlines and (o is None) != (f is None)) \
                or (o is not None and len(o) != n):
            raise ProtocolError("pld-measure's side line does not match its structures")
        answer.append(Measured(m, None if f is None else [(g, font) for g, font in f],
                               None if o is None else [(bytes.fromhex(h), tuple(t)) for h, t in o]))
    return answer


def _job(name: str, payload: bytes, resources: Sequence[bytes], exe: str | os.PathLike | None) -> list[bytes]:
    """The resources of a job's reply."""
    argv = [os.fspath(exe or default_tool()), "--job", name]
    head = struct.pack(f"<II{len(resources)}Q", len(payload), len(resources), *map(len, resources))
    run = subprocess.run(argv, input=b"".join((head, payload, *resources)), capture_output=True)
    if run.returncode != 0:
        said = run.stderr.decode(errors="replace").strip()
        raise ToolError(said.splitlines()[-1] if said else f"{argv[0]} exited with status {run.returncode}")
    out = memoryview(run.stdout)
    try:
        size, count = struct.unpack_from("<II", out)
        sizes = struct.unpack_from(f"<{count}Q", out, 8)
    except struct.error as e:
        raise ProtocolError(f"pld-measure's reply to {name} is cut short: {e}") from None
    at = 8 + 8 * count + size
    if at + sum(sizes) != len(out):
        raise ProtocolError(f"pld-measure's reply to {name} is {len(out)} bytes of {at + sum(sizes)}")
    parts = []
    for n in sizes:
        parts.append(bytes(out[at:at + n]))
        at += n
    return parts


def import_svg(file: bytes, *, width: float | None = None, height: float | None = None,
               exe: str | os.PathLike | None = None) -> vector.SvgPicture:
    """`Client.import_svg` without the daemon; ToolError with the message its JobFailed has."""
    from . import vector

    return vector.decode_import(_job("import_svg", vector.encode_import(width, height), (file,), exe))


def trace_picture(file: bytes, labels: bytes | None = None, *, exe: str | os.PathLike | None = None, **how) -> bytes:
    """`Client.trace_picture` without the daemon; ToolError with the message its JobFailed has."""
    from . import vector

    return vector.decode_trace(_job("trace_picture", vector.encode_trace(**how), (file,) if labels is None else (file, labels), exe))


def shape(op: str, paths: Sequence[vector.Path], *, distance: float = 0.0, join: str = "round",
          miter_limit: float = 4.0, radii: float | Sequence[float] = (),
          exe: str | os.PathLike | None = None) -> vector.Shape:
    """`Client.shape` without the daemon; ToolError with the message its JobFailed has."""
    from . import vector

    payload = vector.encode_shape(op, paths, distance=distance, join=join, miter_limit=miter_limit, radii=radii)
    return vector.decode_shape(_job("shape", payload, (), exe))


__all__ = ["TOOL_ENV", "Face", "Measured", "ToolError", "default_tool", "import_svg", "measure", "shape", "trace_picture"]
