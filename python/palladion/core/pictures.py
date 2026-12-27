"""A picture's file whose pixels are read when somebody asks for them: a script of a thousand drawings places them all by their
sizes, and the package reads those that it holds, side by side (`core/scene.py`)."""

from __future__ import annotations

import threading
from collections.abc import Callable, Sequence

import numpy as np


class Unread:
    """The pixels of one picture, `shape` high, wide and 4 deep. `read(given)` makes those of several at once, `given` what
    each of them is made from. They are made once and can't be written to."""

    __slots__ = ("shape", "_given", "_read", "_pixels")

    def __init__(self, shape: tuple[int, int, int], given, read: Callable[[Sequence], Sequence[np.ndarray]]):
        self.shape, self._given, self._read, self._pixels = shape, given, read, None

    @property
    def pixels(self) -> np.ndarray:
        if self._pixels is None:
            together([self])
        return self._pixels


_READING = threading.RLock()  # a copy shares its original's, and any thread may ask for either


def together(pictures: Sequence[Unread]) -> None:
    """Reads those that aren't read yet."""
    with _READING:
        by: dict[Callable, dict[int, Unread]] = {}
        for p in pictures:
            if p._pixels is None:
                by.setdefault(p._read, {})[id(p)] = p
        for read, some in by.items():
            for p, pixels in zip(some.values(), read([p._given for p in some.values()]), strict=True):
                pixels = np.ascontiguousarray(pixels)
                pixels.flags.writeable = False
                p._pixels, p._given = pixels, None


BLOCK = 32  # pixels that are left out of a picture's empty margin at a time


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
