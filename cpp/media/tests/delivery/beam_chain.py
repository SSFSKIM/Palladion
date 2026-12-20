"""Single-guest COLD -> PATCH1 -> PATCH2, sealed before both independent references.
Use the same environment as beam_revision.py. Verify the ordered arguments
with --verify [COLD PATCH1 PATCH2 FRESH1 FRESH2] before handing them off.
"""
import json
import os
from pathlib import Path
import re
import resource
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

from beam_revision import (CPU, ROOT, DAEMON, IR, SCRIPT, SOURCE, SETTINGS, EXPORT,
                           build, digest, fingerprint, need)

FILES = ("COLD", "PATCH1", "PATCH2", "FRESH1", "FRESH2")
BIND = "BEAM-CHAIN.json"
# fb5f9e368:revision.counts, before either lane or second-edit code existed.
OLD = [416281, "b1e4fc72d83a71a5fd910bbdb9c80b78ccc49be9ea40982b2e5fb470f57906df"]
FIRST = [48730, "881f0eadb1cd0fa4715ba994c60529cf549b34daa2ad2a5b6655d7fe7ad33d89"]


def context():
    return dict(settings=SETTINGS, directory=[EXPORT.stat().st_dev, EXPORT.stat().st_ino],
                sender=digest(CPU), driver=digest(Path(__file__)),
                helper=digest(Path(__file__).with_name("beam_revision.py")), source=SOURCE)


def edges(pins, packages):
    # Exact prior state after each prefix. Never substitute FRESH1 as B.
    return [[packages[0], packages[1], pins["COLD"], pins["PATCH1"]],
            [packages[1], packages[2], pins["COLD"], pins["PATCH1"], pins["PATCH2"]]]


def ordered(paths):
    need([Path(p).absolute() for p in paths] == [(EXPORT/name).absolute() for name in FILES],
         "wrong order or export instance")


def verify(paths):
    ordered(paths)
    need((EXPORT/BIND).is_file() and not (EXPORT/BIND).is_symlink(), "missing binding")
    manifest = json.loads((EXPORT/BIND).read_bytes())
    need(manifest["context"] == context(), "different directory, sender, driver or settings")
    pins = {name: fingerprint(EXPORT/name) for name in FILES}
    need(pins == manifest["streams"] and pins["COLD"] == OLD and pins["PATCH1"] == FIRST and
         manifest["edges"] == edges(pins, manifest["packages"]), "wrong stream or donor")
    print("CHAIN BOUND", *FILES, "manifest_sha256", digest(EXPORT/BIND),
          "manifest_B", (EXPORT/BIND).stat().st_size,
          "recheck_B", sum(p[0] for p in pins.values()))


def main(root):
    for name in (*FILES, BIND):
        need(not os.path.lexists(EXPORT/name), "existing chain output "+name)
    need(digest(SCRIPT) == SOURCE, "wrong illustration")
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
    need(client.socket.parent == rt, "private runtime")

    def staged(name, data):
        script.write_bytes(data)
        try:
            return build(root, script, name)
        finally:
            client.stop(wait=30)

    pins, support, proofs = {}, {}, {}

    def send(mode, version, prior=(), *, wrong=False):
        pkg, (identity, sha, keys) = version
        need(digest(pkg) == sha, "package changed")
        result = sp.run([CPU, mode, pkg, identity, *keys, *prior], cwd=root,
                        text=True, stdout=sp.PIPE, timeout=120)
        out = result.stdout
        print(out, end="")
        if wrong:
            need(result.returncode == 3 and "REFUSED wrong predecessor" in out and
                 not os.path.lexists(Path(os.environ["PLD_CUT_EXPORT"])/mode), "incorrect A as predecessor of C accepted")
            return
        result.check_returncode()
        if mode.startswith("PATCH"):
            need("beamLanes available=" in out and "resolve_peak_B=0 " in out,
                 "missing lane sender; assemble beam_lanes.h before the build")
        need([int(p) for p in re.findall(r"^beamPosition=(\d+)", out, re.M)] == [200, 201] and
             "PASS "+mode in out, "incomplete handoff")
        if mode in ("PATCH1", "PATCH2", "FRESH1"):
            hashes = re.findall(r"^supportB position=(\d+) digest=([0-9a-f]{64})$", out, re.M)
            need([p for p, _ in hashes] == ["200", "201"], "missing intermediate proof")
            proofs[mode] = hashes
        pins[mode] = fingerprint(EXPORT/mode)

    a = staged("original", src)
    send("COLD", a)
    need(pins["COLD"] == OLD, "cold baseline changed")
    support["support.bin"] = fingerprint(root/"support.bin")
    token = b"APPROACH_LIFT = 35"
    need(src.count(token) == 1, "ambiguous lift")
    b_src = src.replace(token, b"APPROACH_LIFT = 105")
    b = staged("first", b_src)
    send("PATCH1", b, a[1][2])
    need(pins["PATCH1"] == FIRST, "first packet differs from one-shot")
    support["hop.bin"] = fingerprint(root/"hop.bin")
    c_src = src.replace(token, b"APPROACH_LIFT = 70")
    c = staged("second", c_src)
    packages = [a[1], b[1], c[1]]
    need(len({k for p in packages for k in p[2]}) == 6, "not six distinct exposure keys")
    send("PATCH2", c, b[1][2])
    need(pins["PATCH2"] != pins["PATCH1"], "repeated patch")
    need(proofs["PATCH1"] == proofs["PATCH2"], "B support changed on restore")
    need(all(fingerprint(root/name) == pin for name, pin in support.items()), "support drift")
    need(all(fingerprint(EXPORT/name) == pin for name, pin in pins.items()) and
         not any(os.path.lexists(EXPORT/name) for name in FILES[3:]), "premature reference or mutation")
    meta = dict(context=context(), packages=packages, streams=pins, support=support,
                edges=edges(pins, packages), intermediate=proofs["PATCH1"])
    print("CHAIN SEALED before fresh", json.dumps(meta, sort_keys=True), flush=True)

    # Wrong donor control: same immutable support, same C input, wrong
    # expected predecessor keys. No writes to the real handoff directory.
    wrong_dir = root/"negative"
    wrong_dir.mkdir()
    os.environ["PLD_CUT_EXPORT"] = str(wrong_dir)
    try:
        send("PATCH2", c, a[1][2], wrong=True)
        need(not any(wrong_dir.iterdir()), "negative published data")
    finally:
        os.environ["PLD_CUT_EXPORT"] = str(EXPORT)
    paths = [EXPORT/name for name in FILES]
    for i, j in ((1, 2), (0, 3)):
        bad = paths.copy()
        bad[i], bad[j] = bad[j], bad[i]
        try:
            ordered(bad)
        except ValueError:
            print("REFUSED wrong order", FILES[i], FILES[j])
        else:
            raise AssertionError("alias or order guard")

    for i, data in enumerate((src, b_src, c_src)):
        ref = staged("repeat-"+str(i), data)
        need(ref[1] == packages[i], "non-deterministic SDK package, SHA or keys")
        if i:
            send("FRESH"+str(i), ref)
    need(proofs["PATCH1"] == proofs["FRESH1"], "sparse support differs from fresh B metadata")
    sp.run([CPU, "controls"], cwd=root, timeout=60, check=True)
    with (EXPORT/BIND).open("x") as out:
        json.dump(meta, out, sort_keys=True)
    verify(paths)
    print("PASS chain sender wire_B", *(pins[k][0] for k in FILES),
          "support_A_and_A_to_B_B", *(p[0] for p in support.values()),
          "verification_hash_stream_support_B", 2*sum(p[0] for p in support.values()) +
          sum(pins[k][0] for k in FILES[:3]) + 2*sum(p[0] for p in pins.values()),
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(EXPORT.is_absolute() and EXPORT.is_dir() and not EXPORT.is_symlink() and
         EXPORT.resolve() != Path("/tmp"), "private absolute export directory")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    if sys.argv[1:2] == ["--verify"]:
        verify(sys.argv[2:] or [EXPORT/name for name in FILES])
    else:
        need(not sys.argv[1:], "usage: beam_chain.py [--verify [ordered paths]]")
        tmp = Path(os.environ["TMPDIR"])
        need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
        need(all(tool.is_file() for tool in (CPU, DAEMON, IR)), "missing binaries")
        with TemporaryDirectory(prefix="bc-", dir=tmp.resolve()) as scratch:
            main(Path(scratch))
