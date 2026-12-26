"""shot5_repaint.py <kept passes> <out> [variant] [frames, comma]: the painting again from kept passes, without Blender (KEEP=1 ./s5look.sh kept them)"""
import sys, os, numpy as np, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import shot5_paint as PT, re, ast
src = open(os.path.join(PT.HERE, "shot5.py")).read(); V = eval(src[src.index("VARIANTS = ") + 11:src.index("\nRENDER")])
class Var:
    def __init__(s, n): s.spec = V[n]; s.off = set(s.spec.get("off", ()))
    def on(s, w): return w not in s.off
d, out, *r = sys.argv[1:]; v = Var(r[0] if r else "target"); os.makedirs(out, exist_ok=True); fs = r[1].split(",") if len(r) > 1 else [x[:4] for x in sorted(os.listdir(d)) if x[0].isdigit()]; ln = dict(np.load(d + "/lines.npz")); m = dict(np.load(d + "/marks.npz"))
for f in fs:
    q = np.load(f"{d}/{int(f):04d}.npz"); g = {k[2:]: q[k] for k in q if k[:2] == "g_"}; p = {k[2:]: q[k] for k in q if k[:2] == "r_"}; H, W = g["ao"].shape; t = time.time(); PT.save(f"{out}/{int(f):04d}.exr", PT.paint(v, int(f), g, q["cam"], p, q["cam2"], m, q["ship"], ln, (int(os.environ.get("OW", W)), int(os.environ.get("OH", H))))); print(f, round(time.time() - t, 1), flush=True)
