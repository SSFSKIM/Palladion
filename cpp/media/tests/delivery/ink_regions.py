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
    orange = b'"FF692D"'
    need(src.count(orange) == 1, "ambiguous butterfly palette edit")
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

    def pair(prefix):
        versions = []
        try:
            for role, data in (("original", src), ("edit", src.replace(orange, b'"00CED1"'))):
                script.write_bytes(data)  # only the run's staged copy
                versions.append(build(root, script, prefix+role))
        finally:
            client.stop(wait=30)
        return versions

    def run(mode, version):
        pkg, (identity, file_sha, keys) = version
        need(digest(pkg) == file_sha, "package changed")
        out = sp.check_output([CPU, mode, pkg, identity, *keys], cwd=root, timeout=120, text=True)
        print(out, end="")
        need(len(re.findall(r"^position=", out, re.M)) == B-A, "missing frame")
        return out

    original, edit = pair("candidate-")
    need(original[1][0] != edit[1][0] and not set(original[1][2]).intersection(edit[1][2]),
         "not a persistent full-key miss")
    run("cold", original)
    # The candidate must price all support programs and old colour records it opens.
    idx_pin = digest(root/"old.idx")
    repair = run("repair", edit)
    need(digest(root/"old.idx") == idx_pin, "mutated cold directory")
    files = ("old.idx", "old.tiles", "edit.idx", "edit.tiles", "ink.idx", "ink.programs")
    seal = {name: digest(root/name) for name in files}
    sizes = {name: (root/name).stat().st_size for name in files}

    def field(line, key):
        return int(re.search(rf"^{line} .*?\b{key}=(\d+)", repair, re.M)[1])

    need(all(field("repair", key) == 0 for key in ("draws", "expanded_B", "resource_fetch_B", "strip_B")),
         "repair rebuilt geometry")
    need(field("repair-bank", "selected_read_B") == sizes["ink.programs"] and
         field("repair-bank", "decode_calls") == B-A and "REFUSED stale program" in repair,
         "incomplete program replay or missing crossed-exposure control")
    need(field("repair", "old_payload_read_B") == field("repair", "superseded_payload_B") and
         field("repair", "decode_B") == field("repair", "input_B") and
         0 < field("repair", "resolved_pixel_poses") < field("repair", "input_B")//4*STEPS,
         "not a subregion replay from just the replaced records")
    print("SEALED before independent rebuild", seal, "backing_B", sizes)
    first, second = pair("reference-")
    need(first[1] == original[1] and second[1] == edit[1], "non-deterministic package bytes or ordered keys")
    run("check-original", first)
    verify = run("check-edit", second)
    need("REFUSED stale tile" in verify, "invalid control")
    need(all(digest(root/name) == h for name, h in seal.items()), "mutated backing")
    whole = [(root/(phase+".whole"+suffix)).stat().st_size
             for phase in ("old", "edit") for suffix in ("", ".idx")]
    cold, patch = sum(sizes[k] for k in files[:2]), sum(sizes[k] for k in files[2:4])
    side = sizes["ink.idx"] + sizes["ink.programs"]
    reads = side + sizes["old.idx"] + field("repair", "old_payload_read_B")
    need(reads == field("repair", "total_read_B"), "unpriced repair extent")
    advantage = sum(whole) - sum(sizes.values())
    saving = sum(whole[2:]) - patch
    extra = max(0, (-advantage + saving - 1)//saving) if saving > 0 else None
    inputs = int(re.search(r"repair .*? input_B=(\d+)", repair)[1])
    need(0 < inputs < RAW and inputs % REGION == 0, "repair did not avoid whole-picture compression")
    print("BACKING cold/repair/combined_B regions_with_programs", cold+side, patch, cold+side+patch,
          "whole", sum(whole[:2]), sum(whole[2:]), sum(whole), "inc_indices_obsolete_retained")
    print("TRADE program_backing_B", side, "two_version_advantage_B", advantage,
          "repair_backing_read_B", reads, "additional_equal_size_edits_to_amortize", extra)
    print("DISCOVERY separate index integrity rereads_B", 2*sizes["old.idx"],
          "verification seal reads_B", 2*sum(sizes.values()))
    print("PASS exact four ordered RGBA pictures per version; dirty regions", inputs//REGION,
          "of", (B-A)*135, "repair_input_B", inputs, "whole_input_B", RAW,
          "still_owed_per_stock_export", B-A, "RGBA_B", RAW,
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    tmp = Path(os.environ["TMPDIR"])
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "need one pinned CPU and nice 18")
    need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "short private TMPDIR")
    need(all(tool.is_file() for tool in (CPU, DAEMON, IR)), "missing warm binaries")
    with TemporaryDirectory(prefix="ir-", dir=tmp.resolve()) as scratch:
        main(Path(scratch))
