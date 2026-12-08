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
    a quantity  is a colour at a frame, when every path drawn in that colour, or in a
                colour that lies along the same line from the background, is such a
                shape wholly inside the frame, and Manim's own raster of the frame, read
                by `measure.read`, returns the box of their geometry within half a pixel;
    frames      lie in the scene's whole-frame prefix (before the first play or wait
                that does not show run_time x 30 frames): up to twelve, evenly spaced
                among the frames at which some candidate quantity's box moves, and the
                first frame after the last of them;
  accepted    with at least four frames that hold a quantity. The walk stops at sixteen
              accepted scenes. A candidate that fails is counted and never repaired.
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
MAX_FRAMES = 12
VALID = 0.5 * measure.PIXEL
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
    """rows by frame, with a frozen frame's rows standing for the frames it was held."""
    rows, end = record["rows"], int(record["end"])
    by = {}
    for r in rows:
        by.setdefault(int(r[0]), []).append(r)
    out, last = {}, None
    for k in range(end):
        if k in by:
            last = by[k]
        if last is not None:
            out[k] = last
    return out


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
    """{frame: {colour: box}}: per frame, the colours every path of which is a shape that
    does not depend on typesetting, with the union box of their ink."""
    half_w, half_h = measure.FRAME_HEIGHT * measure.WIDTH / measure.HEIGHT / 2, measure.FRAME_HEIGHT / 2
    out = {}
    for k, rows in plain.items():
        other = scaled.get(k)
        if other is None or len(other) != len(rows):
            continue
        drawn = {}
        for a, b in zip(rows, other):
            colours = {tuple(int(v) for v in a[4:7])} if a[7] > 0 and a[4] >= 0 else set()
            if a[11] > 0 and a[12] > 0 and a[8] >= 0:
                colours.add(tuple(int(v) for v in a[8:11]))
            box = tuple(a[13:17])
            good = (a[2] >= 0 and not a[3] and len(colours) == 1 and a[1] == b[1]
                    and max(abs(x - y) for x, y in zip(box, b[13:17])) <= 1e-9
                    and box[0] > -half_w and box[2] < half_w and box[1] > -half_h and box[3] < half_h)
            if a[3]:
                colours.add(None)  # a gradient: its ink can lie along any line
            for c in colours:
                drawn.setdefault(c, []).append((good, box))
        found = {}
        for c, items in drawn.items():
            if c is None or c == tuple(bg) or not all(g for g, _ in items) or None in drawn:
                continue
            if any(o != c and o is not None and along(c, o, bg) for o in drawn):
                continue
            found[c] = measure.union([b for _, b in items])
        if found:
            out[k] = found
    return out


def why_not(plain, fp, fs, found) -> str:
    """Which condition of the rule left a scene without a frame to register."""
    if int(plain["end"]) == 0:
        return "its first play or wait is not whole frames"
    if not any(r[2] >= 0 for rows in fp.values() for r in rows):
        return "no shape on screen in the whole-frame prefix"
    same = [max(abs(x - y) for x, y in zip(a[13:17], b[13:17])) <= 1e-9
            for k, rows in fp.items() if k in fs and len(fs[k]) == len(rows)
            for a, b in zip(rows, fs[k]) if a[2] >= 0]
    if not same:
        return "the scaled run draws a different number of paths"
    if not any(same):
        return "every shape's box depends on typesetting"
    if not found:
        return "every free shape's colour is also worn by another path"
    return "no quantity moves in the whole-frame prefix"


def choose(found):
    """Up to MAX_FRAMES frames evenly spaced among those where a quantity moves, and the
    first frame after the last of them."""
    moving, previous = [], {}
    for k in sorted(found):
        if any(c in previous and any(abs(found[k][c][f] - previous[c][f]) > 1e-6 for f in ("x", "y", "width", "height"))
               for c in found[k]) and k - 1 in found:
            moving.append(k)
        previous = found[k]
    if not moving:
        return []
    n = min(MAX_FRAMES, len(moving))
    picks = sorted({moving[round(i * (len(moving) - 1) / max(n - 1, 1))] for i in range(n)})
    after = moving[-1] + 1
    return picks + ([after] if after in found else [])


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
    state = scratch / "progress.json"
    for vid in twelve + rest:
        if len(accepted) >= ACCEPT:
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
                        request = {"frames": {str(k): [list(c) for c in sorted(found[k])] for k in picks}}
                        fail = run("raster", scratch, work, media, s["file"], s["name"], run_root / "raster.json",
                                   request=request, log=run_root / "raster.log")
                        if fail is not None:
                            outcome = "failed: " + fail
                        else:
                            got = json.loads((run_root / "raster.json").read_text())["readings"]
                            frames = []
                            for k in picks:
                                qs = []
                                for c, reading in zip(sorted(found[k]), got.get(str(k), [])):
                                    known = found[k][c]
                                    if reading is None:
                                        continue
                                    d = max(abs(reading[f] - known[f]) for f in ("x", "y", "width", "height"))
                                    if d <= VALID:
                                        qs.append({"colour": list(c), "geometry": known, "manim": reading,
                                                   "deviation_px": d / measure.PIXEL})
                                if qs:
                                    frames.append({"frame": k, "quantities": qs})
                            if len(frames) < MIN_FRAMES:
                                outcome = "rejected: fewer than four frames hold a quantity Manim's raster confirms"
                            else:
                                accepted.append({"video": vid, "ordinal": s["ordinal"], "file": s["file"],
                                                 "class": s["name"], "background": bg, "frames": frames,
                                                 "whole_frame_prefix": int(plain["end"])})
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
        state.write_text(json.dumps({"tally": dict(tally), "accepted": len(accepted),
                                     "seconds": round(time.time() - started)}))
    newer = subprocess.run(["find", str(root), "-newer", str(marker), "-not", "-type", "l", "-print", "-quit"],
                           capture_output=True, text=True).stdout.strip()
    registration = {"rule": "C3 V10 owner parity set, version 1", "seed": SEED, "count": len(accepted),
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
    print("anything under the reference set newer than the batch's start:", "YES, STOP" if newer else "nothing")
    print("registration sha256", hashlib.sha256(out.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
