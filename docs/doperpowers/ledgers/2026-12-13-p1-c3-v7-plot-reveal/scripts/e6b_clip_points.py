import json, struct, subprocess, sys
PLD, D = sys.argv[1], sys.argv[2]
def num(v): return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] if isinstance(v, str) else float(v)
def draw(pkg, frame):
    s = json.loads(subprocess.run([PLD, "snapshot", pkg, "--frame", str(frame)], check=True, capture_output=True, text=True).stdout)
    g = s["overlay"]["steps"][0]["draws"][0]["geometry"]["value"]
    pts = [(num(q["x"]), num(q["y"])) for q in g["points"]]
    return len(pts), sum(1 for v in g["verbs"] if v == 0), max(abs(y) for _, y in pts), pts
def raw(pkg, frame):
    d = json.loads(subprocess.run([PLD, "evaluate", pkg, "--frames", f"{frame}:{frame+1}"], check=True, capture_output=True, text=True).stdout.splitlines()[0])
    (g,) = [n["geometry"] for n in d["nodes"].values() if n["geometry"].get("kind") == "Path"]
    ys = [abs(float.fromhex(v)) for v in g["points"][1::2]]
    return len(ys), max(ys)
for name, frames in (("tan_breaks", (57, 58, 59, 60, 62, 120, 182, 183, 240)), ("inv_break", (119, 120, 121, 124, 240))):
    for j in frames:
        tn, tr, ty, tp = draw(f"{D}/{name}_reveal.pldn", j)
        en, er, ey, ep = draw(f"{D}/{name}_e{j}.pldn", 0)
        rn, ry = raw(f"{D}/{name}_e{j}.pldn", 0)
        # on-screen part: points with |y| <= 4.5; compare the two drawn point sets there by nearest distance
        import math
        on_t = [p for p in tp if abs(p[1]) <= 4.5]; on_e = [p for p in ep if abs(p[1]) <= 4.5]
        print(f"{name} frame {j}: trunk draws {tn} points in {tr} runs, largest |y| {ty:g} | cut-then-clip draws {en} points in {er} runs, largest |y| {ey:g} "
              f"(the cut before the clip: {rn} points, largest |y| {ry:.4g}) | on-screen vertices: trunk {len(on_t)}, cut {len(on_e)}")
