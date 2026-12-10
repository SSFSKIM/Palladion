"""K9's member of `xbackend` (C1 FD15): the example scenes' frames on Metal (the mini) against
the same frames on Vulkan (the L4).

`replay` leaves, per scene of examples/SUPPORTED, four frames rendered with no cache by the frame
job, as DIR/<scene>/xbackend/<frame>.png with frames.json saying whether each ran the 3D pass,
and for a frame that did, its entity buffer as <frame>.entity. Each pair is compared by K4's
pld-compare under FD15's profile for it: `within-1` (every pixel within one code) for a 2D-only
frame, `xbackend-3d` (which includes the entity measure) for a frame with Tier-1 content. A frame
on one host only, whose 3D flags differ, or with Tier-1 content and no entity buffer, fails.

    python3 examples/tools/examples_xbackend.py MAC_DIR L4_DIR --out DIR   # exit 0 when every pair passes
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
COMPARE = ROOT / "build" / "release" / "bin" / "pld-compare"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("mac")
    ap.add_argument("l4")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    mac, l4, out = Path(a.mac), Path(a.l4), Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    scenes = sorted({d.parent.name for d in mac.glob("*/xbackend")} | {d.parent.name for d in l4.glob("*/xbackend")})
    results, ok = [], bool(scenes)
    if not scenes:
        print("examples-xbackend: no scene left xbackend frames on either host")
    for scene in scenes:
        try:
            m = json.loads((mac / scene / "xbackend" / "frames.json").read_text())["frames"]
            v = json.loads((l4 / scene / "xbackend" / "frames.json").read_text())["frames"]
        except FileNotFoundError as e:
            results.append({"scene": scene, "pass": False, "why": f"missing on one host: {e.filename}"})
            ok = False
            continue
        if [f["frame"] for f in m] != [f["frame"] for f in v]:
            results.append({"scene": scene, "pass": False, "why": "the hosts left different frames"})
            ok = False
            continue
        for f, g in zip(m, v):
            if f["tier1"] != g["tier1"]:
                results.append({"scene": scene, "frame": f["frame"], "pass": False,
                                "why": "one host ran the 3D pass and the other did not"})
                ok = False
                continue
            profile = "xbackend-3d" if f["tier1"] else "within-1"
            report = out / f"{scene}-{f['frame']:06d}.json"
            cmd = [str(COMPARE), "image", str(mac / scene / "xbackend" / f["file"]),
                   str(l4 / scene / "xbackend" / g["file"]), "--profile", profile, "--json", str(report)]
            if f["tier1"]:
                if not (f.get("entity") and g.get("entity")):
                    results.append({"scene": scene, "frame": f["frame"], "profile": profile, "pass": False,
                                    "why": "a frame with Tier-1 content left no entity buffer on one host"})
                    ok = False
                    continue
                cmd += ["--entity", str(mac / scene / "xbackend" / f["entity"]),
                        str(l4 / scene / "xbackend" / g["entity"])]
            p = subprocess.run(cmd, capture_output=True, text=True)
            passed = p.returncode == 0
            ok = ok and passed
            results.append({"scene": scene, "frame": f["frame"], "profile": profile, "pass": passed,
                            "report": report.name, **({} if passed else {"why": (p.stdout + p.stderr)[-1500:]})})
    (out / "examples-xbackend.json").write_text(json.dumps(results, indent=2) + "\n")
    for r in results:
        print(f"examples-xbackend: {r['scene']} {r.get('frame', '')} {r.get('profile', '')}: "
              f"{'pass' if r['pass'] else 'FAIL ' + r.get('why', '')}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
