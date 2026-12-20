"""Coordinator only: one guarded Linux CPU, nice18, short private TMPDIR.
Set PLD_CUT_EXPORT to a new private directory; run under tools/env python3 -Bu.
--verify rechecks the same-directory binding before independent consumption.
No 3D input or reference edges in the sender. Adapted from ink_regions.py.
"""
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import resource
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

ROOT = Path(os.environ["PALLADION_ROOT"]).resolve()
BUILD = ROOT / "build/release"
IR = BUILD / "cpp/ir/pld-ir"
CPU = BUILD / "bin/pq-beam-revision"
DAEMON = BUILD / "bin/palladiond"
SCRIPT = ROOT / "perf/c11/library/illustration/scene.py"
SOURCE = "629979eacb15f94907436908cf945f162c5805d4727d661991133f04396b7dff"
A, B, STEPS = 200, 202, 8
EXPORT = Path(os.environ["PLD_CUT_EXPORT"])
FILES = ("COLD", "PATCH", "FRESH")
BIND = "BEAM-BINDING.json"
SETTINGS = [200, 201, 8, 1920, 1080, 128, 15485863, "Hybrid64", "ChangesOnly"]


def need(ok, why):
    if not ok:
        raise ValueError(why)


def digest(path):
    h = sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def build(root, script, name):
    out = root/name
    sp.run([sys.executable, "-B", script, "--build", "--no-cache", "--out", out],
           cwd=ROOT, check=True, timeout=90, stdout=sys.stderr)
    report = json.loads((out/"report.json").read_bytes())
    job, = report["jobs"]
    need(report["status"] == 0 and job["job"] == "build" and job["ok"] is True and
         job["frames"] == 360 and job["rate"] == [60, 1], "not the illustration timeline")
    pkg = out/"scene.pldn"
    identity = json.loads(sp.check_output([IR, "verify", pkg], timeout=30))["package_hash"]
    need(identity == job["package_hash"], "build vs verify")
    recipe = [IR, "keys", pkg, "--frames", f"{A}:{B}", "--steps", str(STEPS)]
    rows = [json.loads(line) for line in sp.check_output(recipe, timeout=30).splitlines()]
    need([r["frame"] for r in rows] == list(range(A, B)), "wrong order")
    keys = [r["frame_key"] for r in rows]
    need(len(set(keys)) == B-A, "need a moving flight")
    pin = (identity, digest(pkg), keys)
    print(name, "package", identity, "file_SHA256", pin[1], "keys", *keys)
    return pkg, pin



def fingerprint(path):
    need(path.is_file() and not path.is_symlink(), "expected regular file")
    s = path.stat()
    need(s.st_nlink == 1 and s.st_size > 0, "empty or aliased handoff")
    return [s.st_size, digest(path)]


def check(names, expected):
    for name in names:
        need(fingerprint(EXPORT/name) == expected[name], "changed "+name)


def verify():
    need((EXPORT/BIND).is_file() and not (EXPORT/BIND).is_symlink(), "missing binding")
    meta = json.loads((EXPORT/BIND).read_bytes())
    need(meta["settings"] == SETTINGS and meta["source"] == SOURCE and
         meta["sender"] == digest(CPU) and meta["driver"] == digest(Path(__file__)),
         "wrong producer/settings")
    need(meta["directory"] == [EXPORT.stat().st_dev, EXPORT.stat().st_ino], "different export instance")
    need(set(meta["streams"]) == set(FILES), "handoff incomplete")
    check(FILES, meta["streams"])
    print("BOUND COLD PATCH FRESH", digest(EXPORT/BIND), "manifest_B", (EXPORT/BIND).stat().st_size,
          "stream_recheck_B", sum(pair[0] for pair in meta["streams"].values()))


def main(root):
    need(digest(SCRIPT) == SOURCE, "wrong illustration source")
    src = SCRIPT.read_bytes()
    script = root/"scene.py"
    rt = root/"r"
    rt.mkdir(mode=0o700)
    os.environ.update(PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(root/"cache"),
                      PALLADION_BLOB_ROOT=str(root/"blobs"), PALLADION_DAEMON=str(DAEMON),
                      PALLADION_DAEMON_IDLE_EXIT="60", PALLADION_SELF_CHECK="1", PALLADION_PLD_IR=str(IR),
                      TMPDIR=str(root), PYTHONDONTWRITEBYTECODE="1",
                      OMP_NUM_THREADS="1", MKL_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1")
    sys.path.insert(0, str(ROOT/"python"))
    from palladion.client import Client
    client = Client(daemon=DAEMON)
    need(client.socket.parent == rt, "private runtime required")

    def staged(name, data):
        script.write_bytes(data)
        try:
            return build(root, script, name)
        finally:
            client.stop(wait=30)

    def send(mode, version, old=()):
        pkg, (identity, sha, keys) = version
        need(digest(pkg) == sha, "package changed")
        result = sp.run([CPU, mode, pkg, identity, *keys, *old], cwd=root,
                        text=True, stdout=sp.PIPE, timeout=120)
        print(result.stdout, end="")
        result.check_returncode()
        need([int(p) for p in re.findall(r"^beamPosition=(\d+)", result.stdout, re.M)] == [200, 201],
             "wrong exposure order")
        need("PASS "+mode in result.stdout, "incomplete sender")
        return fingerprint(EXPORT/mode)

    for name in (*FILES, BIND):
        need(not os.path.lexists(EXPORT/name), "refuse existing export "+name)
    # Cold has no edit, diff or selected site list. The support file is
    # private to the run. It is not needed by the downstream receiver.
    original = staged("base", src)
    pins = {"COLD": send("COLD", original)}
    support = fingerprint(root/"support.bin")
    print("sealed COLD", pins, "support", support)
    token = b"APPROACH_LIFT = 35"
    need(src.count(token) == 1, "ambiguous lift")
    moved = src.replace(token, b"APPROACH_LIFT = 105")
    edit = staged("revised", moved)
    need(not set(original[1][2]).intersection(edit[1][2]) and original[1][0] != edit[1][0],
         "not full-key misses")
    need(fingerprint(root/"support.bin") == support, "wrong support")
    pins["PATCH"] = send("PATCH", edit, original[1][2])
    check(("COLD",), pins)
    need(fingerprint(root/"support.bin") == support and not os.path.lexists(EXPORT/"FRESH"),
         "support mutated or reference already exists")
    meta = dict(settings=SETTINGS, directory=[EXPORT.stat().st_dev, EXPORT.stat().st_ino],
                sender=digest(CPU), driver=digest(Path(__file__)), source=SOURCE,
                original=original[1], edit=edit[1], support=support, streams=pins)
    print("SEALED before fresh", json.dumps(meta, sort_keys=True), flush=True)
    # Neither reference package existed when the edited records were chosen.
    ref_old = staged("repeat-original", src)
    ref_edit = staged("repeat-revised", moved)
    need(ref_old[1] == original[1] and ref_edit[1] == edit[1],
         "non-deterministic build, SHA256 or ordered SDK keys")
    pins["FRESH"] = send("FRESH", ref_edit)
    sp.run([CPU, "controls"], cwd=root, timeout=60, check=True)
    with (EXPORT/BIND).open("x") as out:
        json.dump(meta, out, sort_keys=True)
    verify()
    print("beamBacking cold_support_B", support[0], "cold_stream_B", pins["COLD"][0],
          "patch_B", pins["PATCH"][0], "verification_fresh_B", pins["FRESH"][0],
          "separate_outer_stream_and_support_hash_B",
          3*support[0]+3*pins["COLD"][0]+2*pins["PATCH"][0]+2*pins["FRESH"][0],
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(EXPORT.is_absolute() and EXPORT.is_dir() and not EXPORT.is_symlink() and
         EXPORT.resolve() != Path("/tmp"), "private absolute export directory")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    if sys.argv[1:] == ["--verify"]:
        verify()
    else:
        need(not sys.argv[1:], "usage: beam_revision.py [--verify]")
        tmp = Path(os.environ["TMPDIR"])
        need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
        need(all(tool.is_file() for tool in (CPU, DAEMON, IR)), "missing binaries")
        with TemporaryDirectory(prefix="br-", dir=tmp.resolve()) as scratch:
            main(Path(scratch))
