"""Private B shutter source. Fresh PLD_CUT_EXPORT; one pinned CPU under the guest guard.
Generate CLOCK before the earlier dense eight-tick control FRESH1. Recheck
--verify [CLOCK FRESH1] on the same ordered paths before launching playback.
For the independent 48-left stream, use a separate fresh PLD_CUT_EXPORT
and prefix both generation and verification with --nested. Add --stream
after --nested to resolve two mixed previews before realizing their side
samples (read room.txt from stdin); --stream --verify requires this export.
"""
import json
import os
from pathlib import Path
import re
import resource
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

from beam_revision import (ROOT, BUILD, CPU, IR, DAEMON, EXPORT, SCRIPT, SOURCE,
                           build, digest, fingerprint, need)

SENDER = BUILD / "bin/pq-beam-clock"
FILES = ("CLOCK", "FRESH1")
SPLIT = ("CENTRES", "SIDES", "CENTRES.open")
STREAM = BUILD / "bin/pq-beam-stream"
BIND = "CLOCK-BINDING.json"
# SDK B and the independent 8-left full panel from 199d5fc2a and fba7efefe.
B = ("cd8c7c69c4126e1d7ed02a8dff3f1a4c6006c6745cece55105aea6bcf99190b3",
     "7796af7ee195d84fe027dd56fbb57f5005e433de72fb8b739963302b6bc7fc5e",
     ["1ddaa8979a00a03697d340c0a9eba5933fe3fb1b3c02dcf10adc44f443ee4071",
      "7621e52a310733febad4f6340edc548ce8a42bd13f4ab841baf870b2c1b1bdb2"])
CONTROL = [637928, "5fc0fe5d2ff990be54916c98c03c779a253c437910f5d749317f395a5eabf2c3"]
SETTINGS = dict(lift=105, frames=[200, 201], fps=60, flicks_per_s=705600000,
                time="SceneEvaluator.step_times", poses=128, control_poses=8,
                realization="contiguous16-vs-interleaved8", self_check=True,
                resolution=[1920, 1080], xy_half_open=[[918, 934], [344, 434]],
                order="x,y", raster="Hybrid64", fans="ChangesOnly")


def context():
    return dict(settings=SETTINGS, source=digest(SCRIPT), package=list(B),
                directory=[EXPORT.stat().st_dev, EXPORT.stat().st_ino],
                driver=digest(Path(__file__)), helper=digest(Path(__file__).with_name("beam_revision.py")),
                ir=digest(IR), sender=digest(SENDER), control=digest(CPU))


def ordered(paths):
    need([Path(p).absolute() for p in paths] == [(EXPORT/name).absolute() for name in FILES],
         "wrong order or export instance")


def verify(paths, require_split=False):
    ordered(paths)
    binding = EXPORT/BIND
    need(binding.is_file() and not binding.is_symlink(), "missing clock binding")
    meta = json.loads(binding.read_bytes())
    need(meta["context"] == context() and meta["context"]["source"] == SOURCE,
         "different producer, package, settings or directory")
    pins = {name: fingerprint(EXPORT/name) for name in FILES}
    need(pins == meta["streams"] and pins["FRESH1"] == CONTROL, "changed clock or wrong control")
    need(meta["sent"] == meta["read"] and len(meta["sent"]["records"]) == 2 and
         len(meta["sent"]["steps"]) == 2, "unverified clock")
    need(not require_split or "split" in meta, "not a mixed stream export")
    if "split" in meta:
        need(SETTINGS["poses"] == 48 and digest(STREAM) == meta["stream_sender"],
             "wrong mixed producer or clock")
        actual = {name: fingerprint(EXPORT/name) for name in SPLIT}
        need(actual == meta["split"], "mixed publication changed")
        print("splitBound", *SPLIT, "recheck_B", sum(v[0] for v in actual.values()), flush=True)
    print("CLOCK BOUND", *FILES, "manifest_sha256", digest(binding),
          "manifest_B", binding.stat().st_size, "recheck_B", sum(v[0] for v in pins.values()), flush=True)


def proof(out, batch):
    # A miswired target could pass the eight shared poses at either rate.
    # Check the actual grouping on both sides before binding the export.
    slices = re.findall(r"^clockSlices frame=(\d+) groups=(\d+) poses_per_group=(\d+) ", out, re.M)
    need([(int(f), int(n), int(k)) for f, n, k in slices] ==
         [(f, SETTINGS["poses"] // batch, batch) for f in SETTINGS["frames"]],
         "wrong clock rate or regrouping")

    def pair(label):
        matches = re.findall(r"^"+label+r" frame=(\d+) digest=([0-9a-f]{64})$", out, re.M)
        need([int(f) for f, _ in matches] == SETTINGS["frames"], "missing proof or wrong timeline")
        return [value for _, value in matches]
    return dict(records=pair("clockProof"), steps=pair("clockSteps"))


def main(root, stream=False):
    for name in (*FILES, BIND):
        need(not os.path.lexists(EXPORT/name), "existing clock output "+name)
    ctx = context()
    need(ctx["source"] == SOURCE, "wrong illustration")
    src = SCRIPT.read_bytes()
    token = b"APPROACH_LIFT = 35"
    need(src.count(token) == 1, "ambiguous lift")
    script = root/"scene.py"
    script.write_bytes(src.replace(token, b"APPROACH_LIFT = 105"))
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
    need(client.socket.parent == rt, "private runtime")
    try:
        pkg, pin = build(root, script, "first")
    finally:
        client.stop(wait=30)
    need(pin == B and digest(pkg) == B[1], "not the prior SDK B")
    # In this mode publish the actual mixed images before even creating
    # the dense reference. Use the same verified package in both processes.
    if stream:
        stages = [EXPORT/name for name in SPLIT[:2]]
        need(all(not os.path.lexists(EXPORT/name) for name in SPLIT), "occupied stream paths")
        stream_hash = digest(STREAM)
        print("splitSender", stream_hash, "package", B[0], flush=True)
        # The mixed CPU film reads its pinned AgX files relative to the checkout.
        sp.run([STREAM, "stream", pkg, B[0], *stages], cwd=ROOT, check=True, timeout=180)
        sealed = {name: fingerprint(EXPORT/name) for name in SPLIT}
        need(not os.path.lexists(EXPORT/"CLOCK") and digest(pkg) == B[1],
             "premature reference or changed SDK input")
        print("splitSealed", json.dumps(sealed, sort_keys=True), flush=True)
    # No monolithic 128-pose key: the reference path exceeded the guard
    # even for one exposure. Compare all poses under a second grouping.
    clock, fresh = paths = [EXPORT/name for name in FILES]

    def run(mode, *args):
        result = sp.run([SENDER, mode, pkg, B[0], clock, *args], cwd=root, text=True,
                        stdout=sp.PIPE, timeout=360 if mode == "send" else 180)
        print(result.stdout, end="", flush=True)
        result.check_returncode()
        need("PASS clock "+mode in result.stdout.splitlines(), "incomplete "+mode)
        return proof(result.stdout, 16 if mode == "send" else 8)

    sent = run("send")
    pins = {"CLOCK": fingerprint(clock)}
    need(not os.path.lexists(fresh), "premature control")
    meta = dict(context=ctx, sent=sent, streams=pins)
    print("CLOCK SEALED before control", json.dumps(meta, sort_keys=True), flush=True)

    # Use the established full-resolve control, not the new gather or a
    # downsample of CLOCK. Compare packet, timing and decoded fields separately.
    need(digest(pkg) == B[1], "package changed")
    sp.run([CPU, "--crop", "FRESH1", pkg, B[0], *B[2]], cwd=root, check=True, timeout=120)
    pins["FRESH1"] = fingerprint(fresh)
    need(pins["FRESH1"] == CONTROL and fingerprint(clock) == pins["CLOCK"], "control or seal changed")
    meta["read"] = run("audit", fresh, *B[2])
    need(meta["read"]["steps"] == sent["steps"], "SDK step changed with grouping")
    need(meta["read"]["records"] == sent["records"] and digest(pkg) == B[1],
         "clock record drift or package changed")
    try:
        ordered(paths[::-1])
    except ValueError:
        print("REFUSED reversed CLOCK FRESH1")
    else:
        raise AssertionError("wrong order accepted")
    if stream:
        need(digest(STREAM) == stream_hash and
             {name: fingerprint(EXPORT/name) for name in SPLIT} == sealed, "changed mixed packet")
        sp.run([STREAM, "check-split", clock, *stages], cwd=root, check=True, timeout=60)
        meta.update(stream_sender=stream_hash, split=sealed)
    with (EXPORT/BIND).open("x") as out:
        json.dump(meta, out, sort_keys=True)
    verify(paths, stream)
    print("PASS clock sender wire_B", pins["CLOCK"][0], "control_B", pins["FRESH1"][0],
          "stream_hash_reads_B", 3*pins["CLOCK"][0]+2*pins["FRESH1"][0]+
          (3*sum(v[0] for v in sealed.values()) if stream else 0),
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(EXPORT.is_absolute() and EXPORT.is_dir() and not EXPORT.is_symlink() and
         EXPORT.resolve() != Path("/tmp"), "private absolute export directory")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    args = sys.argv[1:]
    if args[:1] == ["--nested"]:
        args = args[1:]
        SENDER = BUILD / "bin/pq-beam-clock48"
        SETTINGS = dict(SETTINGS, poses=48)
    stream = args[:1] == ["--stream"] and SETTINGS["poses"] == 48
    if stream:
        args = args[1:]
    if args[:1] == ["--verify"]:
        verify(args[1:] or [EXPORT/name for name in FILES], stream)
    else:
        need(not args, "usage: beam_clock.py [--nested [--stream]] [--verify [CLOCK FRESH1]]")
        tmp = Path(os.environ["TMPDIR"])
        need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
        need(all(p.is_file() for p in (CPU, SENDER, DAEMON, IR)), "missing binaries")
        with TemporaryDirectory(prefix="bt-", dir=tmp.resolve()) as scratch:
            main(Path(scratch), stream)
