#!/usr/bin/env python3
"""Every package this checkout can make, drawn on a card so that a kernel's wrong address shows, at a landing's closed head.

    tools/env python3 cpp/graph/check/walk.py --out DIR [--packages DIR] [--make] [--also SCRIPT] [--only REGEX] [--ways sharp,...]

It builds nothing: the release build (palladion, palladiond, pld-ir, graph-check) is there. The scenes are those of examples/ and
perf/c11, and each script that --also names (the scholar's, whose slot was read after its life, is perf/tools/rigs/scholar_shot.py on
the branch c2/scholar-shot-54). Each package is drawn in each way of WAYS, and a few are encoded besides, by the frame loop alone. Two
things are asked of every run:

  - Is it drawn? The device refuses a push whose pointer is null, and names the pipeline and the field. Under a fill a kernel that follows
    an address out of a slot whose life is over follows the pattern, and the card may be lost: that is a find, named with its package,
    and the walk goes on with a new daemon. Where a job ends with a lost card, the last lines say what was being drawn.
  - Is it the same under two fills? Each slot of a frame holds a pattern before its first declared use and after its last
    (DeviceOptions::fillLives), and slots share memory by their lives. A frame that a second pattern changes shows what nobody wrote, or
    what a slot held that was given up: the line says package, way and frame, and then the slot whose pattern shows, where the build
    takes PALLADION_GPU_FILL_SLOTS (gpu.h).

Two controls come first, and the run fails without them: graph-check's case that reads a slot which its pass doesn't declare comes out
wrong under either pattern, and a daemon started as these are fills slots at all (where the build can name them).

Not seen: Metal, which fills nothing; and a wrong read that changes no byte of the frames drawn. A scene that needs files which aren't
in the repository is left out, by name (run the make.py beside it first where it has one). Making the packages takes processors and drawing them a card, so they can be two
jobs: --make --packages DIR ends once DIR has the packages and the programs, and --packages DIR draws what is there.
"""
import argparse
import collections
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
# As floats a large one below nothing and a small one, as integers a large one and one that is large in another way.
WORDS = ("0xDEADBEEF", "0x3E800001")
WAYS = {
    "sharp": [],
    "steps": ["--shutter-steps", "8"],
    "areas": ["--edges", "areas"],
    "film": ["--preset", "master-1080p", "--shutter-angle", "180"],
    "light": ["--light", "all", "--light-samples", "16"],
}
CELLS = {"light": 4}  # frames of each package; 14 in the other ways
CODES = {"chunks8": ["--bits", "8"], "chunks10": ["--bits", "10"], "readback": ["--sink", "readback"]}
CODED = ("circle_area", "classroom", "found", "gearbox", "ripple", "street_lamps")  # flat, lit, narrated and moving ones
MADE = {"wide-2-history": "shapes"}  # scenes that read what the make.py beside them makes once, by hand, and the directory it makes
CONTROL = "GraphCheck.WhatIsFoundThroughAnAddressAsTheLivesAreFilled"
NAMED = 6  # finds whose slot is looked for; each takes a dozen draws of a frame

said = threading.Lock()


def say(*words) -> None:
    with said:
        print(*words, flush=True)


def tail(text: str, lines: int = 2) -> str:
    return " ".join(text.strip().splitlines()[-lines:])[-500:].replace(str(ROOT), ".").replace(str(Path.home()), "~")


def scenes(also: list[str]) -> dict[str, Path]:
    """The scripts by the names of their packages."""
    found = sorted((ROOT / "examples").glob("*/scene.py"))
    found += [s for part in ("library", "unseen", "wide") for s in sorted((ROOT / "perf/c11" / part).rglob("scene.py"))]
    names = {"-".join(s.parent.relative_to(ROOT).parts).removeprefix("examples-").removeprefix("perf-c11-"): s for s in found}
    for script in (Path(s).resolve() for s in also):
        name = script.stem if script.stem != "scene" else script.parent.name
        if name in names:
            sys.exit(f"walk: two scenes are called {name}: {names[name]} and {script}")
        names[name] = script
    return names


def environment() -> dict[str, str]:
    """The caller's, without fills of its own."""
    return {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GPU_FILL_")}


def make(a, at: Path) -> bool:
    """Each scene's package into at/keep, the programs that draw them into at/bin, and into at/made.json, last, what is there. Whether all is."""
    build = ROOT / a.build / "bin"
    (at / "bin").mkdir(parents=True, exist_ok=True)
    for name in ("palladion", "palladiond", "graph-check"):
        shutil.copy2(build / name, at / "bin" / name)
    head = subprocess.run(["git", "-C", ROOT, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    (at / "made.json").unlink(missing_ok=True)
    shutil.rmtree(at / "keep", ignore_errors=True)
    (at / "keep").mkdir()
    work = Path(tempfile.mkdtemp(prefix="pldw"))
    env = {**environment(), "PALLADION_RUNTIME_DIR": str(work), "PALLADION_CACHE_DIR": str(work / "cache"), "PALLADION_BLOB_ROOT": str(at / "blobs"), "PALLADION_GPU_ADAPTER": "none is asked for"}

    missing: list[str] = []

    def one(name: str, script: Path) -> str:
        done = subprocess.run([sys.executable, script, "--build", "--rehearse", "--no-cache", "--out", work / name], cwd=ROOT, env=env, capture_output=True, text=True)
        made = sorted((work / name).rglob("*.pldn")) if not done.returncode else []
        for p in made:  # a film has one for each shot
            shutil.move(p, at / "keep" / (f"{name}.pldn" if len(made) == 1 else f"{name}-{p.parent.name}.pldn"))
        shutil.rmtree(work / name, ignore_errors=True)
        if made:
            return "made"
        gone = tail(done.stderr, 1).startswith("FileNotFoundError") or (name in MADE and not (script.parent / MADE[name]).is_dir())
        if not gone:
            missing.append(name)
        say(f"{'left out' if gone else 'NOT MADE'}: {name}: {tail(done.stderr or done.stdout)}")
        return "left out for files that aren't here" if gone else "not made"

    try:
        with concurrent.futures.ThreadPoolExecutor(a.makers) as pool:
            tally = collections.Counter(pool.map(lambda s: one(*s), [(n, s) for n, s in scenes(a.also).items() if re.search(a.only, n)]))
    finally:
        subprocess.run([build / "palladion", "daemon", "stop", "--wait", "30"], env=env, capture_output=True)
        shutil.rmtree(work, ignore_errors=True)
    say("scenes: " + ", ".join(f"{n} {what}" for what, n in sorted(tally.items())))
    (at / "made.json").write_text(json.dumps({"head": head, "only": a.only, "missing": sorted(missing), "packages": sorted(p.name for p in (at / "keep").iterdir())}))
    return not missing


class Refused(Exception):
    pass


class Lost(Exception):
    """The daemon went away as it drew, whether or not a second one that its client started drew it after all."""


class Drawer:
    """The packages drawn by daemons of its own, one for each pattern."""

    def __init__(self, a, at: Path, driver: dict[str, str]):
        self.a, self.at, self.driver = a, at, driver
        self.home = Path(tempfile.mkdtemp(prefix="pldw"))  # short: a socket's path has a bound
        self.daemons: dict[str, dict[str, str]] = {}
        self.many: dict[str, int] = {}
        self.finds: list[str] = []

    def env(self, daemon: str, **more: str) -> dict[str, str]:
        if daemon not in self.daemons:
            runtime = self.home / daemon
            runtime.mkdir(mode=0o700)
            self.daemons[daemon] = {**environment(), "PALLADION_GPU_SHARE_MEMORY": "1", "PALLADION_BLOB_ROOT": str(self.at / "blobs"), **self.driver, **more, "PALLADION_FRAME_PATH": "loop",
                                    # A lost card names the pass that didn't end; and should this process be ended, its daemons don't hold the card for an hour.
                                    "PALLADION_MARKS": "1", "PALLADION_DAEMON_IDLE_EXIT": "120",
                                    "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(self.home / "caches" / daemon), "PALLADION_DAEMON": str(self.at / "bin/palladiond")}
        return self.daemons[daemon]

    def run(self, env: dict[str, str], command: str, package: Path, *more) -> subprocess.CompletedProcess:
        done = subprocess.run([self.at / "bin/palladion", command, package, "--no-cache", *map(str, more)], env=env, capture_output=True, text=True, timeout=self.a.each)
        if gone := [line for line in done.stderr.splitlines() if "went away" in line]:
            raise Lost(tail(gone[0]))
        return done

    def frames(self, package: Path, way: str) -> str:
        """Spread evenly from the first to the last; how many there are is in the refusal of one that isn't there."""
        if package.name not in self.many:
            done = self.run(self.env(WORDS[0], PALLADION_GPU_FILL_LIVES=WORDS[0]), "render", package, "--size", self.a.size, "--frames", "99999999", "--out", self.home / "none")
            many = re.search(r"outside the scene's (\d+)", done.stderr + done.stdout)
            if not many:
                raise Refused(f"exit {done.returncode}: {tail(done.stderr or done.stdout)}")
            self.many[package.name] = int(many[1])
        last, cells = self.many[package.name] - 1, CELLS.get(way, 14)
        return ",".join(map(str, sorted({round(i * last / (cells - 1)) for i in range(cells)})))

    def draw(self, env: dict[str, str], package: Path, way: str, frames: str | None = None) -> dict[str, bytes]:
        """The bytes of each frame or, of an encoded film, of each file."""
        out = Path(tempfile.mkdtemp(dir=self.home)) / "drawn"
        try:
            if way in CODES:
                done = self.run(env, "chunks", package, "--frame-range", "0:24", "--preset", "master-1080p", "--size", "960x540", *CODES[way], "--out", out)
            else:
                done = self.run(env, "render", package, "--no-reuse", "--size", self.a.size, *WAYS[way], "--frames", frames or self.frames(package, way), "--out", out)
            if done.returncode:
                raise Refused(f"exit {done.returncode}: {tail(done.stderr or done.stdout)}")
            if way in CODES:
                return {p.name: p.read_bytes() for p in sorted(out.rglob("*")) if p.is_file() and p.suffix != ".json"}
            asked = (frames or self.frames(package, way)).split(",")
            drawn = {str(r["frame"]): (out / r["file"]).read_bytes() for r in json.loads((out / "frames.json").read_text())["frames"]}
            w, h = map(int, self.a.size.split("x"))
            if drawn.keys() != set(asked) or any(len(b) != 4 * w * h for b in drawn.values()):
                raise Refused(f"{len(drawn)} frames for {len(asked)}, or not of {self.a.size}")
            return drawn
        finally:
            shutil.rmtree(out.parent, ignore_errors=True)

    def slots(self, package: Path, way: str, frame: str, named: list[str] | None = None) -> tuple[bytes, list[str]]:
        """One frame with the second pattern in the slots named and the first in the others, by a daemon of its own that lets no slots
        share, so that a pattern is one slot's; and every slot that was filled."""
        asked = self.home / "asked"
        asked.write_text("\n".join([WORDS[1], *(named or [])]) + "\n")
        filled = self.home / "asked.filled"
        filled.unlink(missing_ok=True)
        env = self.env("slots", PALLADION_GPU_FILL_LIVES=WORDS[0], PALLADION_GPU_FILL_SLOTS=str(asked))
        try:
            drawn = self.draw(env, package, way, frame)[frame]
        finally:
            self.stop(env)
        return drawn, sorted(set(filled.read_text().splitlines())) if filled.exists() else []

    def shows(self, package: Path, way: str, frame: str) -> str:
        """The first slot by name whose pattern changes the frame, those before it changed too."""
        base, names = self.slots(package, way, frame)
        if not names:
            return "this build names no slots"
        if self.slots(package, way, frame, names)[0] == base:
            return "no slot's while each has memory of its own"
        same, off = 0, len(names)
        while off - same > 1:
            at = (same + off) // 2
            same, off = (same, at) if self.slots(package, way, frame, names[:at])[0] != base else (at, off)
        return f"slot '{names[off - 1]}', one of {len(names)}"

    def compare(self, package: Path, way: str) -> tuple[str, str]:
        """What became of a package drawn one way, and the line that says so where it isn't well."""
        first, second = (self.draw(self.env(w, PALLADION_GPU_FILL_LIVES=w), package, way) for w in WORDS)
        if not first or first.keys() != second.keys():
            return "differs", f"{len(first)} and {len(second)} frames"
        off = [k for k in first if first[k] != second[k]]
        if not off:
            return "the same", ""
        try:
            again = self.draw(self.env(WORDS[0]), package, way)
        except (Refused, Lost, subprocess.TimeoutExpired):
            if way in CODES:
                raise
            again = {}  # that they differ is known already
        if way in CODES:  # a film's file and its record have a name and times of their own in them, by some routes
            off = [k for k in off if again.get(k) == first[k]]
            if not off:
                return "the same", ""
        tell = []
        for k in off:
            for w, drawn in zip(WORDS, (first, second)):
                if k == off[0]:
                    (self.a.out / f"{package.stem}.{way}.{k}.{w}").write_bytes(drawn[k])
            line = f"{k}"
            if len(first[k]) == len(second[k]) and len(first[k]) % 4 == 0 and way in WAYS:
                far = {i // 4 for i, (p, q) in enumerate(zip(first[k], second[k])) if p != q}
                line += f" ({len(far)} pixels, by up to {max(abs(p - q) for p, q in zip(first[k], second[k]))})"
            tell.append(line + ("" if again.get(k) == first[k] else " (another under the same pattern too)" if again else " (not drawn a third time)"))
        if way in WAYS:
            self.finds.append(f"{package.stem} {way} {off[0]}")
        return "differs", f"{len(off)} of {len(first)} frames: " + ", ".join(tell)

    def stop(self, env: dict[str, str]) -> None:
        subprocess.run([self.at / "bin/palladion", "daemon", "stop", "--wait", "30"], env=env, capture_output=True)

    def close(self) -> list[str]:
        """What the daemons' own logs say of a refused push or a lost device."""
        for env in self.daemons.values():
            self.stop(env)
        heard = set()
        for log in self.home.glob("*/*.log"):
            heard |= set(re.findall(r"pipeline '[^']*' is pushed a null pointer in [\w.]*|FRAME_LOOP_REFUSED[^\n]{0,200}|watchdog[^\n]{0,160}|marks: submission[^\n]{0,200}|VK_ERROR_DEVICE_LOST", log.read_text(errors="replace")))
        shutil.rmtree(self.home, ignore_errors=True)
        return sorted(heard)


def controls(drawer: Drawer, package: Path) -> bool:
    """Whether a slot that its pass doesn't declare shows, and whether these daemons fill theirs."""
    env = {**environment(), **drawer.driver, "PALLADION_REQUIRE_GPU": "1"}
    done = subprocess.run([drawer.at / "bin/graph-check", f"--gtest_filter={CONTROL}"], cwd=ROOT, env=env, capture_output=True, text=True, timeout=900)
    ran = re.search(r"^\[  PASSED  \] 1 test", done.stdout, re.M) and "SKIPPED" not in done.stdout
    say("control: a slot found through an address that isn't declared " + ("shows under either pattern" if ran else f"DOESN'T SHOW: {CONTROL} exit {done.returncode}: {tail(done.stdout + done.stderr, 6)}"))
    if b"PALLADION_GPU_FILL_SLOTS" not in (drawer.at / "bin/palladiond").read_bytes():
        say("this build names no slots, so it isn't shown that its daemons fill any")
        return bool(ran)
    try:
        many, why = len(drawer.slots(package, "sharp", "0")[1]), ""
    except (Refused, Lost, subprocess.TimeoutExpired) as e:
        many, why = 0, f": {tail(str(e))}"
    say(f"control: the daemon {'fills' if many else 'FILLS'} {many or 'NONE'} of {package.stem}'s slots{why}")
    return bool(ran and many)


def draw(a, at: Path) -> int:
    driver: dict[str, str] = {}
    if a.processor:
        sys.path.insert(0, str(ROOT / "cpp/gpu/testkit"))
        from run_on_processor import driver_environment
        driver = driver_environment(False, None)
    try:
        made = json.loads((at / "made.json").read_text())
    except OSError:
        sys.exit(f"walk: the packages in {at} weren't made to the end: make them again")
    if made["only"] not in (".", a.only) or [n for n in made["packages"] if not (at / "keep" / n).is_file()]:
        sys.exit(f"walk: not every package is in {at}: made with --only {made['only']}")
    packages = [at / "keep" / n for n in made["packages"] if re.search(a.only, Path(n).stem)]
    if not packages:
        sys.exit(f"walk: no packages in {at / 'keep'}")
    ways = a.ways.split(",")
    work = collections.deque((p, w) for w in ways for p in packages)
    if not a.processor:
        work.extend((p, w) for w in CODES if a.ways == ",".join(WAYS) for p in packages if p.stem in CODED)
    begun = time.monotonic()
    say(f"{len(packages)} packages made at {made['head'] or 'no commit'}, {a.ways}, {a.size}, {len(work)} runs under {WORDS[0]} and {WORDS[1]}")
    tally: collections.Counter = collections.Counter()
    took: collections.Counter = collections.Counter()
    finds: list[str] = []
    alone: list[tuple[Path, str, str]] = []  # to be drawn again with nothing beside it, and what became of it at first
    heard: set[str] = set()

    def judged(drawer: Drawer, package: Path, way: str) -> tuple[str, str]:
        try:
            return drawer.compare(package, way)
        except Lost as e:
            return "lost", str(e)
        except Refused as e:
            return ("refused by name" if "ALL_LIGHT_UNSUPPORTED" in str(e) else "not drawn"), str(e)
        except (subprocess.TimeoutExpired, OSError, ValueError, KeyError) as e:
            return "not drawn", f"{type(e).__name__} {tail(str(e))}"

    def shard() -> None:
        drawer = Drawer(a, at, driver)
        while True:
            with said:
                if not work:
                    break
                package, way = work.popleft()
            t = time.monotonic()
            say(f"{package.stem} {way}")  # what was being drawn, should the machine end this job for a card that it lost
            what, line = judged(drawer, package, way)
            with said:
                tally[what] += 1
                took[way] += time.monotonic() - t
                if what in ("lost", "not drawn"):
                    alone.append((package, way, what))
            if what != "the same":
                say(f"{what}: {package.stem} {way}: {line}")
        logs = drawer.close()
        with said:
            finds.extend(drawer.finds)
            heard.update(logs)

    one = Drawer(a, at, driver)
    red = controls(one, next((p for p in packages if p.stem == "circle_area"), packages[0]))
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for done in [pool.submit(shard) for _ in range(a.jobs)]:
            done.result()
    # What others on the card took from it is no fault of a package. A card that was lost stays a find: of two packages on it, which one's
    # shows here.
    for package, way, was in alone:
        what, line = judged(one, package, way)
        if was == "not drawn":
            tally[was] -= 1
            tally[what] += 1
        say(f"drawn alone, {what}: {package.stem} {way}" + (f": {line}" if line else ""))
    finds += one.finds
    for find in finds[:NAMED]:
        package, way, frame = find.split(" ")
        try:
            say(f"{package} {way} {frame} shows: {one.shows(at / 'keep' / f'{package}.pldn', way, frame)}")
        except (Refused, Lost, subprocess.TimeoutExpired, KeyError) as e:
            say(f"{package} {way} {frame}: no slot named: {type(e).__name__} {tail(str(e))}")
    heard.update(one.close())
    for line in sorted(heard):
        say("a daemon said:", line)
    say("; ".join(f"{way} {s / a.jobs:.0f} s" for way, s in took.items()))
    if made["missing"]:
        say("NOT MADE, so not drawn:", ", ".join(made["missing"]))
    say(f"{time.monotonic() - begun:.0f} s: " + ", ".join(f"{n} {what}" for what, n in sorted(tally.items()) if n) + ("" if red else "; NO CONTROL"))
    return 0 if red and not heard and not made["missing"] and not any(tally[w] for w in ("differs", "not drawn", "lost")) else 1


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--out", type=Path, default=Path("build/walk"), help="where the bytes of a frame that differs are kept")
    p.add_argument("--packages", type=Path, help="where the packages lie: made there if there are none (OUT/packages)")
    p.add_argument("--make", action="store_true", help="make the packages and end")
    p.add_argument("--also", action="append", default=[], metavar="SCRIPT", help="a scene's script beside the repository's")
    p.add_argument("--only", default=".", metavar="REGEX", help="packages by name")
    p.add_argument("--ways", default=",".join(WAYS))
    p.add_argument("--size", default="480x270")
    p.add_argument("--each", type=int, default=1200, metavar="SECONDS", help="the bound of one draw")
    p.add_argument("--jobs", type=int, default=2, help="packages drawn at once, each by two daemons")
    p.add_argument("--makers", type=int, default=max(1, int(os.environ.get("DEVCLOUD_CORES", os.cpu_count() or 1)) // 2), help="packages made at once")
    p.add_argument("--processor", action="store_true", help="on Mesa's processor driver, where there is no card (slow)")
    p.add_argument("--build", default="build/release")
    a = p.parse_args()
    if unknown := set(a.ways.split(",")) - WAYS.keys():
        p.error(f"no way called {', '.join(sorted(unknown))}: {', '.join(WAYS)}")
    a.out = a.out.resolve()
    a.out.mkdir(parents=True, exist_ok=True)
    at = (a.packages or a.out / "packages").resolve()
    if a.also and not a.make and (at / "keep").is_dir():
        p.error(f"--also is for making packages, and {at} has some: add --make")
    if a.make or not (at / "keep").is_dir():
        whole = make(a, at)
        if a.make:
            return 0 if whole else 1
    return draw(a, at)


if __name__ == "__main__":
    sys.exit(main())
