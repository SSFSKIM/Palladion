"""The census's engine reading (C3 AD17 stage A): for each pair `plugin.py` saved, both wires
built, and what each draws at each model step's frame (the root's drawing children whose
`visible` holds, by z_index then node order); the steps where the two differ, with the
model's verdict there. A step is read at its interval's edge, so a play's end and the next
play's start share a frame and are read as one. Usage: read.py PLD_IR DIR OUT.json"""
import json, subprocess, sys, tempfile
from pathlib import Path
exe, d = sys.argv[1], Path(sys.argv[2])
tmp = Path(tempfile.mkdtemp())
NONDRAW = {"Tracker", "Camera", "Light", "Scene"}  # nodes that draw nothing of their own

def build(wire: Path, out: Path):
    r = subprocess.run([exe, "build", str(wire), "-o", str(out)], capture_output=True, text=True)
    return r.returncode == 0, r.stderr[-300:]

def frames(pkg: Path):
    ev = subprocess.run([exe, "evaluate", str(pkg)], capture_output=True, text=True)
    dump = json.loads(subprocess.run([exe, "dump", str(pkg)], capture_output=True, text=True, check=True).stdout)
    nodes = dump["composition"]["nodes"]
    out = []
    for line in ev.stdout.splitlines():
        fr = json.loads(line)["nodes"]
        top = [n for n in nodes if n["parent"] == 0 and fr[str(n["id"])]["visible"]
               and n.get("type_name") not in NONDRAW]
        top.sort(key=lambda n: float.fromhex(fr[str(n["id"])]["properties"]["z_index"][0]))
        out.append([n.get("key") or f"{n.get('type_name', '')}#{n['id'] % 10000}" for n in top])
    return out, dump

res = {}
for meta in sorted(d.glob("*.json")):
    h = meta.stem
    if h == "counts":
        continue
    m = json.loads(meta.read_text())
    row = res[h] = {"test": m["test"], "native": m.get("native"), "diffs": [], "steps": [],
                    "authored_z": m.get("authored_z", {})}
    ok1, e1 = build(d / f"{h}.tree.wire", tmp / "t.pldn")
    ok2, e2 = build(d / f"{h}.model.wire", tmp / "m.pldn")
    if not ok1 or not ok2:
        row["build"] = {"tree": ok1 or e1, "model": ok2 or e2}
        continue
    ft, dump = frames(tmp / "t.pldn")
    fm, _ = frames(tmp / "m.pldn")
    solved = dump["baked"]["solved"]
    last = min(len(ft), len(fm)) - 1
    for k, s in enumerate(m["steps"]):
        if s["iv"] is None or last < 0:
            continue
        sp = solved[s["iv"]]
        f = min(sp["start"] if s["edge"] == "start" else sp["end"], last)
        row["steps"].append({"step": k, "frame": f, "drawn": s["drawn"]})  # every step's verdict, on its frame
        a, b = ft[f], fm[f]
        if a == b:
            continue
        kind = "order" if sorted(map(str, a)) == sorted(map(str, b)) else "presence"
        row["diffs"].append({"step": k, "kind_step": s["kind"], "classes": s["classes"], "frame": f, "kind": kind,
                             "tree": a, "model": b, "model_drawn": s["drawn"], "model_next": fm[min(f + 1, last)]})
    # also frames anywhere (not only at steps) where they differ
    row["frames_differ"] = sum(1 for x, y in zip(ft, fm) if x != y)
    row["frames"] = last + 1
Path(sys.argv[3]).write_text(json.dumps(res, indent=1))
print(len(res), "pairs;", sum(1 for r in res.values() if r["diffs"]), "with step differences;",
      sum(1 for r in res.values() if "build" in r), "not built")
