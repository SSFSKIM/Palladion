"""Private B shutter source. Fresh PLD_CUT_EXPORT; one pinned CPU under the guest guard.
Generate CLOCK before the earlier dense eight-tick control FRESH1. Recheck
--verify [CLOCK FRESH1] on the same ordered paths before launching playback.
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
BIND = "CLOCK-BINDING.json"
# SDK B and the independent 8-left full panel from 199d5fc2a and fba7efefe.
B = ("cd8c7c69c4126e1d7ed02a8dff3f1a4c6006c6745cece55105aea6bcf99190b3",
     "7796af7ee195d84fe027dd56fbb57f5005e433de72fb8b739963302b6bc7fc5e",
     ["1ddaa8979a00a03697d340c0a9eba5933fe3fb1b3c02dcf10adc44f443ee4071",
      "7621e52a310733febad4f6340edc548ce8a42bd13f4ab841baf870b2c1b1bdb2"])
CONTROL = [637928, "5fc0fe5d2ff990be54916c98c03c779a253c437910f5d749317f395a5eabf2c3"]
SETTINGS = dict(lift=105, frames=[200, 201], fps=60, flicks_per_s=705600000,
                time="SceneEvaluator.step_times", poses=128, control_poses=8,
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


def verify(paths):
    ordered(paths)
    binding = EXPORT/BIND
    need(binding.is_file() and not binding.is_symlink(), "missing clock binding")
    meta = json.loads(binding.read_bytes())
    need(meta["context"] == context() and meta["context"]["source"] == SOURCE,
         "different producer, package, settings or directory")
    pins = {name: fingerprint(EXPORT/name) for name in FILES}
    need(pins == meta["streams"] and pins["FRESH1"] == CONTROL, "changed clock or wrong control")
    need(meta["sent"] == meta["read"] and len(meta["sent"]) == 2, "unverified clock")
    print("CLOCK BOUND", *FILES, "manifest_sha256", digest(binding),
          "manifest_B", binding.stat().st_size, "recheck_B", sum(v[0] for v in pins.values()), flush=True)


def proof(out):
    matches = re.findall(r"^clockProof frame=(\d+) digest=([0-9a-f]{64})$", out, re.M)
    need([int(f) for f, _ in matches] == SETTINGS["frames"], "missing proof or wrong timeline")
    return [value for _, value in matches]


def main(root):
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
    # Separate evaluator, opposite evaluation order; pld-ir returns rows in frame order.
    recipe = [IR, "keys", pkg, "--frames", "200:202", "--steps", "128", "--reverse"]
    rows = [json.loads(line) for line in sp.check_output(recipe, cwd=root, timeout=150).splitlines()]
    need([r["frame"] for r in rows] == SETTINGS["frames"] and
         len(set(B[2]+[r["frame_key"] for r in rows])) == 4, "clock keys or order")
    keys = [r[k] for r in rows for k in ("frame_key", "snapshot")]
    clock, fresh = paths = [EXPORT/name for name in FILES]

    def run(mode, *args):
        result = sp.run([SENDER, mode, pkg, B[0], clock, *args], cwd=root, text=True,
                        stdout=sp.PIPE, timeout=360 if mode == "send" else 90)
        print(result.stdout, end="", flush=True)
        result.check_returncode()
        need("PASS clock "+mode in result.stdout.splitlines(), "incomplete "+mode)
        return proof(result.stdout)

    sent = run("send", *keys)
    pins = {"CLOCK": fingerprint(clock)}
    need(not os.path.lexists(fresh), "premature control")
    meta = dict(context=ctx, fine=rows, sent=sent, streams=pins)
    print("CLOCK SEALED before control", json.dumps(meta, sort_keys=True), flush=True)

    # Use the established full-resolve control, not the new gather or a
    # downsample of CLOCK. Compare packet, timing and decoded fields separately.
    need(digest(pkg) == B[1], "package changed")
    sp.run([CPU, "--crop", "FRESH1", pkg, B[0], *B[2]], cwd=root, check=True, timeout=120)
    pins["FRESH1"] = fingerprint(fresh)
    need(pins["FRESH1"] == CONTROL and fingerprint(clock) == pins["CLOCK"], "control or seal changed")
    meta["read"] = run("audit", fresh)
    need(meta["read"] == sent and digest(pkg) == B[1], "clock record drift or package changed")
    try:
        ordered(paths[::-1])
    except ValueError:
        print("REFUSED reversed CLOCK FRESH1")
    else:
        raise AssertionError("wrong order accepted")
    with (EXPORT/BIND).open("x") as out:
        json.dump(meta, out, sort_keys=True)
    verify(paths)
    print("PASS clock sender wire_B", pins["CLOCK"][0], "control_B", pins["FRESH1"][0],
          "stream_hash_reads_B", 3*pins["CLOCK"][0]+2*pins["FRESH1"][0],
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(EXPORT.is_absolute() and EXPORT.is_dir() and not EXPORT.is_symlink() and
         EXPORT.resolve() != Path("/tmp"), "private absolute export directory")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    if sys.argv[1:2] == ["--verify"]:
        verify(sys.argv[2:] or [EXPORT/name for name in FILES])
    else:
        need(not sys.argv[1:], "usage: beam_clock.py [--verify [CLOCK FRESH1]]")
        tmp = Path(os.environ["TMPDIR"])
        need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
        need(all(p.is_file() for p in (CPU, SENDER, DAEMON, IR)), "missing binaries")
        with TemporaryDirectory(prefix="bt-", dir=tmp.resolve()) as scratch:
            main(Path(scratch))
