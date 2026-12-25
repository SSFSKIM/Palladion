"""palladion.water: the sea, a lake, a harbour, a canal (C5, `docs/doperpowers/specs/2026-12-25-water.md`)."""

import sys as _sys

from palladion.timeline import whole as _whole

from .riding import settle
from .sea import Sea, begin, done, place

__all__ = ["Sea"]
if (_here := _sys.modules[__name__]) not in _whole.MAKERS:
    _whole.MAKERS.append(_here)
