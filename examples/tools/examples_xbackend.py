"""K9's member of `xbackend` (C1 FD15): the example scenes' frames on Metal (the mini) against
the same frames of the same package on Vulkan (this host, the L4, in the `cross` role).

`replay` on the mini leaves, per scene of examples/SUPPORTED, the package it built
(DIR/<scene>/run/scene.pldn, with report.json naming its preset and size) and four frames
rendered from it with no cache, as DIR/<scene>/xbackend/<frame>.png with frames.json saying
whether each ran the 3D pass and, for one that did, its entity buffer <frame>.entity. This
script renders those frames of that same package here, the same way (`replay_check`'s
`xbackend_frames`), and compares each pair with K4's pld-compare under FD15's profile for it:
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


def render_here(mac_scene: Path, frames: list[int], env: dict[str, str], out: Path) -> list[str]:
    """Renders the mini's listed frames of the mini's package on this host into `out`, as replay
    did there; returns the failures."""
    report = json.loads((mac_scene / "run" / "report.json").read_text())
    size = report.get("size") or [0, 0]
    sized = ["--preset", report["preset"]] + (["--size", f"{size[0]}x{size[1]}"] if size[0] else [])
    result: dict = {"failures": []}
    replay_check.xbackend_frames(mac_scene / "run" / "scene.pldn", frames, sized, env, out, result)
    return result["failures"]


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


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("mac")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    mac, out = Path(a.mac), Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    scenes = sorted(d.parent.name for d in mac.glob("*/xbackend"))
    results, ok = [], bool(scenes)
    if not scenes:
        print("examples-xbackend: the mini's replay left no xbackend frames")
    with tempfile.TemporaryDirectory(prefix="pldxb-", dir="/tmp") as rt:
        runtime = Path(rt) / "rt"
        runtime.mkdir(mode=0o700)
        env = replay_check.validation_env()
        env.update(PALLADION_RUNTIME_DIR=str(runtime), PALLADION_CACHE_DIR=str(Path(rt) / "cache"))
        try:
            for scene in scenes:
                here = Path(rt) / scene
                try:
                    listed = json.loads((mac / scene / "xbackend" / "frames.json").read_text())["frames"]
                    failures = render_here(mac / scene, [f["frame"] for f in listed], env, here)
                except (OSError, KeyError, ValueError) as e:  # the mini's replay left this scene incomplete
                    failures = [f"the mini's artifacts: {type(e).__name__}: {e}"]
                if failures:
                    results.append({"scene": scene, "pass": False, "why": "; ".join(failures)})
                    ok = False
                    continue
                mine = json.loads((here / "frames.json").read_text())["frames"]
                for f, g in zip(listed, mine):
                    r = compare(scene, f, g, mac / scene / "xbackend", here, out)
                    ok = ok and r["pass"]
                    results.append(r)
        finally:
            replay_check.daemon(env, "stop")
    (out / "examples-xbackend.json").write_text(json.dumps(results, indent=2) + "\n")
    for r in results:
        print(f"examples-xbackend: {r['scene']} {r.get('frame', '')} {r.get('profile', '')}: "
              f"{'pass' if r['pass'] else 'FAIL ' + r.get('why', '')}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
