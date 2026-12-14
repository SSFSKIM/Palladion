#!/usr/bin/env python3
"""The owner parity set (C3 composite, "Parity registration").

    <manim venv>/bin/python -I owner_set.py FEATURES.json TWELVE.json SCRATCH OUT.json

Draws scenes of the reference videos that A3's numeric rule can judge, and for each the
frames and quantities to compare. Every input, the scratch directory and OUT name videos
and scenes: all of it stays outside the repository, and this script prints only counts
over the set, aggregate deviations and the registration's SHA-256.

The rule, fixed with its seed before any scene was run:

  candidates  a scene on Manim's plain `Scene` whose body constructs a coordinate shape
              (`shapes.py`) and has a play of whole frames at 30 fps that animates a
              coordinate (`features.py`), and which is the definition its file binds to
              its name (the last of that name), one drawn uniformly per video;
  order       the twelve's videos in their order, then the rest in a seeded order;
  judged by `instrument.py`, run under the pinned release in a sandbox with no network and
  no write outside the run's own directory, on a copy of the scene's scripts, from one
  random seed, over one opaque background that does not change:
    a shape     is a path of one of `shapes.py`'s classes, one solid colour, whose box is
                the same whether or not typeset and imported outlines are scaled 7%, and
                which no `Transform` is carrying through in-between shapes;
    a quantity  is the ink of such shapes of one colour that touch or nearly touch,
                wholly inside the frame, read in a window `MARGIN` pixels around them,
                when no other path whose colour lies along the same line from the
                background reaches into that window, and Manim's own raster of the
                frame, read there by `measure.read`, returns the box of their geometry
                within half a pixel; at most `PER_FRAME` a frame, the first drawn first;
    frames      lie in a play or wait of whole frames (one that shows exactly
                run_time x 30 frames), wherever it stands in the scene's first
                `instrument.MAX_FRAMES` frames: up to `MAX_FRAMES`, evenly spaced over
                the frames at which a quantity moves and the first frame of each
                stretch over which the same shapes stand still, and the first frame
                after the last motion. A frame is registered as the ordinal of its play
                or wait in the scene and its offset inside it, with Manim's index
                beside them: the comparison takes the other renderer's frame at the
                start of that play plus the offset, so it does not depend on how long
                an earlier play of fractional run time lasted there;
  accepted    with at least four frames that hold a quantity. The walk stops at sixteen
              accepted scenes, or after `BOUND[0]` candidates if fewer than `BOUND[1]`
              are accepted by then. A candidate that fails is counted and never repaired.
              A scene's three runs together are bounded at `TIMEOUT` seconds of
              processor time, which judges the scene (past it: failed, counted), and
              at `WALL` seconds by the clock, which only caps how long a scene may
              hold the machine. The processor time is the kernel's account of each
              run when it is reaped (`attend`), so nothing this driver does is
              charged to a scene. A scene the clock stops while it is under the
              processor bound was starved, not judged: it is set aside with the
              load and run once more before the walk's stop is decided, and counted
              as not run if the clock stops it again. A scene that only waits is
              stopped the same way, and the clock cannot tell the two apart, so the
              processor time each such scene had used is kept beside the count, with
              how many of them could have changed the set (they stand before its
              last scene, or the set is short): a scene not run has no verdict. The
              set is the first sixteen accepted in the walk's order, whenever each
              was run, so what else the machine was doing does not decide it unless
              that count is above zero. A walk still depends on its host's speed:
              the registered file is the registration, and a rerun need not equal it.

This is the fifth form of the rule (after two rounds of review); the seed never changed. No comparison with another
renderer existed while it changed: each form selects on what this instrument can measure
in Manim's own frames. The first asked that a colour be worn by coordinate shapes only,
anywhere in the frame, and that a quantity move; the second replaced the frame by a
window around the shapes; the third let shapes that stand still count; all three kept to
the frames before the first play of fractional run time, and the fourth registered by
play and offset. The fifth followed reviews of the fourth: the instrument keeps the
scene's clock and seeds the scene, reads the frame as the release composes it (its static
image under the moving objects), a `Transform`'s in-between shapes are no quantity, a
background that changes is refused, every stretch of stillness is sampled, and the
feature record that names the candidates was corrected.
"""
from __future__ import annotations

import hashlib
import json
import os
import random
import shutil
import signal
import subprocess
import sys
import time
from collections import Counter
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
import measure  # noqa: E402
from private import private  # noqa: E402
from shapes import SHAPES  # noqa: E402

SEED = 20261207
ACCEPT = 16
MIN_FRAMES = 4
MAX_FRAMES = 24
BOUND = (60, 10)
VALID = 0.5 * measure.PIXEL
MARGIN = 6 * measure.PIXEL
PER_FRAME = 8
TIMEOUT = 600
WALL = 900
BUSY = "stopped by the clock under the processor bound"
PROBE = 2.0  # seconds between two looks at a run's processor time and at the clock
LINKED = {".json", ".txt", ".csv", ".tsv", ".svg", ".png", ".jpg", ".jpeg", ".npy", ".npz", ".yaml", ".yml", ".tex",
          ".wav", ".mp3", ".md", ".toml", ".cfg"}
SECRET = ("secret", "credential", "token", "password", "apikey", "api_key", "api-key", ".pem", ".key",
          "service_account", "service-account")


def shadow(source: Path, root: Path, reference: Path) -> tuple[Path, Path]:
    """A working copy of a video's scripts: the .py files copied, data files linked, no
    dotfile, nothing that looks like a credential, no `media`; and Manim's caches copied.
    A video's `source` may itself be a link to where its scripts lie; a file is taken
    when it resolves into that directory or into the reference set, and a link from
    there to anywhere else is not followed."""
    work, media = root / "work", root / "media"
    homes = {reference.resolve(), source.resolve()}

    def inside(path) -> bool:
        return bool(homes & set(Path(os.path.realpath(path)).parents))
    for dp, dns, fns in os.walk(source, followlinks=True):
        rel = Path(dp).relative_to(source)
        dns[:] = sorted(d for d in dns if not d.startswith(".") and d not in ("media", "__pycache__", "node_modules"))
        for fn in sorted(fns):
            low = fn.lower()
            if fn.startswith(".") or any(s in low for s in SECRET):
                continue
            src, dst = Path(dp) / fn, work / rel / fn
            if not inside(src):
                continue
            if low.endswith(".py"):
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(src, dst)
            elif Path(low).suffix in LINKED:
                dst.parent.mkdir(parents=True, exist_ok=True)
                os.symlink(os.path.realpath(src), dst)
    for cache in ("Tex", "texts"):
        (media / cache).mkdir(parents=True, exist_ok=True)
        for found in sorted(source.glob(f"media/**/{cache}")):
            if found.is_dir():
                for f in found.glob("*.svg"):
                    if inside(f) and not (media / cache / f.name).exists():
                        shutil.copyfile(f, media / cache / f.name)
    return work, media


# The sandbox of a run. The paths are parameters, never text of the policy. A run writes
# only inside its own box; what the driver writes (this profile, requests, logs, progress,
# the registration) lies outside every box, so no scene can redirect it.
PROFILE = """(version 1)
(allow default)
(deny network*)
(deny file-write*)
(allow file-write* (subpath (param "BOX")) (literal "/dev/null") (literal "/dev/tty") (literal "/dev/dtracehelper"))
(deny file-read* %s)
""" % " ".join('(subpath (string-append (param "HOME") "/%s"))' % d for d in (
    ".ssh", ".aws", ".config", ".netrc", ".gnupg", ".docker", ".kube", "Library/Keychains", ".claude"))


def produced(path: Path) -> bool:
    """A file a run left in its box, taken only if it is a file of its own and no link."""
    return path.is_file() and not path.is_symlink()


def processor_seconds(group: int) -> tuple[float, float]:
    """Processor time used so far by the live processes of a process group: (its leader's,
    the others')."""
    leader = others = 0.0
    listing = subprocess.run(["ps", "-A", "-o", "pid=,pgid=,time="], capture_output=True, text=True).stdout
    for line in listing.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1] == str(group):
            days, _, clock = fields[2].rpartition("-")
            parts = [float(x) for x in clock.split(":")]
            spent = float(days or 0) * 86400 + sum(x * 60 ** i for i, x in enumerate(reversed(parts)))
            if fields[0] == str(group):
                leader += spent
            else:
                others += spent
    return leader, others


def _exit_watch(pid: int):
    """A test of whether child `pid` has exited that never reaps it: `waitid` with WNOWAIT where the platform has it
    (Linux), a kqueue exit note otherwise (macOS)."""
    if hasattr(os, "waitid"):
        return lambda: os.waitid(os.P_PID, pid, os.WEXITED | os.WNOHANG | os.WNOWAIT) is not None
    import select
    kq = select.kqueue()
    done = []
    try:
        kq.control([select.kevent(pid, select.KQ_FILTER_PROC, select.KQ_EV_ADD | select.KQ_EV_ONESHOT,
                                  select.KQ_NOTE_EXIT)], 0, 0)
    except ProcessLookupError:  # already a zombie: exited, not reaped
        done.append(True)
        kq.close()

    def exited():
        if not done and kq.control(None, 1, 0):
            done.append(True)
            kq.close()
        return bool(done)
    return exited


def attend(cmd, env, cwd, log, budget) -> tuple[str | None, int]:
    """Runs `cmd` in a process group of its own, inside what is left of `budget`: seconds
    of processor time, and a deadline on the monotonic clock. Returns (why it was stopped
    or refused, its exit code), and takes what it used off the budget. Its stderr is
    left in `log`.

    The processor time that judges is the kernel's account of the run when it is reaped:
    the run's own and that of every helper it waited for, and nothing of this driver's.
    While it runs, the live processes of its group are looked at every `PROBE` seconds;
    that count misses a helper that has exited, so the account at the end decides again,
    with what the helpers still running at the last look had used (a stopped run never
    reaps those). Processor time past the bound comes first: a run past both bounds was
    judged. A run that ends by itself keeps its verdict whatever the clock says."""
    open(log, "wb").close()  # a run refused here has an empty log, as one that printed nothing
    if budget["processor"] <= 0:
        return "time bound", -1
    if time.monotonic() > budget["deadline"]:
        return BUSY, -1
    with open(log, "wb") as err:
        child = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL, stderr=err, cwd=str(cwd),
                                 start_new_session=True)
    exited = _exit_watch(child.pid)
    late, looked, helpers = None, time.monotonic(), 0.0
    while True:
        if exited():
            break
        if time.monotonic() - looked >= PROBE:
            looked = time.monotonic()
            own, helpers = processor_seconds(child.pid)
            if own + helpers > budget["processor"]:
                late = "time bound"
            elif looked > budget["deadline"]:
                late = BUSY
            if late:
                break
        time.sleep(min(0.05, PROBE))
    # The whole group, so that the bound ends everything the run started; and only now, before the run is reaped:
    # an unreaped leader (alive or a zombie) keeps its pid, so the group's id is still this run's and no other
    # process on a shared host can hold it. Signalling it after the reap could reach a group that reused the id.
    try:
        os.killpg(child.pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):
        pass
    _, status, used = os.wait4(child.pid, 0)
    if late == BUSY and os.WIFEXITED(status):  # it ended by itself while it was looked at: a verdict
        late = None
    child.returncode = os.waitstatus_to_exitcode(status)
    budget["processor"] -= used.ru_utime + used.ru_stime + (helpers if late else 0.0)
    if budget["processor"] < 0:
        late = "time bound"
    return late, child.returncode


def run(mode, scratch, box, work, media, module, cls, out, budget, log, request=None):
    """One sandboxed run, inside what is left of its scene's `budget`. Returns None on
    success, else a category of failure."""
    python = sys.executable
    env = {"PATH": "/usr/bin:/bin:/usr/sbin:/sbin:/Library/TeX/texbin", "HOME": str(box / "home"),
           "TMPDIR": str(box / "tmp"), "LANG": "en_US.UTF-8", "PYTHONDONTWRITEBYTECODE": "1"}
    for d in ("home", "tmp"):
        (box / d).mkdir(exist_ok=True)
    policy = scratch / "instrument.sb"
    policy.write_text(PROFILE)
    cmd = ["nice", "-n", "10", "sandbox-exec", "-D", f"BOX={box}", "-D", f"HOME={Path.home()}", "-f", str(policy),
           python, "-I", "-B", str(HERE / "instrument.py"), mode, str(work), str(media), module, cls, str(out)]
    if request is not None:
        req = log.with_suffix(".request.json")
        req.write_text(json.dumps(request))
        cmd.append(str(req))
    late, code = attend(cmd, env, box, log, budget)
    with open(log, "rb") as f:  # a failure is told apart on all of stderr; otherwise its tail is enough
        if late or code == 0:
            f.seek(max(0, f.seek(0, os.SEEK_END) - 20000))
        r = subprocess.CompletedProcess(cmd, code, "", f.read().decode(errors="replace"))
    log.write_text(r.stderr[-20000:])
    if late:
        return late
    if r.returncode != 0:
        last = [line for line in r.stderr.strip().splitlines() if line.strip()][-1:] or [""]
        name = last[0].split(":")[0].strip().split(".")[-1]
        known = {"ModuleNotFoundError": "a module is missing", "ImportError": "a module is missing",
                 "FileNotFoundError": "a file is missing", "OSError": "refused by the sandbox",
                 "PermissionError": "refused by the sandbox", "ValueError": "an error in the scene",
                 "TypeError": "an error in the scene", "AttributeError": "an error in the scene",
                 "KeyError": "an error in the scene", "IndexError": "an error in the scene",
                 "NameError": "an error in the scene", "AssertionError": "an error in the scene",
                 "RuntimeError": "an error in the scene", "ZeroDivisionError": "an error in the scene"}
        if "the parity instrument has no network" in r.stderr:
            return "it reached for the network"
        if "the parity instrument starts no program" in r.stderr:
            return "it started a program"
        return known.get(name, "TeX did not compile" if "latex" in r.stderr.lower() else "another error")
    return None


def frames_of(record):
    """rows by frame over the whole-frame plays, a frozen frame's rows standing for the
    frames it was held."""
    by = {}
    for r in record["rows"]:
        by.setdefault(int(r[0]), []).append(r)
    out = {}
    for k, held in record["stamps"][:, :2]:
        for j in range(int(k), int(k + held)):
            out[j] = by.get(int(k), [])
    return out


def place(plays, k):
    """(ordinal, offset) of frame `k` in the scene's plays and waits."""
    for i, (start, n, _, whole) in enumerate(plays):
        if start <= k < start + n:
            assert whole
            return i, int(k - start)
    raise KeyError(k)


def along(c, other, bg):
    """Whether `other` lies along the line from the background to `c` closely enough for
    its ink to be read as `c`'s: the sine of the angle between the two directions."""
    u, v = np.subtract(c, bg, dtype=float), np.subtract(other, bg, dtype=float)
    nu, nv = np.linalg.norm(u), np.linalg.norm(v)
    if nu == 0 or nv == 0:
        return True
    cos = float(u @ v) / (nu * nv)
    return cos > 0 and np.sqrt(max(0.0, 1 - cos * cos)) < 0.25


def quantities(plain, scaled, bg):
    """{frame: [quantity]}: per frame, the clusters of free shapes of one colour that no
    other ink of that colour's line reaches, each with its window, the union box of its
    geometry and its members' boxes (to tell when it moves)."""
    half_w, half_h = measure.FRAME_HEIGHT * measure.WIDTH / measure.HEIGHT / 2, measure.FRAME_HEIGHT / 2
    out = {}

    def near(p, q, gap):
        return p[0] < q[2] + gap and q[0] < p[2] + gap and p[1] < q[3] + gap and q[1] < p[3] + gap

    held = {}  # a frozen frame's rows are one list for every frame it is held: read once
    for k, rows in plain.items():
        other = scaled.get(k)
        if other is None or len(other) != len(rows):
            continue
        if (id(rows), id(other)) in held:
            if held[id(rows), id(other)]:
                out[k] = held[id(rows), id(other)]
            continue
        drawn = []  # (member index, colours, free, box)
        for a, b in zip(rows, other):
            colours = {tuple(int(v) for v in a[4:7])} if a[7] > 0 and a[4] >= 0 else set()
            if a[11] > 0 and a[12] > 0 and a[8] >= 0:
                colours.add(tuple(int(v) for v in a[8:11]))
            box = tuple(float(v) for v in a[13:17])
            free = (a[2] >= 0 and not a[3] and len(colours) == 1 and a[1] == b[1]
                    and max(abs(x - y) for x, y in zip(box, b[13:17])) <= 1e-9
                    and box[0] > -half_w and box[2] < half_w and box[1] > -half_h and box[3] < half_h)
            if a[3]:
                colours = {None}  # a gradient: its ink can lie along any line
            if colours:
                drawn.append((int(a[1]), colours, free, box))
        found, used = [], set()
        for i, colours, free, box in drawn:
            if not free or i in used:
                continue
            c = next(iter(colours))
            if c == tuple(bg):
                continue
            cluster, grew = {i: box}, True
            while grew:  # shapes of this colour that touch or nearly touch are read together
                grew = False
                for j, cj, fj, bj in drawn:
                    if j not in cluster and fj and cj == colours and any(near(bj, bb, MARGIN) for bb in cluster.values()):
                        cluster[j] = bj
                        grew = True
            used |= set(cluster)
            u = measure.union(list(cluster.values()))
            window = (u["x"] - u["width"] / 2 - MARGIN, u["y"] - u["height"] / 2 - MARGIN,
                      u["x"] + u["width"] / 2 + MARGIN, u["y"] + u["height"] / 2 + MARGIN)
            if any(j not in cluster and near(bj, window, 0.0)
                   and any(o is None or o == c or along(c, o, bg) for o in cj) for j, cj, fj, bj in drawn):
                continue
            found.append({"colour": list(c), "window": list(window), "geometry": u,
                          "members": {str(j): list(bb) for j, bb in sorted(cluster.items())}})
        held[id(rows), id(other)] = found[:PER_FRAME]
        if found:
            out[k] = found[:PER_FRAME]
    return out


def side(reading, known) -> str:
    """Where a reading that misses the geometry lies: its four edges against the box's."""
    e = [s * ((reading[c] + t * reading[d] / 2) - (known[c] + t * known[d] / 2)) / measure.PIXEL
         for c, d in (("x", "width"), ("y", "height")) for s, t in ((1, -1), (-1, 1))]  # positive: inside
    if min(e) >= -0.25:
        return "inside the geometry, by 1.5 pixels or less" if max(e) <= 1.5 else "inside the geometry, by more"
    return "outside the geometry" if max(e) <= 0.25 else "on both sides"


def why_not(plain, fp, fs, found) -> str:
    """Which condition of the rule left a scene without a frame to register."""
    if not fp:
        return "no play or wait of whole frames"
    if not any(r[2] >= 0 for rows in fp.values() for r in rows):
        return "no shape on screen in a whole-frame play"
    same = [max(abs(x - y) for x, y in zip(a[13:17], b[13:17])) <= 1e-9
            for k, rows in fp.items() if k in fs and len(fs[k]) == len(rows)
            for a, b in zip(rows, fs[k]) if a[2] >= 0]
    if not same:
        return "the scaled run draws a different number of paths"
    if not any(same):
        return "every shape's box depends on typesetting"
    if not found:
        return "other ink of its colour reaches every free shape"
    return "no frame to read"


def choose(found):
    """Up to MAX_FRAMES frames, evenly spaced over those worth reading: every frame at
    which a quantity moves, and the first frame of every stretch over which the same
    shapes are read standing still; and the first frame after the last motion."""
    worth, moving, previous, was_moving = [], [], None, False
    for k in sorted(found):
        if k - 1 not in found:
            previous = None  # after a gap (a play of fractional run time, nothing readable) a stretch is new
        before = {j: bb for q in found.get(k - 1, []) for j, bb in q["members"].items()}
        now = sorted(tuple(q["members"]) for q in found[k])
        moves = any(j in before and max(abs(x - y) for x, y in zip(bb, before[j])) > 1e-6
                    for q in found[k] for j, bb in q["members"].items())
        if moves:
            moving.append(k)
            worth.append(k)
        elif now != previous or was_moving:  # a stillness begins: new shapes, or the motion has stopped
            worth.append(k)
        previous, was_moving = now, moves
    if not worth:
        return []
    n = min(MAX_FRAMES, len(worth))
    picks = {worth[round(i * (len(worth) - 1) / max(n - 1, 1))] for i in range(n)}
    if moving and moving[-1] + 1 in found:
        picks.add(moving[-1] + 1)
    return sorted(picks)


def judge(vid, s, root, scratch, run_root):
    """One candidate through its three runs. Returns (outcome, registration entry or None,
    counts): `counts` holds what the walk adds up when the outcome stands."""
    counts = {"raster": Counter(), "missed": Counter(), "whole": [0, 0], "every": 0}
    shutil.rmtree(run_root, ignore_errors=True)
    box = run_root / "box"  # all a run may write; the driver's own files stay beside it
    box.mkdir(parents=True)
    budget = {"processor": float(TIMEOUT), "deadline": time.monotonic() + WALL}  # for the scene's runs together
    outcome, entry = "accepted", None
    try:
        work, media = shadow(root / vid / "source", box, root)
        fail = run("plain", scratch, box, work, media, s["file"], s["name"], box / "plain.npz", budget,
                   log=run_root / "plain.log")
        refused = box / "plain.npz.refused"
        if fail is None and not produced(refused):
            fail = run("scaled", scratch, box, work, media, s["file"], s["name"], box / "scaled.npz", budget,
                       log=run_root / "scaled.log")
        if fail is not None:
            outcome = "failed: " + fail
        elif produced(refused):
            outcome = "refused: " + {"camera": "a moving or 3D camera", "frame": "a frame that is not 8 units high"}.get(
                refused.read_text(), "for another reason")
        elif not produced(box / "plain.npz") or not produced(box / "scaled.npz"):
            outcome = "failed: no record"
        else:
            plain, scaled = np.load(box / "plain.npz"), np.load(box / "scaled.npz")
            counts["whole"] = [int(sum(n for _, n, _, w in plain["plays"] if w)), int(plain["end"])]
            grounds = {tuple(g) for g in plain["stamps"][:, 2:6].tolist()}
            bg = [int(x) for x in next(iter(grounds))[:3]] if grounds else [0, 0, 0]
            unfit = len(grounds) > 1 or any(g[3] < 1.0 for g in grounds)  # decided before any row is read
            fp, fs = ({}, {}) if unfit else (frames_of(plain), frames_of(scaled))
            found = quantities(fp, fs, bg)
            picks = choose(found)
            if unfit:
                outcome = "rejected: a background that changes or is not opaque"
            elif not picks:
                outcome = "rejected: " + why_not(plain, fp, fs, found)
            else:
                request = {"frames": {str(k): [{"colour": q["colour"], "window": q["window"]}
                                               for q in found[k]] for k in picks},
                           "every": bool(plain["styled"])}  # see instrument.py: the drawing state
                counts["every"] = int(bool(plain["styled"]))
                fail = run("raster", scratch, box, work, media, s["file"], s["name"], box / "raster.json", budget,
                           request=request, log=run_root / "raster.log")
                if fail is None and not produced(box / "raster.json"):
                    fail = "no record"
                if fail is not None:
                    outcome = "failed: " + fail
                else:
                    got = json.loads((box / "raster.json").read_text())["readings"]
                    frames = []
                    for k in picks:
                        qs = []
                        for q, reading in zip(found[k], got.get(str(k), [])):
                            known = q["geometry"]
                            if reading is None:
                                counts["raster"]["no reading"] += 1
                                continue
                            d = max(abs(reading[f] - known[f]) for f in ("x", "y", "width", "height"))
                            px = d / measure.PIXEL
                            counts["raster"]["within half a pixel" if px <= 0.5 else "within one pixel" if px <= 1
                                             else "within three pixels" if px <= 3 else "further"] += 1
                            if px > 0.5:
                                counts["missed"][side(reading, known)] += 1
                            if d <= VALID:
                                qs.append({"colour": q["colour"], "window": q["window"], "geometry": known,
                                           "manim": reading, "deviation_px": d / measure.PIXEL})
                        if qs:
                            play, offset = place(plain["plays"], k)
                            frames.append({"frame": k, "play": play, "offset": offset, "quantities": qs})
                    if len(frames) < MIN_FRAMES:
                        outcome = "rejected: fewer than four frames hold a quantity Manim's raster confirms"
                    else:
                        entry = {"video": vid, "ordinal": s["ordinal"], "file": s["file"], "class": s["name"],
                                 "background": bg, "frames": frames, "seed": int(plain["seed"]),
                                 "plays": len(plain["plays"])}
    except Exception as e:  # the driver's own failure on a candidate: counted, never repaired
        outcome = "failed: the driver (" + type(e).__name__ + ")"
    shutil.rmtree(box, ignore_errors=True)  # the bulk goes once it is measured: the copy, caches, records
    counts["processor"] = TIMEOUT - budget["processor"]
    return outcome, entry, counts


def walk(candidates, judge, note) -> dict:
    """The walk over `candidates`, each (its place in the walk's order, a candidate or
    None where the video has none), judged by `judge(ordinal, place, candidate)`, which
    returns (outcome, registration entry or None, counts). `note` is handed the progress
    after every verdict and every setting aside.

    A candidate the clock stopped is set aside and run once more, and that happens before
    the walk's stop is decided: at sixteen accepted, at the candidate bound, or at the end
    of the order. So a verdict that came late counts where its candidate stands, and the
    walk goes on if the bound no longer holds. The set is the first `ACCEPT` accepted in
    the walk's order, whenever each was run."""
    tally, accepted, pending = Counter(), [], []  # accepted: (place in the walk's order, entry)
    confirmed, missed, whole = Counter(), Counter(), [0, 0]
    loads, idle = [], []  # load when a scene was set aside; (place, processor seconds) of each not run
    started = time.monotonic()

    def progress():
        return {"tally": dict(tally), "accepted": len(accepted), "raster": dict(confirmed), "missed": dict(missed),
                "set aside": len(loads), "loads when set aside": [round(x) for x in loads],
                "processor seconds of those not run": [round(x, 1) for _, x in idle],
                "whole_play_frames": list(whole), "seconds": round(time.monotonic() - started)}

    def settle(place, outcome, entry, counts):
        tally[outcome] += 1
        tally["of them, scenes rasterised at every frame"] += counts["every"]
        confirmed.update(counts["raster"])
        missed.update(counts["missed"])
        whole[0] += counts["whole"][0]
        whole[1] += counts["whole"][1]
        if entry is not None:
            accepted.append((place, entry))
        note(progress())

    def stops():
        return len(accepted) >= ACCEPT or (tally["candidates run"] >= BOUND[0] and len(accepted) < BOUND[1])

    candidates = iter(candidates)
    while True:
        following = None if stops() else next(candidates, None)
        if following is not None:
            place, candidate = following
            if candidate is None:
                tally["videos with no candidate"] += 1
                continue
            tally["candidates run"] += 1
            ordinal = tally["candidates run"]
            outcome, entry, counts = judge(ordinal, place, candidate)
            if outcome == "failed: " + BUSY:  # starved, not judged: once more before the walk's stop is decided
                pending.append((ordinal, place, candidate))
                loads.append(os.getloadavg()[0])
                tally["set aside for load, to run again"] += 1
                note(progress())
            else:
                settle(place, outcome, entry, counts)
            continue
        if not pending:  # stopped, or the order is spent, with no verdict owed
            break
        for ordinal, place, candidate in pending:
            outcome, entry, counts = judge(ordinal, place, candidate)
            if outcome == "failed: " + BUSY:
                outcome = "not run: machine busy"
                idle.append((place, counts["processor"]))
            settle(place, outcome, entry, counts)
        pending.clear()
    accepted.sort(key=lambda a: a[0])
    tally["accepted after the sixteenth in the walk's order, left out"] += max(0, len(accepted) - ACCEPT)
    chosen = accepted[:ACCEPT]
    # A scene not run has no verdict. One that stands before the last scene of the set, or any
    # when the set is short, could have changed the set had the machine been free.
    last = chosen[-1][0] if len(chosen) == ACCEPT else float("inf")
    return {"tally": tally, "scenes": [entry for _, entry in chosen], "raster": confirmed, "missed": missed,
            "whole": whole, "loads": loads, "progress": progress(),
            "not run": {"processor": [x for _, x in idle],
                        "that could change the set": sum(1 for place, _ in idle if place < last)}}


def span(values) -> str:
    """Least, median and greatest: what a summary gives of per-scene figures."""
    v = sorted(values)
    return f"least {v[0]:.3g}, median {v[len(v) // 2] if len(v) % 2 else (v[len(v) // 2 - 1] + v[len(v) // 2]) / 2:.3g}, greatest {v[-1]:.3g}"


def main() -> None:
    features_path, twelve_path = (Path(a).expanduser().resolve() for a in sys.argv[1:3])
    scratch = private(sys.argv[3], "owner_set: the scratch of a walk")
    out = private(sys.argv[4], "owner_set: the registration")
    root = Path(os.environ.get("OWNER_ROOT", "~/.local/share/palladion-manim-ref")).expanduser()
    raw = features_path.read_bytes()
    videos = {v["id"]: v for v in json.loads(raw)["videos"]}
    twelve = [v["id"] for v in json.loads(twelve_path.read_text())["videos"]]
    rng = random.Random(SEED * 10 + 2)
    rest = sorted(v for v in videos if v not in twelve)
    for i in range(len(rest) - 1, 0, -1):
        j = int(rng.random() * (i + 1))
        rest[i], rest[j] = rest[j], rest[i]
    scratch.mkdir(parents=True, exist_ok=True)
    marker = scratch / "batch-start"
    marker.write_text("")
    state = scratch / "progress.json"

    def candidates():
        for place, vid in enumerate(twelve + rest):
            v = videos[vid]
            bound = {}  # a file that defines a name twice binds the last: only that one can be run by name
            for s in v["scenes"]:
                bound[s["file"], s["name"]] = max(bound.get((s["file"], s["name"]), 0), s["line"])
            fit = [s for s in v["scenes"] if s["manim_base"] == "Scene" and s["shapes"]
                   and bound[s["file"], s["name"]] == s["line"]
                   and any(p["whole"] and (p["animated"] or p["movers"]) for p in s["plays"])]
            pick = rng.random()  # drawn for every video, so the order does not depend on who had candidates
            yield place, ((vid, fit[int(pick * len(fit))]) if fit else None)

    def judge_one(ordinal, place, candidate):
        vid, s = candidate
        return judge(vid, s, root, scratch, scratch / f"run-{ordinal:03d}")

    result = walk(candidates(), judge_one, lambda progress: state.write_text(json.dumps(progress)))
    tally, accepted, confirmed, missed = result["tally"], result["scenes"], result["raster"], result["missed"]
    not_run = result["not run"]
    worst = max((q["deviation_px"] for a in accepted for f in a["frames"] for q in f["quantities"]), default=0.0)
    readings_n = sum(len(f["quantities"]) for a in accepted for f in a["frames"])
    newer = subprocess.run(["find", str(root), "-newer", str(marker), "-not", "-type", "l", "-print", "-quit"],
                           capture_output=True, text=True).stdout.strip()
    registration = {"rule": "C3 V10 owner parity set, fifth form", "seed": SEED, "count": len(accepted),
                    "features_sha256": hashlib.sha256(raw).hexdigest(),
                    "twelve_sha256": hashlib.sha256(twelve_path.read_bytes()).hexdigest(),
                    "measurement": {"pixel": measure.PIXEL, "valid_within": VALID, "fps": 30},
                    "scenes": accepted}
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(registration, indent=1, sort_keys=True) + "\n")
    state.write_text(json.dumps({**result["progress"], "accepted": len(accepted),
                                 "not run, that could change the set": not_run["that could change the set"]}))
    quiet = ("candidates run", "videos with no candidate", "of them, scenes rasterised at every frame")
    print("accepted", len(accepted), "of", tally["candidates run"], "candidates run;",
          "videos with no candidate", tally["videos with no candidate"])
    for k, n in sorted(tally.items()):
        if k not in quiet and n:
            print(f"  {k}: {n}")
    print("candidates rasterised at every frame (a path with a cap or joint style of its own):",
          tally["of them, scenes rasterised at every frame"])
    print("scenes from the twelve", sum(1 for a in accepted if a["video"] in twelve),
          "; frames", sum(len(a["frames"]) for a in accepted), "; quantities", readings_n,
          f"; largest distance of Manim's reading from its geometry {worst:.3f} px")
    print("Manim's raster against its geometry, over every quantity asked:", dict(sorted(confirmed.items())))
    print("  where it read differently, the reading's edges lie:", dict(sorted(missed.items())))
    print("frames in plays and waits of whole frames:", result["whole"][0], "of", result["whole"][1], "recorded")
    if result["loads"]:
        print("load average when a scene was set aside:", len(result["loads"]), "times;", span(result["loads"]))
    if not_run["processor"]:
        print("scenes the clock stopped twice:", len(not_run["processor"]), "; processor seconds each had used:",
              span(not_run["processor"]), "; of them, scenes that could have changed the set (they stand",
              "before its last scene in the walk's order, or the set is short):", not_run["that could change the set"])
    if len(accepted) < ACCEPT:
        print("STOPPED SHORT of", ACCEPT, "accepted")
    print("anything under the reference set newer than the batch's start:", "YES, STOP" if newer else "nothing")
    print("registration sha256", hashlib.sha256(out.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
