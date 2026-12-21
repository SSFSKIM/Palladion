"""Private mixed editing check. Same guarded Linux environment and room.txt
on stdin as beam_clock.py --nested --stream. All three publications precede
the independent full-panel draws, including the opening labels.
--witness instead exports only the last edit at two dense clock rates
to a new private PLD_CUT_EXPORT directory for the temporal diagnostic.
--nearby exports C plus four small real SDK trajectory edits at 48 left.
--bracket subdivides one of those edit intervals around a changed glint.
--estimate exports only the two versions on either side of the change.
--live instead publishes the five versions and a return before any dense audit.
--study appends the three earlier trajectories to that same pair.
"""
import os
from pathlib import Path
import resource
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

from beam_revision import (BUILD, DAEMON, IR, ROOT, SCRIPT, SOURCE, build, digest,
                           fingerprint, need)

STREAM = BUILD / "bin/pq-beam-stream"
DENSE = BUILD / "bin/pq-beam-clock48"
FULL = BUILD / "bin/pq-beam-clock"
# Package identities from the fixed-backdrop lift24 test on this branch.
VERSIONS = (
    (35, "9ae07be58cc0fe0d56a1facb8bf3d2e0bacda3b50f440431644984c40d0560bd"),
    (105, "cd8c7c69c4126e1d7ed02a8dff3f1a4c6006c6745cece55105aea6bcf99190b3"),
    (70, "230a26bd6e6e02952c8654b2ab65d34f57a20f367a08b5f73303fef3f8068035"),
)
# The B stream is also known independently from the single cold trial.
B_HASHES = (
    "b3b07f6978f2dcb6b35ddeb2a2834b2b27c7562f9d1da9ef7054a7340e740a2a",
    "b4ca8c80601bc847110408bf2a36987b3d1007e01c51eedd38ae66aea39587ab",
    "781e221b289bb27eb57208a5056c66ed875688e88277d75bb175944af8d75ac3",
    "86cce6e3fbb6746725d49bee70ad651fa5234bbe362f447c0117f9d808115d3c",
)


def exercise(root, mode):
    token = b"APPROACH_LIFT = 35"
    source = SCRIPT.read_bytes()
    need(digest(SCRIPT) == SOURCE and source.count(token) == 1, "unexpected illustration")
    runtime = root / "r"
    runtime.mkdir(mode=0o700)
    os.environ.update(PALLADION_RUNTIME_DIR=str(runtime), PALLADION_CACHE_DIR=str(root/"cache"),
                      PALLADION_BLOB_ROOT=str(root/"blobs"), PALLADION_DAEMON=str(DAEMON),
                      PALLADION_DAEMON_IDLE_EXIT="60", PALLADION_SELF_CHECK="1", PALLADION_PLD_IR=str(IR),
                      TMPDIR=str(root), PYTHONDONTWRITEBYTECODE="1",
                      OMP_NUM_THREADS="1", MKL_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1")
    sys.path.insert(0, str(ROOT / "python"))
    from palladion.client import Client
    client = Client(daemon=DAEMON)
    need(client.socket.parent == runtime, "shared runtime")
    script = root / "scene.py"
    packages, paths = [], []
    live = mode == "--live"
    export = mode and not live
    args = [STREAM, "live" if live else "revise"]
    variants = VERSIONS
    if export:
        out = Path(os.environ["PLD_CUT_EXPORT"])
        need(out.is_absolute() and out.is_dir() and not out.is_symlink() and not any(out.iterdir()),
             "expected empty private export")
        variants = (VERSIONS[2],)
        if mode == "--nearby":
            variants += tuple((x, None) for x in ("69.9", "69.975", "70.025", "70.1"))
        if mode == "--bracket":
            variants += tuple((x, None) for x in ("69.995", "69.990", "69.985", "69.980", "69.975"))
    if mode in ("--estimate", "--study", "--live"):
        variants = (("69.995", "1068dec79a6964d220e703825f769f720d05b9d38afe21950ff011f49584f0b4"),
                    ("69.990", "381e7258cd4b26a4f48483fa87a2029ab03153930589eae0362d2b6d1dc2e9ee"))
        if mode != "--estimate":
            variants += VERSIONS
    seen = set()
    for r, (lift, identity) in enumerate(variants):
        script.write_bytes(source.replace(token, f"APPROACH_LIFT = {lift}".encode()))
        try:
            pkg, pin = build(root, script, f"lift{lift}")
        finally:
            client.stop(wait=30)
        need((identity is None or identity == pin[0]) and pin[0] not in seen
             and digest(pkg) == pin[1], "wrong trajectory")
        seen.add(pin[0])
        if export:
            clocks = [(DENSE, "CLOCK48")]
            if mode == "--witness":
                clocks.append((FULL, "CLOCK128"))
            for sender, name in clocks:
                dest = out / (name if mode == "--witness" else str(lift))
                sp.run([sender, "send", pkg, pin[0], dest], cwd=root, check=True, timeout=180)
                size, sha = fingerprint(dest)
                if name == "CLOCK48" and lift == 70:
                    need(sha == "6ca55d3cc70a930566559ac0c384522ea1b6dcc5c1bb21ba4f2e2fc6530cf74a",
                         "not the audited C clock")
                need(digest(pkg) == pin[1], "package changed")
                print("witnessClock", name, size, sha, "sender", digest(sender), "lift", lift, flush=True)
            continue
        packages.append((pkg, pin))
        files = [root / f"{r}.{suffix}" for suffix in ("pilot", "sides", "pilot.open", "dense")]
        paths.append(files)
        args.extend([pkg, identity, *files[:2]])
    if export:
        return
    if live:
        pkg, pin = packages[0]
        files = [root / f"return.{suffix}" for suffix in ("pilot", "sides", "pilot.open", "dense")]
        paths.append(files)
        args.extend([pkg, pin[0], *files[:2]])
    print("revisionSDK source", SOURCE, "sender", digest(STREAM), "dense", digest(DENSE), flush=True)
    sp.run(args, cwd=ROOT, check=True, timeout=240)
    sealed = [[fingerprint(p) for p in files[:3]] for files in paths]
    need(all(not os.path.lexists(files[3]) for files in paths), "premature dense audit")
    if live:
        need(sealed[-1] == sealed[0], "return packets differ")
    for r, (pkg, pin) in enumerate(packages):
        files = paths[r]
        need(digest(pkg) == pin[1], "package changed")
        pilot, sides, _, dense = files
        sp.run([DENSE, "send", pkg, pin[0], dense], cwd=root, check=True, timeout=90)
        sp.run([STREAM, "check-split", dense, pilot, sides], cwd=ROOT, check=True, timeout=60)
        hashes = [fingerprint(p) for p in files]
        need(hashes[:3] == sealed[r], "Screen packets changed after publication")
        if pin[0] == VERSIONS[1][1]:
            need(tuple(h for _, h in hashes) == B_HASHES, "B differs from cold stream")
        print("revisionBound", r, *[f"{n}:{h}" for n, h in hashes], flush=True)
    if live:
        # Check the return against the original independent drawing,
        # not another copy of the same dense calculation.
        sp.run([STREAM, "check-split", paths[0][3], *paths[-1][:2]], cwd=ROOT, check=True, timeout=60)
        need([fingerprint(p) for p in paths[-1][:3]] == sealed[0], "return drift")
        print("revisionReturn exact=1", flush=True)
    print("PASS mixed revisions", len(paths), "children_maxrss_KiB",
          resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    required = {None: (STREAM,), "--live": (STREAM,), "--witness": (FULL,), "--nearby": (), "--bracket": (),
                "--estimate": (), "--study": ()}
    mode = sys.argv[1] if len(sys.argv) > 1 else None
    need(len(sys.argv) <= 2 and mode in required
         and sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1
         and os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned Linux CPU, nice 18")
    need(0 < resource.getrlimit(resource.RLIMIT_AS)[0] <= 1 << 30, "expected 1 GiB AS ceiling")
    tmp = Path(os.environ["TMPDIR"])
    need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
    need(all(p.is_file() for p in (DAEMON, IR, DENSE, *required[mode])), "missing binaries")
    with TemporaryDirectory(prefix="rev-", dir=tmp.resolve()) as scratch:
        exercise(Path(scratch), mode)
