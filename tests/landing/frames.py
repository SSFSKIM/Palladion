#!/usr/bin/env python3
"""The frame loop's pictures of this landing against those of the landing before (docs/doperpowers/specs/
2026-12-11-below-package-design.md, `NA1`): which frames of a fixed set of scenes changed, by how much and where, and,
where the exact renderer draws the frame, which of the two is nearer to the exact picture.

    tools/env python3 tests/landing/frames.py --out DIR [--before REF|CHECKOUT] [--after REF|CHECKOUT] [SCENE ...]

Runs on the machine whose GPU is asked about. `--before` is what `main` holds on GitHub, unless a branch, a commit there
or a built checkout on this machine is named; it is built here, in a checkout kept from run to run
(~/.local/share/palladion-landing), so that a landing's build compiles what the last landing changed. `--after` is this
checkout's release build. Each side makes the packages of the same scripts (set.json) with its own SDK and draws them with
its own daemon, raw, before any encoder. The drawing is 20 to 40 seconds of the GPU: `--line` takes a shared machine's line
for that part alone.

Writes DIR/report.md, DIR/report.json (every frame's hash too), DIR/sheet-1.png and on (before, after and the difference
of one frame for each scene that looks different, first the frame whose mean brightness moved furthest, so that one gone
dark or empty is met at once) and, for changed frames, DIR/pictures/<frame>/: before.png,
after.png, difference.png (mid grey where nothing changed, 16 steps for each code) and close.png, the place that changed
most, enlarged. Exit status: 1 where a changed frame is clearly further from the exact picture than before
(pictures.py says what that is), and where the job couldn't do its work: a frame that this landing doesn't draw, no frame at all from the landing before, an exact renderer that is
missing or breaks. That something changed is no failure.
"""
from __future__ import annotations

import argparse
import fcntl
import json
import os
import pickle
import re
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from collections import Counter
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(HERE), str(ROOT / "tests/parity")]
import pictures  # noqa: E402
from measure import read_png, write_png  # noqa: E402

REPOSITORY = "https://github.com/SSFSKIM/Palladion.git"
HOME = Path(os.environ.get("PALLADION_LANDING_HOME") or Path.home() / ".local/share/palladion-landing")
TARGETS = ("palladion", "palladiond", "pld-ir")
SCRIPTS = ("examples", "perf/c11/unseen/1", "perf/c11/library/classroom", "perf/workloads/counts", "tests/landing/scenes")  # what set.json's lie in
PRESET = "master-1080p"
PICTURES_MB = 44  # of the 64 that a gate node may hand back
KEPT = ("HOME", "USER", "LOGNAME", "LANG", "TMPDIR", "SSL_CERT_FILE", "VK_DRIVER_FILES", "VK_ADD_LAYER_PATH", "PALLADION_DEPS",
        "PALLADION_MACHINE_ENV", "PALLADION_GPU_ADAPTER", "PALLADION_LOOP_FRAMES_MB", "PALLADION_BUILD_LOAD", "CMAKE_BUILD_PARALLEL_LEVEL")


NO_GPU = {"PALLADION_GPU_ADAPTER": "none is asked for"}  # a daemon opens the GPU with its first job, and packages need none


def say(text: str) -> None:
    print(text, flush=True)


def tail(text: str, lines: int = 6) -> str:
    return "\n".join(text.strip().splitlines()[-lines:])


@dataclass
class Tree:
    """One landing: a checkout with a release build, and a daemon of its own."""
    side: str
    root: Path
    commit: str
    work: Path
    runtime: Path
    env: dict[str, str] = field(init=False)
    other_scripts: set[str] = field(default_factory=set)  # the scenes it made with the script it holds, not the new landing's

    def __post_init__(self) -> None:
        self.bin = self.root / "build/release/bin"
        self.work.mkdir(parents=True, exist_ok=True)
        self.runtime.mkdir(mode=0o700, exist_ok=True)
        # Nothing of the caller's tools/env: another checkout's install, SDK and daemon.
        self.env = {k: v for k, v in os.environ.items() if k in KEPT or k.startswith(("PLD_", "PALLADION_GPU_"))} | {  # measurement only
            "PATH": "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin", "PALLADION_FRAME_PATH": "loop",
            "PALLADION_RUNTIME_DIR": str(self.runtime), "PALLADION_CACHE_DIR": str(self.work / "cache"),
            "PALLADION_DAEMON": str(self.bin / "palladiond"), "PYTHONDONTWRITEBYTECODE": "1"}

    def run(self, *cmd, **env: str) -> subprocess.CompletedProcess:
        return subprocess.run([str(self.root / "tools/env"), *map(str, cmd)], env=self.env | env, cwd=self.work, capture_output=True, text=True)

    def scripts(self) -> Path:
        """This landing's SDK beside the new landing's scripts, which find it from where they lie."""
        at = self.work / "scripts"
        if not at.exists():
            for d in SCRIPTS:
                shutil.copytree(ROOT / d, at / d, ignore=shutil.ignore_patterns("out", "*.render", "__pycache__"))
            (at / "python").symlink_to(self.root / "python")
        return at

    def package(self, name: str, about: dict) -> tuple[Path | None, str]:
        """The scene's package, or why there is none."""
        out = self.work / "packages" / name
        done = self.run("python3", self.scripts() / about["script"], *about.get("args", ()), "--build", "--out", out, **NO_GPU)
        if done.returncode and (own := self.root / about["script"]).exists() and own.read_bytes() != (ROOT / about["script"]).read_bytes():
            shutil.rmtree(out, ignore_errors=True)  # a script changed with the SDK: this landing has the one that goes with it
            self.other_scripts.add(name)
            done = self.run("python3", own, *about.get("args", ()), "--build", "--out", out, **NO_GPU)
        package = next((out / about.get("shot", "")).glob("*.pldn"), None)  # a film has a directory for each shot
        return (package, "") if done.returncode == 0 and package else (None, tail(done.stderr or done.stdout))

    def draw(self, package: Path | str, ask: Ask, out: Path) -> dict:
        """Raw frames of a package: {"hashes": {frame: hash}, "at": directory}, or {"refused": why}."""
        done = self.run(self.bin / "palladion", "render", package, "--preset", ask.preset, "--size", ask.size, *ask.shutter(),
                        "--frames", ",".join(map(str, ask.frames)), "--no-cache", "--out", out)
        if done.returncode:
            return {"refused": tail(done.stderr or done.stdout, 3)}
        rows = json.loads((out / "frames.json").read_text())["frames"]
        return {"files": {r["frame"]: str(out / r["file"]) for r in rows}, "hashes": {r["frame"]: r["blake3"] for r in rows}}

    def stop(self) -> None:
        self.run(self.bin / "palladion", "daemon", "stop")


@dataclass(frozen=True)
class Ask:
    scene: str
    size: str
    frames: tuple[int, ...]
    angle: int = 0  # degrees of shutter; 0: sharp
    preset: str = PRESET

    def shutter(self) -> list[str]:
        return ["--shutter-angle", str(self.angle)] if self.angle else ["--shutter-steps", "1"]

    def name(self, frame: int) -> str:
        return f"{self.scene}-{frame}-{self.size}" + (f"-blur{self.angle}" if self.angle else "") + (f"-{self.preset}" if self.preset != PRESET else "")


def asks(scenes: dict) -> list[Ask]:
    return [Ask(name, draw["size"], tuple(draw.get("frames", about["frames"])), draw.get("angle", 0), draw.get("preset", PRESET))
            for name, about in scenes.items() for draw in about["draws"]]


# ---------------------------------------------------------------- a landing's checkout
def git(*args, at: Path) -> str:
    done = subprocess.run(["git", *args], cwd=at, capture_output=True, text=True)
    if done.returncode:
        raise SystemExit(f"git {' '.join(args)}: {tail(done.stderr)}")
    return done.stdout.strip()


def boot() -> str:
    linux = Path("/proc/sys/kernel/random/boot_id")
    return linux.read_text() if linux.exists() else subprocess.run(["sysctl", "-n", "kern.boottime"], capture_output=True, text=True).stdout


def whole(cmd: list, **kw) -> int:
    """A build that ends with this program, compilers included, when it is stopped."""
    p = subprocess.Popen(cmd, start_new_session=True, **kw)
    try:
        return p.wait()
    except BaseException:
        os.killpg(p.pid, signal.SIGTERM)
        raise


def built(ref: str, slot: str, log: Path) -> tuple[Path, str]:
    """`ref` of the repository on GitHub, checked out and built in this machine's checkout for `slot`."""
    at = HOME / slot
    at.mkdir(parents=True, exist_ok=True)
    if not (at / ".git").exists():
        git("init", "-q", at=at)
    if re.fullmatch("[0-9a-f]{7,39}", ref):
        raise SystemExit(f"{ref}: GitHub gives a commit by its whole hash alone")
    git("fetch", "-q", "--depth", "1", REPOSITORY, ref, at=at)
    git("checkout", "-q", "-f", "--detach", "FETCH_HEAD", at=at)
    said = git("log", "-1", "--format=%h %s", at=at)
    # A build cut off by the machine going down can leave files of zeros that ninja takes for finished ones.
    build, cut = at / "build", at / ".building"
    if cut.exists() and cut.read_text() != boot():
        shutil.rmtree(build, ignore_errors=True)
    cut.write_text(boot())
    env = {k: os.environ[k] for k in KEPT if k in os.environ} | {"PATH": "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"}
    exact = ["pld-exact-flat"] if (at / "tests/reference/paint/tools/pld_exact_flat.cpp").exists() else []
    load = ["--", "-l", env["PALLADION_BUILD_LOAD"]] if env.get("PALLADION_BUILD_LOAD") else []
    steps = [["tools/env", "cmake", "--preset", "release"], ["nice", "-n", "10", "tools/env", "cmake", "--build", "--preset", "release", "--target", *TARGETS, *exact, *load]]
    install = subprocess.run(["tools/env", "--install-dir"], cwd=at, env=env, capture_output=True, text=True).stdout.strip()
    if not (Path(install) / "env.sh").exists():
        steps.insert(0, ["tools/bootstrap"])
    for again in (False, True):
        with log.open("w") as f:
            if all(whole(s, cwd=at, env=env, stdout=f, stderr=subprocess.STDOUT) == 0 for s in steps):
                break
        if again:
            raise SystemExit(f"{ref} ({said}) does not build:\n{tail(log.read_text(errors='replace'), 30)}")
        shutil.rmtree(build, ignore_errors=True)  # once more from nothing, in case the tree itself was the fault
    cut.unlink()
    return at, said


def described(root: Path) -> str:
    synced = root / ".pld-sync-commit"
    if synced.exists():
        return synced.read_text().strip()[:10]
    done = subprocess.run(["git", "log", "-1", "--format=%h %s"], cwd=root, capture_output=True, text=True)
    return done.stdout.strip() or "a checkout"


# ---------------------------------------------------------------- what is compared
def raw(path: str, size: str) -> np.ndarray:
    w, h = map(int, size.split("x"))
    return np.fromfile(path, np.uint8).reshape(h, w, 4)[..., :3]


def exact_picture(tool: Path, env: dict, package: Path, ask: Ask, frame: int, out: Path) -> tuple[np.ndarray | None, str, bool]:
    """The defined picture in codes, or why there is none, and whether that is no refusal but a fault."""
    steps = ["--steps", "8", "--angle", str(ask.angle)] if ask.angle else []
    done = subprocess.run([tool, package, "--frame", str(frame), "--size", ask.size, *steps, "--out", out], env=env, capture_output=True, text=True)
    if done.returncode:
        why = (done.stderr.strip().splitlines() or [f"exit {done.returncode}"])[-1]
        return None, why.removeprefix("refused: "), done.returncode != 3
    w, h = map(int, ask.size.split("x"))
    return np.fromfile(out / "picture.f32", "<f4").astype(np.float64).reshape(h, w, 3) * 255, "", False


def compared(job: tuple) -> dict:
    """One changed frame, in a process of its own: its numbers, its pictures on disk, the exact renderer's verdict."""
    ask, frame, before, after, package, tool, env, out = job
    a, b = raw(before, ask.size), raw(after, ask.size)
    new = before == after  # a frame that the landing before didn't draw: only how far it is from the exact one
    row = {} if new else pictures.change(a, b)
    if not new and not row["pixels"]:
        return row  # in the alpha channel alone, which no video has
    exact, why, broken = exact_picture(tool, env, package, ask, frame, out / "exact") if tool else (None, "no exact renderer here", True)
    if exact is None:
        row |= {"no_exact": why} | ({"exact_broken": True} if broken else {})
    elif new:
        row["off"] = pictures.off(b, exact)
    else:
        row["exact"] = pictures.judge(a, b, exact)
        row["verdict"] = pictures.word(row["exact"])
    if new:
        shutil.rmtree(out / "exact", ignore_errors=True)
        return row
    at = row["exact"]["worst"]["at"] if row.get("verdict") == "clearly further" else row["at"]
    out.mkdir(parents=True, exist_ok=True)
    write_png(out / "close.png", pictures.close(a, b, exact, at))
    write_png(out / "before.png", a)
    write_png(out / "after.png", b)
    write_png(out / "difference.png", pictures.difference(a, b))
    shutil.rmtree(out / "exact", ignore_errors=True)
    return row


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("scenes", nargs="*")
    p.add_argument("--out", type=Path)
    p.add_argument("--before", default="main")
    p.add_argument("--after", default=str(ROOT))
    p.add_argument("--set", type=Path, default=HERE / "set.json")
    p.add_argument("--exact", type=Path, help="the directory of the exact renderer (default: the new landing's build)")
    p.add_argument("--keep", type=Path, help="leave the packages and the raw frames in this new directory")
    p.add_argument("--line", default="", help="a command that waits for this machine's GPU and runs what follows it: only the drawing goes through it")
    p.add_argument("--draw", type=Path, help=argparse.SUPPRESS)
    a = p.parse_args()
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # so that its daemons and its files go with it
    if a.draw:
        draw(a.draw)
        return 0
    if not a.out:
        p.error("--out")
    a.out = a.out.resolve()
    a.out.mkdir(parents=True, exist_ok=True)
    scenes = json.loads(a.set.read_text())["scenes"]
    if unknown := set(a.scenes) - set(scenes):
        p.error(f"no scene {', '.join(sorted(unknown))} in {a.set}")
    scenes = {n: s for n, s in scenes.items() if not a.scenes or n in a.scenes}
    HOME.mkdir(parents=True, exist_ok=True)
    clock = {}

    def lap(name: str, since: float) -> None:
        clock[name] = round(time.monotonic() - since, 1)
        say(f"-- {name}: {clock[name]} s")

    given = {side: Path(asked).resolve() for side, asked in (("before", a.before), ("after", a.after)) if "/" in asked and Path(asked).is_dir()}
    with (HOME / "lock").open("w") as lock:
        if len(given) < 2:  # one run at a time: the checkout is one
            fcntl.flock(lock, fcntl.LOCK_EX)
        scratch = a.keep and a.keep.resolve() or Path(tempfile.mkdtemp(prefix="pld-landing-"))
        runtime = Path(tempfile.mkdtemp(prefix="pld-lf-", dir="/tmp"))  # short: a socket's path has 104 bytes
        trees: dict[str, Tree] = {}
        try:
            t = time.monotonic()
            for side, asked in (("before", a.before), ("after", a.after)):
                root, commit = (given[side], "") if side in given else built(asked, side, a.out / f"build-{side}.log")
                trees[side] = Tree(side, root, commit or described(root), scratch / side, runtime / side)
                say(f"{side}: {trees[side].commit}")
            lap("the landings built", t)
            return report(a, scenes, trees, scratch, clock, lap)
        finally:
            for tree in trees.values():
                tree.stop()
            shutil.rmtree(runtime, ignore_errors=True)
            if not a.keep:
                shutil.rmtree(scratch, ignore_errors=True)


def draw(scratch: Path) -> None:
    """Every frame of both landings, by each one's own daemon."""
    start, said = time.monotonic(), json.loads((scratch / "draw.json").read_text())
    trees = {side: Tree(side, Path(root), "", Path(work), Path(runtime)) for side, root, work, runtime in said["trees"]}
    made = {(side, n): (package, why) for side, n, package, why in said["made"]}
    todo = [Ask(n, size, tuple(frames), angle, preset) for n, size, frames, angle, preset in said["asks"]]
    drawn: dict[tuple[str, Ask], dict] = {}
    crossed: dict[Ask, dict] = {}
    try:
        for side, tree in trees.items():
            for ask in todo:
                package, why = made[side, ask.scene]
                drawn[side, ask] = tree.draw(package, ask, scratch / side / "frames" / ask.name(0)) if package else {"refused": f"no package: {why}"}
        # Where a landing's SDK writes another package, the new renderer's picture of the old package tells the two apart.
        for ask in todo:
            old = drawn["before", ask]
            if "files" in old and not said["same_package"][ask.scene] and old["hashes"] != drawn["after", ask].get("hashes"):
                crossed[ask] = trees["after"].draw(made["before", ask.scene][0], ask, scratch / "crossed" / ask.name(0))
    finally:
        for tree in trees.values():
            tree.stop()
    (scratch / "drawn.pickle").write_bytes(pickle.dumps((drawn, crossed, time.monotonic() - start)))


def report(a: argparse.Namespace, scenes: dict, trees: dict[str, Tree], scratch: Path, clock: dict, lap) -> int:
    t = time.monotonic()
    made: dict[tuple[str, str], tuple[Path | None, str]] = {}
    for tree in trees.values():
        tree.scripts()
    with ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 3)) as pool:
        jobs = {(side, n): pool.submit(tree.package, n, about) for n, about in scenes.items() for side, tree in trees.items()}
        made = {k: j.result() for k, j in jobs.items()}
    for tree in trees.values():
        tree.stop()
    lap("packages", t)

    todo = asks(scenes)
    same_package = {n: None not in (x := made["before", n][0], y := made["after", n][0]) and x.read_bytes() == y.read_bytes() for n in scenes}
    # The GPU's part in a process of its own, so that a machine's line for its GPU holds nothing else (--line).
    (scratch / "draw.json").write_text(json.dumps({
        "trees": [[side, str(tree.root), str(tree.work), str(tree.runtime)] for side, tree in trees.items()],
        "asks": [[k.scene, k.size, k.frames, k.angle, k.preset] for k in todo], "same_package": same_package,
        "made": [[side, n, str(package) if package else None, why] for (side, n), (package, why) in made.items()]}))
    if subprocess.run([*shlex.split(a.line), sys.executable, __file__, "--draw", scratch]).returncode:
        raise SystemExit("the frames were not drawn")
    drawn, crossed, seconds = pickle.loads((scratch / "drawn.pickle").read_bytes())
    lap("frames", time.monotonic() - seconds)  # without the wait for the line

    t = time.monotonic()
    tool = next((x for x in [(a.exact or trees["after"].bin) / "pld-exact-flat"] if x.exists()), None)
    rows, changed, fresh = [], {}, {}
    with ProcessPoolExecutor(max(2, (os.cpu_count() or 4) // 2)) as pool:
        for ask in todo:
            old, new = drawn["before", ask], drawn["after", ask]
            for f in ask.frames:
                row = {"name": ask.name(f), "scene": ask.scene, "frame": f, "size": ask.size, "angle": ask.angle, "same_package": same_package[ask.scene],
                       "before": old.get("hashes", {}).get(f), "after": new.get("hashes", {}).get(f)}
                rows.append(row)
                if "refused" in new:
                    row["state"], row["why"] = ("lost" if "files" in old else "drawn by neither"), new["refused"]
                elif "refused" in old:
                    row["state"], row["why"] = "new", old["refused"]
                    fresh[row["name"]] = pool.submit(compared, (ask, f, new["files"][f], new["files"][f], made["after", ask.scene][0], tool,
                                                                trees["after"].env, scratch / "pictures" / row["name"]))
                elif row["before"] == row["after"]:
                    row["state"] = "same"
                else:
                    row["state"] = "changed"
                    if ask in crossed:
                        across = crossed[ask].get("hashes", {}).get(f)
                        row["by"] = ("not told apart" if across is None else
                                     "the SDK" if across == row["before"] else "the renderer" if across == row["after"] else "both")
                    else:
                        row["by"] = "the renderer"
                    if any(ask.scene in tree.other_scripts for tree in trees.values()):
                        row["by"] = "another script"
                    changed[row["name"]] = pool.submit(compared, (ask, f, old["files"][f], new["files"][f], made["after", ask.scene][0], tool,
                                                                  trees["after"].env, scratch / "pictures" / row["name"]))
        for row in rows:
            if row["state"] == "changed":
                row |= changed[row["name"]].result()
            elif row["state"] == "new":
                row |= fresh[row["name"]].result()
    lap("comparison", t)

    # The sheets, then the pictures that fit: each frame's close-up, then whole pictures, in the report's order.
    first = sorted((r for r in rows if r.get("pixels")),
                   key=lambda r: (r.get("verdict") != "clearly further", -round(abs(r["brighter"]), 1), -r["shows_most"], -r["pixels"]))
    left = PICTURES_MB * 2**20 - sheets(first, scratch / "pictures", a.out)
    for files in (("close.png",), ("before.png", "after.png", "difference.png")):
        for r in first:
            at = scratch / "pictures" / r["name"]
            need = sum((at / f).stat().st_size for f in files)
            if need <= left:
                left -= need
                (a.out / "pictures" / r["name"]).mkdir(parents=True, exist_ok=True)
                for f in files:
                    shutil.copyfile(at / f, a.out / "pictures" / r["name"] / f)
            else:
                r["pictures_left_out"] = True
    device = next((d["device"] for d in [device_of(trees["after"])] if d), "")
    said = {"before": trees["before"].commit, "after": trees["after"].commit, "device": device, "seconds": clock, "rows": rows,
            "notes": {n: s["note"] for n, s in scenes.items() if "note" in s},
            "failures": failures(rows, tool)}
    (a.out / "report.json").write_text(json.dumps(said, indent=1) + "\n")
    text = table(said, first)
    (a.out / "report.md").write_text(text)
    say(text)
    return 1 if said["failures"] else 0


def sheets(first: list[dict], at: Path, out: Path) -> int:
    """DIR/sheet-N.png, eight scenes each; how many bytes they take."""
    scenes: dict[str, dict] = {}
    for r in first:
        if r["shown"] >= pictures.FEW:
            scenes.setdefault(r["scene"], r)
    rows, size = list(scenes.values()), 0
    for k in range(0, len(rows), 8):
        some = [(f"{r['name']}  brightness {r['brighter']:+.1f}  it shows in {r['shown']} pixels  {r.get('verdict') or 'no exact picture'}",
                 *(read_png(at / r["name"] / f"{side}.png") for side in ("before", "after"))) for r in rows[k:k + 8]]
        write_png(out / f"sheet-{k // 8 + 1}.png", pictures.sheet(some))
        size += (out / f"sheet-{k // 8 + 1}.png").stat().st_size
    return size


def failures(rows: list[dict], tool: Path | None) -> list[str]:
    """Why the job fails, in words."""
    def names(some: list[dict]) -> str:
        return ", ".join(r["name"] for r in some[:12]) + (f" and {len(some) - 12} more" if len(some) > 12 else "")

    out = []
    if some := [r for r in rows if r.get("verdict") == "clearly further"]:
        out.append(f"clearly further from the exact picture than before: {names(some)}")
    if some := [r for r in rows if r["state"] in ("lost", "drawn by neither")]:
        out.append(f"not drawn by this landing: {names(some)}")
    if not any(r["state"] in ("same", "changed", "lost") for r in rows):
        out.append("the landing before drew nothing, so nothing was compared")
    if not tool:
        out.append("no exact renderer (pld-exact-flat) in this landing's build")
    elif some := [r for r in rows if r.get("exact_broken")]:
        out.append(f"the exact renderer broke on {names(some)}: {some[0]['no_exact'][:200]}")
    return out


def device_of(tree: Tree) -> dict:
    for log in tree.runtime.rglob("*.log"):
        for line in log.read_text(errors="replace").splitlines():
            if "device: " in line:
                return {"device": line.split("device: ", 1)[1][:120]}
    return {}


def table(said: dict, changed: list[dict]) -> str:
    rows = said["rows"]
    count = {s: sum(r["state"] == s for r in rows) for s in ("same", "changed", "new", "lost", "drawn by neither")}
    unproven = [r for r in changed if "no_exact" in r]
    out = [f"# Frames against the landing before\n\nBefore: {said['before']}. After: {said['after']}. {said['device']}\n",
           f"{len(rows)} frames: {count['same']} the same bytes, {count['changed']} changed" +
           "".join(f", {count[s]} {w}" for s, w in (("new", "not drawn before"), ("lost", "**drawn before and not now**"), ("drawn by neither", "drawn by neither")) if count[s]) + "."]
    out += [f"\n**Fails: {why}.**" for why in said["failures"]]
    if changed:
        out += [f"\nOf the changed ones {sum(r['shown'] >= pictures.FEW for r in changed)} can be told from the old ones by eye; "
                f"{len(unproven)} have no exact picture to be judged by. The others against the exact one: "
                + (", ".join(f"{n} {word}" for word, n in Counter(r["verdict"] for r in changed if "verdict" in r).most_common()) or "none") + ".\n",
                "| Frame | Whole frame brighter by (codes) | Pixels | Largest, mean (codes) | Mean of R, G, B | Pixels where it shows | Most, at | Changed by | RMS from the exact picture | Verdict |",
                "|---|---|---|---|---|---|---|---|---|---|"]
        for r in changed:
            e = r.get("exact")
            exact = f"{e['rms'][0]:.3f} → {e['rms'][1]:.3f}" if e else ""
            seen = f"; visibly off {e['worse']} px more, {e['better']} px less" if e and (e["worse"] or e["better"]) else ""
            out.append(f"| {r['name']} | {r['brighter']:+.2f} | {r['pixels']} | {r['largest']}, {r['mean']} | {', '.join(f'{v:+.2f}' for v in r['signed'])} | {r['shown']} | "
                       f"{r['shows_most']} at {r['at'][0]}, {r['at'][1]} | {r['by']} | {exact}{seen} | {r.get('verdict') or 'no exact picture: ' + r['no_exact'][:90]} |")
        if any(r["by"] == "not told apart" for r in changed):
            out.append("\nNot told apart: the new renderer doesn't open the packages of the landing before, so a change is the renderer's or the SDK's.")
        if any(r["by"] == "another script" for r in changed):
            out.append("\nAnother script: the landing before can't run the scene's present script, so it drew the one it holds.")
        out += [f"\nKnown of {n}: {note}" for n, note in said["notes"].items() if any(r["scene"] == n for r in changed)]
    for state, title in (("lost", "Drawn before and not now"), ("new", "Not drawn before"), ("drawn by neither", "Drawn by neither")):
        if some := [r for r in rows if r["state"] == state]:
            why: dict[str, list[str]] = {}
            for r in some:
                far = f" ({r['off']['rms']:.2f} codes RMS from the exact picture, visibly off in {r['off']['pixels']} pixels)" if "off" in r else ""
                why.setdefault(" ".join(r["why"].split())[:300], []).append(r["name"] + far)
            out += [f"\n{title}:", *(f"- {', '.join(names)}: {reason}" for reason, names in why.items())]
    out.append("\n" + ", ".join(f"{k} {v:.0f} s" for k, v in said["seconds"].items()) + ".")
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    sys.exit(main())
