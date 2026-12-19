"""Scenes whose number of Scene.play calls differs between the 30 fps copies run (cp.jsonl) and the own-fps rerun
(cpf.jsonl) (M1 for V10 and V5, C3, 2026-12-17): copies facts recorder, CE-side; no SDK head. For each, its own fps, both
counts, its plays over a carrier at each rate, and every line in the video's sources that reads the scene clock
(`renderer.time` or `self.time`), which is where a scene can branch on time that CE advances one frame at a time.

    python3 -I plays_by_rate.py cp.jsonl cpf.jsonl fps793.jsonl REF_DIR OUT.md"""
import json
import os
import re
import sys

OLD, OWN, FPS, REF, OUT = sys.argv[1:6]
CLOCK = re.compile(r"\brenderer\.time\b|\bself\.time\b")


def recs(path):
    out, buf = {}, None
    for line in open(path):
        if '"t": "copies"' not in line and '"t": "unit"' not in line:
            continue
        d = json.loads(line)
        if d["t"] == "copies":
            buf = d
            continue
        if buf is not None:
            out["|".join((d["video"], d["unit"], d["only"][0]))] = (buf["plays"], buf["plays_with_carrier"])
        buf = None
    return out


a, b = recs(OLD), recs(OWN)
fps = {json.loads(x)["scene"]: json.loads(x)["fps"] for x in open(FPS)}
diff = sorted(k for k in a if a[k][0] != b.get(k, (None,))[0])
L = ["# Plays per scene at 30 fps and at own fps (copies facts recorder, CE-side; no SDK head)", "",
     f"Scenes in both runs: {len(a)} | {len(b)}. Plays: {sum(v[0] for v in a.values()):,} at 30 fps, "
     f"{sum(v[0] for v in b.values()):,} at own fps. Scenes whose play count differs: {len(diff)}; their plays over a "
     f"carrier: {sum(a[k][1] for k in diff)} at 30 fps, {sum(b[k][1] for k in diff)} at own fps.", "",
     "| scene | own fps | plays at 30 fps | plays at own fps | clock reads in the video's sources |", "|---|---|---|---|---|"]
no_read = []
for k in diff:
    video = k.split("|")[0]
    src = os.path.join(REF, video, "source")
    hits = []
    for root, _, names in os.walk(src):
        for n in sorted(names):
            if n.endswith(".py"):
                p = os.path.join(root, n)
                for i, line in enumerate(open(p, errors="replace"), 1):
                    if CLOCK.search(line):
                        hits.append(f"{os.path.relpath(p, src)}:{i}")
    if not hits:
        no_read.append(k)
    shown = ", ".join(hits[:4]) + (f" (+{len(hits) - 4})" if len(hits) > 4 else "") if hits else "none"
    cell = k.replace("|", "\\|")  # a table cell's pipes are escaped, code span or not
    L.append(f"| `{cell}` | {fps.get(k)} | {a[k][0]} | {b[k][0]} | {shown} |")
L += ["", f"Differing scenes with no clock read in their video's sources: {len(no_read)}" + (
    ": " + ", ".join(f"`{k}`" for k in no_read) if no_read else ".")]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
