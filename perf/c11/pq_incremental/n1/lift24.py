"""Rebuild the frozen illustration and its trajectory revision in isolation.

The old eight-left keys identify the edit, not the nested colour schedules.
The receiver and render checks run in pq-lift24; no daemon renders a frame.
"""
import os
from pathlib import Path
import resource
import subprocess as sp
import sys
from tempfile import TemporaryDirectory
import time

import holdout as sdk

sys.path.insert(0, str(sdk.ROOT / "cpp/media/tests/delivery"))
from ink_regions import SCRIPT, SOURCE, build, digest, need

DRIVER = sdk.BUILD / "bin/pq-lift24"

# Same inputs as the original geometry-rows proof on this schema.
PACKAGES = (
    "9ae07be58cc0fe0d56a1facb8bf3d2e0bacda3b50f440431644984c40d0560bd",
    "cd8c7c69c4126e1d7ed02a8dff3f1a4c6006c6745cece55105aea6bcf99190b3",
    "230a26bd6e6e02952c8654b2ab65d34f57a20f367a08b5f73303fef3f8068035",
)


def run(root):
    end = time.monotonic() + 580
    rt = root / "r"
    rt.mkdir(mode=0o700)
    os.environ.update(PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(root / "cache"),
                      PALLADION_BLOB_ROOT=str(root / "blobs"), PALLADION_DAEMON=str(sdk.DAEMON),
                      PALLADION_DAEMON_IDLE_EXIT="60", PALLADION_SELF_CHECK="1",
                      PALLADION_PLD_IR=str(sdk.IR), TMPDIR=str(root), PYTHONDONTWRITEBYTECODE="1",
                      OPENBLAS_NUM_THREADS="1", OMP_NUM_THREADS="1", MKL_NUM_THREADS="1")
    sys.path.insert(0, str(sdk.ROOT / "python"))
    from palladion.client import Client
    client = Client(daemon=sdk.DAEMON)
    need(client.socket.parent == rt, "shared runtime")
    src = SCRIPT.read_bytes()
    lift = b"APPROACH_LIFT = 35"
    need(digest(SCRIPT) == SOURCE and src.count(lift) == 1, "unexpected original")
    script = root / "scene.py"
    versions = []
    sources = [("base", src), ("lift", src.replace(lift, b"APPROACH_LIFT = 105"))]
    if sys.argv[1:] in (["--chain"], ["--window"], ["--park"], ["--fold"]):
        sources.append(("second", src.replace(lift, b"APPROACH_LIFT = 70")))
    for name, data in sources:
        script.write_bytes(data)
        try:
            versions.append(build(root, script, name))
        finally:
            client.stop(wait=30)
    need(tuple(pin[0] for _, pin in versions) == PACKAGES[:len(sources)], "wrong trajectory packages")
    for (_, before), (_, after) in zip(versions, versions[1:]):
        need(not set(before[2]).intersection(after[2]), "expected changed keys")
    args = [DRIVER]
    for pkg, (identity, sha, _) in versions:
        need(digest(pkg) == sha, "mutated input")
        args.extend([pkg, identity])
    scope = sys.argv[1][2:] if sys.argv[1:] in (["--window"], ["--park"], ["--fold"]) else "200"
    print("liftSDK source", SOURCE, "driver", digest(DRIVER), "scope", scope, flush=True)
    remaining = end - time.monotonic()
    need(remaining > 0, "SDK deadline exceeded")
    sp.run([*args, scope], cwd=root, check=True, timeout=remaining)
    print("PASS liftSDK children_peak_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(sys.argv[1:] in ([], ["--chain"], ["--window"], ["--park"], ["--fold"]) and sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU, nice 18")
    limit = resource.getrlimit(resource.RLIMIT_AS)[0]
    need(0 < limit <= 1 << 30, "expected 1 GiB AS ceiling")
    tmp = Path(os.environ["TMPDIR"])
    need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
    need(all(p.is_file() for p in (sdk.DAEMON, sdk.IR, DRIVER)), "missing binaries")
    with TemporaryDirectory(prefix="lt-", dir=tmp.resolve()) as scratch:
        run(Path(scratch))
