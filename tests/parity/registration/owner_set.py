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
              coordinate (`features.py`), one drawn uniformly per video;
  order       the twelve's videos in their order, then the rest in a seeded order;
  judged by `instrument.py`, run under the pinned release in a sandbox with no network and
  no write outside SCRATCH, on a copy of the scene's scripts:
    a shape     is a path of one of `shapes.py`'s classes, one solid colour, whose box is
                the same whether or not typeset and imported outlines are scaled 7%;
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
              A run is bounded at `TIMEOUT` seconds, so a walk depends on its host:
              the registered file is the registration, and a rerun need not equal it.

This is the fourth form of the rule; the seed, the candidates and their order never
changed. No comparison with another renderer existed while it changed: each form selects
on what this instrument can measure in Manim's own frames. The first asked that a colour
be worn by coordinate shapes only, anywhere in the frame, and that a quantity move; the
second replaced the frame by a window around the shapes; the third let shapes that stand
still count; all three kept to the frames before the first play of fractional run time.
"""
from __future__ import annotations

import hashlib
import json
import os
import random
import shutil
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
LINKED = {".json", ".txt", ".csv", ".tsv", ".svg", ".png", ".jpg", ".jpeg", ".npy", ".npz", ".yaml", ".yml", ".tex",
          ".wav", ".mp3", ".md", ".toml", ".cfg"}
SECRET = ("secret", "credential", "token", "password", "apikey", "api_key", "api-key", ".pem", ".key",
          "service_account", "service-account")


def shadow(source: Path, root: Path) -> tuple[Path, Path]:
    """A working copy of a video's scripts: the .py files copied, data files linked, no
    dotfile, nothing that looks like a credential, no `media`; and Manim's caches copied."""
    work, media = root / "work", root / "media"
    for dp, dns, fns in os.walk(source, followlinks=True):
        rel = Path(dp).relative_to(source)
        dns[:] = sorted(d for d in dns if not d.startswith(".") and d not in ("media", "__pycache__", "node_modules"))
        for fn in sorted(fns):
            low = fn.lower()
            if fn.startswith(".") or any(s in low for s in SECRET):
                continue
            src, dst = Path(dp) / fn, work / rel / fn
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
                    if not (media / cache / f.name).exists():
                        shutil.copyfile(f, media / cache / f.name)
    return work, media


def profile(scratch: Path) -> Path:
    home = Path.home()
    p = scratch / "instrument.sb"
    deny = " ".join(f'(subpath "{home / d}")' for d in (".ssh", ".aws", ".config", ".netrc", ".gnupg", ".docker",
                                                         ".kube", "Library/Keychains", ".claude"))
    p.write_text(f"""(version 1)
(allow default)
(deny network*)
(deny file-write*)
(allow file-write* (subpath "{scratch}") (literal "/dev/null") (literal "/dev/tty") (literal "/dev/dtracehelper"))
(deny file-read* {deny})
""")
    return p


def run(mode, scratch, work, media, module, cls, out, request=None, log=None):
    """One sandboxed run. Returns None on success, else a category of failure."""
    python = sys.executable
    env = {"PATH": "/usr/bin:/bin:/usr/sbin:/sbin:/Library/TeX/texbin", "HOME": str(scratch / "home"),
           "TMPDIR": str(scratch / "tmp"), "LANG": "en_US.UTF-8", "PYTHONDONTWRITEBYTECODE": "1"}
    for d in ("home", "tmp"):
        (scratch / d).mkdir(exist_ok=True)
    cmd = ["nice", "-n", "10", "sandbox-exec", "-f", str(profile(scratch)), python, "-I", "-B",
           str(HERE / "instrument.py"), mode, str(work), str(media), module, cls, str(out)]
    if request is not None:
        req = out.with_suffix(".request.json")
        req.write_text(json.dumps(request))
        cmd.append(str(req))
    try:
        r = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=TIMEOUT, cwd=str(scratch))
    except subprocess.TimeoutExpired:
        return "timeout"
    if log is not None:
        log.write_text(r.stderr[-20000:])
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
    for k, held in record["stamps"]:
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
    worth, moving, previous = [], [], None
    for k in sorted(found):
        before = {j: bb for q in found.get(k - 1, []) for j, bb in q["members"].items()}
        now = sorted(tuple(q["members"]) for q in found[k])
        if any(j in before and max(abs(x - y) for x, y in zip(bb, before[j])) > 1e-6
               for q in found[k] for j, bb in q["members"].items()):
            moving.append(k)
            worth.append(k)
        elif now != previous:
            worth.append(k)
        previous = now
    if not worth:
        return []
    n = min(MAX_FRAMES, len(worth))
    picks = {worth[round(i * (len(worth) - 1) / max(n - 1, 1))] for i in range(n)}
    if moving and moving[-1] + 1 in found:
        picks.add(moving[-1] + 1)
    return sorted(picks)


def main() -> None:
    features_path, twelve_path, scratch, out = (Path(a).expanduser().resolve() for a in sys.argv[1:5])
    for p in (scratch, out):
        if REPO in p.parents:
            raise SystemExit("owner_set: nothing of this run is written inside the repository")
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
    started = time.time()
    marker = scratch / "batch-start"
    marker.write_text("")
    tally, accepted, worst, readings_n = Counter(), [], 0.0, 0
    confirmed, whole_share = Counter(), [0, 0]  # how Manim's raster answered; frames in whole plays, of all
    state = scratch / "progress.json"
    for vid in twelve + rest:
        if len(accepted) >= ACCEPT or (tally["candidates run"] >= BOUND[0] and len(accepted) < BOUND[1]):
            break
        v = videos[vid]
        candidates = [s for s in v["scenes"] if s["manim_base"] == "Scene" and s["shapes"]
                      and any(p["whole"] and (p["animated"] or p["movers"]) for p in s["plays"])]
        pick = rng.random()  # drawn for every video, so the order does not depend on who had candidates
        if not candidates:
            tally["videos with no candidate"] += 1
            continue
        s = candidates[int(pick * len(candidates))]
        tally["candidates run"] += 1
        run_root = scratch / f"run-{tally['candidates run']:03d}"
        shutil.rmtree(run_root, ignore_errors=True)
        run_root.mkdir()
        outcome = "accepted"
        try:
            work, media = shadow(root / vid / "source", run_root)
            fail = run("plain", scratch, work, media, s["file"], s["name"], run_root / "plain.npz",
                       log=run_root / "plain.log")
            if fail is None and not (run_root / "plain.npz.refused").exists():
                fail = run("scaled", scratch, work, media, s["file"], s["name"], run_root / "scaled.npz",
                           log=run_root / "scaled.log")
            if fail is not None:
                outcome = "failed: " + fail
            elif (run_root / "plain.npz.refused").exists():
                outcome = "refused: " + {"camera": "a moving or 3D camera", "frame": "a frame that is not 8 units high"}[
                    (run_root / "plain.npz.refused").read_text()]
            elif not (run_root / "plain.npz").exists() or not (run_root / "scaled.npz").exists():
                outcome = "failed: no record"
            else:
                plain, scaled = np.load(run_root / "plain.npz"), np.load(run_root / "scaled.npz")
                whole_share[0] += int(sum(n for _, n, _, w in plain["plays"] if w))
                whole_share[1] += int(plain["end"])
                bg = [int(x) for x in plain["background"][:3]]
                if plain["background"][3] < 1.0:
                    outcome = "rejected: a background that is not opaque"
                else:
                    fp, fs = frames_of(plain), frames_of(scaled)
                    found = quantities(fp, fs, bg)
                    picks = choose(found)
                    if not picks:
                        outcome = "rejected: " + why_not(plain, fp, fs, found)
                    else:
                        request = {"frames": {str(k): [{"colour": q["colour"], "window": q["window"]}
                                                       for q in found[k]] for k in picks}}
                        fail = run("raster", scratch, work, media, s["file"], s["name"], run_root / "raster.json",
                                   request=request, log=run_root / "raster.log")
                        if fail is not None:
                            outcome = "failed: " + fail
                        else:
                            got = json.loads((run_root / "raster.json").read_text())["readings"]
                            frames = []
                            for k in picks:
                                qs = []
                                for q, reading in zip(found[k], got.get(str(k), [])):
                                    known = q["geometry"]
                                    if reading is None:
                                        confirmed["no reading"] += 1
                                        continue
                                    d = max(abs(reading[f] - known[f]) for f in ("x", "y", "width", "height"))
                                    px = d / measure.PIXEL
                                    confirmed["within half a pixel" if px <= 0.5 else "within one pixel" if px <= 1
                                              else "within three pixels" if px <= 3 else "further"] += 1
                                    if d <= VALID:
                                        qs.append({"colour": q["colour"], "window": q["window"], "geometry": known,
                                                   "manim": reading, "deviation_px": d / measure.PIXEL})
                                if qs:
                                    frames.append({"frame": k, "quantities": qs})
                            for f in frames:
                                f["play"], f["offset"] = place(plain["plays"], f["frame"])
                            if len(frames) < MIN_FRAMES:
                                outcome = "rejected: fewer than four frames hold a quantity Manim's raster confirms"
                            else:
                                accepted.append({"video": vid, "ordinal": s["ordinal"], "file": s["file"],
                                                 "class": s["name"], "background": bg, "frames": frames,
                                                 "plays": len(plain["plays"])})
                                for f in frames:
                                    for q in f["quantities"]:
                                        worst = max(worst, q["deviation_px"])
                                        readings_n += 1
        except Exception as e:  # the driver's own failure on a candidate: counted, never repaired
            outcome = "failed: the driver (" + type(e).__name__ + ")"
        tally[outcome] += 1
        # The bulk goes once it is measured: the copy, the caches, the records.
        for name in ("work", "media", "plain.npz", "scaled.npz"):
            target = run_root / name
            shutil.rmtree(target, ignore_errors=True) if target.is_dir() else target.unlink(missing_ok=True)
        state.write_text(json.dumps({"tally": dict(tally), "accepted": len(accepted), "raster": dict(confirmed),
                                     "whole_play_frames": whole_share, "seconds": round(time.time() - started)}))
    newer = subprocess.run(["find", str(root), "-newer", str(marker), "-not", "-type", "l", "-print", "-quit"],
                           capture_output=True, text=True).stdout.strip()
    registration = {"rule": "C3 V10 owner parity set, fourth form", "seed": SEED, "count": len(accepted),
                    "features_sha256": hashlib.sha256(raw).hexdigest(),
                    "twelve_sha256": hashlib.sha256(twelve_path.read_bytes()).hexdigest(),
                    "measurement": {"pixel": measure.PIXEL, "valid_within": VALID, "fps": 30},
                    "scenes": accepted}
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(registration, indent=1, sort_keys=True) + "\n")
    print("accepted", len(accepted), "of", tally["candidates run"], "candidates run;",
          "videos with no candidate", tally["videos with no candidate"])
    for k, n in sorted(tally.items()):
        if k not in ("candidates run", "videos with no candidate"):
            print(f"  {k}: {n}")
    print("scenes from the twelve", sum(1 for a in accepted if a["video"] in twelve),
          "; frames", sum(len(a["frames"]) for a in accepted), "; quantities", readings_n,
          f"; largest distance of Manim's reading from its geometry {worst:.3f} px")
    print("Manim's raster against its geometry, over every quantity asked:", dict(sorted(confirmed.items())))
    print("frames in plays and waits of whole frames:", whole_share[0], "of", whole_share[1], "recorded")
    if len(accepted) < ACCEPT:
        print("STOPPED SHORT of", ACCEPT, "accepted")
    print("anything under the reference set newer than the batch's start:", "YES, STOP" if newer else "nothing")
    print("registration sha256", hashlib.sha256(out.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
