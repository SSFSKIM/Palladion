"""SDK: the remedy as worded, built; drawn keys in paint order and a's stroke alpha per frame."""
import json, struct, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
import palladion.timeline as TL
from palladion.animation.add import Add
E = sys.argv[1]; tmp = Path(tempfile.mkdtemp(prefix="srrel"))
def f32(x): return struct.unpack(">f", bytes.fromhex(x[4:]))[0]
def frames(s, rng):
    (tmp / "s.wire").write_bytes(s.to_wire())
    subprocess.run([E, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")], check=True, capture_output=True)
    dump = json.loads(subprocess.run([E, "dump", str(tmp / "s.pldn")], capture_output=True, text=True).stdout)
    nodes = dump["composition"]["nodes"]; ents = dump["entities"]
    key = lambda e: nodes[ents[e]["node"]].get("key")
    out = []
    for f in rng:
        snap = json.loads(subprocess.run([E, "snapshot", str(tmp / "s.pldn"), "--frame", str(f)], capture_output=True, text=True).stdout)
        draws = [d for st in snap["overlay"]["steps"] for d in st.get("draws", [])]
        order = []
        alpha = None
        for d in draws:
            k = key(d["entity"])
            if k not in order: order.append(k)
            if k == "a" and d.get("stroke"):
                alpha = round(f32(d["paint"]["value"]["color"]["w"]) * f32(d.get("opacity", "f32:3f800000")), 4)
        out.append((order, alpha))
    return out
def scene(kind):
    s = TL.Scene(fps=30); a = P.Square(key="a").shift(0.3 * P.RIGHT); b = P.Circle(key="b"); s.add(b)
    if kind == "first": s.timeline = TL.Sequential(TL.Wait(1), Add(a), P.FadeOut(a))
    else: s.timeline = TL.Sequential(Add(a), P.Indicate(a), P.FadeOut(a))
    return s
res = {"first": frames(scene("first"), range(30, 60)), "earlier": frames(scene("earlier"), range(0, 60))}
json.dump(res, open(sys.argv[2], "w"))
