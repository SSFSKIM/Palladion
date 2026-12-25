"""What a scene's runs asked the typesetter, kept under the cache root for its next run.

An edit leaves nearly every text, equation and layout of a scene as it was, and each one's size takes a
round trip to the daemon, a few tenths of a millisecond, a layout's some milliseconds. The daemon's
answer follows from the request and the daemon's build alone (its fonts are its own, and a request
names an author's by the digest of its bytes), and it
already keeps answers by content; this keeps them on this side too, one file for each script.

An answer is given back only for the same request, the same daemon build and the same SDK code
that made it of the daemon's reply (`_code`). A file that cannot be read, or that is not whole, is
no file; one that cannot be written is not missed.
"""

from __future__ import annotations

import functools
import hashlib
import marshal
import os
import sys
from pathlib import Path

MOST = 4096  # answers a file keeps; with more, those the last run asked for


@functools.cache
def _code() -> bytes:
    """A digest of the Python between the daemon's reply and an answer, and of what a layout's wire is written by, which
    its answer isn't named by (`layout.projection.inputs_name`)."""
    from palladion.client import client, layout, wire_fb
    from palladion.core import nodes, properties, scene
    from palladion.glyphs import structure
    from palladion.layout import projection

    from . import measure

    h = hashlib.blake2b(digest_size=16)
    for module in (wire_fb, client, layout, structure, projection, scene, nodes, properties, measure, sys.modules[__name__]):
        file = module.__file__
        h.update(hashlib.blake2b(Path(file).read_bytes()).digest())
    return h.digest()


class Measured:
    """One script's answers: `get(key)` and `put(key, value)` once `open` has named the daemon's
    build. Keys and values are plain tuples, strings, bytes and numbers."""

    def __init__(self, script: Path, cache: Path):
        name = f"{sys.version}\0{Path(script).resolve()}"  # marshal's format is a Python version's own
        self.path = cache / "measured" / hashlib.blake2b(os.fsencode(name), digest_size=16).hexdigest()
        self.build = None  # the daemon's
        self.kept, self.asked = {}, {}
        self.new = False  # whether an answer is not in the file

    def open(self, build: str) -> Measured:
        if build != self.build:
            self.build, self.kept, self.asked, self.new = build, self._read(build), {}, False
        return self

    def _read(self, build: str) -> dict:
        try:
            data = self.path.read_bytes()
            if data[:32] != hashlib.blake2b(data[32:], digest_size=32).digest():
                return {}
            *of, kept = marshal.loads(data[32:])
        except (OSError, ValueError, EOFError, TypeError):
            return {}
        return kept if of == [build, _code()] else {}

    def get(self, key: tuple):
        value = self.asked.get(key)
        if value is None:
            value = self.kept.get(key)
            if value is not None:
                self.asked[key] = value
        return value

    def put(self, key: tuple, value) -> None:
        self.asked[key] = value
        self.new = True

    def save(self) -> None:
        """Writes the file if this run was given an answer it does not hold."""
        if not self.new:
            return
        kept = self.kept | self.asked
        data = marshal.dumps((self.build, _code(), kept if len(kept) <= MOST else self.asked))
        temporary = self.path.with_name(f"{self.path.name}.{os.getpid()}")
        try:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            temporary.write_bytes(hashlib.blake2b(data, digest_size=32).digest() + data)
            os.replace(temporary, self.path)
        except OSError:
            return
        self.kept, self.new = kept, False


__all__ = ["Measured"]
