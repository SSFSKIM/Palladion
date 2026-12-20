"""Standalone SDK B. Two private eight-pose producers, no fine-clock dependency.
Run under the same single CPU guard as beam_revision.py, with a fresh export.
Use --panel first to request cold selection. Repeat it before --verify
[MID LEFT]. FRESH1 is never a display input.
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

SENDER = BUILD/"bin/pq-beam-eight"
FILES = ("MID", "LEFT")
BIND = "EIGHT-BINDING.json"
# Frozen SDK and full-resolve control from the two-edit window, fba7efefe.
B = ("cd8c7c69c4126e1d7ed02a8dff3f1a4c6006c6745cece55105aea6bcf99190b3",
     "7796af7ee195d84fe027dd56fbb57f5005e433de72fb8b739963302b6bc7fc5e",
     ["1ddaa8979a00a03697d340c0a9eba5933fe3fb1b3c02dcf10adc44f443ee4071",
      "7621e52a310733febad4f6340edc548ce8a42bd13f4ab841baf870b2c1b1bdb2"])
CONTROL = [637928, "5fc0fe5d2ff990be54916c98c03c779a253c437910f5d749317f395a5eabf2c3"]
# 78ed0847e:eight.counts. No prior files enter either process.
ANCHOR = {
    "MID": [102465, "a20bb25f1ec091deb4ffc8da5268382f51a4478d665e8e00a75593657e789e0a"],
    "LEFT": [102894, "409474cc21745ced0eea8c125bf4fefa94d4109e797b9ca1d5f706b3ff75f4e0"],
}
SETTINGS = dict(lift=105, frames=[200, 201], fps=60, flicks_per_s=705600000, poses=8,
                opening="frame_start/owner0", display=["MID", "LEFT"], self_check=True,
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


def validate(keys):
    # Common opening instant and geometry; distinct colour keys even when
    # a held picture would have made the two schedules look identical.
    for f in range(2):
        mid, left = (keys[name][f] for name in FILES)
        need(mid["opening"] == left["opening"] and mid["first"] != mid["opening"] and
             left["first"] == left["opening"], "wrong opening pose")
        need(len({mid["display"], left["display"], mid["opening"]}) == 3, "key alias")
        need(left["frame_key"] == B[2][f], "wrong SDK left-edge frame")


def verify(paths, *, panel=None):
    ordered(paths)
    binding = EXPORT/BIND
    need(binding.is_file() and not binding.is_symlink(), "missing binding")
    meta = json.loads(binding.read_bytes())
    need(meta["context"] == context() and meta["context"]["source"] == SOURCE,
         "different directory, source, control or producer")
    validate(meta["keys"])
    pins = {name: fingerprint(EXPORT/name) for name in FILES}
    cold = meta["panel"]
    need(type(cold) is bool and (panel is None or panel is cold), "wrong producer arm")
    if cold:
        need(pins == ANCHOR, "panel drift")
    need(pins == meta["streams"] and fingerprint(EXPORT/"FRESH1") == CONTROL == meta["control"],
         "packet or reference drift")
    print("EIGHT BOUND", *FILES, "panel", cold, "manifest_sha256", digest(binding),
          "manifest_B", binding.stat().st_size, "recheck_B", sum(v[0] for v in pins.values())+CONTROL[0],
          flush=True)


def main(root, *, panel=False):
    for name in (*FILES, "FRESH1", BIND):
        need(not os.path.lexists(EXPORT/name), "existing output "+name)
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
    need(pin == B, "not SDK B")

    def run(mode, *args):
        need(digest(pkg) == B[1], "package changed")
        cmd = [SENDER, "--panel"] if panel else [SENDER]
        result = sp.run([*cmd, mode, pkg, B[0], *args], cwd=root, text=True,
                        stdout=sp.PIPE, timeout=120)
        print(result.stdout, end="", flush=True)
        result.check_returncode()
        need("PASS eight "+mode in result.stdout.splitlines(), "incomplete "+mode)
        if panel:
            need(("PASS coldControls" if mode == "audit" else "coldGate role=display ") in
                 result.stdout, "missing cold proof")
        return result.stdout

    paths = [EXPORT/name for name in FILES]
    fresh = EXPORT/"FRESH1"
    pins, keys = {}, {}
    for mode, path in zip(FILES, paths):
        out = run(mode, path)
        groups = [dict(s.split("=") for s in line.split()[1:])
                  for line in out.splitlines() if line.startswith("eightKeys ")]
        need([int(row["frame"]) for row in groups] == SETTINGS["frames"] and
             all(re.fullmatch("[0-9a-f]{64}", row[k]) for row in groups
                 for k in ("frame_key", "display", "first", "opening")), "bad key report")
        keys[mode] = groups
        pins[mode] = fingerprint(path)
    validate(keys)
    need(pins["MID"] != pins["LEFT"] and not os.path.lexists(fresh) and
         all(fingerprint(EXPORT/name) == pin for name, pin in pins.items()), "unsealed pair")
    if panel:
        need(pins == ANCHOR, "cold selection changed MID or LEFT")
    meta = dict(context=ctx, keys=keys, streams=pins, panel=panel)
    print("EIGHT SEALED before control", json.dumps(meta, sort_keys=True), flush=True)
    sp.run([CPU, "--crop", "FRESH1", pkg, B[0], *B[2]], cwd=root, check=True, timeout=120)
    meta["control"] = fingerprint(fresh)
    need(meta["control"] == CONTROL, "wrong dense control")
    run("audit", *paths, fresh)
    try:
        ordered(paths[::-1])
    except ValueError:
        print("REFUSED reversed MID LEFT")
    else:
        raise AssertionError("order guard")
    with (EXPORT/BIND).open("x") as out:
        json.dump(meta, out, sort_keys=True)
    verify(paths, panel=panel)
    print("PASS eight sender wire_B", *(pins[k][0] for k in FILES), "control_B", CONTROL[0],
          "stream_hash_reads_B", 3*sum(v[0] for v in pins.values())+2*CONTROL[0],
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(EXPORT.is_absolute() and EXPORT.is_dir() and not EXPORT.is_symlink() and
         EXPORT.resolve() != Path("/tmp"), "private absolute export directory")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    args = sys.argv[1:]
    panel = args[:1] == ["--panel"]
    if panel:
        args = args[1:]
    if args[:1] == ["--verify"]:
        verify(args[1:] or [EXPORT/name for name in FILES], panel=panel)
    else:
        need(not args, "usage: beam_eight.py [--panel] [--verify [MID LEFT]]")
        tmp = Path(os.environ["TMPDIR"])
        need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
        need(all(p.is_file() for p in (CPU, SENDER, DAEMON, IR)), "missing binaries")
        with TemporaryDirectory(prefix="eight-", dir=tmp.resolve()) as scratch:
            main(Path(scratch), panel=panel)
