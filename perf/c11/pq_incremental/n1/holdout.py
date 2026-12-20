"""One frozen SDK pair per isolated CPU job. Run with tools/env python3 -Bu."""
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import resource
import subprocess as sp
import sys
from tempfile import TemporaryDirectory
import time

ROOT = Path(os.environ["PALLADION_ROOT"]).resolve()
BUILD = ROOT / "build/release"
IR = BUILD / "cpp/ir/pld-ir"
DRIVER = BUILD / "bin/pq-holdout"
DAEMON = BUILD / "bin/palladiond"

# Authored source SHA256, duration, fps and predeclared first frames.
SHOTS = {
    "illustration": ("629979eacb15f94907436908cf945f162c5805d4727d661991133f04396b7dff", 360, 60, (116, 11)),
    "linearity": ("9f20ed2b2a493c13228e671931429ce49db21e827e320af9e15add3acfe192ad", 2394, 30, (522,)),
    "standing_wave": ("d8c107b168f06b0229fb8238c6b6623f71a0746b5daf7978199a5bac09a17701", 1518, 30, (158, 640)),
}


def need(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    h = sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def run(root, shot, first):
    deadline = time.monotonic() + 580

    def remaining():
        budget = deadline - time.monotonic()
        need(budget > 0, "pair budget exhausted")
        return budget

    source, duration, fps, _ = SHOTS[shot]
    scene = root / "scene.py"
    scene.write_bytes((ROOT / "perf/c11/library" / shot / "scene.py").read_bytes())
    need(digest(scene) == source, "SDK source changed")
    rt = root / "r"
    rt.mkdir(mode=0o700)
    os.environ.update(PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(root / "cache"),
                      PALLADION_BLOB_ROOT=str(root / "blobs"), PALLADION_DAEMON=str(DAEMON),
                      PALLADION_PLD_IR=str(IR), PALLADION_DAEMON_IDLE_EXIT="60",
                      PALLADION_SELF_CHECK="1", TMPDIR=str(root), PYTHONDONTWRITEBYTECODE="1",
                      OMP_NUM_THREADS="1", MKL_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1")
    sys.path.insert(0, str(ROOT / "python"))
    from palladion.client import Client

    client = Client(daemon=DAEMON)
    need(client.socket.parent == rt, "not a private SDK daemon")
    out = root / "build"
    try:
        sp.run([sys.executable, "-B", scene, "--build", "--no-cache", "--out", out],
               check=True, cwd=ROOT, stdout=sys.stderr, timeout=min(180, remaining()))
    finally:
        client.stop(wait=30)

    report = json.loads((out / "report.json").read_bytes())
    job, = report["jobs"]
    need(report["status"] == 0 and job["job"] == "build" and job["ok"] is True and
         job["frames"] == duration and job["rate"] == [fps, 1], "wrong SDK timeline")
    pkg = out / "scene.pldn"
    identity = json.loads(sp.check_output([IR, "verify", pkg], timeout=remaining()))["package_hash"]
    need(identity == job["package_hash"], "build/verify disagreement")
    rows = sp.check_output([IR, "keys", pkg, "--frames", f"{first}:{first+2}", "--steps", "8"],
                           timeout=remaining())
    keys = [json.loads(line) for line in rows.splitlines()]
    need([row["frame"] for row in keys] == [first, first+1], "wrong pair")
    left = [row["frame_key"] for row in keys]
    # Equal LEFT keys are legal for a hold. They do not authorize skipping
    # a different schedule, nor even an independent owner comparison.
    need(all(re.fullmatch("[0-9a-f]{64}", h) for h in (identity, *left)), "invalid key")
    print("holdSDK", shot, first, first+1, "fps", fps, "source", source, "package", identity,
          "file_SHA256", digest(pkg), "left_keys", *left, "driver", digest(DRIVER), flush=True)
    sp.run([DRIVER, pkg, identity, str(first), str(duration), str(fps), *left],
           cwd=root, check=True, timeout=remaining())
    print("PASS holdSDK", shot, first, "children_peak_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(len(sys.argv) == 3 and sys.argv[1] in SHOTS, "expected SHOT FIRST")
    name, start = sys.argv[1], int(sys.argv[2])
    need(start in SHOTS[name][3], "not a frozen frame pair")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    limit = resource.getrlimit(resource.RLIMIT_AS)[0]
    need(0 < limit <= 1 << 30, "require a soft address-space limit of at most 1 GiB")
    print("holdLimit AS_B", limit, flush=True)
    tmp = Path(os.environ["TMPDIR"])
    need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR required")
    need(all(f.is_file() for f in (DRIVER, IR, DAEMON)), "missing binaries")
    with TemporaryDirectory(prefix="ho-", dir=tmp.resolve()) as scratch:
        run(Path(scratch), name, start)
