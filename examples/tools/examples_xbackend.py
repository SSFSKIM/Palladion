"""K9's member of `xbackend` (C1 FD15): every frame of every example scene on Metal (the mini)
against the same frame of the same package on Vulkan (this host, the L4, in the `cross` role).

`xbackend-carrier` on the mini (`replay_check.py --xbackend-only`) leaves, per scene of
examples/SUPPORTED, the package `replay` built there and the render it kept (DIR/<scene>/run/:
scene.pldn, frames.json, report.json naming its preset and size) and every frame of that package
rendered once more with no cache, no reuse and entity ids, carried compressed as
DIR/<scene>/xbackend/frames.json and frames.bin (replay_check.pack_frames: per frame its class, whether it ran the 3D pass, from the render
manifest's `tier1`, and its colour and, for a frame with Tier-1 content, its entity ids, each a
delta from the buffer before it of its kind, zlib-compressed, with the raw buffer's SHA-256).

This script takes the scenes from examples/SUPPORTED, not from the artifacts, so a scene with
none fails; requires the mini's set to hold exactly the kept render's frames, in order, rendered
on Metal; renders the same package here the same way (replay_check.render_every), requiring
Vulkan, the same frame count and size, and a class on every frame (a daemon that writes none is
refused, never guessed at); and compares every frame, by id, with K4's pld-compare under FD15's
profile for it: `within-1` (every pixel within one code) for a 2D-only frame, `xbackend-3d`
(which includes the entity measure) for a frame with Tier-1 content, or `psnr-48` and the same bound on its ids where rays
sample its light (SAMPLED_LIGHT). A frame the two hosts class
differently fails uncompared. A pair whose colour (and, for a Tier-1 frame, entity) bytes are
identical passes every profile, so it is recorded as identical without running pld-compare.
A scene whose shadows one host draws and the other doesn't (the manifests' `undrawn`, LAMP_SHADOWS_NOT_DRAWN) has two
pictures by design: its colours are left out, by name and counted, and its classes and ids are compared all the same.
Both sides render one package because the package is what crosses hosts (root I3): a package
built on each host would compare the builders' maths libraries as well as the backends.

`xbackend-3d` excepts an isolated pixel from "none beyond 8 codes". Each row lists the pixels it
excepted as [x, y, code] ("isolated"; a frame with more than the first clause allows, which fails,
gives its count alone), so one that recurs at one place from frame to frame shows in
the one report; the frame's pld-compare report, with each pixel's values, is kept beside the JSON
within a byte budget.

The report, --out/examples-xbackend.json, has per scene the bytes the mini carried and its counts
("scenes"), and one row per frame (or one per scene that failed before its frames could be
compared: a carrier that is missing or does not tile its frames.bin is one) ("rows"), each with
pld-compare's three figures: the fraction of pixels
beyond one code, the largest code difference, and the fraction of entity ids differing. Printed:
a line per scene, then a table of every failing frame; each failing frame's pld-compare report is
kept beside the JSON.

    python3 examples/tools/examples_xbackend.py MAC_DIR --out DIR   # exit 0 when every frame passes
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import replay_check  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
COMPARE = ROOT / "build" / "release" / "bin" / "pld-compare"
# Scenes whose light is sampled by rays where things stand close together: two makes of ray hardware meet a triangle's edge
# differently in the last digits, so another sample counts and the narrow gaps differ by chance, to both sides alike
# (disc_method: up to 2.6 % of the pixels beyond a code, 50 dB at the least). Their 3D frames are held to `psnr-48`, and
# to the same ids as every other.
SAMPLED_LIGHT = {"disc_method"}
SAME_IDS = 1e-5  # xbackend-3d's bound on the entity ids that differ


def sized_of(mac_scene: Path) -> list[str]:
    report = json.loads((mac_scene / "run" / "report.json").read_text())
    return replay_check.settings_of(report)


def frame_count(mac_scene: Path) -> int:
    """The frame count of the render the mini kept, which the every-frame set must match."""
    return len(json.loads((mac_scene / "run" / "frames.json").read_text())["frames"])


def manifest_problems(m: dict, count: int, carried: int) -> list[str]:
    """What is wrong with the mini's every-frame manifest for a scene of `count` frames: its format, codec, device,
    size, and frames (exactly 0..count-1 in order, each with a boolean class, a colour payload, and an entity payload
    exactly when it has Tier-1 content)."""
    out = []
    if m.get("format") != replay_check.XB_FORMAT:
        out.append(f"format {m.get('format')!r}, not {replay_check.XB_FORMAT}")
    if m.get("codec") != replay_check.XB_CODEC:
        out.append(f"codec {m.get('codec')!r}, not {replay_check.XB_CODEC}")
    if m.get("count") != count:
        out.append(f"count {m.get('count')}, the kept render has {count}")
    if not str(m.get("device", "")).startswith(replay_check.XB_REFERENCE):
        out.append(f"rendered on {m.get('device')!r}, not Metal")
    if not (isinstance(m.get("width"), int) and isinstance(m.get("height"), int)):
        out.append("no frame size")
    frames = m.get("frames")
    if not isinstance(frames, list) or [f.get("frame") if isinstance(f, dict) else None for f in frames] != list(range(count)):
        out.append(f"its frames are not 0..{count - 1} in order")
        return out

    def span(v) -> bool:
        return (isinstance(v, list) and len(v) == 3 and all(isinstance(x, int) for x in v[:2])
                and isinstance(v[2], str))

    for f in frames:
        n = f["frame"]
        if not isinstance(f.get("tier1"), bool):
            out.append(f"frame {n}'s class is not true or false")
        elif not span(f.get("rgba")) or (f["tier1"] != span(f.get("entity"))) or (not f["tier1"] and "entity" in f):
            out.append(f"frame {n}'s payloads do not match its class")
        if len(out) > 5:
            break
    if not out:  # the payloads tile frames.bin (`carried` bytes) exactly: a carrier cut short is incomplete
        spans = sorted(tuple(f[k][:2]) for f in frames for k in ("rgba", "entity") if k in f)
        at = 0
        for start, length in spans:
            if start != at:  # a gap or an overlap: each payload has its own span
                at = -1
                break
            at += length
        if at != carried:
            out.append(f"its payloads do not tile frames.bin ({carried} bytes): the carrier is incomplete")
    return out


def figures(report: dict) -> dict:
    """pld-compare's three figures: pixels beyond one code over all pixels, the largest code difference, and the
    fraction of entity ids differing (None without the entity measure)."""
    w, h = report["size"]
    ent = report.get("entity")
    return {"beyond_1": report["pixels_over"]["1"] / (w * h) if w * h else 0.0, "max_code": report["max_abs_code"],
            "entity_fraction": ent["fraction"] if ent else None}


LISTED_FLOOR = 64  # a row lists up to this many excepted pixels even where the first clause allows fewer (a small frame)
REPORT_BYTES = 16 * 2**20  # pld-compare reports kept beside the JSON, at most: a broad failure stays under the cap
_kept = [0]
_kept_lock = threading.Lock()


def keep_report(text: str) -> bool:
    """Whether a frame's pld-compare report (`text`) may be kept: while the reports kept so far and it stay within
    REPORT_BYTES. Every row keeps its verdict and figures regardless; the rows carry no per-pixel lists."""
    with _kept_lock:
        if _kept[0] + len(text) > REPORT_BYTES:
            return False
        _kept[0] += len(text)
        return True


def compare(scene: str, f: dict, g: dict, mine: tuple[bytes, bytes | None], here: Path, work: Path, size: str,
            out: Path, colours: bool = True) -> dict:
    """One frame: the mini's buffers (`mine`) against this host's render of it (`g`, from render_every's manifest,
    files under `here`), under the profile of its class. Without `colours`, which only shadows are left out for, a frame of
    the 3D pass has its class and its ids compared alone."""
    n = f["frame"]
    colours = colours or not f["tier1"]
    profile = "within-1" if not f["tier1"] else "psnr-48" if scene in SAMPLED_LIGHT else "xbackend-3d"
    row = {"scene": scene, "frame": n, "profile": profile} | ({} if colours else {"colours": "left out"})
    if f["tier1"] != g["tier1"]:
        return {**row, "pass": False, "why": f"the hosts class it differently: the 3D pass ran on Metal {f['tier1']}, "
                                             f"on Vulkan {g['tier1']}"}
    rgba, ent = mine
    cand = here / g["file"]
    cand_ent = cand.with_suffix(".entity")
    full = int(size.split("x")[0]) * int(size.split("x")[1]) * 4
    if len(rgba) != full or (ent is not None and len(ent) != full):
        return {**row, "pass": False, "why": f"the mini's buffers are not {size} at 4 bytes a pixel"}
    if not colours:
        rgba = cand.read_bytes()
    if rgba == cand.read_bytes() and (ent is None or ent == cand_ent.read_bytes()):
        return {**row, "pass": True, "identical": colours, "isolated": [], "excepted": 0, "beyond_1": 0.0, "max_code": 0,
                "entity_fraction": 0.0 if ent is not None else None}
    ref = work / f"{n:06d}.rgba"
    ref.write_bytes(rgba)
    cmd = [str(COMPARE), "image", str(ref), str(cand), "--size", size, "--profile", profile]
    if ent is not None:
        ref_ent = work / f"{n:06d}.entity"
        ref_ent.write_bytes(ent)
        cmd += ["--entity", str(ref_ent), str(cand_ent)]
    try:
        p = subprocess.run(cmd, capture_output=True, text=True)
    finally:
        for x in (ref, work / f"{n:06d}.entity"):
            x.unlink(missing_ok=True)
    try:
        report = json.loads(p.stdout)
        row.update(figures(report))
    except (ValueError, KeyError, TypeError):
        return {**row, "pass": False, "why": f"pld-compare exited {p.returncode}: {(p.stdout + p.stderr)[-1500:]}"}
    # Every pixel the profile excepted, in the row itself (never dropped with the per-frame files: the first clause
    # bounds them), so a pixel that recurs at one place from frame to frame is visible in the one report.
    iso = report.get("isolated_pixels", [])
    w, h = report["size"]
    row["excepted"] = len(iso)
    if len(iso) <= max(LISTED_FLOOR, 1e-4 * w * h):  # the first clause's bound: every frame that can pass lists all
        row["isolated"] = [[q["at"][0], q["at"][1], q["code"]] for q in iso]
    else:  # a frame that fails the first clause anyway: its count only, so a broad failure keeps the summary small
        row["isolated"] = None
        row["isolated_over_bound"] = True
    ids = profile != "psnr-48" or (row["entity_fraction"] is not None and row["entity_fraction"] <= SAME_IDS)
    if p.returncode == 0 and ids:
        if row["excepted"] and keep_report(p.stdout):  # what the profile let through is kept for a reader
            (out / f"{scene}-{n:06d}.json").write_text(p.stdout)
            row["report"] = f"{scene}-{n:06d}.json"
        return {**row, "pass": True}
    if keep_report(p.stdout):
        (out / f"{scene}-{n:06d}.json").write_text(p.stdout)
        row["report"] = f"{scene}-{n:06d}.json"
    failed = [c for c in report.get("checks", []) if not c.get("pass")]
    whys = [f"{c.get('check')}: {c.get('value')}" for c in failed]
    if not ids:
        whys.append(f"entity fraction differing <= {SAME_IDS}: {row['entity_fraction']}")
    return {**row, "pass": False, "why": "; ".join(whys) or f"pld-compare exited {p.returncode}"}


def carried_bytes(mac_scene: Path) -> int | None:
    """The bytes the mini carried for a scene (its every-frame set), or None where it carried none."""
    files = [mac_scene / "xbackend" / n for n in ("frames.json", "frames.bin")]
    return sum(f.stat().st_size for f in files if f.is_file()) if any(f.is_file() for f in files) else None


def check_scene(scene: str, mac: Path, env: dict[str, str], rt: Path, out: Path, workers: int) -> list[dict]:
    """The rows of one supported scene: one failing row when an artifact or a manifest is wrong (a carrier that is
    missing or incomplete included: nothing of the scene is compared), else one row per frame (and a failing row
    where a payload stops decoding, after which nothing more of the scene is compared)."""
    fail = lambda why: [{"scene": scene, "pass": False, "why": why}]  # noqa: E731
    ms = mac / scene
    try:
        count = frame_count(ms)
        reference = json.loads((ms / "xbackend" / "frames.json").read_text())
        sized = sized_of(ms)
        carried = (ms / "xbackend" / "frames.bin").stat().st_size
        problems = manifest_problems(reference, count, carried)
    except (OSError, KeyError, ValueError, TypeError, AttributeError) as e:
        return fail(f"the mini's artifacts for this supported scene: {type(e).__name__}: {e}")
    if problems:
        return fail("the mini's manifest: " + "; ".join(problems))
    here = rt / scene
    try:
        try:
            candidate = replay_check.render_every(ms / "run" / "scene.pldn", count, sized, env, here)
        except (RuntimeError, OSError, KeyError, ValueError, TypeError) as e:
            return fail(f"this host's render: {e}")
        if not str(candidate.get("device", "")).startswith("vulkan "):
            return fail(f"this host rendered on {candidate.get('device')!r}, not Vulkan")
        if (candidate.get("width"), candidate.get("height")) != (reference["width"], reference["height"]):
            return fail(f"this host's frames are {candidate.get('width')}x{candidate.get('height')}, the mini's "
                        f"{reference['width']}x{reference['height']}")
        size = f"{reference['width']}x{reference['height']}"
        colours = reference.get("undrawn", []) == candidate.get("undrawn", [])
        work = rt / f"{scene}.ref"
        work.mkdir()
        rows: list[dict] = []
        gate = threading.BoundedSemaphore(2 * workers)  # decoded frames waiting: memory, not the frame count

        def job(f, g, mine):
            try:
                return compare(scene, f, g, mine, here, work, size, out, colours)
            finally:
                gate.release()

        futures = []
        with ThreadPoolExecutor(max_workers=workers) as pool:
            try:
                for (f, rgba, ent), g in zip(replay_check.unpack_frames(ms / "xbackend", reference), candidate["frames"]):
                    gate.acquire()
                    futures.append(pool.submit(job, f, g, (rgba, ent)))
            except (replay_check.PayloadError, OSError) as e:
                rows.append({"scene": scene, "pass": False, "why": f"the mini's frames: {e}; the frames after it are "
                                                                   "not compared"})
            rows = [x.result() for x in futures] + rows
        return rows
    finally:
        shutil.rmtree(here, ignore_errors=True)
        shutil.rmtree(rt / f"{scene}.ref", ignore_errors=True)


def fmt(v, spec: str) -> str:
    return "-" if v is None else format(v, spec)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("mac", type=lambda p: Path(p).resolve())
    ap.add_argument("--out", required=True, type=lambda p: Path(p).resolve())
    ap.add_argument("--workers", type=int, default=os.cpu_count() or 4, help="pld-compare runs at once")
    a = ap.parse_args()
    mac, out = a.mac, a.out
    out.mkdir(parents=True, exist_ok=True)
    scenes = [replay_check.scene_name(s) for s, _ in replay_check.supported()]
    results = []
    with tempfile.TemporaryDirectory(prefix="pldxb-", dir="/tmp") as rt:
        runtime = Path(rt) / "rt"
        runtime.mkdir(mode=0o700)
        env = replay_check.validation_env()
        env.update(PALLADION_RUNTIME_DIR=str(runtime), PALLADION_CACHE_DIR=str(Path(rt) / "cache"))
        try:
            for scene in scenes:
                results += check_scene(scene, mac, env, Path(rt), out, max(1, a.workers))
        finally:
            replay_check.daemon(env, "stop")
    ok = bool(scenes) and all(r["pass"] for r in results)
    summary = []
    for scene in scenes:
        rows = [r for r in results if r["scene"] == scene]
        framed = [r for r in rows if "frame" in r]
        summary.append({"scene": scene, "carried_bytes": carried_bytes(mac / scene), "frames": len(framed),
                        "colours_left_out": sum("colours" in r for r in framed), "pass": sum(r["pass"] for r in framed), "identical": sum(bool(r.get("identical")) for r in framed),
                        "fail": sum(not r["pass"] for r in rows), "excepted": sum(r.get("excepted", 0) for r in framed)})
    (out / "examples-xbackend.json").write_text(json.dumps({"scenes": summary, "rows": results}, indent=1) + "\n")
    for s in summary:
        print(f"examples-xbackend: {s['scene']}: {s['frames']} frames compared, {s['pass']} pass ({s['identical']} "
              f"identical), {s['fail']} fail; {s['excepted']} isolated pixels beyond 8 codes excepted; carried {s['carried_bytes'] if s['carried_bytes'] is not None else 'nothing'}"
              f"{' bytes' if s['carried_bytes'] is not None else ''}")
    for s in summary:
        if n := s["colours_left_out"]:
            print(f"examples-xbackend: {s['scene']}: the colours of {n} frames left out: one of the hosts does not draw the scene's "
                  "shadows (LAMP_SHADOWS_NOT_DRAWN)")
    failing = [r for r in results if not r["pass"]]
    if failing:
        print(f"examples-xbackend: FAIL: {len(failing)} rows")
        print(f"{'scene':<20} {'frame':>6} {'profile':<12} {'beyond 1':>10} {'max code':>8} {'entity':>10}  why")
        for r in failing:
            print(f"{r['scene']:<20} {r.get('frame', '-'):>6} {r.get('profile', '-'):<12} "
                  f"{fmt(r.get('beyond_1'), '.6g'):>10} {fmt(r.get('max_code'), 'd'):>8} "
                  f"{fmt(r.get('entity_fraction'), '.6g'):>10}  {r.get('why', '')[:300]}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
