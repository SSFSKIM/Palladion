"""The `replay` gate job's check (C1 FD15's same-host rows, G4, G6; owner K9).

For each scene: run its script through a daemon the client starts itself, in a private
runtime directory, with the backend's validation on; stop that daemon; then render the package
again with the native `palladion` binary, which starts a daemon of its own, both processes in an
environment with no Python on the path and no Python variables; and require

- the replay's raw frames bit-identical to the first run's, every frame rendered in the
  replay (no reuse, no frame cache) so the path under test ran;
- the first run's frames are the package's, every one in order (the build job's frame count);
- G6's cache rows, where the present renderer drew the frames (the manifest's `renderer`; the frame loop, which draws
  what that one cannot, keeps no frame): the first run (its render, and its sheet where the present renderer draws it) writes the frame cache (a
  private cache root in the scratch directory), and a third pass, the native binary again
  with the cache on, renders nothing,
  serves every frame it does not reuse from the cache, and leaves frames bit-identical to the
  uncached replay's (cached against --no-cache). The third pass of a scene that the loop draws gives the same frames too;
- the first run's frames, with runs of equal frame keys rendered once, bit-identical to the
  replay's: the reuse changes no pixel;
- no call into the typesetting library while rendering or cutting the sheet, in the first run
  or the replay (FD3's closure), and at least one while building a scene that typesets;
- zero backend errors;
- where the scene directory has picks.json, the entity-id query (`palladion pick`) naming the
  node key it lists at each point, with the scene's file and a line, and nothing drawn where
  it lists null (`picks.py`).

    python3 examples/tools/replay_check.py --out DIR [SCENE ...]   # default: examples/SUPPORTED
    python3 examples/tools/replay_check.py --out DIR --xbackend-only REPLAY_DIR [SCENE ...]   # the carrier

`--xbackend-only` is the carrier, the reference side of `examples-xbackend` (FD15), run by the
gate job `xbackend-carrier` on the `mac` host over the run directories `replay` kept there
(REPLAY_DIR/<name>/run/), never by the replay itself, so the carried set does not count against
the replay's artifacts. Per scene it copies the kept package and its render's manifest and report
to DIR/<name>/run/, renders every frame of that copy once more with no cache, no reuse and entity
ids (the render manifest's per-frame `tier1` says whether each ran the 3D pass; a manifest without
it is refused), on Metal only, and carries them compressed as DIR/<name>/xbackend/frames.json and
frames.bin (each buffer as a delta from the one before it of its kind, then zlib). DIR is then
what `examples_xbackend.py` renders again on the other backend and compares frame by frame. It
prints each scene's carried bytes and the node's total against ARTIFACT_CAP, and above the cap
fails, naming a group of scenes for a second carrier job.

A SCENE is a directory of `examples/` holding a scene.py, given by its name or by a relative
path; its artifacts go to DIR/<name>. With no SCENE, every scene examples/SUPPORTED lists, each
with the flags its line gives (`--size`, say). Writes DIR/replay.json; exit 0 when every scene
passes.

The raw frames (about 8 MiB each) are written to and compared in a scratch directory, never
DIR: the gate fetches DIR from every host. DIR/<name> keeps each pass's manifest (frames.json,
a hash per frame), report, package and contact sheet; on a failure also the first differing
frame pair, and the scratch directory is kept and its path printed. DIR over ARTIFACT_CAP fails
the check, so the artifacts cannot grow back unnoticed.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import zlib
from concurrent.futures import ThreadPoolExecutor
from itertools import combinations
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from picks import check as pick_check  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build" / "release" / "bin"


def settings_of(report: dict) -> list[str]:
    """The options that ask a `palladion` command for the pictures of the run `report` tells of."""
    size = report.get("size") or [0, 0]
    out = ["--preset", report["preset"]] + (["--size", f"{size[0]}x{size[1]}"] if size[0] else [])
    for name in ("look", "shutter_angle", "shutter_steps"):
        if report.get(name):
            out += [f"--{name.replace('_', '-')}", str(report[name])]
    return out


def validation_env() -> dict[str, str]:
    env = dict(os.environ)
    if sys.platform == "darwin":
        # Metal's API checks alone: beside its shader checks they end a daemon whose kernel takes more than half the group memory.
        env.update(MTL_DEBUG_LAYER="1", MTL_SHADER_VALIDATION="0", MTL_DEBUG_LAYER_ERROR_MODE="assert")
    else:
        env["PALLADION_GPU_VALIDATION"] = "1"
    return env


def daemon(env: dict[str, str], *args: str) -> subprocess.CompletedProcess:
    return subprocess.run([str(BIN / "palladion"), "daemon", *args], cwd="/", env=env, capture_output=True, text=True)


def pid(env: dict[str, str]) -> int | None:
    m = re.search(r"^running: palladiond pid (\d+)", daemon(env, "status").stdout)
    return int(m.group(1)) if m else None


def scene_name(arg: str) -> str:
    """The name of the example SCENE names, or ValueError. Only a directory of `examples/` is
    accepted, given by name or relative path: the artifact directory, which the check empties
    first, is built from this name and never from the argument."""
    p = Path(arg)
    if p.is_absolute():
        raise ValueError(f"{arg}: name a scene of examples/ by its name or a relative path, not an absolute path")
    examples = (ROOT / "examples").resolve()
    d = (examples / p if len(p.parts) == 1 else Path.cwd() / p).resolve()
    if d.parent != examples or d.name == "tools" or not (d / "scene.py").is_file():
        raise ValueError(f"{arg}: not a scene directory of examples/ (one holding a scene.py)")
    return d.name


ARTIFACT_CAP = 128 * 2**20  # bytes DIR may hold when the check ends: ARTIFACT_CAP_MIB of tools/lib/gate.py
MARKER = ".palladion-replay-check"  # written into each artifact directory this script makes


def claim(d: Path) -> None:
    """Makes `d` this script's own: empties it only if this script made it (absent, empty, or
    holding the marker an earlier run wrote), else raises ValueError and deletes nothing."""
    if d.is_symlink() or (d.exists() and not d.is_dir()):
        raise ValueError(f"{d}: not a directory this check made; nothing was deleted")
    if d.is_dir() and any(d.iterdir()):
        if not (d / MARKER).is_file():
            raise ValueError(f"{d}: holds files and no {MARKER} marker, so this check did not make it; "
                             "nothing was deleted (name another --out)")
        shutil.rmtree(d)
    d.mkdir(parents=True, exist_ok=True)
    (d / MARKER).write_text("made by examples/tools/replay_check.py; emptied by its next run\n")


def supported() -> list[tuple[str, list[str]]]:
    """Each scene examples/SUPPORTED lists, with the flags its line gives."""
    out = []
    for line in (ROOT / "examples" / "SUPPORTED").read_text().splitlines():
        words = shlex.split(line.split("#", 1)[0])
        if words:
            out.append((words[0], words[1:]))
    return out


# The every-frame set examples-xbackend compares (FD15): on the reference host (the gate job `xbackend-carrier`, on
# `mac`), every frame of the kept package rendered once with entity ids and carried compressed,
# DIR/<name>/xbackend/frames.json and frames.bin.
XB_FORMAT = "palladion.xbackend-frames/2"
# Each buffer minus the previous one of its kind, bytewise mod 256 (a frame's colour against the frame before it, a
# Tier-1 frame's entity ids against the previous Tier-1 frame's; the first of each kind as it is), then zlib level 6.
XB_CODEC = "delta-zlib6"
XB_REFERENCE = "metal "  # the device the reference is rendered on (FD15: Metal against Vulkan)


def render_every(package: Path, count: int, sized: list[str], env: dict[str, str], out: Path) -> dict:
    """Renders every frame of `package` with no cache, no reuse and entity ids into `out` (raw frames: a scratch
    directory, never the artifacts) and returns its manifest, after requiring exactly the frames 0..count-1, each
    with its own colour and entity files and its class `tier1` (whether the frame ran the 3D pass, as `palladion
    frame` reports it). A daemon older than that field writes none: its manifest is refused, never classed by a
    guess. Raises RuntimeError."""
    q = subprocess.run([str(BIN / "palladion"), "render", str(package), *sized, "--entity", "--no-cache", "--no-reuse",
                        "--out", str(out)], cwd="/", env=env, capture_output=True, text=True)
    if q.returncode != 0:
        raise RuntimeError(f"palladion render --entity exited {q.returncode}: {q.stderr.strip()[-1000:]}")
    m = json.loads((out / "frames.json").read_text())
    frames = m.get("frames", [])
    if [f.get("frame") for f in frames] != list(range(count)):
        raise RuntimeError(f"the render lists {len(frames)} frames, not the kept render's {count} in order")
    for f in frames:
        n = f["frame"]
        if "tier1" not in f:
            raise RuntimeError(f"frame {n}: the render manifest has no \"tier1\" (a daemon older than the per-frame "
                               "class); no class is guessed")
        if not isinstance(f["tier1"], bool):
            raise RuntimeError(f"frame {n}: \"tier1\" is {f['tier1']!r}, not true or false")
        if "same_as" in f:
            raise RuntimeError(f"frame {n} names another frame's file: --no-reuse renders every frame")
        if f.get("file") != f"frames/{n:06d}.rgba":
            raise RuntimeError(f"frame {n} names {f.get('file')!r}, not its own file")
        w, h = m.get("width"), m.get("height")
        if not (isinstance(w, int) and isinstance(h, int) and w > 0 and h > 0):
            raise RuntimeError(f"the render manifest's size is {w}x{h}")
        for x in ((out / f["file"]), (out / f["file"]).with_suffix(".entity")):
            if not x.is_file() or x.stat().st_size != w * h * 4:
                raise RuntimeError(f"frame {n}: {x.name} is missing or not {w}x{h} at 4 bytes a pixel")
    return m


def _delta(cur: bytes, prev: bytes | None) -> bytes:
    if prev is None:
        return cur
    if len(prev) != len(cur):
        raise ValueError("a buffer is not the size of the one before it")
    return (np.frombuffer(cur, np.uint8) - np.frombuffer(prev, np.uint8)).tobytes()  # wraps mod 256


def _undelta(d: bytes, prev: bytes | None) -> bytes:
    if prev is None:
        return d
    if len(prev) != len(d):
        raise ValueError("a payload does not decode to the size of the buffer before it")
    return (np.frombuffer(d, np.uint8) + np.frombuffer(prev, np.uint8)).tobytes()


def pack_frames(render: Path, m: dict, out: Path, threads: int | None = None) -> dict:
    """Writes the every-frame set of the render in `render` (`m`, render_every's manifest) to out/frames.bin and
    out/frames.json (XB_FORMAT): per frame its class, and for its colour and, on a Tier-1 frame only, its entity ids,
    the payload's offset and length in frames.bin with the SHA-256 of the raw buffer. Payloads are compressed in
    parallel: each depends only on its own buffer and the one before it of its kind. Returns the manifest."""
    out.mkdir(parents=True, exist_ok=True)
    frames = m["frames"]
    prev_ent: list[str | None] = []
    last = None
    for f in frames:
        prev_ent.append(last)
        if f["tier1"]:
            last = f["file"]

    def one(i: int) -> tuple[bytes, str, bytes | None, str | None]:
        f = frames[i]
        cur = (render / f["file"]).read_bytes()
        prev = (render / frames[i - 1]["file"]).read_bytes() if i else None
        rgba, rh = zlib.compress(_delta(cur, prev), 6), hashlib.sha256(cur).hexdigest()
        if not f["tier1"]:
            return rgba, rh, None, None
        e = (render / f["file"]).with_suffix(".entity").read_bytes()
        pe = (render / prev_ent[i]).with_suffix(".entity").read_bytes() if prev_ent[i] else None
        return rgba, rh, zlib.compress(_delta(e, pe), 6), hashlib.sha256(e).hexdigest()

    listed = []
    with ThreadPoolExecutor(max_workers=threads or min(16, os.cpu_count() or 4)) as pool, \
            open(out / "frames.bin", "wb") as b:
        at = 0
        for f, (rgba, rh, ent, eh) in zip(frames, pool.map(one, range(len(frames)))):
            entry = {"frame": f["frame"], "tier1": f["tier1"], "rgba": [at, len(rgba), rh]}
            b.write(rgba)
            at += len(rgba)
            if ent is not None:
                entry["entity"] = [at, len(ent), eh]
                b.write(ent)
                at += len(ent)
            listed.append(entry)
    manifest = {"format": XB_FORMAT, "codec": XB_CODEC, "count": len(frames), "device": m["device"],
                "width": m["width"], "height": m["height"], "undrawn": m.get("undrawn", []), "frames": listed}
    (out / "frames.json").write_text(json.dumps(manifest, indent=1) + "\n")
    return manifest


class PayloadError(ValueError):
    """A payload of the every-frame set that does not decode to its recorded buffer."""


def unpack_frames(d: Path, manifest: dict):
    """Yields (entry, colour bytes, entity bytes or None) for each frame of the set in `d`, in order, each buffer
    checked against its recorded SHA-256: PayloadError at the first that does not match (every later frame of its
    kind decodes from it)."""
    data = (d / "frames.bin").read_bytes()
    prev_rgba = prev_ent = None

    def take(span, prev, what, n):
        at, length, digest = span
        if at < 0 or length < 0 or at + length > len(data):
            raise PayloadError(f"frame {n}'s {what} payload lies outside frames.bin")
        try:
            raw = _undelta(zlib.decompress(data[at:at + length]), prev)
        except (zlib.error, ValueError) as e:
            raise PayloadError(f"frame {n}'s {what} payload does not decode: {e}") from e
        if hashlib.sha256(raw).hexdigest() != digest:
            raise PayloadError(f"frame {n}'s {what} does not decode to its recorded SHA-256")
        return raw

    for f in manifest["frames"]:
        prev_rgba = take(f["rgba"], prev_rgba, "colour", f["frame"])
        ent = None
        if f["tier1"]:
            ent = prev_ent = take(f["entity"], prev_ent, "entity", f["frame"])
        yield f, prev_rgba, ent


def xbackend_frames(package: Path, count: int, sized: list[str], env: dict[str, str], scratch: Path, out: Path,
                    result: dict) -> None:
    """The every-frame set: every frame of `package` rendered into `scratch` (render_every), packed into `out`
    (pack_frames), the raw frames then removed. examples_xbackend.py renders the same package the same way on the
    other backend and compares every frame."""
    try:
        m = render_every(package, count, sized, env, scratch)
        if not str(m.get("device", "")).startswith(XB_REFERENCE):
            raise RuntimeError(f"the every-frame render ran on {m.get('device')!r}; the reference is Metal's")
        manifest = pack_frames(scratch, m, out)
        result["xbackend"] = {"frames": manifest["count"], "tier1": sum(f["tier1"] for f in manifest["frames"]),
                              "bytes": (out / "frames.bin").stat().st_size}
    except (RuntimeError, OSError, KeyError, ValueError) as e:
        result["failures"].append(f"xbackend frames: {e}")
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


def carry(run: Path, dest: Path, env: dict[str, str], scratch: Path, result: dict) -> None:
    """The carrier, self-contained: from a scene's kept run directory as replay keeps it (DIR/<name>/run/:
    scene.pldn, frames.json, report.json), every frame of its package rendered on this host and packed into `dest`
    (xbackend_frames), its bytes in result["xbackend"]. The reference must be Metal, so a kept render from another
    device is a failure and nothing is carried. `--xbackend-only` (xbackend_only) calls it per scene."""
    try:
        kept = json.loads((run / "frames.json").read_text())
        report = json.loads((run / "report.json").read_text())
    except (OSError, ValueError) as e:
        result["failures"].append(f"xbackend frames: the kept render: {e}")
        return
    if not str(kept.get("device", "")).startswith(XB_REFERENCE):
        result["failures"].append(f"xbackend frames: the kept render ran on {kept.get('device')!r}; the reference is "
                                  "Metal's")
        return
    sized = settings_of(report)
    xbackend_frames(run / "scene.pldn", len(kept.get("frames", [])), sized, env, scratch, dest, result)


def check(scene: str, flags: list[str], scratch: Path, runtime: Path, no_python: Path, result: dict) -> None:
    """Runs and replays `scene` with both passes' outputs in `scratch` (run/, replay/, warm/),
    filling `result` as it goes, so what it found survives an exception from a later step."""
    fail = result["failures"].append
    first, replay, warm = scratch / "run", scratch / "replay", scratch / "warm"
    env = validation_env()
    env["PALLADION_RUNTIME_DIR"] = str(runtime)
    env["PALLADION_CACHE_DIR"] = str(scratch / "cache")  # private, and cold: G6's rows start empty
    p = subprocess.run([sys.executable, str(ROOT / "examples" / scene / "scene.py"), "--sheet", "--render", *flags,
                        "--out", str(first)], cwd=ROOT, env=env, capture_output=True, text=True)
    result["run_status"] = p.returncode
    if p.returncode != 0:
        fail(f"the scene script exited {p.returncode}: {p.stderr.strip()[-2000:]}")
        return
    report = json.loads((first / "report.json").read_text())
    jobs = {j["job"]: j for j in report["jobs"]}
    # The entries the first run as a whole wrote: its sheet and its render share the private
    # cache, and a sheet of the present renderer's may store every key before the render runs (and its reply has no
    # stored count), so the entries on disk are counted, not the render's reply.
    first_entries = sum(1 for _ in (scratch / "cache").rglob("*.frame"))
    result["client"] = report["client"]
    for name in ("sheet", "render"):
        if jobs[name].get("typeset_calls") != 0:
            fail(f"{name} called the typesetting library {jobs[name].get('typeset_calls')} times")
        if jobs[name].get("backend_errors") != 0:
            fail(f"{name} reported {jobs[name].get('backend_errors')} backend errors")
    result["build_typeset_calls"] = jobs["build"]["typeset_calls"]
    if jobs["build"]["typeset_calls"] < 1:
        fail("the build made no call into the typesetting library: the counter is not counting")

    # The replay: the native binary and a daemon it starts, with no Python on PATH (an empty
    # directory: python3 lives in /usr/bin on macOS) and no Python variables. The first run's
    # daemon, started from Python's environment, is stopped first.
    bare = {k: v for k, v in env.items() if not k.startswith("PYTHON") and k not in ("VIRTUAL_ENV", "PATH")}
    bare["PATH"] = str(no_python)
    first_pid = pid(bare)
    stop = daemon(bare, "stop")
    if stop.returncode != 0 or pid(bare) is not None:
        fail(f"the first run's daemon did not stop: {stop.stderr.strip()[-2000:]}")
        return
    sized = settings_of(report)
    q = subprocess.run([str(BIN / "palladion"), "render", str(first / "scene.pldn"), "--out", str(replay),
                        "--no-reuse", "--no-cache", *sized], cwd="/", env=bare, capture_output=True, text=True)
    result["replay_status"] = q.returncode
    result["replay_output"] = q.stdout.strip()
    if q.returncode != 0:
        fail(f"palladion render exited {q.returncode}: {q.stderr.strip()[-2000:]}")
        return
    replay_pid = pid(bare)
    if replay_pid is None or replay_pid == first_pid:
        fail(f"the replay did not run in a daemon of its own (first run's pid {first_pid}, replay's {replay_pid})")
    m = re.search(r"typeset calls (\d+), backend errors (\d+)", q.stdout)
    if not m:
        fail(f"palladion render did not report its typeset calls: {q.stdout.strip()}")
    else:
        result["replay_typeset_calls"] = int(m.group(1))
        if int(m.group(1)) != 0:
            fail(f"the replay called the typesetting library {m.group(1)} times")
        if int(m.group(2)) != 0:
            fail(f"the replay reported {m.group(2)} backend errors")
    a = json.loads((first / "frames.json").read_text())
    b = json.loads((replay / "frames.json").read_text())
    count = jobs["build"].get("frames")
    if not isinstance(count, int) or isinstance(count, bool) or count < 1:
        fail(f"the build job reported no frame count: {count!r}")
        count = len(a["frames"])
    elif [f["frame"] for f in a["frames"]] != list(range(count)):
        fail(f"the first run's frames are not the package's {count} frames in order "
             f"({len(a['frames'])} listed)")
    if [f["frame"] for f in a["frames"]] != [f["frame"] for f in b["frames"]]:
        fail("the replay's frames are not the first run's")
    replayed = rendered_counts(q.stdout)
    if replayed is None:
        fail(f"palladion render did not report its counts: {q.stdout.strip()}")
    elif replayed["rendered"] != len(b["frames"]) or replayed["frames"] != len(b["frames"]):
        fail(f"the replay rendered {replayed['rendered']} of {len(b['frames'])} frames: it must render every frame")
    if any("same_as" in f for f in b["frames"]):
        fail("the replay's manifest names a reused frame: it must render every frame")
    diff = [f["frame"] for f, g in zip(a["frames"], b["frames"]) if f["blake3"] != g["blake3"]]
    if diff:
        fail(f"{len(diff)} frames differ between the run and the replay, first {diff[:5]}")
    for f, g in zip(a["frames"], b["frames"]):
        if (first / f["file"]).read_bytes() != (replay / g["file"]).read_bytes():
            fail(f"frame {f['frame']}'s bytes differ")
            result["first_differing"] = {"frame": f["frame"], "run": f["file"], "replay": g["file"]}
            break
    keys = [f["render_key"] for f in a["frames"]] == [f["render_key"] for f in b["frames"]]
    if not keys:
        fail("the replay's render keys differ from the first run's")
    # G6, cached against --no-cache: the first run wrote the cache; a warm pass renders nothing. The frame loop keeps none.
    result["renderer"] = a["renderer"]
    caches = a["renderer"] == "present"
    result["first_run_cache_entries"] = first_entries
    if caches and first_entries < 1:
        fail(f"the first run wrote no frame cache entry (the render job stored {jobs['render'].get('cache_stored')})")
    w = subprocess.run([str(BIN / "palladion"), "render", str(first / "scene.pldn"), "--out", str(warm), *sized],
                       cwd="/", env=bare, capture_output=True, text=True)
    result["warm_output"] = w.stdout.strip()
    if w.returncode != 0:
        fail(f"the warm palladion render exited {w.returncode}: {w.stderr.strip()[-2000:]}")
        return
    c = json.loads((warm / "frames.json").read_text())
    counts = rendered_counts(w.stdout)
    if counts is None:
        fail(f"the warm palladion render did not report its counts: {w.stdout.strip()}")
        return
    result["warm_cached"] = counts["cached"]
    if caches and counts["rendered"]:
        fail(f"the warm render rendered {counts['rendered']} frames: a warm cache renders none")
    if caches and counts["cached"] < 1:
        fail("the warm render served no frame from the cache")
    # The whole sequence first: a warm pass that dropped or added a frame is not the replay.
    if [f["frame"] for f in c["frames"]] != [f["frame"] for f in b["frames"]] or counts["frames"] != len(b["frames"]):
        fail(f"the warm render's frames are not the replay's ({len(c['frames'])} listed, {counts['frames']} delivered, "
             f"{len(b['frames'])} replayed)")
        return
    for f, g in zip(b["frames"], c["frames"]):
        if f["render_key"] != g["render_key"] or (replay / f["file"]).read_bytes() != (warm / g["file"]).read_bytes():
            fail(f"frame {f['frame']}: the {'cached' if caches else 'warm'} frame differs from the uncached replay's")
            result["first_differing_cached"] = f["frame"]
            break
    picks = ROOT / "examples" / scene / "picks.json"
    if picks.exists():
        preset = json.loads((first / "report.json").read_text())["preset"]
        got, failed = pick_check(first / "scene.pldn", picks, a["width"], a["height"], preset, bare)
        result["picks"] = [g["got"] for g in got]
        for f in failed:
            fail(f)
    result.update(frames=len(a["frames"]), rendered_first=jobs["render"].get("rendered", 0),
                  rendered_replay=replayed["rendered"] if replayed else 0, device=a["device"])


KEPT = ("frames.json", "report.json", "*.pldn", "*.sheet.png", "*.sheet.png.json")  # of each pass


def rendered_counts(stdout: str) -> dict | None:
    """`palladion render`'s counts from its line: frames.json is fixed by the request (the render
    job is replayable), so whether a frame was rendered or served from the cache is the reply's."""
    m = re.search(r"rendered (\d+) of (\d+) frames \((\d+) reused, (\d+) cached\)", stdout)
    return dict(zip(("rendered", "frames", "reused", "cached"), map(int, m.groups()))) if m else None


def compact_sheet(png: bytes) -> bytes:
    """Repack only the daemon's single-IDAT sheets (cpp/daemon/jobs/src/png.cpp).

    The daemon uses stored blocks for fast output. At 4.8 MB per sheet those
    alone fill the replay artifact budget after 13 scenes. Preserve the header
    and filtered scanlines verbatim. Keep unfamiliar or broken evidence as-is.
    """
    header = 8 + 12 + 13  # PNG signature and IHDR chunk
    if not png.startswith(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR") or png[header+4:header+8] != b"IDAT":
        return png
    size = int.from_bytes(png[header:header+4], "big")
    end = header + 8 + size
    if len(png) != end + 4 + 12 or png[end+8:end+12] != b"IEND":
        return png
    if zlib.crc32(png[header+4:end]) != int.from_bytes(png[end:end+4], "big"):
        return png
    try:
        packed = zlib.compress(zlib.decompress(png[header+8:end]), level=3)
    except zlib.error:
        return png
    if len(packed) >= size:
        return png
    chunk = b"IDAT" + packed
    return png[:header] + len(packed).to_bytes(4, "big") + chunk + zlib.crc32(chunk).to_bytes(4, "big") + png[end+4:]


def keep(scratch: Path, dest: Path, result: dict) -> None:
    """Copies to `dest` what a reader of `result` needs from `scratch`: each pass's KEPT files
    (never a raw frame) and, when a frame differed, that one pair, under differing/."""
    for part in ("run", "replay", "warm"):
        if not (scratch / part).is_dir():
            continue
        for f in sorted({f for pattern in KEPT for f in (scratch / part).glob(pattern) if f.is_file()}):
            (dest / part).mkdir(parents=True, exist_ok=True)
            target = dest / part / f.name
            if f.name.endswith(".sheet.png"):
                target.write_bytes(compact_sheet(f.read_bytes()))
            else:
                shutil.copy(f, target)
    if d := result.get("first_differing"):
        (dest / "differing").mkdir(parents=True, exist_ok=True)
        for part in ("run", "replay"):
            shutil.copy(scratch / part / d[part], dest / "differing" / f"{part}-{Path(d[part]).name}")


def artifact_bytes(out: Path) -> int:
    return sum(f.stat().st_size for f in out.rglob("*") if f.is_file() and not f.is_symlink())


CARRIED_RUN = ("scene.pldn", "frames.json", "report.json")  # of the kept run, beside the set: what the cross side reads


def second_group(results: list[dict], fixed: int) -> tuple[list[str], str]:
    """The remedy the carrier names at the cap: the fewest scenes (in list order) a second carrier job would take so
    that both nodes, each with `fixed` bytes of its own beside its scenes', are within ARTIFACT_CAP, and "". Where it
    finds no such split, no scenes and the reason: the scenes no job can hold, that no split into two fits, or (past
    16 scenes, where it tries only largest first) that that order found none."""
    alone = [r["scene"] for r in results if fixed + r["node_bytes"] > ARTIFACT_CAP]
    if alone:
        return [], f"{' '.join(alone)}: each alone is over the cap, so no carrier job can hold it"
    sizes = [r["node_bytes"] for r in results]
    total = sum(sizes)
    if len(results) <= 16:  # every split, fewest moved first
        for k in range(1, len(results) + 1):
            for moved in combinations(range(len(results)), k):
                there = sum(sizes[i] for i in moved)
                if fixed + there <= ARTIFACT_CAP and fixed + total - there <= ARTIFACT_CAP:
                    return [results[i]["scene"] for i in moved], ""
        return [], "no split of these scenes into two jobs is within the cap, so they need three or more"
    here, moved_set = fixed, set()  # too many to search: largest first, each kept while it fits
    for r in sorted(results, key=lambda r: -r["node_bytes"]):
        if here + r["node_bytes"] <= ARTIFACT_CAP:
            here += r["node_bytes"]
        else:
            moved_set.add(r["scene"])
    there = fixed + sum(r["node_bytes"] for r in results if r["scene"] in moved_set)
    if there > ARTIFACT_CAP:
        return [], "placing the scenes largest first found no split into two jobs within the cap; one may still exist"
    return [r["scene"] for r in results if r["scene"] in moved_set], ""


def xbackend_only(replay_dir: Path, out: Path, scenes: list[str]) -> int:
    """`--xbackend-only REPLAY_DIR`: the carrier, for each scene over the run directory a replay kept
    (REPLAY_DIR/<name>/run/): the kept package, manifest and report copied to OUT/<name>/run/, and every frame of
    that copy carried into OUT/<name>/xbackend/, under the backend's validation. Prints each scene's carried bytes
    and the node's total against ARTIFACT_CAP, whether it passes or not, so a row that adds a scene can quote them;
    over the cap it fails and names the scenes a second carrier job would take."""
    results = []
    with tempfile.TemporaryDirectory(prefix="pldxo-", dir="/tmp") as rt:
        runtime = Path(rt) / "rt"
        runtime.mkdir(mode=0o700)
        env = validation_env()
        env.update(PALLADION_RUNTIME_DIR=str(runtime), PALLADION_CACHE_DIR=str(Path(rt) / "cache"))
        try:
            for scene in scenes:
                r: dict = {"scene": scene, "failures": []}
                results.append(r)
                run = out / scene / "run"
                try:  # the package rendered here is the one the cross side renders: this job's own copy of it
                    run.mkdir(parents=True, exist_ok=True)
                    for name in CARRIED_RUN:
                        shutil.copy(replay_dir / scene / "run" / name, run / name)
                except OSError as e:
                    r["failures"].append(f"xbackend frames: the kept run: {e}")
                    continue
                try:
                    carry(run, out / scene / "xbackend", env, Path(rt) / scene, r)
                except Exception as e:  # named, and the other scenes and the figures still come
                    r["failures"].append(f"xbackend frames: the carrier raised {type(e).__name__}: {e}")
        finally:
            daemon(env, "stop")
    for r in results:
        r["node_bytes"] = artifact_bytes(out / r["scene"])
    (out / "xbackend.json").write_text(json.dumps(results, indent=2) + "\n")
    # The gate measures the node's whole artifact directory; OUT is usually one directory inside it.
    arts = Path(os.environ["PALLADION_ARTIFACTS"]).resolve() if os.environ.get("PALLADION_ARTIFACTS") else None
    root = arts if arts is not None and (out == arts or arts in out.parents) else out
    size = artifact_bytes(root)
    fixed = size - sum(r["node_bytes"] for r in results)
    for r in results:
        print(f"xbackend-carrier: {r['scene']}: {'carried' if not r['failures'] else 'FAIL'} "
              f"{r.get('xbackend', {}).get('bytes', 0)} bytes ({r['node_bytes']} bytes in the node with its package "
              "and manifests)")
        for f in r["failures"]:
            print(f"xbackend-carrier:   {f}")
    cap = ARTIFACT_CAP // 2**20
    print(f"xbackend-carrier: the node holds {size} bytes ({size / 2**20:.1f} MiB) of the gate's cap of {cap} MiB "
          f"({size / ARTIFACT_CAP:.0%})")
    over = size > ARTIFACT_CAP
    if over:
        group, why = second_group(results, fixed)
        print(f"xbackend-carrier: FAIL: over the cap of {cap} MiB a node, so the gate would copy none of it back. "
              + (f"Remedy: a second carrier job on `mac` (ci/jobs.d/k9.toml) running `--xbackend-only` for the scenes "
                 f"{' '.join(group)}, this job given the rest, and examples-xbackend consuming both (issue #251)"
                 if group else f"No second carrier job is named: {why} (issue #251)"))
    return 0 if all(not r["failures"] for r in results) and not over else 1


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--xbackend-only", metavar="REPLAY_DIR",
                    help="only carry every frame of each scene, from the run directories a replay kept there")
    ap.add_argument("scenes", nargs="*")
    args = ap.parse_args()
    try:
        listed = [(s, []) for s in args.scenes] if args.scenes else supported()
        scenes = [scene_name(s) for s, _ in listed]
        flags = {scene_name(s): f for s, f in listed}
    except ValueError as e:
        ap.error(str(e))
    out = Path(args.out).resolve()
    examples = (ROOT / "examples").resolve()
    if out == examples or examples in out.parents:
        ap.error(f"--out {args.out}: inside examples/, where the check would empty a scene's own directory")
    if args.xbackend_only:
        source = Path(args.xbackend_only).resolve()
        sources = [(source / sc).resolve() for sc in scenes]
        for scene in scenes:  # claiming the output empties it: it must not hold the replay it reads
            o = (out / scene).resolve()
            if any(o == i or i in o.parents or o in i.parents for i in sources):
                ap.error(f"--out {args.out} overlaps --xbackend-only {args.xbackend_only} at {scene}: the carrier "
                         "would empty the replay it reads")
    out.mkdir(parents=True, exist_ok=True)
    try:
        for scene in scenes:  # every artifact directory, before anything runs
            claim(out / scene)
    except ValueError as e:
        ap.error(str(e))
    if args.xbackend_only:
        return xbackend_only(Path(args.xbackend_only).resolve(), out, scenes)
    results = []
    scratches: list[tuple[dict, Path]] = []
    artifacts = [out] + ([Path(os.environ["PALLADION_ARTIFACTS"]).resolve()]
                         if os.environ.get("PALLADION_ARTIFACTS") else [])
    with tempfile.TemporaryDirectory(prefix="pldrt-", dir="/tmp") as rt:
        runtime = Path(rt) / "rt"
        runtime.mkdir(mode=0o700)
        no_python = Path(rt) / "bin"  # the replay's PATH: nothing on it
        no_python.mkdir()
        try:
            for scene in scenes:
                scratch = Path(tempfile.mkdtemp(prefix=f"pld-replay-{scene}-")).resolve()
                if any(scratch == a or a in scratch.parents for a in artifacts):
                    shutil.rmtree(scratch)
                    ap.error(f"the scratch directory {scratch} is inside the artifacts: set TMPDIR elsewhere")
                # Printed first, so a run killed at its timeout still names where its frames are.
                print(f"replay: {scene}: raw frames in {scratch}, removed if the check passes", flush=True)
                r: dict = {"scene": scene, "failures": [], "scratch": str(scratch)}
                results.append(r)
                scratches.append((r, scratch))
                try:
                    check(scene, flags[scene], scratch, runtime, no_python, r)
                except Exception as e:  # the evidence is kept, as for any failure
                    r["failures"].append(f"the check raised {type(e).__name__}: {e}")
                keep(scratch, out / scene, r)
        finally:
            subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env={**os.environ,
                           "PALLADION_RUNTIME_DIR": str(runtime)}, capture_output=True)
            for log in runtime.glob("*.log"):  # the daemons' logs, kept beside the results
                shutil.copy(log, out / log.name)
    (out / "replay.json").write_text(json.dumps(results, indent=2) + "\n")
    ok = all(not r["failures"] for r in results)
    size = artifact_bytes(out)
    print(f"replay: {size / 2**20:.1f} MiB of artifacts in {out} (cap {ARTIFACT_CAP // 2**20} MiB)")
    if size > ARTIFACT_CAP:
        print("replay: FAIL: the artifacts exceed the cap; raw frames belong in the scratch directory")
        ok = False
    for r, scratch in scratches:  # removed only once the run as a whole, cap included, passed
        if ok:
            shutil.rmtree(scratch)
        else:
            print(f"replay: {r['scene']}: raw frames kept in {scratch}")
    for r in results:
        print(f"replay: {r['scene']}: {'pass' if not r['failures'] else 'FAIL'} "
              f"({r.get('frames', 0)} frames, {r.get('rendered_first', 0)} rendered then "
              f"{r.get('rendered_replay', 0)} on replay, {r.get('device', '?')}"
              f"{', drawn by the frame loop: no cache rows' if r.get('renderer') == 'loop' else ''})")
        for f in r["failures"]:
            print(f"replay:   {f}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
