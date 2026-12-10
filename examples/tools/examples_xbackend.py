"""K9's member of `xbackend` (C1 FD15): every frame of every example scene on Metal (the mini)
against the same frame of the same package on Vulkan (this host, the L4, in the `cross` role).

`replay` on the mini leaves, per scene of examples/SUPPORTED, the package it built and the
render it kept (DIR/<scene>/run/: scene.pldn, frames.json, report.json naming its preset and
size) and every frame of that package rendered once more with no cache, no reuse and entity ids,
carried compressed as DIR/<scene>/xbackend/frames.json and frames.bin
(replay_check.pack_frames: per frame its class, whether it ran the 3D pass, from the render
manifest's `tier1`, and its colour and, for a frame with Tier-1 content, its entity ids, each a
delta from the buffer before it of its kind, zlib-compressed, with the raw buffer's SHA-256).

This script takes the scenes from examples/SUPPORTED, not from the artifacts, so a scene with
none fails; requires the mini's set to hold exactly the kept render's frames, in order, rendered
on Metal; renders the same package here the same way (replay_check.render_every), requiring
Vulkan, the same frame count and size, and a class on every frame (a daemon that writes none is
refused, never guessed at); and compares every frame, by id, with K4's pld-compare under FD15's
profile for it: `within-1` (every pixel within one code) for a 2D-only frame, `xbackend-3d`
(which includes the entity measure) for a frame with Tier-1 content. A frame the two hosts class
differently fails uncompared. A pair whose colour (and, for a Tier-1 frame, entity) bytes are
identical passes every profile, so it is recorded as identical without running pld-compare.
Both sides render one package because the package is what crosses hosts (root I3): a package
built on each host would compare the builders' maths libraries as well as the backends.

`xbackend-3d` excepts a silhouette tie from "none beyond 8 codes" (pld-compare names every pixel
it excepts or refuses). Where examples/<scene>/xbackend_expected.json lists pixels, the member
holds each frame's refused pixels to that list exactly: a refused pixel not listed fails, and so
does a listed pixel that is no longer refused, so the change that cures one empties the list in
its own pull request.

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


def sized_of(mac_scene: Path) -> list[str]:
    report = json.loads((mac_scene / "run" / "report.json").read_text())
    size = report.get("size") or [0, 0]
    return ["--preset", report["preset"]] + (["--size", f"{size[0]}x{size[1]}"] if size[0] else [])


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
            if start != at:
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


TIE_CHECK = "none beyond 8 codes except silhouette ties"  # pld-compare's xbackend-3d check of that clause
EXPECTED = "xbackend_expected.json"  # beside a scene: the pixels the clause is expected to refuse there


def expected_of(scene: str) -> dict[int, set[tuple[int, int]]]:
    """The pixels examples/<scene>/xbackend_expected.json lists, by frame; none when the scene has no list. Raises
    ValueError for a list that is not well formed."""
    p = replay_check.ROOT / "examples" / scene / EXPECTED
    if not p.is_file():
        return {}
    out: dict[int, set[tuple[int, int]]] = {}
    for e in json.loads(p.read_text())["pixels"]:
        if not all(isinstance(e.get(k), int) and not isinstance(e.get(k), bool) for k in ("frame", "x", "y")):
            raise ValueError(f"{p.name}: an entry without integer frame, x and y: {e}")
        out.setdefault(e["frame"], set()).add((e["x"], e["y"]))
    return out


def judge(report: dict, listed: set[tuple[int, int]]) -> tuple[bool, str]:
    """pld-compare's report of a frame held to the scene's list: every check passes, except that the silhouette-tie
    check may fail on exactly the listed pixels; a refused pixel not listed, or a listed pixel not refused, fails."""
    failed = [c for c in report.get("checks", []) if not c.get("pass")]
    refused = {tuple(x["at"]) for x in report.get("silhouette_ties", {}).get("refused", [])}
    why = [f"{c.get('check')}: {c.get('value')}" for c in failed if c.get("check") != TIE_CHECK]
    if refused - listed:
        why.append(f"refused and not listed in {EXPECTED}: {sorted(refused - listed)}")
    if listed - refused:
        why.append(f"listed in {EXPECTED} and no longer refused (empty the list): {sorted(listed - refused)}")
    return not why, "; ".join(why)


def compare(scene: str, f: dict, g: dict, mine: tuple[bytes, bytes | None], here: Path, work: Path, size: str,
            out: Path, listed: set[tuple[int, int]] = frozenset()) -> dict:
    """One frame: the mini's buffers (`mine`) against this host's render of it (`g`, from render_every's manifest,
    files under `here`), under the profile of its class."""
    n = f["frame"]
    profile = "xbackend-3d" if f["tier1"] else "within-1"
    row = {"scene": scene, "frame": n, "profile": profile}
    if f["tier1"] != g["tier1"]:
        return {**row, "pass": False, "why": f"the hosts class it differently: the 3D pass ran on Metal {f['tier1']}, "
                                             f"on Vulkan {g['tier1']}"}
    rgba, ent = mine
    cand = here / g["file"]
    cand_ent = cand.with_suffix(".entity")
    if rgba == cand.read_bytes() and (ent is None or ent == cand_ent.read_bytes()):
        same = {**row, "identical": True, "beyond_1": 0.0, "max_code": 0, "entity_fraction": 0.0 if ent is not None else None}
        if listed:
            return {**same, "pass": False, "why": f"listed in {EXPECTED} and no longer refused (empty the list): "
                                                  f"{sorted(listed)}"}
        return {**same, "pass": True}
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
    ties = report.get("silhouette_ties", {})
    row["excepted"] = len(ties.get("excepted", []))
    if p.returncode not in (0, 1):
        return {**row, "pass": False, "why": f"pld-compare exited {p.returncode}: {(p.stdout + p.stderr)[-1500:]}"}
    passed, why = judge(report, listed)
    if passed and (p.returncode == 0 or listed):
        if listed:
            row["expected_refused"] = sorted(listed)
        if row["excepted"] or listed:  # what the profile let through, or held to the list, is kept for a reader
            (out / f"{scene}-{n:06d}.json").write_text(p.stdout)
            row["report"] = f"{scene}-{n:06d}.json"
        return {**row, "pass": True}
    (out / f"{scene}-{n:06d}.json").write_text(p.stdout)
    return {**row, "pass": False, "report": f"{scene}-{n:06d}.json", "why": why or f"pld-compare exited {p.returncode}"}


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
    try:
        listed = expected_of(scene)
    except (OSError, KeyError, ValueError, TypeError) as e:
        return fail(f"examples/{scene}/{EXPECTED}: {type(e).__name__}: {e}")
    if beyond := sorted(n for n in listed if not 0 <= n < count):
        return fail(f"examples/{scene}/{EXPECTED} lists frames the scene does not have: {beyond}")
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
        work = rt / f"{scene}.ref"
        work.mkdir()
        rows: list[dict] = []
        gate = threading.BoundedSemaphore(2 * workers)  # decoded frames waiting: memory, not the frame count

        def job(f, g, mine):
            try:
                return compare(scene, f, g, mine, here, work, size, out, listed.get(f["frame"], frozenset()))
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
                        "pass": sum(r["pass"] for r in framed), "identical": sum(bool(r.get("identical")) for r in framed),
                        "fail": sum(not r["pass"] for r in rows), "excepted": sum(r.get("excepted", 0) for r in framed),
                        "expected_refused": sum(len(r.get("expected_refused", [])) for r in framed)})
    (out / "examples-xbackend.json").write_text(json.dumps({"scenes": summary, "rows": results}, indent=1) + "\n")
    for s in summary:
        print(f"examples-xbackend: {s['scene']}: {s['frames']} frames compared, {s['pass']} pass ({s['identical']} "
              f"identical), {s['fail']} fail; {s['excepted']} silhouette ties excepted, {s['expected_refused']} listed "
              f"pixels refused as expected; carried {s['carried_bytes'] if s['carried_bytes'] is not None else 'nothing'}"
              f"{' bytes' if s['carried_bytes'] is not None else ''}")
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
