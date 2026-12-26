"""What runs on a machine with a card, for the models that we run ourselves (``adapters.open_models`` is the calling side).

The files here are sent there as they are, under the hash of all of them, and run by themselves: ``jobs.py`` and what it
imports need Python 3.10 and nothing else, ``rig.py`` and ``bones.py`` run in the environment that ``setup.py`` makes.
So nothing here imports the package, and the calling side imports only ``weights``.
"""

from __future__ import annotations

import hashlib
import io
import tarfile
from pathlib import Path


def bundle() -> tuple[str, bytes]:
    """The files that are sent, as a tar, and the hash they lie under there."""
    folder = Path(__file__).resolve().parent
    digest, out = hashlib.sha256(), io.BytesIO()
    with tarfile.open(fileobj=out, mode="w") as tar:
        for p in sorted(folder.iterdir()):
            if p.suffix not in (".py", ".txt") or p.name == "__init__.py":
                continue
            data, info = p.read_bytes(), tarfile.TarInfo(p.name)
            digest.update(f"{p.name} {len(data)}\n".encode() + data)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    return digest.hexdigest()[:16], out.getvalue()
