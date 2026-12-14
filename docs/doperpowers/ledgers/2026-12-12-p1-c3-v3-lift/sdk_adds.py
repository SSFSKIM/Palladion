"""The SDK's side of release_adds.py: each shape at 10 fps, built by pld-ir on the default arm and on
the scene-list model's arm (`arms.MODEL`), and at every frame the drawn keyed leaves in paint order
(the overlay's stroked draws: x, y, z are small circles here where the release has dots, which the SDK fills), each with its stroke opacity. Run from a checkout's root with that checkout's
pld-ir: python3 sdk_adds.py out.json"""
import json, struct, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
from palladion.timeline import solve
from palladion.timeline.tests import arms

EXE = solve.tool()
TMP = Path(tempfile.mkdtemp(prefix="v3lift"))

def f32(x):
    return struct.unpack(">f", bytes.fromhex(x[4:]))[0]

def frames(wire: bytes):
    w, pkg = TMP / "s.wire", TMP / "s.pldn"
    w.write_bytes(wire)
    b = subprocess.run([EXE, "build", str(w), "-o", str(pkg)], capture_output=True, text=True)
    if b.returncode:
        return "rejected: " + b.stderr.strip().splitlines()[-1][:160]
    d = json.loads(subprocess.run([EXE, "dump", str(pkg)], capture_output=True, text=True, check=True).stdout)
    nodes, ents = d["composition"]["nodes"], d["entities"]
    end = max(s["end"] for s in d["baked"]["solved"])
    out = []
    for f in range(end + 1):
        snap = json.loads(subprocess.run([EXE, "snapshot", str(pkg), "--frame", str(f)], capture_output=True,
                                         text=True, check=True).stdout)
        row = []
        for dr in (dr for st in snap["overlay"]["steps"] for dr in st.get("draws", [])):
            k = nodes[ents[dr["entity"]]["node"]].get("key")
            if k is not None and dr.get("stroke"):
                row.append([k, round(f32(dr["paint"]["value"]["color"]["w"]) * f32(dr.get("opacity", "f32:3f800000")), 3)])
        out.append(row)
    return out

def objs():
    o = dict(a=P.Square(key="a").shift(0.3 * P.RIGHT), b=P.Triangle(key="b").shift(0.4 * P.LEFT),
             bys=P.Circle(key="bys"), x=P.Circle(radius=0.1, key="x").shift(P.UP), y=P.Circle(radius=0.1, key="y").shift(P.DOWN), z=P.Circle(radius=0.1, key="z").shift(P.LEFT),
             p=P.Square(key="p").shift(P.LEFT), q=P.Triangle(key="q").shift(0.5 * P.RIGHT), t=P.Star(key="t"))
    o["g"] = P.VGroup(o["p"], o["q"])
    return o

SHAPES = {
    "first": ([], lambda o: [TL.Wait(0.5), P.FadeOut(o["a"])]),
    "earlier": ([], lambda o: [P.Indicate(o["a"]), P.FadeOut(o["a"])]),
    "whole": ([], lambda o: [P.FadeOut(o["g"])]),
    "alone": ([], lambda o: [P.FadeOut(o["q"])]),
    "partly": (["p", "x"], lambda o: [P.FadeOut(o["g"])]),
    "succession": ([], lambda o: [P.Succession(TL.Wait(0.5), P.FadeOut(o["a"]))]),
    "lagged": ([], lambda o: [P.LaggedStart(P.FadeOut(o["a"]), P.FadeOut(o["b"]), lag_ratio=1.0)]),
    "on_already": (["x", "y", "z"], lambda o: [P.Indicate(o["x"])]),
    "group_lift": (["x", "y", "z"], lambda o: [P.AnimationGroup(P.Indicate(o["x"]), P.Indicate(o["y"]))]),
    "readd": (["x", "y"], lambda o: [P.FadeOut(o["x"]), P.Indicate(o["x"]), TL.Wait(0.5)]),
    "fadetransform": ([], lambda o: [P.FadeTransform(o["a"], o["t"])]),
    "uncreate": ([], lambda o: [P.Uncreate(o["a"])]),
    "from_copy": ([], lambda o: [P.TransformFromCopy(o["a"], o["t"])]),
    "intro_on": (["x", "y"], lambda o: [P.FadeIn(o["x"])]),
    "same_play": (["x", "y"], lambda o: [TL.Parallel(P.FadeOut(o["a"]), P.Indicate(o["x"]))]),
    "member_then_owner": ([], lambda o: [P.Indicate(o["p"]), P.FadeOut(o["g"])]),
    "owner_then_member": ([], lambda o: [P.Indicate(o["g"]), P.FadeOut(o["p"]), TL.Wait(0.5)]),
}
out = {}
for name, (added, plays) in SHAPES.items():
    for arm_name, arm in (("default", None), ("model", arms.MODEL)):
        o = objs()
        s = TL.Scene(fps=10)
        s.add(o["bys"], *[o[k] for k in added])
        s.timeline = TL.Sequential(*plays(o))
        try:
            out[f"{name}:{arm_name}"] = frames(s._to_wire(arm))
        except Exception as e:
            out[f"{name}:{arm_name}"] = f"refused: {type(e).__name__}: {str(e)[:200]}"
json.dump(out, open(sys.argv[1], "w"))
