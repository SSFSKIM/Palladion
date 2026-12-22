"""One render, however it is cut, interrupted or resumed (C9 M2; README.md says when to run it).

    python3 tests/reference/portability/portability.py PART... [--scene NAME] [--out DIR]
                                                               [--seed N] [--no-render]

PART  order   the frames of a package in a shuffled order, as three uneven shards on fresh
              daemons, and before and after another project's edit of it in one daemon, equal the
              whole render's
      kill    a cached render whose daemon is killed once completes with the same frames and
              takes what was committed from the cache; killed twice, it ends in an error and the
              next command completes the same way; from both clients
      hang    a script whose measuring, build or typesetting never returns ends by itself, with a
              message, and other sessions' jobs go on; one whose daemon dies there completes
      damage  every file under the cache root, and the blob store, truncated, zeroed or with a
              flipped bit: the next run draws the right frames or refuses with a message

`hang` needs no GPU, nor does `damage --no-render` (builds only). Each scene of a part is a task
of its own with its own daemons, runtime directory and cache root. Its result is printed and
written to DIR/<task>.json when it ends, and a later run into the same DIR goes on from there: it
skips what passed with the same engine build. Exit 0 when every task passed. A failed task keeps
its scratch directory and names it. `order` and `kill` need about 10 GB there ($TMPDIR).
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
SETTINGS = ("--preset", "preview", "--size", "640x360")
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


def ended(p: subprocess.Popen, status: int | None = 0, limit: float = 600) -> subprocess.CompletedProcess:
    """`p`'s output once it exits with `status` (any, for None) within `limit` seconds, or Failed."""
    command = " ".join(a if len(a) < 200 else a[:60] + "..." for a in p.args)
    try:
        out, err = p.communicate(timeout=limit)
    except subprocess.TimeoutExpired:
        p.kill()
        out, err = p.communicate()
        raise Failed(f"{command}: still waiting after {limit:.0f} s, and ended by this check; it had said: "
                     f"{err.strip()[-1500:] or 'nothing'}") from None
    if status is not None and p.returncode != status:
        raise Failed(f"{command}: exit {p.returncode}, not {status}: {(err or out).strip()[-2500:]}")
    return subprocess.CompletedProcess(p.args, p.returncode, out, err)


class Machine:
    """What one user's sessions share: a runtime directory, a cache root and the daemon there."""

    def __init__(self, work: Path, name: str, **env: str):
        self.cache = work / f"{name}-cache"
        self.runtime = Path(tempfile.mkdtemp(prefix="pldp-", dir="/tmp"))  # short: it holds sockets
        self.env = {**os.environ, "PALLADION_RUNTIME_DIR": str(self.runtime), "PALLADION_CACHE_DIR": str(self.cache),
                    "PALLADION_DAEMON_IDLE_EXIT": "300", **env}

    def __enter__(self) -> Machine:
        return self

    def __exit__(self, *_) -> None:
        """Ends this machine's daemons, each by its pid, known as ours by the socket it was given."""
        listing = subprocess.run(["ps", "-axww", "-o", "pid=,args="], capture_output=True, text=True).stdout
        for line in listing.splitlines():
            pid, args = line.split(None, 1)
            if "palladiond" in args and f"--socket {self.runtime}/" in args:
                end(int(pid))
        shutil.rmtree(self.runtime, ignore_errors=True)

    def start(self, *args, **env: str) -> subprocess.Popen:
        return subprocess.Popen([str(a) for a in args], cwd=ROOT, env={**self.env, **env}, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)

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

    def entries(self) -> dict[Path, tuple[int, int]]:
        """The frame cache's committed entries, each with what changes if it is written again."""
        out = {}
        for p in self.cache.glob("frames/*/*/*.frame"):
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


def manifest(out: Path) -> dict[int, dict]:
    return {f["frame"]: f for f in json.loads((out / "frames.json").read_text())["frames"]}


def counts(client: str, stdout: str, out: Path) -> dict[str, int]:
    """What a render says of its frames: the script's in its report, the native client's printed."""
    if client == "script":
        return next(j for j in json.loads((out / "report.json").read_text())["jobs"] if j["job"] == "render")
    m = re.search(r"rendered (\d+) of (\d+) frames \((\d+) reused, (\d+) cached\).*backend errors (\d+)", stdout)
    if not m:
        raise Failed(f"palladion render reported no counts: {stdout.strip()!r}")
    return dict(zip(("rendered", "frames", "reused", "cached", "backend_errors"), map(int, m.groups())))


def render(m: Machine, package: Path, out: Path, frames: str | None = None) -> Path:
    """An uncached render, which must draw each frame it was asked for."""
    p = m.run(PALLADION, "render", package, "--out", out, *SETTINGS, *UNCACHED, *(("--frames", frames) if frames else ()))
    c = counts("palladion", p.stdout, out)
    if c["rendered"] != c["frames"] or c["backend_errors"]:
        raise Failed(f"an uncached render drew {c['rendered']} of {c['frames']} frames, {c['backend_errors']} backend errors")
    return out


def differences(what: str, want: Path, got: Path, frames=None) -> list[str]:
    """`got`'s raw frames against `want`'s, bit for bit: at most one line, on the first that differs.
    `got`'s frames are deleted when they all agree (a scene's are 1.5 GB)."""
    a, b = manifest(want), manifest(got)
    frames = list(a) if frames is None else list(frames)
    if sorted(b) != sorted(frames):
        return [f"{what}: {len(b)} frames delivered, not the {len(frames)} asked for; "
                f"first missing or extra: {sorted(set(b) ^ set(frames))[:5]}"]
    pair = lambda f: (want / a[f]["file"], got / b[f]["file"])  # noqa: E731
    with ThreadPoolExecutor(8) as pool:
        same = list(pool.map(lambda f: pair(f)[0].read_bytes() == pair(f)[1].read_bytes(), frames))
    bad = [f for f, s in zip(frames, same) if not s]
    if not bad:
        shutil.rmtree(got)
        return []
    f = bad[0]
    x, y = (np.fromfile(p, np.uint8).astype(int) for p in pair(f))
    how = f"{x.size} bytes against {y.size}"
    if x.size == y.size:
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


def order(scene: str, work: Path, rng: random.Random, notes: list[str]) -> list[str]:
    script, bad = SCENES[scene], []
    edited = edit(scene, work / "other")
    with Machine(work, "shared") as m:
        package = m.package(script, work / "a")
        whole = render(m, package, work / "whole")
        n = len(manifest(whole))
        shuffled = rng.sample(range(n), n)
        bad += differences("shuffled", whole, render(m, package, work / "shuffled", ",".join(map(str, shuffled))))

        neighbour = m.package(edited, work / "b", PALLADION_CACHE_DIR=str(work / "other" / "cache"))
        with Machine(work, "alone") as alone:
            want = render(alone, neighbour, work / "edit-alone")
        a, b = ([f["blake3"] for f in manifest(d).values()] for d in (whole, want))
        changed = sum(x != y for x, y in zip(a, b))
        notes.append(f"{n} frames, {len(set(a))} distinct; the edit changes {changed}")
        if changed < n / 2:
            raise Failed(f"the edit changes only {changed} of {n} frames: it is no neighbour to test with")
        bad += differences("the edit in the daemon that drew the scene, against a daemon of its own", want,
                           render(m, neighbour, work / "edit-after"))
        shutil.rmtree(want)

        again = m.package(script, work / "again")
        if again.read_bytes() != package.read_bytes():
            bad.append(f"built again after the other project's build, the scene is another package ({again}, {package})")
        bad += differences("after the edit was built and drawn in the same daemon", whole,
                           render(m, package, work / "after"))
        if len(m.daemons()) != 1:
            bad.append(f"the shared daemon did not live through it: {m.daemons()} served")

    cuts = [0, n * 137 // 600, n * 419 // 600, n]
    for first, last in zip(cuts, cuts[1:]):
        with Machine(work, "shard") as m:
            bad += differences(f"the shard {first}:{last} on a fresh daemon", whole,
                               render(m, package, work / f"shard-{first}", f"{first}-{last - 1}"), range(first, last))
    return bad


# --------------------------------------------------------------------------------- kill


def killed(m: Machine, p: subprocess.Popen, victim: int, entries: int) -> dict | None:
    """Kills `victim` once `entries` frames are committed; the entries it left, or None when the
    command had ended first. The daemon is stopped before the count, so none is committed unseen."""
    while p.poll() is None:
        if len(m.entries()) >= entries:
            os.kill(victim, signal.SIGSTOP)
            time.sleep(0.02)
            left = m.entries()
            os.kill(victim, signal.SIGKILL)
            return left
        time.sleep(0.001)
    return None


def kill(scene: str, work: Path, rng: random.Random, notes: list[str]) -> list[str]:
    script, bad = SCENES[scene], []
    with Machine(work, "reference") as m:
        package = m.package(script, work / "a")
        whole = render(m, package, work / "whole")
    distinct = len({f["render_key"] for f in manifest(whole).values()})

    def attempt(client: str, deaths: int, m: Machine, out: Path) -> bool:
        """One cached render whose daemon is killed `deaths` times; False when it was over first."""
        what = f"{client}, killed {'once' if deaths == 1 else 'twice'}"
        start = partial(m.start, *((sys.executable, script, "--render") if client == "script" else
                                   (PALLADION, "render", package)), *SETTINGS, "--out", out)
        m.run(PALLADION, "daemon", "start")
        p, victims, left = start(), [], {}
        for _ in range(deaths):
            while len(m.daemons()) == len(victims) and p.poll() is None:  # the replay's daemon
                time.sleep(0.001)
            victims.append(m.daemons()[-1])
            left = killed(m, p, victims[-1], rng.randint(len(left) + 1, max(len(left) + 1, distinct * 7 // 10)))
            if left is None or len(left) >= distinct:
                ended(p, None)
                return False
        done = ended(p, 0 if deaths == 1 else 3)
        said = done.stderr.split(f"palladiond pid {victims[-1]} went away while running job render")
        if len(said) < 2 or (deaths == 2 and str(victims[0]) not in said[-1]):
            bad.append(f"{what}: it does not say what it lost: {done.stderr.strip()[-1500:]}")
        if deaths == 2:
            notes.append(f"{what}: {last(done.stderr)}")
            done = ended(start())
        c, now = counts(client, done.stdout, out), m.entries()
        notes.append(f"{what} at {len(left)} of {distinct} entries: then {c['cached']} cached, {c['rendered']} rendered, "
                     f"{c['reused']} reused")
        if c["cached"] < len(left):
            bad.append(f"{what}: {len(left)} of {distinct} frames were committed before the kill, and the run that "
                       f"completed took {c['cached']} from the cache and rendered {c['rendered']}")
        if lost := [p.name for p, id_ in left.items() if now.get(p) != id_]:
            bad.append(f"{what}: {len(lost)} entries committed before the kill were lost or written again, "
                       f"first {lost[0]}")
        if len(now) != distinct:
            bad.append(f"{what}: {len(now)} entries at the end, for {distinct} distinct frames")
        bad.extend(differences(what, whole, out))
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
    return bad


# --------------------------------------------------------------------------------- hang


def hooked(job: str, sig: str, times: int, delay: float = 0) -> dict[str, str]:
    return {"PLD_HOOK": f"{job}:{sig}:{times}:{delay}", "PYTHONPATH": f"{HERE / 'hook'}:{os.environ.get('PYTHONPATH', '')}"}


def wait_stopped(pid: int, p: subprocess.Popen) -> None:
    while p.poll() is None:
        if "T" in subprocess.run(["ps", "-o", "stat=", "-p", str(pid)], capture_output=True, text=True).stdout:
            return
    raise Failed(f"the script ended before its daemon was stopped: {ended(p, None).stderr}")


class HeldTypesetter:
    """A daemon whose typesetting threads stop for good, the rest of it alive (Linux: ptrace holds
    a thread, where a signal stops the process whole). Used from one thread, as ptrace demands."""

    def __init__(self, m: Machine):
        socket = m.run(PALLADION, "daemon", "status").stdout.split(" at ")[1].strip()
        self.daemon = m.start(PALLADION.with_name("palladiond"), "--socket", socket, "--idle-exit", "300")
        while not Path(socket).exists():  # our child, so that ptrace is allowed
            time.sleep(0.01)
        self.held: list[int] = []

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

    def reap(self) -> None:
        self.daemon.kill()
        for t in self.held:  # a held thread stays until its tracer has seen it end
            try:
                while not os.WIFSIGNALED(status := os.waitpid(t, 0x40000000)[1]) and not os.WIFEXITED(status):  # __WALL
                    pass
            except ChildProcessError:
                pass
        self.daemon.communicate()


def hang(where: str, work: Path, rng: random.Random, notes: list[str]) -> list[str]:
    """A `measure` or `build` job whose daemon stops answering, or the typesetting inside a build:
    the script ends in an error that says so, and another session's build and the next one complete."""
    if where == "typeset" and sys.platform != "linux":
        notes.append("skipped: holding one thread needs Linux")
        return []
    limits = {"PALLADION_BUILD_LIMIT": "8", "PALLADION_TYPESET_LIMIT": "5"}  # the client's, the daemon's
    if where == "typeset":
        del limits["PALLADION_BUILD_LIMIT"]
    job, bad = "measure" if where == "measure" else "build", []
    with Machine(work, "hang", **limits) as m:
        if where == "typeset":
            holder = HeldTypesetter(m)
            victim = holder.daemon.pid
        else:
            m.run(PALLADION, "daemon", "start")
            victim = m.daemons()[0]
        t0 = time.monotonic()
        p = m.start(sys.executable, SCENES["hold"], "--build", "--out", work / "a",
                    **hooked(job, "SIGSTOP", 1 if where == "typeset" else 99))
        wait_stopped(victim, p)
        if where == "typeset":
            holder.hold()
        beside = None  # not for measure: its 60 s are longer than a new client waits for a stopped daemon's hello
        if where != "measure":
            beside = m.start(sys.executable, SCENES["rig"], "--build", "--out", work / "b")
        try:
            done = ended(p, None, 100)
            said = done.stderr.strip()
            notes.append(f"ended after {time.monotonic() - t0:.0f} s, exit {done.returncode}: {last(said)}")
            if done.returncode == 0 or not re.search("hold.py:[0-9]+" if where == "typeset" else rf"\bjob {job}\b", said):
                bad.append(f"exit {done.returncode}, with no word of what hung: {said[-1500:]}")
        except Failed as e:
            bad.append(str(e))
            end(victim)  # nobody else does
        if where == "typeset":
            holder.reap()
        try:
            if beside is not None:
                ended(beside, 0, 60)
        except Failed as e:
            bad.append(f"another session's build, sent meanwhile: {e}")
        m.package(SCENES["hold"], work / "after")
    return bad


def crash(work: Path, rng: random.Random, notes: list[str]) -> list[str]:
    """The daemon dies during a build: once at a random point, then twice. (During a measure:
    cpp/daemon/core/tests/py/test_daemon.py.)"""
    script, bad = SCENES["foundation_seams"], []
    with Machine(work, "crash") as m:
        want = m.package(script, work / "a").read_bytes()
        landed = tries = 0
        while landed < 5 and tries < 30:
            tries += 1
            done = m.build(script, work / "b", **hooked("build", "SIGKILL", 1, rng.uniform(0, 0.02)))
            landed += "went away while running job build" in done.stderr
            if (work / "b" / "scene.pldn").read_bytes() != want:
                bad.append("the package built after a crash is not the undisturbed build's")
        notes.append(f"{landed} of {tries} kills landed inside a build")
        if not landed:
            bad.append("no kill landed inside a build")
        said = m.build(script, work / "b", status=3, **hooked("build", "SIGKILL", 2)).stderr.strip()
        notes.append(f"two crashes: {last(said)}")
        if "went away while running job build; not run again" not in said:
            bad.append(f"two crashes: it does not say what it lost: {said[-1500:]}")
        if m.package(script, work / "b").read_bytes() != want:
            bad.append("the package built after two crashes is not the undisturbed build's")
    return bad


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


def damage(scene: str, work: Path, rng: random.Random, notes: list[str], *, rendering: bool) -> list[str]:
    script, bad = SCENES[scene], []
    flags = ("--render", *SETTINGS) if rendering else ("--build",)
    with Machine(work, "damaged") as m:
        m.build(script, work / "whole", *flags)
        package = (work / "whole" / f"{script.stem}.pldn").read_bytes()
        pristine = work / "pristine"
        shutil.copytree(m.cache, pristine)
        kinds = {d.name: [f for f in d.rglob("*") if f.is_file()] for d in sorted(pristine.iterdir())}
        notes.append("under the cache root: " + ", ".join(
            f"{k} ({len(v)} files, {sum(f.stat().st_size > 4096 for f in v)} over 4 KiB)" for k, v in kinds.items()))
        for (kind, files), (how, damaged) in ((k, d) for k in kinds.items() for d in DAMAGE.items()):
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
                out = work / f"out-{len(notes)}-{i}"
                p = m.build(script, out, *flags, status=None)
                if len(m.daemons()) != 1:
                    return [*bad, f"{what}: the daemon died: {p.stderr.strip()[-1500:]}"]
                if p.returncode != 0:
                    refused += 1
                    notes.append(f"{what}: exit {p.returncode}: {last(p.stderr)}")
                    if not known:  # a cache can always be made again
                        bad.append(f"{what}: exit {p.returncode}: {p.stderr.strip()[-1500:]}")
                elif (out / f"{script.stem}.pldn").read_bytes() != package:
                    changed += 1
                    if not known:
                        bad.append(f"{what}: the build made another package, with no message ({out})")
                elif rendering:
                    c = counts("script", "", out)
                    notes.append(f"{what}: {c['cached']} frames cached, {c['rendered']} rendered")
                    bad += differences(what, work / "whole", out)
            if known:
                notes.append(f"{what}, {draws} draws: {changed} made another package with no message, "
                             f"{refused} ended in an error")
    return bad


def damaged_blob(work: Path, rng: random.Random, notes: list[str]) -> list[str]:
    script, store, bad = SCENES["foundation_seams"], work / "store", []
    with Machine(work, "blobs") as m:
        source = Path(m.run(PALLADION, "blob-root").stdout.strip())
        listed = json.loads(m.run(PALLADION, "blobs", m.package(script, work / "whole")).stdout)["blobs"]
        blob = listed[0]["id"].removeprefix("sha256:")
        path = Path("sha256") / blob[:2] / blob
        whole = (source / path).read_bytes()
        (store / path).parent.mkdir(parents=True)
        for how, damaged in DAMAGE.items():
            (store / path).write_bytes(damaged(whole, rng))
            p = m.build(script, work / "out", status=None, PALLADION_BLOB_ROOT=str(store))
            said = p.stderr.strip()
            notes.append(f"the blob: {how}: exit {p.returncode}: {last(said)[:300]}")
            if p.returncode == 0 or blob not in said or "Traceback" in said or len(m.daemons()) != 1:
                bad.append(f"the blob: {how}: exit {p.returncode}, {len(m.daemons())} daemons, not a refusal that names "
                           f"it: {said[-1500:]}")
        (store / path).write_bytes(whole)
        m.package(script, work / "out", PALLADION_BLOB_ROOT=str(store))
    return bad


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
    args = ap.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    build = subprocess.run([PALLADION.with_name("palladiond"), "--print-build-id"], capture_output=True, text=True,
                           check=True).stdout.strip()

    def run(name: str, task) -> bool:
        kept, stamp = out / f"{name}.json", {"build": build, "render": not args.no_render}
        if kept.is_file():
            r = json.loads(kept.read_text())
            if not r["failures"] and all(r[k] == v for k, v in stamp.items()):
                print(f"portability: {name}: passed before ({kept})", flush=True)
                return True
        work, notes, t0 = Path(tempfile.mkdtemp(prefix=f"pld-portability-{name}-")).resolve(), [], time.monotonic()
        try:
            bad = task(work, random.Random(f"{args.seed} {name}"), notes)
        except Failed as e:
            bad = [str(e)]
        except Exception:  # noqa: BLE001 - reported as any failure is, and the other tasks go on
            bad = [traceback.format_exc()]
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
