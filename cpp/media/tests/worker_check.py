"""C7's `worker-check`: a video made by several workers, and on another machine (A4's shard-parity and second-machine
bullets).

- raw frames of a scene whose objects follow a baked simulation are the same bytes drawn whole, in shards that match no
  chunk (0:137, 137:419, 419:600), each from a process and a cache of its own, in a shuffled order, and from the cache;
- three workers with those ranges, each with its own daemon and cache, make every chunk of the video once; the master
  that joins them draws nothing and its frames are the chunks' own;
- a chunk whose record names another shader pack, colour configuration or engine build is refused by name, the last
  taken when it is named; a damaged one is encoded again;
- the narrated scene's package with its exported blobs, copied with the two binaries to a directory outside the checkout
  and mastered there with no Python, no network, no home and an empty cache: the origin's frame count, frame keys and
  captions (Linux; elsewhere the network stays, which macOS cannot take from one process without privilege).

    python3 cpp/media/tests/worker_check.py --out DIR [--preset preview] [--size 640x360]

Runs daemons of its own. Writes DIR/worker-check.json. Exit 0 when everything holds.
"""

from __future__ import annotations

import argparse
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from chunk_check import Bench, frame_md5
from master_check import BIN, ROOT, out_of, pictures_env, write_scene

MODULES = [str(ROOT / "python"), str(ROOT / "python/palladion_materializer/src")]

SHARDS = [(0, 137), (137, 419), (419, 600)]

# Two bodies on springs, stepped in Python frame by frame, with state no expression can follow.
SIMULATED = '''
import palladion as P

s = P.Scene(fps=60)

def sprung(v, pull, drag):
    state = {"v": v, "x": 0.0}
    def step(m, dt):
        state["v"] += (-pull * state["x"] - drag * state["v"] ** 3) * dt
        state["x"] += state["v"] * dt
        m.shift(P.RIGHT * state["v"] * dt + P.UP * state["x"] * dt / 4)
    return step

arm = P.Square(side_length=1.2, color=P.BLUE, fill_opacity=0.8, key="arm")
hand = P.Circle(radius=0.4, color=P.YELLOW, fill_opacity=0.9, key="hand")
arm.add_updater(sprung(2.0, 6.0, 0.15))
hand.add_updater(sprung(-3.0, 9.0, 0.05))
s.add(arm, hand)
s.wait(10)
if __name__ == "__main__":
    from palladion.animation import bake
    bake.provide(s, bake.record(s))
    P.run(s)
'''


def frames_of(folder: Path) -> dict[int, bytes]:
    return {int(p.stem): p.read_bytes() for p in (folder / "frames").glob("*.rgba")}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--preset", default="preview")
    ap.add_argument("--size", default="640x360")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="pld-workers-"))
    runtimes = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
    environments: dict[str, dict[str, str]] = {}

    def at(name: str) -> dict[str, str]:
        """An environment with a daemon and a cache of its own."""
        if name not in environments:
            (runtimes / name).mkdir(mode=0o700)
            environments[name] = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtimes / name), "PALLADION_DAEMON":
                                  str(BIN / "palladiond"), "PALLADION_CACHE_DIR": str(scratch / "caches" / name)}
        return environments[name]

    failed: list[str] = []

    def hold(ok: bool, what: str) -> None:
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failed.append(what)

    def tool(name: str, *args, env: dict[str, str] | None = None) -> subprocess.CompletedProcess:
        return subprocess.run([str(BIN / "palladion"), *map(str, args)], env=env or at(name), capture_output=True, text=True)

    look = ["--preset", a.preset, "--size", a.size]
    measured: dict = {}
    try:
        t0 = time.perf_counter()
        b = Bench(scratch, at("origin"), a.preset, a.size)
        scene = scratch / "simulated"
        scene.mkdir()
        (scene / "scene.py").write_text(SIMULATED)
        package = b.build(scene)

        def render(name: str, frames: str, *flags: str) -> dict[int, bytes]:
            out = scratch / "raw"
            shutil.rmtree(out, ignore_errors=True)
            p = tool(name, "render", package, *look, "--out", out, *(["--frames", frames] if frames else []), *flags,
                     env=pictures_env(at(name)))
            if p.returncode:
                sys.exit(f"palladion render exited {p.returncode}: {p.stderr[-3000:]}")
            return frames_of(out)

        whole = render("origin", "", "--no-cache")
        hold(len(whole) == 600 and len(set(whole.values())) > 590, f"{len(whole)} frames of a baked simulation, "
             f"{len(set(whole.values()))} of them different")
        shards: dict[int, bytes] = {}
        for i, (first, end) in enumerate(SHARDS):
            shards |= render(f"shard{i}", f"{first}-{end - 1}")
        hold(shards == whole, "drawn in shards 0:137, 137:419 and 419:600, each cold: the same bytes")
        order = list(range(600))
        random.Random(7).shuffle(order)
        hold(render("shuffled", ",".join(map(str, order))) == whole, "drawn in a shuffled order: the same bytes")
        hold(render("shuffled", "") == whole, "served from that run's cache: the same bytes")

        # The narrated scene, by workers.
        narrated = scratch / "narrated"
        write_scene(narrated, 2)
        package = b.build(narrated)
        origin, listing, _ = b.master(package, scratch / "origin.mp4")
        total = len(listing["frames"])
        cuts = [0, total // 3 + 7, total * 2 // 3 - 11, total]
        dirs = []
        made = []
        for i, (first, end) in enumerate(zip(cuts, cuts[1:], strict=False)):
            dirs.append(scratch / f"worker{i}")
            p = tool(f"worker{i}", "chunks", package, *look, "--frame-range", f"{first}:{end}", "--out", dirs[-1])
            if p.returncode:
                sys.exit(f"palladion chunks exited {p.returncode}: {p.stderr[-3000:]}")
            made.append(json.loads(p.stdout))
        # A sequence of frames that comes again is one entry, made by each worker that has it in its range.
        keys = {d.name for x in dirs for d in x.iterdir()}
        hold(keys == {c["key"] for c in listing["chunks"]} and sum(m["frames"] for m in made) == total and
             [m["chunks"] for m in made] == [sum(lo <= c["first"] < hi for c in listing["chunks"])
                                             for lo, hi in zip(cuts, cuts[1:], strict=False)],
             f"three workers cover the video's {len(listing['chunks'])} chunks, each once: {[m['chunks'] for m in made]}")
        joined = [x for d in dirs for x in ("--chunks", str(d))]
        joiner = Bench(scratch, at("joiner"), a.preset, a.size)
        result, after, _ = joiner.master(package, scratch / "joined.mp4", *joined)
        e = result["encode"]
        by_key = {d.name: next(d.glob("stream.*")) for x in dirs for d in x.iterdir()}
        hold(e["chunks_made"] == 0 and e["rendered"] == 0 and e["chunks_taken"] == len(keys) and
             frame_md5(scratch / "joined.mp4") == [h for c in after["chunks"] for h in frame_md5(by_key[c["key"]])] and
             (scratch / "joined.vtt").read_bytes() == (scratch / "origin.vtt").read_bytes(),
             "the master of their chunks draws nothing, and is their frames with the origin's captions")
        measured["joined"] = result

        # Another engine's.
        strange = scratch / "strange"

        def seal(name: str, value: str) -> str:
            key = sorted(d.name for d in strange.iterdir())[0]
            subprocess.run([str(ROOT / "build/release/cpp/media/pld-chunk-seal"), str(strange), key, name, value], check=True)
            return key

        def refused(name: str, value: str, says: str) -> None:
            shutil.rmtree(strange, ignore_errors=True)
            shutil.copytree(dirs[1], strange)
            key = seal(name, value)
            out = scratch / "refused.mp4"
            p = subprocess.run(joiner.command(package, out, "--no-cache", "--chunks", str(strange)), env=at("joiner"),
                               capture_output=True, text=True)
            hold(p.returncode == 1 and key in p.stderr and says in p.stderr and not out.exists(), f"another {name}: refused by name")

        other = "ab" * 32
        refused("shader_pack", other, f"shader_pack {other}")
        refused("colour_config", other, f"colour_config {other}")
        refused("engine_build", other, f"--accept-build {other}")
        key = seal("render_epoch", other)
        result, theirs, _ = joiner.master(package, scratch / "accepted.mp4", "--no-cache", "--chunks", str(strange),
                                          "--accept-build", other)
        hold(result["encode"]["chunks_taken"] == len(list(dirs[1].iterdir())) and
             all((c["render_epoch"] == other) == (c["key"] == key) for c in theirs["chunks"]),
             "another engine build, named: taken, and listed under its own render epoch")
        p = tool("worker1", "chunks", package, *look, "--frame-range", f"{cuts[1]}:{cuts[2]}", "--no-cache", "--out", strange)
        hold(p.returncode == 0 and json.loads(p.stdout)["made"] == 1 and f"render_epoch {other}" not in
             (strange / key / "record").read_text(), "a worker run again replaces what another engine left in its directory")
        victim = by_key[after["chunks"][0]["key"]]
        data = bytearray(victim.read_bytes())
        data[-20] ^= 0xFF
        victim.write_bytes(data)
        result, _, said = joiner.master(package, scratch / "mended.mp4", "--no-cache", *joined)
        hold(result["encode"]["chunks_made"] == 1 and "damaged" in said, "a damaged chunk of a worker's is encoded again")

        # The second machine.
        away = scratch / "away"
        away.mkdir()
        for name in ("palladion", "palladiond"):
            shutil.copy(BIN / name, away)
        shutil.copy(package, away / "scene.pldn")
        out_of([sys.executable, "-m", "palladion_materializer.cli", "closure", "export", "--package", package,
                "--palladion", BIN / "palladion", away / "blobs"],
               env={**at("origin"), "PYTHONPATH": os.pathsep.join(MODULES)})
        (runtimes / "away").mkdir(mode=0o700)
        bare = {"PATH": "/nonexistent", "HOME": "/nonexistent", "PALLADION_RUNTIME_DIR": str(runtimes / "away"),
                "PALLADION_BLOB_ROOT": str(away / "blobs"), "PALLADION_CACHE_DIR": str(away / "cache")}
        # What the binaries load and run from the dependency install: its libraries and its ffmpeg.
        for k in ("PALLADION_INSTALL", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "VK_DRIVER_FILES", "VK_ICD_FILENAMES",
                  "PALLADION_LOAD_CEILING", "PALLADION_LOAD_STOP", "PALLADION_FRAME_PATH", "PALLADION_2D", "PALLADION_GPU_ADAPTER"):
            if k in os.environ:
                bare[k] = os.environ[k]
        offline = ["/usr/bin/unshare", "-rn"] if sys.platform == "linux" else []
        # Its daemon lives in the same namespace, so one shell runs the master and stops it.
        script = 'cd "$1" && ./palladion master scene.pldn "${@:2}" --out scene.mp4 --json; c=$?; ./palladion daemon stop >&2; exit $c'
        p = subprocess.run([*offline, "/bin/bash", "-c", script, "bash", str(away), *look], env=bare, capture_output=True, text=True)
        ok = p.returncode == 0
        theirs = json.loads((away / "scene.mp4.json").read_text()) if ok else {"frames": []}
        hold(ok and [f["render_key"] for f in theirs["frames"]] == [f["render_key"] for f in listing["frames"]] and
             (away / "scene.vtt").read_bytes() == (scratch / "origin.vtt").read_bytes() and
             len(frame_md5(away / "scene.mp4")) == total,
             f"mastered away from the checkout, with no Python{', no network' if offline else ''}: {total} frames, the "
             "same keys and captions" + ("" if ok else f": {p.stderr[-2000:]}"))
        measured.update(origin=origin, workers=made, wall_seconds=time.perf_counter() - t0, failed=failed)
        (a.out / "worker-check.json").write_text(json.dumps(measured, indent=2) + "\n")
    finally:
        for env in environments.values():
            for e in (env, pictures_env(env)):
                subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=e, capture_output=True)
        shutil.rmtree(scratch, ignore_errors=True)
        shutil.rmtree(runtimes, ignore_errors=True)
    print("failed: " + "; ".join(failed) if failed else "worker-check: all held")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
