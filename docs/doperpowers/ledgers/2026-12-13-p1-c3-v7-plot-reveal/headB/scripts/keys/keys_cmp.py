"""SUPPORTED keys (C3 V7 head B, thirtieth landing): per scene, `pld-ir keys` and `pld-scene keys` at 1 and 8 shutter
steps over the package's frames, each package read by the tools of the tree named for it; then the comparison of two
labels, frame line by frame line, on every field except the one that names the frame key (pld-ir's `frame_key`,
pld-scene's third column, ir::frame_key over the snapshot's section hashes), which is counted on its own beside.
    keys_cmp.py run <out> <label>=<tree> ...        writes <out>/keys/<label>_<scene>_<tool>_s<steps>.txt
    keys_cmp.py compare <out> <left> <right>"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

SCENES = ["foundation_seams", "expr_surface", "vertex_form", "circle_area", "camera_pixels"]
TOOLS = {"pld-ir": "build/release/cpp/ir/pld-ir", "pld-scene": "build/release/bin/pld-scene"}
STEPS = (1, 8)
mode, out = sys.argv[1], Path(sys.argv[2]).resolve()
(out / "keys").mkdir(exist_ok=True)


def path(label, scene, tool, steps):
    return out / "keys" / f"{label}_{scene}_{tool}_s{steps}.txt"


if mode == "run":
    jobs = []
    for spec in sys.argv[3:]:
        label, tree = spec.split("=", 1)
        for scene in SCENES:
            n = json.loads((out / f"{label}_{scene}.json").read_text()).get("frames")
            rng = ["--frames", f"0:{n}"] if n else []
            for tool, rel in TOOLS.items():
                for s in STEPS:
                    cmd = ["nice", "-n", "10", str(Path(tree) / rel), "keys", str(out / f"{label}_{scene}.pldn"),
                           "--steps", str(s), *rng]
                    jobs.append((cmd, path(label, scene, tool, s)))

    def one(job):
        cmd, dest = job
        with open(dest, "w") as f:
            r = subprocess.run(cmd, stdout=f, stderr=subprocess.PIPE, text=True, env=dict(os.environ, PALLADION_SELF_CHECK="0"))
        return dest.name, r.returncode, r.stderr[-500:]

    bad = 0
    with ThreadPoolExecutor(8) as ex:
        for name, rc, err in ex.map(one, jobs):
            print(f"{name}: exit {rc}" + (f" {err}" if rc else ""), flush=True)
            bad += rc != 0
    sys.exit(1 if bad else 0)

left, right = sys.argv[3], sys.argv[4]
total = 0
for scene in SCENES:
    for tool in TOOLS:
        for s in STEPS:
            rows = {}
            for label in (left, right):
                lines = path(label, scene, tool, s).read_text().splitlines()
                if tool == "pld-ir":
                    parsed = [json.loads(x) for x in lines]
                    rows[label] = [({k: v for k, v in p.items() if k != "frame_key"}, p.get("frame_key")) for p in parsed]
                else:
                    parsed = [x.split() for x in lines]
                    rows[label] = [((p[0], p[1]), p[2] if len(p) > 2 else None) for p in parsed]
            a, b = rows[left], rows[right]
            differ = [i for i, (x, y) in enumerate(zip(a, b)) if x[0] != y[0]]
            keyd = [i for i, (x, y) in enumerate(zip(a, b)) if x[1] != y[1]]
            refused = sum(1 for r in a + b if "refused" in str(r[0]))
            n = len(differ) + abs(len(a) - len(b))
            total += n
            row = {"scene": scene, "tool": tool, "steps": s, "lines": {left: len(a), right: len(b)},
                   "compared": min(len(a), len(b)), "differing": n, "frame_key_differing": len(keyd),
                   "refused_lines": refused}
            if differ:
                row["first_differing_frames"] = [a[i][0].get("frame") if tool == "pld-ir" else a[i][0][0]
                                                 for i in differ[:8]]
            print(json.dumps(row), flush=True)
print(json.dumps({"left": left, "right": right, "fields_compared": {"pld-ir": ["frame", "view", "tier1", "overlay",
                  "snapshot"], "pld-scene": ["frame", "sections_digest"]}, "differing_lines": total}))
sys.exit(1 if total else 0)
