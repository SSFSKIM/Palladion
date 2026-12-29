#!/usr/bin/env python3
"""The first thing that is asked of a head: does it draw what authors write? A few small scenes, each as one still and as a
short film with the film's blur, made into packages by this checkout's SDK and drawn by its own daemon.

    tools/gate run first-pictures                                    # a worktree's head, built and asked on an L4 and on the mini
    tools/env python3 tests/landing/first.py --out DIR [SCENE ...]   # here: a machine with a release build and a GPU

A shader or a pipeline that the driver refuses, a kernel given a null pointer, a daemon that dies: no compiler and no CPU
test shows these, and any one drawn frame does. So it judges nothing but that each picture is there: drawn by the frame loop
(no other renderer steps in), in time, and not empty. How the pictures look is for tests/landing/frames.py and for eyes: DIR
has every still and every film. One daemon draws them all: two hold 14 GB, and a Mac of 16 GB then swaps until a picture is given up.

Exit status 1, and a line `FAILED ...` as each is met, for a scene that has no package, is refused, doesn't end, or is empty.
One failure stops nothing: the other scenes are drawn, by a new daemon where the last one is gone or hangs. A line `LATE ...` on a Mac
is for a picture that was drawn at the second try alone, because the GPU's watchdog ended the first; more than two are failures.
"""
from __future__ import annotations

import argparse
import contextlib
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
    "flat_footage": (OWN, ["flat_footage"], 24, 12),
    "footage": (OWN, ["footage"], 24, 12),
    # Pairs: each thing's own tests draw it without the other.
    "signs": (OWN, ["signs"], 24, 12),  # words in the world, in misty air
    "finished": (OWN, ["finished"], 24, 12),  # words in the world, under a film's finish
    "glass": (OWN, ["glass"], 24, 12),  # lines, and what one sees through
    "water": (OWN, ["water"], 24, 12),  # a sea, and a film's blur
    "cut": (OWN, ["cut"], 24, 12),  # cut bodies, and lamps with shadows
    "desk": (OWN, ["desk"], 24, 12),  # solids that stand on something, their shadows and the light from all round at their feet
    "looks": (OWN, ["looks"], 24, 12),  # shaders of the author's own on solids and copies, in marks, inside a log and in the space
    "worked": (OWN, ["worked"], 24, 12),  # solids made of solids and worn, on land with trees
    # One kind of thing in the space and nothing else, before a plain background.
    **{name: (OWN, [name], 24, 12) for name in ("lone_lines", "lone_words", "lone_cloud", "lone_surface", "lone_water", "lone_points")},
}
SIZE, PRESET, FILM = "1920x1080", frames.PRESET, 12  # frames of a film
# Seconds: a package's; the first picture's, for which a driver that has kept nothing may compile for minutes; and each other one's.
PACKAGE_S, FIRST_S, LIMIT_S = 240, 600, 120
TOO_LONG = 124
# How many pictures may be late here. The watchdog counts 20 s from when work is handed to the GPU, and a Mac that swaps may not have
# begun it by then. This goes when it counts from when the work begins on the card (item 8 of the GPU layer's plan, C12 N2).
LATE = 2 if sys.platform == "darwin" else 0
STALLED = re.compile(r"\[gpu\]\[\w+\] watchdog: (submission \d+ is outstanding on the device, .*)")
SMALL = (320, 180)  # what a film is read back as
LEAST = .005  # of a picture is to differ from its background: less is that alone, or with a label left on it


def drawn_share(picture: np.ndarray) -> float:
    """How much of a picture differs from its background, which is what most of its edge has."""
    p = picture.reshape(*picture.shape[:2], 3).astype(int)
    edge = np.concatenate([p[0], p[-1], p[:, 0], p[:, -1]])
    return float((np.abs(p - np.median(edge, axis=0)).max(2) > 8).mean())


class Fault(Exception):
    """Why a picture is not there."""


class Bounded(Tree):
    """A tree each of whose commands ends within `limit` seconds, with all that it started but a daemon, which is a session of its own."""
    limit = PACKAGE_S
    live: set[subprocess.Popen] = set()

    def run(self, *cmd, **env: str) -> subprocess.CompletedProcess:
        # Files and no pipes: a daemon that the command started would hold one open.
        with tempfile.TemporaryFile("w+", errors="replace") as out, tempfile.TemporaryFile("w+", errors="replace") as err:
            p = subprocess.Popen([str(self.root / "tools/env"), *map(str, cmd)], env=self.env | env, cwd=self.work, stdout=out, stderr=err,
                                 start_new_session=True)
            self.live.add(p)
            try:
                rc = p.wait(self.limit)
            except subprocess.TimeoutExpired:
                rc = TOO_LONG
                print(f"not ended after {self.limit} s", file=err, flush=True)
            finally:
                end(p)
                self.live.discard(p)
            for f in (out, err):
                f.seek(0)
            return subprocess.CompletedProcess(cmd, rc, out.read(), err.read())


def end(p: subprocess.Popen) -> None:
    if p.poll() is None:
        with contextlib.suppress(ProcessLookupError):
            os.killpg(p.pid, signal.SIGKILL)
        p.wait()


class Daemon:
    """This checkout's daemon, asked with a limit. One that lets it pass is ended, and the next question starts another."""

    def __init__(self, tree: Bounded):
        self.tree, self.next_limit, self.palladion = tree, FIRST_S, tree.bin / "palladion"
        self.late: list[str] = []  # the watchdog's words, for each command that it made late

    def stalls(self) -> list[str]:
        return [m[1] for f in self.tree.runtime.glob("*.log") for m in STALLED.finditer(f.read_text(errors="replace"))]

    def ask(self, *cmd) -> subprocess.CompletedProcess:
        self.tree.limit, self.next_limit = self.next_limit, LIMIT_S  # drawn or not, the driver has compiled then
        before = len(self.stalls())
        done = self.tree.run(self.palladion, *cmd)
        if done.returncode == TOO_LONG:
            self.tree.run(self.palladion, "daemon", "stop", "--wait", 5)
            raise Fault(f"not drawn after {self.tree.limit} s, and its daemon was stopped")
        if done.returncode:
            raise Fault(" ".join(tail(done.stderr or done.stdout, 3).split()) or f"exit {done.returncode}")
        # The command asks a new daemon where the first one dies.
        if gone := [x for x in done.stderr.splitlines() if "went away while" in x]:
            stalls = self.stalls()[before:]
            if not len(gone) == len(stalls) == 1 or len(self.late) == LATE:
                raise Fault(f"drawn at the second try alone: {'; '.join(gone + stalls)}")
            self.late += stalls
        return done


def by_the_loop(renderer: str | None, why: str | None = None) -> None:
    if renderer != "loop":
        raise Fault(f"drawn by the renderer {renderer!r} and not by the frame loop{f': {why}' if why else ''}")


def still(daemon: Daemon, package: Path, name: str, _fps: int, at: int, out: Path) -> float:
    ask, where = Ask(name, SIZE, (at,)), daemon.tree.work / "frames" / name
    daemon.ask("render", package, "--preset", PRESET, "--size", SIZE, *ask.shutter(), "--frames", at, "--no-cache", "--out", where)
    said = json.loads((where / "frames.json").read_text())
    by_the_loop(said.get("renderer"))
    picture = raw(str(where / said["frames"][0]["file"]), SIZE)
    write_png(out / f"{name}.png", picture)  # whole: a fault of a pixel's size is gone in a smaller one
    if (share := drawn_share(picture)) < LEAST:
        raise Fault(f"drawn, and empty: {share:.2%} of it is anything but its background")
    return share


def film(daemon: Daemon, package: Path, name: str, fps: int, at: int, out: Path) -> float:
    """Some of the scene's frames as `palladion master`, the author's own command, makes a video of them: a film of one shot."""
    from palladion.ir.container import read

    to, script = out / f"{name}.mp4", daemon.tree.work / f"{name}.film.json"
    script.write_text(json.dumps({"format": "palladion.film/2", "rate": [fps, 1], "passages": [], "music": [], "shots": [
        {"name": name, "package": os.path.relpath(package, script.parent), "package_hash": read(package.read_bytes()).package_hash.hex(),
         "first": at, "end": at + FILM}]}))
    done = daemon.ask("master", script, "--preset", PRESET, "--size", SIZE, "--shutter-angle", 180, "--no-cache", "--json", "--out", to)
    said = json.loads(done.stdout[done.stdout.index("{"):])["encode"]
    by_the_loop(said.get("renderer"), said.get("loop_refused"))
    w, h = SMALL
    back = subprocess.run(["ffmpeg", "-v", "error", "-i", to, "-vf", f"scale={w}:{h}:flags=area", "-f", "rawvideo",
                           "-pix_fmt", "rgb24", "-"], capture_output=True, timeout=LIMIT_S)
    pictures = np.frombuffer(back.stdout[:len(back.stdout) // (w * h * 3) * w * h * 3], np.uint8).reshape(-1, h, w, 3)
    if back.returncode or len(pictures) != FILM:
        raise Fault(f"its video has {len(pictures)} frames of {FILM}: {tail(back.stderr.decode(errors='replace'), 2)}")
    shares = [drawn_share(p) for p in pictures]
    if some := [at + k for k, share in enumerate(shares) if share < LEAST]:
        raise Fault(f"drawn, and empty at frame{'s' if len(some) > 1 else ''} {', '.join(map(str, some))}: "
                    f"{min(shares):.2%} is anything but the background")
    return min(shares)


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("scenes", nargs="*", metavar="SCENE", help=", ".join(SCENES))
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    if unknown := set(a.scenes) - set(SCENES):
        p.error(f"no scene {', '.join(sorted(unknown))}; there are {', '.join(SCENES)}")
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # so that its daemons and its files go with it
    pool = ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 3))
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    scenes = {n: s for n, s in SCENES.items() if not a.scenes or n in a.scenes}
    work = Path(tempfile.mkdtemp(prefix="pld-first-"))
    runtime = Path(tempfile.mkdtemp(prefix="pld-fp-", dir="/tmp"))  # short: a socket's path has 104 bytes
    # The daemon that makes the packages is told of no GPU (frames.NO_GPU), so the one that draws is another.
    maker, tree = (Bounded("first", ROOT, "", work, runtime / d) for d in ("p", "d"))
    tree.env |= {k: v for k, v in os.environ.items() if k.startswith("__GL_")}  # where the driver keeps what it compiles
    failed, late = [], []
    try:
        maker.scripts()
        daemon, start = Daemon(tree), time.monotonic()
        made = {n: pool.submit(maker.package, n, {"script": script, "args": args}) for n, (script, args, *_) in scenes.items()}
        for name, (_, _, fps, at) in scenes.items():
            package, why = made[name].result()
            for what, draw in (("still", still), ("film", film)):
                t, before = time.monotonic(), len(daemon.late)
                try:
                    if package is None:
                        raise Fault(f"no package: {' '.join(why.split())}")
                    share = draw(daemon, package, name, fps, at, out)
                    print(f"drawn {name} {what} {time.monotonic() - t:.1f} s, {share:.0%} of it beside its background", flush=True)
                    if daemon.late[before:]:
                        late.append(f"{name} {what}")
                        print(f"LATE {name} {what}: drawn at the second try alone: {daemon.late[-1]}", flush=True)
                except (Fault, subprocess.TimeoutExpired, OSError, ValueError, KeyError) as e:
                    failed.append(f"{name} {what}")
                    print(f"FAILED {name} {what}: {e if isinstance(e, Fault) else repr(e)}", flush=True)
                    if package is None:
                        break
        print(f"{2 * len(scenes)} asked for in {time.monotonic() - start:.0f} s, "
              + (f"{len(failed)} not drawn: {', '.join(failed)}" if failed else f"all drawn, in {out}")
              + (f"; {len(late)} late: {', '.join(late)}" if late else ""), flush=True)
        if failed or late:
            for k, log in enumerate(sorted(runtime.rglob("*.log"))):
                shutil.copyfile(log, out / f"daemon-{k}.log")
        return 1 if failed else 0
    finally:
        pool.shutdown(wait=False, cancel_futures=True)
        for p in list(Bounded.live):
            end(p)
        for side in (maker, tree):
            side.limit = 30
            side.stop()
        for d in (work, runtime):
            shutil.rmtree(d, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
