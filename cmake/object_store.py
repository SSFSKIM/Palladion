"""object_store.py <store>: brings the machine's object store (cmake/sccache-launch) under its bound, the entries least
recently used first, and removes what a killed compile left there. The bound is $PALLADION_OBJECT_STORE_GB; a release
build's objects are 0.45 GB (2026-12-25)."""
import contextlib
import os
import sys
import time
from pathlib import Path

store, now = Path(sys.argv[1]), time.time()
(store / "bounded").touch()  # first: the next compiles then leave it alone for a while (sccache-launch)
bound = float(os.environ.get("PALLADION_OBJECT_STORE_GB") or (6 if sys.platform == "darwin" else 25)) * 1e9
entries, total = [], 0
for f in store.glob("??/*"):
    with contextlib.suppress(OSError):
        st = f.stat()
        if f.name.count(".") > 1:  # <key>.<pid>.o, on its way to its name
            if now - st.st_mtime > 3600:
                f.unlink()
            continue
        entries.append((st.st_mtime, st.st_size, f))
        total += st.st_size
if total > bound:
    for _, size, f in sorted(entries, key=lambda e: e[0]):
        with contextlib.suppress(OSError):
            f.unlink()
            total -= size
        if total <= 0.9 * bound:
            break
