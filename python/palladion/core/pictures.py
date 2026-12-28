"""A picture's file whose pixels are read when somebody asks for them: a script of a thousand drawings places them all by their
sizes, and the package names the files themselves, which a renderer reads as it draws them (`core/scene.py`)."""

from __future__ import annotations

import threading
from collections.abc import Callable, Collection, Sequence
from pathlib import Path
from typing import NamedTuple, Protocol, Self

import numpy as np

BLOCK = 32  # pixels that are left out of a picture's empty margin at a time


class Look(NamedTuple):
    """What the package has to know of a picture: whether nothing shows through it, and `trimmed` of it."""

    opaque: bool
    box: tuple[int, int, int, int] | None


class File(NamedTuple):
    """The file of a picture, which has its pixels as they are, from so many from the left and the top on."""

    digest: str  # SHA-256, in hex
    data: bytes
    left: int
    top: int
    name: str  # as the script calls it
    path: Path | None  # where it was read, if anywhere


class Given(Protocol):
    """What the pixels of a picture are made from. `read` and `look` do so for several at once."""

    file: File | None

    @staticmethod
    def read(given: Sequence[Self]) -> Sequence[np.ndarray]: ...
    @staticmethod
    def look(given: Sequence[Self]) -> Sequence[Look]: ...
    def part(self, left: int, top: int, right: int, bottom: int) -> Self: ...


class Unread:
    """The pixels of one picture, `shape` high, wide and 4 deep. They are made once and can't be written to."""

    __slots__ = ("shape", "_given", "_look", "_pixels")

    def __init__(self, shape: tuple[int, int, int], given: Given, pixels: np.ndarray | None = None):
        self.shape, self._given, self._look, self._pixels = shape, given, None, pixels

    @property
    def pixels(self) -> np.ndarray:
        if self._pixels is None:
            together([self])
        return self._pixels

    @property
    def look(self) -> Look:
        if self._look is None:
            looked_at([self])
        return self._look

    @property
    def file(self) -> File | None:
        return self._given.file

    def part(self, left: int, top: int, right: int, bottom: int) -> Unread:
        pixels = None if self._pixels is None else _kept(self._pixels[top:bottom, left:right].copy())
        return Unread((bottom - top, right - left, 4), self._given.part(left, top, right, bottom), pixels)


_READING = threading.RLock()  # a copy shares its original's, and any thread may ask for either


def together(pictures: Sequence[Unread]) -> None:
    """Reads the pixels of those whose aren't read yet."""
    with _READING:
        for p, pixels in _made("read", [p for p in pictures if p._pixels is None]):
            p._pixels = _kept(np.ascontiguousarray(pixels))


def looked_at(pictures: Sequence[Unread], *, read: Collection[Unread] = ()) -> None:
    """Looks at those that nobody looked at yet. The pixels of those in `read` are read for it, and stay; of others none do."""
    with _READING:
        new = [p for p in pictures if p._look is None]
        together(read)
        for p in new:
            if p._pixels is not None:
                p._look = look(p._pixels)
        for p, seen in _made("look", [p for p in new if p._look is None]):
            p._look = seen


def _made(what: str, pictures: list[Unread]):
    """Each of them once with what its kind of `Given` makes for all of that kind."""
    by: dict[Callable, dict[int, Unread]] = {}
    for p in pictures:
        by.setdefault(getattr(type(p._given), what), {})[id(p)] = p
    for make, some in by.items():
        yield from zip(some.values(), make([p._given for p in some.values()]), strict=True)


def _kept(pixels: np.ndarray) -> np.ndarray:
    pixels.flags.writeable = False
    return pixels


def look(pixels: np.ndarray) -> Look:
    alpha = pixels[:, :, 3]
    return Look(True, None) if alpha.min() == 255 else Look(False, trimmed(alpha))


def trimmed(alpha: np.ndarray) -> tuple[int, int, int, int] | None:
    """The part of a picture beyond which it is empty: its left, top, right and bottom. Some of the margin stays, so that its edges are empty in the
    small sizes too that are drawn of it, and whole blocks of pixels go, for those are means of such blocks. One pixel of what shows nothing, and None
    where it is the whole picture."""
    shows = alpha > 0
    if not shows.any():
        return (0, 0, 1, 1) if alpha.size > 1 else None
    box = []
    for axis in (1, 0):
        n, at = shows.shape[axis], np.flatnonzero(shows.any(1 - axis))
        room = max(shows.shape) // BLOCK + 2
        box.append((max(at[0] - room, 0) // BLOCK * BLOCK, min(-(-(at[-1] + 1 + room) // BLOCK) * BLOCK, n)))
    (left, right), (top, bottom) = box
    return None if (right - left, bottom - top) == shows.shape[::-1] else (int(left), int(top), int(right), int(bottom))
