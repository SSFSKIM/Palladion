"""Private CPU discriminator; no daemon render, cache, device, sink or production format.

Linux release at the trial pin, one pinned CPU under the guest memory/600 s
guard, nice 18, short absolute private TMPDIR:
  tools/env ninja -C build/release -j1 pq-ink-regions palladiond
  tools/env python3 -Bu cpp/media/tests/delivery/ink_regions.py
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
CPU = BUILD / "bin/pq-ink-regions"
DAEMON = BUILD / "bin/palladiond"
SCRIPT = ROOT / "perf/c11/library/illustration/scene.py"
SOURCE = "629979eacb15f94907436908cf945f162c5805d4727d661991133f04396b7dff"
A, B, STEPS = 198, 202, 8
RAW = (B-A)*1920*1080*4
REGION = 128*120*4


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

    def run(mode, version, decline=False):
        pkg, (identity, file_sha, keys) = version
        need(digest(pkg) == file_sha, "package changed")
        result = sp.run([CPU, mode, pkg, identity, *keys], cwd=root, timeout=120,
                        stdout=sp.PIPE, text=True)
        out = result.stdout
        print(out, end="")
        if decline:
            need(result.returncode == 3 and "DECLINE geometry position=198" in out and
                 "position=198 key=" not in out and not (root/"next.idx").exists() and
                 not (root/"next.tiles").exists(), "geometry edit was not refused before output")
            return
        result.check_returncode()
        need(len(re.findall(r"^position=", out, re.M)) == B-A, "missing frame")
        return out

    def field(out, line, key):
        return int(re.search(rf"^{line} .*?\b{key}=(\d+)", out, re.M)[1])

    # No edited source or package has been staged at cold admission.
    original = staged("candidate-original", src)
    cold = run("cold", original)
    need(not (root/"ink.programs").exists() and not (root/"ink.idx").exists() and
         field(cold, "cold", "marked_commands") == 0 and field(cold, "cold", "cells") == 0,
         "premarked a target")
    base = ("old.idx", "old.tiles", "rgb.idx", "rgb.words")
    promotion = ("edit.idx", "edit.tiles", "ink.idx", "ink.programs")
    replay = ("next.idx", "next.tiles")
    files = base + promotion + replay
    seal = {name: digest(root/name) for name in base}
    orange = b'"FF692D"'
    need(src.count(orange) == 1, "ambiguous butterfly palette edit")
    first_src = src.replace(orange, b'"00CED1"')
    first = staged("candidate-first", first_src)
    promote = run("promote", first)
    seal.update({name: digest(root/name) for name in promotion})

    second_src = src.replace(orange, b'"B927D6"')
    lift = b"APPROACH_LIFT = 35"
    need(second_src.count(lift) == 1, "missing lift control")
    moved = staged("candidate-moved", second_src.replace(lift, b"APPROACH_LIFT = 75"))
    run("repair", moved, decline=True)
    second = staged("candidate-second", second_src)
    versions = (original, first, second)
    need(len({k for v in (*versions, moved) for k in v[1][2]}) == 4*(B-A), "not full-key misses")
    repair = run("repair", second)
    seal.update({name: digest(root/name) for name in replay})
    sizes = {name: (root/name).stat().st_size for name in files}

    def backing(names):
        return sum(sizes[name] for name in names)

    need(field(cold, "cold", "gate_rows") == (B-A)*270 and
         field(promote, "promote", "gate_rows") == (B-A)*270 and
         field(promote, "promote", "marked_commands") > 0, "no rolling discovery")
    need(all(field(repair, "repair", key) == 0 for key in
             ("draws", "expanded_B", "resource_fetch_B", "strip_B", "gate_rows", "marked_commands")),
         "replay rebuilt geometry")
    need("REFUSED stale program" in repair and
         field(promote, "promote-bank", "input_B") == field(repair, "repair-bank", "decode_B") and
         field(promote, "promote", "cells") == field(repair, "repair", "cells"), "bank not reused")
    for mode, out, created in (("cold", cold, base), ("promote", promote, promotion),
                               ("repair", repair, replay)):
        reads = 0
        if mode != "cold":
            old = field(out, mode, "old_payload_read_B")
            reads = old + backing(("old.idx", "rgb.idx", "rgb.words"))
            if mode == "repair":
                reads += backing(("ink.idx", "ink.programs"))
            inputs = field(out, mode, "input_B")
            need(old == field(out, mode, "superseded_payload_B") and
                 field(out, mode, "decode_B") == inputs and 0 < inputs < RAW and inputs % REGION == 0 and
                 0 < field(out, mode, "resolved_pixel_poses") < inputs//4*STEPS, "not selective repair")
        need(field(out, mode, "total_read_B") == reads and
             field(out, mode, "total_written_B") == backing(created), "unpriced extent")
    print("SEALED before independent rebuild", seal, "backing_B", sizes)
    whole = []
    for mode, prefix, candidate, data in zip(("check-original", "check-edit", "check-next"),
                                             ("old", "edit", "next"), versions, (src, first_src, second_src)):
        reference = staged("reference-"+prefix, data)
        need(reference[1] == candidate[1], "non-deterministic package bytes or ordered keys")
        verify = run(mode, reference)
        if prefix != "old":
            need("REFUSED stale tile" in verify, "invalid control")
        whole.append(backing_files(root, prefix))
    need(all(digest(root/name) == h for name, h in seal.items()), "mutated backing")
    print("BACKING original/promote/replay/combined_B", backing(base), backing(promotion),
          backing(replay), backing(files), "whole", *whole, sum(whole), "inc_indices_obsolete_retained")
    print("TRADE RGB_B", backing(("rgb.idx", "rgb.words")), "promotion_program_B",
          backing(("ink.idx", "ink.programs")), "two_version_advantage_B",
          sum(whole[:2])-backing(base+promotion), "three_version_advantage_B", sum(whole)-backing(files),
          "verification_seal_reads_B", 2*backing(files))
    print("PASS three versions, four exact ordered RGBA pictures each; geometry refused;",
          "still_owed_per_stock_export", B-A, "RGBA_B", RAW,
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


def backing_files(root, prefix):
    return sum((root/(prefix+".whole"+suffix)).stat().st_size for suffix in ("", ".idx"))


if __name__ == "__main__":
    tmp = Path(os.environ["TMPDIR"])
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "need one pinned CPU and nice 18")
    need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "short private TMPDIR")
    need(all(tool.is_file() for tool in (CPU, DAEMON, IR)), "missing warm binaries")
    with TemporaryDirectory(prefix="ir-", dir=tmp.resolve()) as scratch:
        main(Path(scratch))
