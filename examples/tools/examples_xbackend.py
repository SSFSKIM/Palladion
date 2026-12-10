"""K9's member of `xbackend` (C1 FD15): the example scenes' frames on Metal (the mini) against
the same frames of the same package on Vulkan (this host, the L4, in the `cross` role).

`replay` on the mini leaves, per scene of examples/SUPPORTED, the package it built and the
render it kept (DIR/<scene>/run/: scene.pldn, frames.json, report.json naming its preset and
size) and four frames rendered from it with no cache, chosen to cover each class of frame
(2D-only, Tier-1 content) among 32 probes, as DIR/<scene>/xbackend/<frame>.png with frames.json
(the frame count, each probe's class, the device, and per frame whether it ran the 3D pass and,
for one that did, its entity buffer <frame>.entity). This script takes the scenes from
examples/SUPPORTED, not from the artifacts, so a scene with none fails; derives the frames from
the kept render's frame count and the choice rule, so a manifest that lists other or fewer
frames fails; requires the reference from Metal; renders the same package here the same way
(`replay_check`'s `xbackend_frames`), requiring Vulkan, the same probe classes and the same
frames; and compares each pair, by frame id, with K4's pld-compare under FD15's profile for it:
`within-1` (every pixel within one code) for a 2D-only frame, `xbackend-3d` (which includes the
entity measure) for a frame with Tier-1 content. Both sides render one package because the
package is what crosses hosts (root I3): a package built on each host would compare the
builders' maths libraries as well as the backends. A frame whose 3D flags differ, or with
Tier-1 content and no entity buffer on one side, fails.

    python3 examples/tools/examples_xbackend.py MAC_DIR --out DIR   # exit 0 when every pair passes
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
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
    """The frame count of the render the mini kept, from which the frames compared are derived."""
    return len(json.loads((mac_scene / "run" / "frames.json").read_text())["frames"])


def manifest_problems(m: dict, count: int, backend: str) -> list[str]:
    """What is wrong with one host's xbackend manifest for a scene of `count` frames: its count,
    its probes (exactly the probe frames, each once), its frames (exactly xbackend_choice of its
    own probes, each once) and its device's backend."""
    out = []
    if m.get("count") != count:
        out.append(f"count {m.get('count')}, the kept render has {count}")
    probes = [p["frame"] for p in m.get("probes", [])]
    if probes != replay_check.xbackend_probes(count):
        out.append(f"probes {probes} are not the probe frames of {count}")
        return out
    classes = {p["frame"]: p["tier1"] for p in m["probes"]}
    if not all(isinstance(t, bool) for t in classes.values()):
        out.append("a probe's class is not true or false")
        return out
    want = replay_check.xbackend_choice(count, classes)
    got = [f["frame"] for f in m.get("frames", [])]
    if got != want:
        out.append(f"frames {got}, the rule asks for {want}")
    # Each compared artifact is named by its validated id, and its class is its probe's.
    for f in m.get("frames", []):
        n = f["frame"]
        if f.get("file") != f"{n:06d}.png":
            out.append(f"frame {n} names {f.get('file')!r}")
        if f.get("tier1") is not classes.get(n):
            out.append(f"frame {n}'s class is not its probe's")
        if f.get("entity") != (f"{n:06d}.entity" if classes.get(n) else None):
            out.append(f"frame {n} names entity {f.get('entity')!r}")
    if not str(m.get("device", "")).startswith(backend + " "):
        out.append(f"rendered on {m.get('device')!r}, not {backend}")
    return out


def compare(scene: str, f: dict, g: dict, mac: Path, here: Path, out: Path) -> dict:
    profile = "xbackend-3d" if f["tier1"] else "within-1"
    row = {"scene": scene, "frame": f["frame"], "profile": profile}
    if f["tier1"] != g["tier1"]:
        return {**row, "pass": False, "why": "one host ran the 3D pass and the other did not"}
    report = out / f"{scene}-{f['frame']:06d}.json"
    cmd = [str(COMPARE), "image", str(mac / f["file"]), str(here / g["file"]), "--profile", profile,
           "--json", str(report)]
    if f["tier1"]:
        if not (f.get("entity") and g.get("entity")):
            return {**row, "pass": False, "why": "a frame with Tier-1 content left no entity buffer on one host"}
        cmd += ["--entity", str(mac / f["entity"]), str(here / g["entity"])]
    p = subprocess.run(cmd, capture_output=True, text=True)
    passed = p.returncode == 0
    return {**row, "pass": passed, "report": report.name, **({} if passed else {"why": (p.stdout + p.stderr)[-1500:]})}


def check_scene(scene: str, mac: Path, env: dict[str, str], rt: Path, out: Path) -> list[dict]:
    """The rows of one supported scene: one failing row when an artifact or a manifest is wrong,
    else one row per compared frame."""
    fail = lambda why: [{"scene": scene, "pass": False, "why": why}]  # noqa: E731
    ms = mac / scene
    try:
        count = frame_count(ms)
        reference = json.loads((ms / "xbackend" / "frames.json").read_text())
        sized = sized_of(ms)
        problems = manifest_problems(reference, count, "metal")
    except (OSError, KeyError, ValueError, TypeError) as e:
        return fail(f"the mini's artifacts for this supported scene: {type(e).__name__}: {e}")
    if problems:
        return fail("the mini's manifest: " + "; ".join(problems))
    here = rt / scene
    result: dict = {"failures": []}
    replay_check.xbackend_frames(ms / "run" / "scene.pldn", count, sized, env, here, result)
    if result["failures"]:
        return fail("; ".join(result["failures"]))
    try:
        candidate = json.loads((here / "frames.json").read_text())
        problems = manifest_problems(candidate, count, "vulkan")
    except (OSError, KeyError, ValueError, TypeError) as e:
        return fail(f"this host's manifest: {type(e).__name__}: {e}")
    if problems:
        return fail("this host's manifest: " + "; ".join(problems))
    # The same frames, by id: both lists are xbackend_choice of their own probes, so a difference
    # in which probes ran the 3D pass shows here.
    if [p["tier1"] for p in reference["probes"]] != [p["tier1"] for p in candidate["probes"]]:
        differ = [p["frame"] for p, q in zip(reference["probes"], candidate["probes"]) if p["tier1"] != q["tier1"]]
        return fail(f"the hosts disagree on which probe frames ran the 3D pass: {differ}")
    theirs = {g["frame"]: g for g in candidate["frames"]}
    return [compare(scene, f, theirs[f["frame"]], ms / "xbackend", here, out) for f in reference["frames"]]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("mac", type=lambda p: Path(p).resolve())
    ap.add_argument("--out", required=True, type=lambda p: Path(p).resolve())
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
                results += check_scene(scene, mac, env, Path(rt), out)
        finally:
            replay_check.daemon(env, "stop")
    ok = bool(scenes) and all(r["pass"] for r in results)
    (out / "examples-xbackend.json").write_text(json.dumps(results, indent=2) + "\n")
    for r in results:
        print(f"examples-xbackend: {r['scene']} {r.get('frame', '')} {r.get('profile', '')}: "
              f"{'pass' if r['pass'] else 'FAIL ' + r.get('why', '')}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
