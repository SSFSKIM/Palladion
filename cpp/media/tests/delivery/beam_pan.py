"""Coordinator only. Same guarded private Linux CPU and SDK B as beam_eight.
Two send policies per arm, sealed before FRESH1 and the independent MID audit.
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

from beam_eight import B, CONTROL, validate

SENDER = BUILD/"bin/pq-beam-pan"
FILES = ("MID", "LEFT")
BIND = "PAN-BINDING.json"
SETTINGS = dict(lift=105, frames=[200, 201], fps=60, flicks_per_s=705600000, poses=8,
                opening="frame_start/owner0", display=["MID", "LEFT"], self_check=True,
                resolution=[1920, 1080], raster="Hybrid64", fans="ChangesOnly", order="x,y",
                side=80, origins=[[918, 344], [919, 344], [955, 347], [918, 344]])


def context():
    return dict(settings=SETTINGS, source=digest(SCRIPT), package=list(B),
                directory=[EXPORT.stat().st_dev, EXPORT.stat().st_ino],
                driver=digest(Path(__file__)), helper=digest(Path(__file__).with_name("beam_revision.py")),
                eight=digest(Path(__file__).with_name("beam_eight.py")),
                ir=digest(IR), sender=digest(SENDER), control=digest(CPU))


def ordered(paths):
    need([Path(p).absolute() for p in paths] == [(EXPORT/name).absolute() for name in FILES],
         "wrong order or export instance")


def verify(paths):
    ordered(paths)
    binding = EXPORT/BIND
    need(binding.is_file() and not binding.is_symlink(), "missing binding")
    meta = json.loads(binding.read_bytes())
    need(meta["context"] == context() and meta["context"]["source"] == SOURCE,
         "different directory, source, control or producer")
    validate(meta["keys"])
    pins = {name: fingerprint(EXPORT/name) for name in FILES}
    need(pins == meta["streams"] == meta["replayed"] and
         fingerprint(EXPORT/"FRESH1") == CONTROL == meta["control"], "packet or reference drift")
    print("PAN BOUND", *FILES, "manifest_sha256", digest(binding),
          "manifest_B", binding.stat().st_size, "recheck_B", sum(v[0] for v in pins.values())+CONTROL[0],
          flush=True)


def main(root):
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

    def run(mode, *args, replay=False):
        need(digest(pkg) == B[1], "package changed")
        cmd = [SENDER, "--replay"] if replay else [SENDER]
        print("panRun", mode, "replay", replay, flush=True)
        result = sp.run([*cmd, mode, pkg, B[0], *args], cwd=root, text=True,
                        stdout=sp.PIPE, timeout=120)
        print(result.stdout, end="", flush=True)
        result.check_returncode()
        need("PASS pan "+mode in result.stdout.splitlines(), "incomplete "+mode)
        if mode == "audit":
            need("panMatch records=303744 openings=37968 mismatches=0 " in result.stdout and
                 "panControls wrong_key=1" in result.stdout and
                 "panControls exact=" in result.stdout, "missing post-seal controls")
            return None
        rows = result.stdout.splitlines()

        def fields(tag):
            return [dict(s.split("=") for s in line.split()[1:])
                    for line in rows if line.startswith(tag+" ")]

        keys = fields("panKeys")
        need([int(row["frame"]) for row in keys] == SETTINGS["frames"] and
             all(re.fullmatch("[0-9a-f]{64}", row[k]) for row in keys
                 for k in ("frame_key", "display", "first", "opening", "join")), "bad key report")
        sent = fields("panSend")
        need([int(x["new_sites"]) for x in sent] == [6400, 80, 3012, 0]*2 and
             [int(x["new_tiles"]) for x in sent] == [40, 0, 23, 0]*2, "pan counts")
        for row in sent:
            sites = int(row["new_sites"])
            need(int(row["display_records"]) == sites*8 and
                 int(row["opening_labels"]) == (sites if mode == "MID" else 0) and
                 int(row["retain"]) == int(not replay), "work accounting")
        need(sum(int(k["header_B"]) for k in keys)+sum(int(r["wire_B"]) for r in sent)
             == args[0].stat().st_size, "wire accounting")
        geom = fields("panGeometry")
        need(len(geom) == 16 and all(int(g["lanes"]) == 9492 and int(g["virgin"]) == 63 and
             int(g["replayed" if replay else "saved"]) > 0 for g in geom), "stock comparison")
        print("panTotals", mode, "replay", replay, "sweeps", sum(int(g["sweeps"]) for g in geom),
              "segments", sum(int(g["segments"]) for g in geom),
              "emitted", sum(int(g["emitted"]) for g in geom),
              "peak_retained_B", max(int(r["retained_B"]) for r in sent),
              "wire_B", args[0].stat().st_size, flush=True)
        return keys

    paths = [EXPORT/name for name in FILES]
    fresh = EXPORT/"FRESH1"
    pins, keys, replayed = {}, {}, {}
    for mode, path in zip(FILES, paths):
        keys[mode] = run(mode, path)
        pins[mode] = fingerprint(path)
        scratch = root/("replay-"+mode)
        need(run(mode, scratch, replay=True) == keys[mode], "different replay keys")
        replayed[mode] = fingerprint(scratch)
        need(replayed[mode] == pins[mode], "replayed stock changed bytes")
    validate(keys)
    need(pins["MID"] != pins["LEFT"] and not os.path.lexists(fresh) and
         all(fingerprint(EXPORT/name) == pin for name, pin in pins.items()), "unsealed pair")
    meta = dict(context=ctx, keys=keys, streams=pins, replayed=replayed)
    print("PAN SEALED before control", json.dumps(meta, sort_keys=True), flush=True)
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
    verify(paths)
    print("PASS pan sender wire_B", *(pins[k][0] for k in FILES), "control_B", CONTROL[0],
          "stream_hash_reads_B", 4*sum(v[0] for v in pins.values())+2*CONTROL[0],
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(EXPORT.is_absolute() and EXPORT.is_dir() and not EXPORT.is_symlink() and
         EXPORT.resolve() != Path("/tmp"), "private absolute export directory")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    args = sys.argv[1:]
    if args[:1] == ["--verify"]:
        verify(args[1:] or [EXPORT/name for name in FILES])
    else:
        need(not args, "usage: beam_pan.py [--verify [MID LEFT]]")
        tmp = Path(os.environ["TMPDIR"])
        need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
        need(all(p.is_file() for p in (CPU, SENDER, DAEMON, IR)), "missing binaries")
        with TemporaryDirectory(prefix="pan-", dir=tmp.resolve()) as scratch:
            main(Path(scratch))
