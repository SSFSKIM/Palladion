#!/usr/bin/env python3
"""The first thing that is asked of a head: does it draw what authors write? A few small scenes, each as one still and as a
short film with the film's blur, made into packages by this checkout's SDK and drawn by its own daemon.

    tools/gate run first-pictures                                    # a worktree's head, built and asked on an L4 and on the mini
    tools/env python3 tests/landing/first.py --out DIR [SCENE ...]   # here: a machine with a release build and a GPU

A shader or a pipeline that the driver refuses, a kernel given a null pointer, a daemon that dies: no compiler and no CPU
test shows these, and any one drawn frame does. So it judges nothing but that each picture is there: drawn by the frame loop
(no other renderer steps in), in time, and not empty. How the pictures look is for tests/landing/frames.py and for eyes: DIR
has every still and every film.

Exit status 1, and a line `FAILED ...` as each is met, for a scene that has no package, is refused, doesn't end, or is empty.
One failure stops nothing: the other scenes are drawn, by a new daemon where the last one is gone or hangs.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

import frames  # tests/landing/frames.py, beside this file
from frames import ROOT, Ask, Tree, raw, tail, write_png

OWN = "tests/landing/scenes/first.py"
# name: its script, the script's arguments, its frames a second, and the frame of the still, from which the film goes on. In the
# order they are drawn.
SCENES = {
    "default": (OWN, ["default"], 24, 12),
    "disc_method": ("examples/disc_method/scene.py", [], 60, 300),  # the 3D scene of docs/authoring.md: axes, a formula beside its place
    "gearbox": ("examples/gearbox/scene.py", [], 60, 100),  # lamps of its own, metal and glass
    "formula": (OWN, ["formula"], 24, 12),
    "paints": ("tests/landing/scenes/paints.py", [], 30, 30),  # gradients, clips, masks, blurs, shadows, glows
    "figure": (OWN, ["figure"], 24, 12),
    "copies": (OWN, ["copies"], 24, 12),
    "view": (OWN, ["view"], 24, 12),
    "globe": (OWN, ["globe"], 24, 12),
    "footage": (OWN, ["footage"], 24, 12),
}
SIZE, PRESET, FILM = "1920x1080", frames.PRESET, 12  # frames of a film
FIRST_S, LIMIT_S = 600, 120  # a driver that has kept nothing compiles for some 350 s before the first picture
SMALL = (320, 180)  # what a film is read back as


def empty(picture: np.ndarray) -> bool:
    """Whether less than a hundredth of it differs from what most of it is: a background alone, or with a label left on it."""
    p = picture.reshape(-1, 3).astype(int)
    return bool((np.abs(p - np.median(p, axis=0)).max(1) > 8).mean() < .01)


class Fault(Exception):
    """Why a picture is not there."""


class Daemon:
    """This checkout's daemon, asked with a limit. One that lets the limit pass is ended, and the next question starts another."""

    def __init__(self, tree: Tree):
        self.tree, self.limit, self.asked = tree, FIRST_S, 0

    def ask(self, *cmd) -> None:
        self.asked += 1
        said = self.tree.work / f"said-{self.asked}.txt"  # no pipe: a daemon that it started would hold one open
        pid = self.pid()
        with said.open("w") as f:
            try:
                rc = subprocess.run([str(self.tree.root / "tools/env"), *map(str, cmd)], env=self.tree.env, cwd=self.tree.work, stdout=f,
                                    stderr=subprocess.STDOUT, timeout=self.limit).returncode
            except subprocess.TimeoutExpired:
                if pid:
                    os.kill(pid, signal.SIGKILL)
                raise Fault(f"not drawn after {self.limit} s, and its daemon was ended") from None
            finally:
                self.limit = LIMIT_S  # drawn or not, the driver has compiled
        if rc:
            raise Fault(" ".join(tail(said.read_text(errors="replace"), 3).split()) or f"exit {rc}")

    def pid(self) -> int | None:
        """The daemon that will be asked, started when there is none; None when none starts, which the question then says."""
        done = self.tree.run(self.tree.bin / "palladion", "daemon", "start")
        m = re.search(r"palladiond pid (\d+)", done.stdout)
        return int(m[1]) if m else None


def still(daemon: Daemon, package: Path, name: str, _fps: int, at: int, out: Path) -> None:
    ask, where = Ask(name, SIZE, (at,)), daemon.tree.work / "frames" / name
    daemon.ask(daemon.tree.bin / "palladion", "render", package, "--preset", PRESET, "--size", SIZE, *ask.shutter(), "--frames", at,
               "--no-cache", "--out", where)
    row = json.loads((where / "frames.json").read_text())["frames"][0]
    picture = raw(str(where / row["file"]), SIZE)
    write_png(out / f"{name}.png", picture[::2, ::2])
    if empty(picture):
        raise Fault("drawn, and empty")


def film(daemon: Daemon, package: Path, name: str, fps: int, at: int, out: Path) -> None:
    """Some of the scene's frames as `palladion master`, the author's own command, makes a video of them: a film of one shot."""
    from palladion.ir.container import read

    to, script = out / f"{name}.mp4", daemon.tree.work / f"{name}.film.json"
    script.write_text(json.dumps({"format": "palladion.film/2", "rate": [fps, 1], "passages": [], "music": [], "shots": [
        {"name": name, "package": os.path.relpath(package, script.parent), "package_hash": read(package.read_bytes()).package_hash.hex(),
         "first": at, "end": at + FILM}]}))
    daemon.ask(daemon.tree.bin / "palladion", "master", script, "--preset", PRESET, "--size", SIZE, "--shutter-angle", 180, "--no-cache", "--out", to)
    w, h = SMALL
    back = subprocess.run(["ffmpeg", "-v", "error", "-i", to, "-vf", f"scale={w}:{h}:flags=area", "-f", "rawvideo",
                           "-pix_fmt", "rgb24", "-"], capture_output=True)
    pictures = np.frombuffer(back.stdout[:len(back.stdout) // (w * h * 3) * w * h * 3], np.uint8).reshape(-1, h, w, 3)
    if back.returncode or len(pictures) != FILM:
        raise Fault(f"its video has {len(pictures)} frames of {FILM}: {tail(back.stderr.decode(errors='replace'), 2)}")
    if some := [at + k for k, p in enumerate(pictures) if empty(p)]:
        raise Fault(f"drawn, and empty at frame{'s' if len(some) > 1 else ''} {', '.join(map(str, some))}")


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("scenes", nargs="*", metavar="SCENE", help=", ".join(SCENES))
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    if unknown := set(a.scenes) - set(SCENES):
        p.error(f"no scene {', '.join(sorted(unknown))}; there are {', '.join(SCENES)}")
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # so that its daemon and its files go with it
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    scenes = {n: s for n, s in SCENES.items() if not a.scenes or n in a.scenes}
    work = Path(tempfile.mkdtemp(prefix="pld-first-"))
    runtime = Path(tempfile.mkdtemp(prefix="pld-fp-", dir="/tmp"))  # short: a socket's path has 104 bytes
    # The daemon that makes the packages is told of no GPU (frames.NO_GPU), so the one that draws is another.
    maker, tree = (Tree("first", ROOT, "", work, runtime / d) for d in ("p", "d"))
    tree.env |= {k: v for k, v in os.environ.items() if k.startswith("__GL_")}  # where the driver keeps what it compiles
    failed = []
    try:
        maker.scripts()
        daemon, start = Daemon(tree), time.monotonic()
        with ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 3)) as pool:
            made = {n: pool.submit(maker.package, n, {"script": script, "args": args}) for n, (script, args, *_) in scenes.items()}
            for name, (_, _, fps, at) in scenes.items():
                package, why = made[name].result()
                for what, draw in (("still", still), ("film", film)):
                    t = time.monotonic()
                    try:
                        if package is None:
                            raise Fault(f"no package: {' '.join(why.split())}")
                        draw(daemon, package, name, fps, at, out)
                        print(f"drawn {name} {what} {time.monotonic() - t:.1f} s", flush=True)
                    except Fault as e:
                        failed.append(f"{name} {what}")
                        print(f"FAILED {name} {what}: {e}", flush=True)
                        if package is None:
                            break
        print(f"{2 * len(scenes)} asked for in {time.monotonic() - start:.0f} s, "
              + (f"{len(failed)} not drawn: {', '.join(failed)}" if failed else f"all drawn, in {out}"), flush=True)
        if failed:
            for k, log in enumerate(sorted(runtime.rglob("*.log"))):
                shutil.copyfile(log, out / f"daemon-{k}.log")
        return 1 if failed else 0
    finally:
        for t in (maker, tree):
            t.stop()
        for d in (work, runtime):
            shutil.rmtree(d, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
