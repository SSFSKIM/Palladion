"""What two drawings laid on each other gave, kept between runs: in the folder `laid/` beside the SDK's other kept results (`palladion.results`), by what was laid
and by the code that laid it. A file is numbers only and holds its own name: one that is damaged, or something else, is as good as none."""

from __future__ import annotations

import functools
import hashlib
import io
from pathlib import Path

import numpy as np

from palladion import results


@functools.cache
def _code() -> bytes:
    """What this module says: another word in it, and all is laid again."""
    h = hashlib.blake2b(digest_size=20)
    for file in sorted(Path(__file__).parent.glob("*.py")):
        h.update(file.name.encode() + b"\0" + file.read_bytes() + b"\0")
    return h.digest()


def _name(key: bytes) -> str:
    return hashlib.blake2b(_code() + key, digest_size=20).hexdigest()


def read(key: bytes) -> dict[str, np.ndarray] | None:
    """The numbers kept under this key."""
    name = _name(key)
    if (data := results.kept_bytes("laid", name)) is None:
        return None
    try:
        with np.load(io.BytesIO(data), allow_pickle=False) as file:
            found = {n: file[n] for n in file.files}
        return found if str(found.pop("name")) == name else None
    except Exception:  # noqa: BLE001 - whatever is wrong with it
        return None


def write(key: bytes, numbers: dict[str, np.ndarray]) -> None:
    to = io.BytesIO()
    np.savez(to, name=np.array(_name(key)), **numbers)
    results.keep_bytes("laid", _name(key), to.getvalue())
