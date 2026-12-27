"""What a sea is worked out to, kept between the runs of a script (`palladion/results`): an edit elsewhere in the scene then has it at
once, and one of the sea works out what follows from it."""

from __future__ import annotations

import functools
import hashlib
from collections.abc import Callable
from pathlib import Path

import numpy as np

from palladion import results


@functools.cache
def _itself() -> bytes:
    """All that decides a result besides what it is asked of: this package's own files, and NumPy's version."""
    said = hashlib.sha256(np.__version__.encode())
    for f in sorted(Path(__file__).parent.glob("*.py")):
        said.update(f.read_bytes())
    return said.digest()


def kept(what: str, said, make: Callable):
    """What `make()` gives, which follows from `said` alone, whose `repr` tells it whole; None of `said` has it made each time."""
    if said is None:
        return make()
    return results.by_content("seas", hashlib.sha256(repr((_itself(), what, said)).encode()).hexdigest(), make)
