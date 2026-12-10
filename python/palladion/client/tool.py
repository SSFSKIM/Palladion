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
from typing import NamedTuple

from .client import REPO, Math, Measurement, Text, decode_measure, encode_measure
from .protocol import ProtocolError

TOOL_ENV = "PALLADION_TYPESET_TOOL"

Face = tuple[int | None, str | None]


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


def measure(items: Sequence[Math | Text], exe: str | os.PathLike | None = None, *,
            outlines: bool = False) -> list[Measured]:
    """Each item's answer (`Measured`). Raises ProtocolError when the tool's output is not a
    reply to `items`, and subprocess.CalledProcessError when it fails."""
    argv = [os.fspath(exe or default_tool())] + (["--outlines"] if outlines else [])
    out = subprocess.run(argv, input=encode_measure(items), capture_output=True, check=True).stdout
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


__all__ = ["TOOL_ENV", "Face", "Measured", "default_tool", "measure"]
