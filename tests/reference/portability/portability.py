"""One render, however it is cut, interrupted or resumed (C9 M2; README.md says when to run it).

    python3 tests/reference/portability/portability.py PART... --out DIR [--scene NAME]
                                                [--seed N] [--no-render] [--jobs N] [--resume]

PART  order   the frames of a package in a shuffled order, as three uneven shards on fresh
              daemons, and before and after another project's edit of it in one daemon, equal the
              whole render's
      kill    a cached render whose daemon is killed once completes with the same frames and
              takes what was committed from the cache; killed twice, it ends in an error and the
              next command completes the same way; from both clients
      hang    a script whose measuring, build or typesetting never returns ends by itself and says
              what hung, the stuck daemon goes, and other sessions' jobs go on; one whose daemon
              dies there completes
      damage  every file under the cache root, and the blob store, truncated, zeroed or with a
              flipped bit: the next run draws the right frames or refuses with a message

`hang` needs no GPU, nor does `damage --no-render` (builds only). Each scene of a part is a task
of its own with its own daemons, runtime directory and cache root. Its result is printed and
written to DIR/<task>.json when it ends. `--resume` skips a task that DIR says passed with the same
palladiond; it does not look at the clients, the scenes or this script. Exit 0 when every task
passed. A failed task keeps its scratch directory and names it. `order` and `kill` need about
10 GB there ($TMPDIR).
"""

from __future__ import annotations

import argparse
import ctypes
import json
import os
import random
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import traceback
from concurrent.futures import ThreadPoolExecutor
from functools import partial
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
PALLADION = ROOT / "build" / "release" / "bin" / "palladion"
DAEMON = PALLADION.with_name("palladiond")
SETTINGS = ("--preset", "preview", "--size", "640x360")
FRAME_BYTES = 640 * 360 * 4
UNCACHED = ("--no-cache", "--no-reuse")

SCENES = {"foundation_seams": ROOT / "examples" / "foundation_seams" / "scene.py",
          "rig": HERE / "scenes" / "rig.py",
          "hold": HERE / "scenes" / "hold.py"}
# The neighbour of `order`: the same nodes and keys, with other colours and shapes.
EDITS = {"foundation_seams": (("color=TEAL", "color=YELLOW"), ("lambda x: x * x,", "lambda x: 0.8 * x * x,"),
                              ('"Area under a parabola"', '"Area under a parabola?"')),
         "rig": (('"#ffbc65"', '"#c04bff"'), ("limb(0.3, 1.8,", "limb(0.36, 1.5,"), ("elbow, 0.0, speed", "elbow, 0.5, speed")),
         "hold": (("Nothing moves", "Nothing stirs"), (r"e^{i\pi} + 1", r"e^{i\tau} - 1"))}


class Failed(Exception):
    pass


def until(what: str, ready, limit: float = 60, child: subprocess.Popen | None = None):
    """What `ready()` returns once that is true, or Failed after `limit` seconds. When `child` exits
    first, what `ready()` returns then, true or not."""
    stop = time.monotonic() + limit
    while not (got := ready()):
        if child is not None and child.poll() is not None:
            return ready()
        if time.monotonic() > stop:
            raise Failed(f"{what}: not within {limit:.0f} s")
        time.sleep(0.001)
    return got


def ps(*args: str) -> str:
    return subprocess.run(["ps", *args], capture_output=True, text=True, timeout=30).stdout


def finish(p: subprocess.Popen) -> str:
    """Ends a child that may still run, reaps it, and returns what it had said on stderr."""
    if p.poll() is None:
        p.kill()
    try:
        return p.communicate(timeout=10)[1].strip()
    except (subprocess.TimeoutExpired, ValueError):  # another process holds its pipe; or it was read before
        return ""


def ended(p: subprocess.Popen, status: int | None = 0, limit: float = 600) -> subprocess.CompletedProcess:
    """`p`'s output once it exits with `status` (any, for None) within `limit` seconds, or Failed."""
    command = " ".join(a if len(a) < 200 else a[:60] + "..." for a in p.args)
    try:
        out, err = p.communicate(timeout=limit)
    except subprocess.TimeoutExpired:
        raise Failed(f"{command}: still waiting after {limit:.0f} s, and ended by this check; it had said: "
                     f"{finish(p)[-1500:] or 'nothing'}") from None
    if status is not None and p.returncode != status:
        raise Failed(f"{command}: exit {p.returncode}, not {status}: {(err or out).strip()[-2500:]}")
    return subprocess.CompletedProcess(p.args, p.returncode, out, err)


def crashed(p: subprocess.CompletedProcess) -> bool:
    """A client that fell over, where it should have said what is wrong."""
    return p.returncode < 0 or "Traceback (most recent call last)" in p.stderr


class Machine:
    """What one user's sessions share: a runtime directory, a cache root and the daemon there."""

    def __init__(self, work: Path, name: str, **env: str):
        self.cache = work / f"{name}-cache"
        self.runtime = Path(tempfile.mkdtemp(prefix="pldp-", dir="/tmp"))  # short: it holds sockets
        self.env = {**os.environ, "PALLADION_DAEMON": str(DAEMON), "PALLADION_RUNTIME_DIR": str(self.runtime),
                    "PALLADION_CACHE_DIR": str(self.cache), "PALLADION_DAEMON_IDLE_EXIT": "300", **env}
        self.children: list[subprocess.Popen] = []

    def __enter__(self) -> Machine:
        return self

    def __exit__(self, *_) -> None:
        """Ends what still runs of this machine: the children, which could start a daemon, then the
        daemons, each by its pid, known as ours by the socket it was given."""
        for p in self.children:
            finish(p)

        def gone() -> bool:
            left = [int(line.split(None, 1)[0]) for line in ps("-axww", "-o", "pid=,args=").splitlines()
                    if "palladiond" in line and f"--socket {self.runtime}/" in line]
            for pid in left:
                end(pid)
            return not left

        until(f"the end of the daemons of {self.runtime} after SIGKILL", gone, 30)
        shutil.rmtree(self.runtime, ignore_errors=True)

    def start(self, *args, **env: str) -> subprocess.Popen:
        """Runs `args`; an `--out` among them is a new directory, so nothing in it is an earlier run's."""
        if "--out" in args:
            Path(args[args.index("--out") + 1]).mkdir(parents=True)
        self.children.append(p := subprocess.Popen([str(a) for a in args], cwd=ROOT, env={**self.env, **env}, text=True,
                                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE))
        return p

    def run(self, *args, status: int | None = 0, **env: str) -> subprocess.CompletedProcess:
        return ended(self.start(*args, **env), status)

    def build(self, script: Path, out: Path, *flags, status: int | None = 0, **env: str) -> subprocess.CompletedProcess:
        return self.run(sys.executable, script, *(flags or ("--build",)), "--out", out, status=status, **env)

    def package(self, script: Path, out: Path, **env: str) -> Path:
        self.build(script, out, **env)
        return out / f"{script.stem}.pldn"

    def daemons(self) -> list[int]:
        """Every daemon started here, in order, from the log they share."""
        return [int(p) for log in self.runtime.glob("*.log")
                for p in re.findall(r"palladiond\[(\d+)\]: serving", log.read_text(errors="replace"))]

    def entries(self, kind: str = "frames/*/*/*.frame") -> dict[Path, tuple[int, int]]:
        """The cache's committed entries, frames or `kind`, each with what changes if it is written again."""
        out = {}
        for p in self.cache.glob(kind):
            s = p.stat()
            out[p] = (s.st_ino, s.st_mtime_ns)
        return out


def last(said: str) -> str:
    """The last thing a client said, before the line that only names the output directory."""
    lines = [x for x in said.strip().splitlines() if not re.match(r"palladion: (failed|done): /", x)]
    return lines[-1] if lines else "nothing"


def end(pid: int) -> None:
    try:
        os.kill(pid, signal.SIGKILL)
    except ProcessLookupError:
        pass


# ------------------------------------------------------------------------------- frames


def report(out: Path, job: str) -> dict:
    """What a script's report says of one of its jobs."""
    return next(j for j in json.loads((out / "report.json").read_text())["jobs"] if j["job"] == job)


def every(package: Path) -> range:
    """A package's frames, by the report of the build that wrote it."""
    n = report(package.parent, "build")["frames"]
    if n <= 0:
        raise Failed(f"{package}: built with {n} frames")
    return range(n)


def manifest(out: Path, asked) -> dict[int, dict]:
    """A render's rows by frame. The daemon writes them as it delivers: they are the frames asked
    for, each once, in the order asked, or Failed."""
    rows, asked = json.loads((out / "frames.json").read_text())["frames"], list(asked)
    if (got := [f["frame"] for f in rows]) != asked:
        at = next((i for i, (g, a) in enumerate(zip(got, asked)) if g != a), min(len(got), len(asked)))
        raise Failed(f"{out}: {len(got)} frames delivered for the {len(asked)} asked for; from row {at} on they are "
                     f"{got[at:at + 5]}, not {asked[at:at + 5]}")
    return {f["frame"]: f for f in rows}


def counts(client: str, stdout: str, out: Path, asked) -> dict[str, int]:
    """What a render says of its frames, the script's in its report, the native client's printed:
    as many as were `asked` for, each from one source, or Failed."""
    if client == "script":
        c = report(out, "render")
    else:
        m = re.search(r"rendered (\d+) of (\d+) frames \((\d+) reused, (\d+) cached\).*backend errors (\d+)", stdout)
        if not m:
            raise Failed(f"palladion render reported no counts: {stdout.strip()!r}")
        c = dict(zip(("rendered", "frames", "reused", "cached", "backend_errors"), map(int, m.groups())))
    if not c["rendered"] + c["reused"] + c["cached"] == c["frames"] == len(asked) or c["backend_errors"]:
        raise Failed(f"{out}: asked for {len(asked)} frames, the render counts {c}")
    return c


def render(m: Machine, package: Path, out: Path, frames=None) -> Path:
    """An uncached render, which must draw each frame it was asked for (every one, for None)."""
    asked = every(package) if frames is None else frames
    flags = () if frames is None else ("--frames", f"{asked[0]}-{asked[-1]}" if isinstance(asked, range) else
                                       ",".join(map(str, asked)))
    p = m.run(PALLADION, "render", package, "--out", out, *SETTINGS, *UNCACHED, *flags)
    c = counts("palladion", p.stdout, out, asked)
    if c["rendered"] != len(asked):
        raise Failed(f"{out}: an uncached render drew {c['rendered']} of {len(asked)} frames")
    manifest(out, asked)
    return out


def differences(what: str, whole: range, want: Path, got: Path, frames=None) -> list[str]:
    """`got`'s raw frames, those asked for, against `want`'s, the `whole` scene's, bit for bit: at
    most one line, on the first that differs. `got`'s frames are deleted when they all agree (a
    scene's are 1.5 GB)."""
    frames = whole if frames is None else frames
    a, b = manifest(want, whole), manifest(got, frames)
    pair = lambda f: (want / a[f]["file"], got / b[f]["file"])  # noqa: E731
    pixels = lambda p: x if len(x := p.read_bytes()) == FRAME_BYTES else None  # noqa: E731
    with ThreadPoolExecutor(8) as pool:
        same = list(pool.map(lambda f: pixels(pair(f)[0]) == pixels(pair(f)[1]) is not None, frames))
    bad = [f for f, s in zip(frames, same) if not s]
    if not bad:
        shutil.rmtree(got)
        return []
    f = bad[0]
    x, y = (np.fromfile(p, np.uint8).astype(int) for p in pair(f))
    how = f"{x.size} bytes against {y.size}"
    if x.size == y.size == FRAME_BYTES:
        by = np.abs(x - y).reshape(-1, 640, 4).max(axis=2)
        rows, cols = np.nonzero(by)
        how = (f"{rows.size} pixels differ by up to {by.max()} codes, in x {cols.min()}-{cols.max()}, "
               f"y {rows.min()}-{rows.max()}")
    keys = "the same render key" if a[f]["render_key"] == b[f]["render_key"] else "another render key"
    return [f"{what}: {len(bad)} of {len(frames)} frames differ, first {bad[:5]}; frame {f} ({keys}): {how} "
            f"({pair(f)[0]} against {pair(f)[1]})"]


# -------------------------------------------------------------------------------- order


def edit(scene: str, root: Path) -> Path:
    """The scene with its EDITS made, under a project root of its own."""
    script = SCENES[scene]
    out = root / scene / script.name
    if script.name == "scene.py":  # an example: its lock directory and the project file come along
        shutil.copytree(script.parent, out.parent)
        shutil.copy(ROOT / "examples" / "palladion.json", root)
    out.parent.mkdir(parents=True, exist_ok=True)
    text = script.read_text()
    for old, new in EDITS[scene]:
        if old not in text:
            raise Failed(f"the edit of {scene} finds no {old!r} in {script}")
        text = text.replace(old, new)
    out.write_text(text)
    return out


def order(scene: str, work: Path, rng: random.Random, notes: list[str], bad: list[str]) -> None:
    script = SCENES[scene]
    edited = edit(scene, work / "other")
    with Machine(work, "shared") as m:
        package = m.package(script, work / "a")
        frames, whole = every(package), render(m, package, work / "whole")
        n = len(frames)
        shuffled = rng.sample(frames, n)
        bad += differences("shuffled", frames, whole, render(m, package, work / "shuffled", shuffled), shuffled)

        neighbour = m.package(edited, work / "b", PALLADION_CACHE_DIR=str(work / "other" / "cache"))
        with Machine(work, "alone") as alone:
            want = render(alone, neighbour, work / "edit-alone")
        theirs = every(neighbour)
        a, b = ([f["blake3"] for f in manifest(d, r).values()] for d, r in ((whole, frames), (want, theirs)))
        changed = sum(x != y for x, y in zip(a, b))
        notes.append(f"{n} frames, {len(set(a))} distinct; the edit changes {changed}")
        if changed < n / 2:
            raise Failed(f"the edit changes only {changed} of {n} frames: it is no neighbour to test with")
        bad += differences("the edit in the daemon that drew the scene, against a daemon of its own", theirs,
                           want, render(m, neighbour, work / "edit-after"))
        shutil.rmtree(want)

        again = m.package(script, work / "again")
        if again.read_bytes() != package.read_bytes():
            bad.append(f"built again after the other project's build, the scene is another package ({again}, {package})")
        bad += differences("after the edit was built and drawn in the same daemon", frames, whole,
                           render(m, package, work / "after"))
        if len(m.daemons()) != 1:
            bad.append(f"the shared daemon did not live through it: {m.daemons()} served")

    cuts = [0, n * 137 // 600, n * 419 // 600, n]
    for first, last in zip(cuts, cuts[1:]):
        with Machine(work, "shard") as m:
            shard = range(first, last)
            bad += differences(f"the shard {first}:{last} on a fresh daemon", frames, whole,
                               render(m, package, work / f"shard-{first}", shard), shard)


# --------------------------------------------------------------------------------- kill


def killed(m: Machine, p: subprocess.Popen, victim: int, entries: int) -> dict | None:
    """Kills `victim` once `entries` frames are committed; the entries it left, or None when the
    command had ended first. The daemon is stopped before the count, so none is committed unseen."""
    if not until(f"{entries} frames in the cache", lambda: p.poll() is None and len(m.entries()) >= entries, 300, p):
        return None
    os.kill(victim, signal.SIGSTOP)
    time.sleep(0.02)
    left = m.entries()
    os.kill(victim, signal.SIGKILL)
    return left


def kill(scene: str, work: Path, rng: random.Random, notes: list[str], bad: list[str]) -> None:
    script = SCENES[scene]
    with Machine(work, "reference") as m:
        package = m.package(script, work / "a")
        frames, whole = every(package), render(m, package, work / "whole")
    distinct = len({f["render_key"] for f in manifest(whole, frames).values()})

    def attempt(client: str, deaths: int, m: Machine, out: Path) -> bool:
        """One cached render whose daemon is killed `deaths` times; False when it was over first."""
        what = f"{client}, killed {'once' if deaths == 1 else 'twice'}"
        start = partial(m.start, *((sys.executable, script, "--render") if client == "script" else
                                   (PALLADION, "render", package)), *SETTINGS, "--out", out)

        def kept(before: dict, now: dict) -> None:
            if lost := [p.name for p, id_ in before.items() if now.get(p) != id_]:
                bad.append(f"{what}: {len(lost)} entries committed before a kill were lost or written again, "
                           f"first {lost[0]}")

        m.run(PALLADION, "daemon", "start")
        p, victims, left = start(), [], {}
        for _ in range(deaths):
            if not until("the replay's daemon", lambda: len(m.daemons()) > len(victims), child=p):
                raise Failed(f"{what}: it ended with no daemon to replay on: {ended(p, None).stderr.strip()[-1500:]}")
            victims.append(m.daemons()[-1])
            now = killed(m, p, victims[-1], rng.randint(len(left) + 1, max(len(left) + 1, distinct * 7 // 10)))
            if now is None:
                ended(p)
                return False
            kept(left, now)
            left = now
            if len(left) >= distinct:
                ended(p, None)
                return False
        done = ended(p, 0 if deaths == 1 else 3)
        said = done.stderr.split(f"palladiond pid {victims[-1]} went away while running job render")
        if len(said) < 2 or (deaths == 2 and str(victims[0]) not in said[-1]):
            bad.append(f"{what}: it does not say what it lost: {done.stderr.strip()[-1500:]}")
        if deaths == 2:
            notes.append(f"{what}: {last(done.stderr)}")
            shutil.rmtree(out)
            done = ended(start())
        c, now = counts(client, done.stdout, out, frames), m.entries()
        notes.append(f"{what} at {len(left)} of {distinct} entries: then {c['cached']} cached, {c['rendered']} rendered, "
                     f"{c['reused']} reused")
        if c["cached"] < len(left):
            bad.append(f"{what}: {len(left)} of {distinct} frames were committed before the kill, and the run that "
                       f"completed took {c['cached']} from the cache and rendered {c['rendered']}")
        kept(left, now)
        if len(now) != distinct:
            bad.append(f"{what}: {len(now)} entries at the end, for {distinct} distinct frames")
        bad.extend(differences(what, frames, whole, out))
        return True

    for client in ("script", "palladion"):
        for deaths in (1, 2):
            for i in range(6):
                name = f"{client}-{deaths}-{i}"
                with Machine(work, name) as m:
                    if attempt(client, deaths, m, work / name):
                        break
            else:
                bad.append(f"{client}: in 6 attempts the render ended before {deaths} kills, so nothing was tested")


# --------------------------------------------------------------------------------- hang


def hooked(job: str, sig: str, times: int, delay: float = 0) -> dict[str, str]:
    return {"PLD_HOOK": f"{job}:{sig}:{times}:{delay}", "PYTHONPATH": f"{HERE / 'hook'}:{os.environ.get('PYTHONPATH', '')}"}


def stat(pid: int) -> str:
    """`ps`'s state of a process: T for a stopped one, nothing for one that is gone."""
    return ps("-o", "stat=", "-p", str(pid)).strip()


class HeldTypesetter:
    """A daemon whose typesetting threads stop for good, the rest of it alive (Linux: ptrace holds
    a thread, where a signal stops the process whole). Used from one thread, as ptrace demands."""

    def __init__(self, m: Machine):
        self.held: list[int] = []
        socket = Path(m.run(PALLADION, "daemon", "status").stdout.split(" at ")[1].strip())
        self.daemon = m.start(DAEMON, "--socket", socket, "--idle-exit", "300")  # our child, so that ptrace is allowed
        if not until("the daemon's socket", socket.exists, child=self.daemon):
            raise Failed(f"the daemon ended before it served: {finish(self.daemon)[-1500:]}")

    def hold(self) -> None:
        """Called while the daemon is stopped; lets everything but its typesetting threads go on."""
        libc = ctypes.CDLL(None, use_errno=True)
        libc.ptrace.argtypes = [ctypes.c_long, ctypes.c_long, ctypes.c_void_p, ctypes.c_void_p]
        for t in Path(f"/proc/{self.daemon.pid}/task").iterdir():
            if (t / "comm").read_text().startswith("pld-typeset"):
                for request in (0x4206, 0x4207):  # PTRACE_SEIZE, PTRACE_INTERRUPT
                    if libc.ptrace(request, int(t.name), None, None):
                        raise Failed(f"ptrace: {os.strerror(ctypes.get_errno())}")
                self.held.append(int(t.name))
        if not self.held:
            raise Failed("the daemon has no thread named pld-typeset: nothing to hold")
        time.sleep(0.1)
        os.kill(self.daemon.pid, signal.SIGCONT)

    def gone(self) -> bool:
        """Whether the daemon has ended. A held thread stays until its tracer has seen it end."""
        for t in list(self.held):
            try:
                pid, status = os.waitpid(t, os.WNOHANG | 0x40000000)  # __WALL
            except ChildProcessError:
                self.held.remove(t)
                continue
            if pid and (os.WIFEXITED(status) or os.WIFSIGNALED(status)):
                self.held.remove(t)
        return not self.held and self.daemon.poll() is not None


def hang(where: str, work: Path, rng: random.Random, notes: list[str], bad: list[str]) -> None:
    """A `measure` or `build` job whose daemon stops answering, or the typesetting inside a build:
    the script ends in an error that says so, the stuck daemon goes (killed by the script's client,
    or by itself, since only its typesetting is held), and another session's build and the next one
    complete."""
    if where == "typeset" and sys.platform != "linux":
        notes.append("skipped: holding one thread needs Linux")
        return
    held, job = where == "typeset", "measure" if where == "measure" else "build"
    # The daemon's own limit, or the client's (a measurement's is fixed, at 60 s).
    limits = {"PALLADION_TYPESET_LIMIT": "5"} if held else {"PALLADION_BUILD_LIMIT": "8"}
    diagnosis = (r"typesetting did not end within 5 s .*hold\.py:\d+" if held else
                 rf"job {job} passed its deadline of {60 if where == 'measure' else 8}\.0 s .*replaces the one killed")
    with Machine(work, "hang", **limits) as m:
        if held:
            holder = HeldTypesetter(m)
            victim, gone = holder.daemon.pid, holder.gone
        else:
            m.run(PALLADION, "daemon", "start")
            victim = m.daemons()[0]
            gone = lambda: stat(victim)[:1] in ("", "Z")
        try:
            t0 = time.monotonic()
            p = m.start(sys.executable, SCENES["hold"], "--build", "--out", work / "a",
                        **hooked(job, "SIGSTOP", 1 if held else 99))
            if not until("the daemon's stop", lambda: p.poll() is None and stat(victim).startswith("T"), child=p):
                raise Failed(f"the script ended before its daemon was stopped: {ended(p, None).stderr.strip()[-1500:]}")
            if held:
                holder.hold()
            beside = None  # not for measure: its 60 s are longer than a new client waits for a stopped daemon's hello
            if where != "measure":
                beside = m.start(sys.executable, SCENES["rig"], "--build", "--out", work / "b")
            done = ended(p, None, 100)
            notes.append(f"ended after {time.monotonic() - t0:.0f} s, exit {done.returncode}: {last(done.stderr)}")
            if done.returncode == 0 or crashed(done) or not re.search(diagnosis, done.stderr):
                bad.append(f"exit {done.returncode}, with no word of what hung: {done.stderr.strip()[-1500:]}")
            t0 = time.monotonic()
            try:  # it gives its client 5 s to read the answer, and its jobs 2 s to return
                until(f"the end of the stuck daemon, pid {victim}, after its script's", gone, 20)
                notes.append(f"the stuck daemon was gone {time.monotonic() - t0:.1f} s later")
                if held and holder.daemon.returncode:
                    bad.append(f"the stuck daemon ended with status {holder.daemon.returncode}, not by its own exit")
            except Failed as e:
                bad.append(str(e))
            try:
                if beside is not None:
                    ended(beside, 0, 60)
            except Failed as e:
                bad.append(f"another session's build, sent meanwhile: {e}")
        finally:
            if not gone():
                end(victim)
                until("the end of the stuck daemon after SIGKILL", gone, 30)
        m.package(SCENES["hold"], work / "after")


def crash(work: Path, rng: random.Random, notes: list[str], bad: list[str]) -> None:
    """The daemon dies during a build: once at a random point, then twice. (During a measure:
    cpp/daemon/core/tests/py/test_daemon.py.)"""
    script = SCENES["rig"]
    with Machine(work, "crash") as m:
        want = m.package(script, work / "a").read_bytes()
        landed = tries = 0
        while landed < 5 and tries < 30:
            tries += 1
            out = work / f"b{tries}"
            done = m.build(script, out, **hooked("build", "SIGKILL", 1, rng.uniform(0, 0.02)))
            landed += "went away while running job build" in done.stderr
            if (out / "rig.pldn").read_bytes() != want:
                bad.append("the package built after a crash is not the undisturbed build's")
        notes.append(f"{landed} of {tries} kills landed inside a build")
        if not landed:
            bad.append("no kill landed inside a build")
        said = m.build(script, work / "twice", status=3, **hooked("build", "SIGKILL", 2)).stderr.strip()
        notes.append(f"two crashes: {last(said)}")
        if "went away while running job build; not run again" not in said:
            bad.append(f"two crashes: it does not say what it lost: {said[-1500:]}")
        if m.package(script, work / "after").read_bytes() != want:
            bad.append("the package built after two crashes is not the undisturbed build's")


# ------------------------------------------------------------------------------- damage


def flipped(b: bytes, rng: random.Random) -> bytes:
    out = bytearray(b)
    out[rng.randrange(len(b))] ^= 1 << rng.randrange(8)
    return bytes(out)


DAMAGE = {"empty": lambda b, rng: b"",
          "cut in half": lambda b, rng: b[:len(b) // 2],
          "one byte short": lambda b, rng: b[:-1],
          "zeros at full size": lambda b, rng: bytes(len(b)),
          "zeros after its first 4 KiB": lambda b, rng: b[:4096] + bytes(max(0, len(b) - 4096)),
          "a flipped bit": flipped}


def damage(scene: str, work: Path, rng: random.Random, notes: list[str], bad: list[str], *, rendering: bool) -> None:
    script = SCENES[scene]
    flags = ("--render", *SETTINGS) if rendering else ("--build",)
    with Machine(work, "damaged") as m:
        m.build(script, work / "whole", *flags)
        whole = work / "whole" / f"{script.stem}.pldn"
        package, frames, pristine = whole.read_bytes(), every(whole), work / "pristine"
        shutil.copytree(m.cache, pristine)
        kinds = {d.name: [f for f in d.rglob("*") if f.is_file()] for d in sorted(pristine.iterdir())}
        notes.append("under the cache root: " + ", ".join(
            f"{k} ({len(v)} files, {sum(f.stat().st_size > 4096 for f in v)} over 4 KiB)" for k, v in kinds.items()))
        typeset, drawn = m.entries("typeset/*/*"), m.entries()
        if not typeset or (rendering and not drawn):
            raise Failed(f"{len(typeset)} typesetting entries and {len(drawn)} frames in the cache: nothing to damage")
        # Undamaged they are used, or what follows would show nothing. A measurement not found is stored again.
        m.build(script, work / "intact", *flags)
        if m.entries("typeset/*/*") != typeset:
            raise Failed("with the cache intact, the build stored its measurements again")
        if rendering:
            c = counts("script", "", work / "intact", frames)
            notes.append(f"intact: {c['cached']} frames cached, {c['rendered']} rendered")
            if not c["cached"] or c["rendered"]:
                raise Failed("with the cache intact, the render did not take every frame from it")
            bad += differences("the cache intact", frames, work / "whole", work / "intact")
        for case, ((kind, files), (how, damaged)) in enumerate((k, d) for k in kinds.items() for d in DAMAGE.items()):
            # The typeset cache keeps no digest, by decision (tech-debt issue #2): a flipped bit there is
            # reported over several draws, and fails only by ending the daemon.
            what, known = f"every {kind} file: {how}", kind == "typeset" and how == "a flipped bit"
            if all(damaged(b := f.read_bytes(), rng) == b for f in files):
                continue  # no file is long enough for it
            changed = refused = 0
            for i in range(draws := 10 if known else 1):
                shutil.rmtree(m.cache)
                shutil.copytree(pristine, m.cache)
                for f in files:
                    (m.cache / f.relative_to(pristine)).write_bytes(damaged(f.read_bytes(), rng))
                out = work / f"out-{case}-{i}"
                p = m.build(script, out, *flags, status=None)
                if len(m.daemons()) != 1:
                    raise Failed(f"{what}: the daemon died: {p.stderr.strip()[-1500:]}")
                if p.returncode != 0:
                    refused += 1
                    notes.append(f"{what}: exit {p.returncode}: {last(p.stderr)}")
                    if not known or crashed(p) or last(p.stderr) == "nothing":  # a cache can always be made again
                        bad.append(f"{what}: exit {p.returncode}: {p.stderr.strip()[-1500:]}")
                elif (out / f"{script.stem}.pldn").read_bytes() != package:
                    changed += 1
                    if not known:
                        bad.append(f"{what}: the build made another package, with no message ({out})")
                elif rendering:
                    c = counts("script", "", out, frames)
                    notes.append(f"{what}: {c['cached']} frames cached, {c['rendered']} rendered")
                    bad += differences(what, frames, work / "whole", out)
            if known:
                notes.append(f"{what}, {draws} draws: {changed} made another package with no message, "
                             f"{refused} ended in an error")


def damaged_blob(work: Path, rng: random.Random, notes: list[str], bad: list[str]) -> None:
    script, store = SCENES["foundation_seams"], work / "store"
    with Machine(work, "blobs") as m:
        source = Path(m.run(PALLADION, "blob-root").stdout.strip())
        listed = json.loads(m.run(PALLADION, "blobs", m.package(script, work / "whole")).stdout)["blobs"]
        blob = listed[0]["id"].removeprefix("sha256:")
        path = Path("sha256") / blob[:2] / blob
        whole = (source / path).read_bytes()
        (store / path).parent.mkdir(parents=True)
        for i, (how, damaged) in enumerate(DAMAGE.items()):
            (store / path).write_bytes(damaged(whole, rng))
            p = m.build(script, work / f"out-{i}", status=None, PALLADION_BLOB_ROOT=str(store))
            said = p.stderr.strip()
            notes.append(f"the blob: {how}: exit {p.returncode}: {last(said)[:300]}")
            if p.returncode == 0 or blob not in said or crashed(p) or len(m.daemons()) != 1:
                bad.append(f"the blob: {how}: exit {p.returncode}, {len(m.daemons())} daemons, not a refusal that names "
                           f"it: {said[-1500:]}")
        (store / path).write_bytes(whole)
        m.package(script, work / "after", PALLADION_BLOB_ROOT=str(store))


# --------------------------------------------------------------------------------- main


def tasks(parts: list[str], scene: str | None, rendering: bool) -> dict:
    scenes = [scene] if scene else list(SCENES)
    out = {}
    for part in parts:
        if part == "hang":
            out |= {f"hang-{w}": partial(hang, w) for w in ("measure", "build", "typeset")}
            out["crash-build"] = crash
        elif part == "damage":
            out |= {f"damage-{s}": partial(damage, s, rendering=rendering) for s in scenes}
            if "foundation_seams" in scenes:
                out["damage-blob"] = damaged_blob
        else:
            out |= {f"{part}-{s}": partial(globals()[part], s) for s in scenes}
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("parts", nargs="+", choices=("order", "kill", "hang", "damage"))
    ap.add_argument("--scene", choices=SCENES)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--seed", type=int, default=random.randrange(10**6))
    ap.add_argument("--no-render", action="store_true", help="damage: builds only")
    ap.add_argument("--jobs", type=int, default=4, help="tasks at once")
    ap.add_argument("--resume", action="store_true", help="skip what DIR says passed with the same palladiond")
    args = ap.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    build = subprocess.run([DAEMON, "--print-build-id"], capture_output=True, text=True, check=True,
                           timeout=60).stdout.strip()

    def run(name: str, task) -> bool:
        kept, stamp = out / f"{name}.json", {"build": build, "render": not args.no_render}
        if args.resume and kept.is_file():
            r = json.loads(kept.read_text())
            if not r["failures"] and all(r[k] == v for k, v in stamp.items()):
                print(f"portability: {name}: passed before ({kept})", flush=True)
                return True
        kept.unlink(missing_ok=True)
        work, t0 = Path(tempfile.mkdtemp(prefix=f"pld-portability-{name}-")).resolve(), time.monotonic()
        notes, bad = [], []
        try:
            task(work, random.Random(f"{args.seed} {name}"), notes, bad)
        except Failed as e:
            bad.append(str(e))
        except Exception:  # noqa: BLE001 - reported as any failure is, and the other tasks go on
            bad.append(traceback.format_exc())
        seconds = round(time.monotonic() - t0, 1)
        kept.write_text(json.dumps({**stamp, "seed": args.seed, "seconds": seconds, "failures": bad, "notes": notes}, indent=2) + "\n")
        head = f"portability: {name}: {'FAIL' if bad else 'pass'} in {seconds} s, seed {args.seed}"
        print("\n".join([head + (f"; its files are in {work}" if bad else ""), *(f"  {n}" for n in notes),
                         *(f"  FAIL: {b}" for b in bad)]), flush=True)
        if not bad:
            shutil.rmtree(work)
        return not bad

    with ThreadPoolExecutor(args.jobs) as pool:
        ok = list(pool.map(lambda t: run(*t), tasks(args.parts, args.scene, not args.no_render).items()))
    return 0 if all(ok) else 1


if __name__ == "__main__":
    sys.exit(main())
