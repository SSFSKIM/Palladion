"""The SDK at 28919d1e5 (trunk after the twenty-fifth for this file): the same scene as
release.py, `a`'s opacity following tracker `t` (a followed property, held by the freeze,
`freeze_unwritten`, over what suspends `a`), the two holding groups in a Parallel's branches
(the later one after a 0.5 s Wait in a Sequential, which the tree leaves unordered against
the 2 s group), a solve read. Per frame at 10 fps: a's drawn opacity, and the solve route.
Run from a checkout at 28919d1e5: tools/env python3 <this> <pld-ir>"""
import json, struct, subprocess, sys, tempfile
from pathlib import Path
import palladion as P
import palladion.timeline as TL
from palladion.timeline.composition import AnimationGroup
from palladion.mobject import ValueTracker
from palladion.timeline import compile as C

E = sys.argv[1]
t = ValueTracker(0.2)
a = P.Square(key="a")
a.node.opacity = t.value  # follows the tracker
s = TL.Scene(fps=10)
s.add(a)
long, short = AnimationGroup(TL.Wait(2), group=a), AnimationGroup(TL.Wait(1), group=a)
s.timeline = TL.Sequential(TL.Parallel(long, TL.Sequential(TL.Wait(0.5), short),
                                       t.animate(run_time=2, rate_func=P.linear).set_value(1)), TL.Wait(0.5))
seen = []
real = C.Compiler._solve_now
def spy(self):
    real(self); seen.append(self)
C.Compiler._solve_now = spy
tmp = Path(tempfile.mkdtemp(prefix="freeze"))
(tmp / "s.wire").write_bytes(s.to_wire())
print("order route:", seen[-1].order_route)
subprocess.run([E, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")], check=True)
f32 = lambda x: struct.unpack(">f", bytes.fromhex(x[4:]))[0]
rows = []
for f in range(25):
    snap = json.loads(subprocess.run([E, "snapshot", str(tmp / "s.pldn"), "--frame", str(f)], capture_output=True,
                                     text=True, check=True).stdout)
    ds = [d for st in snap["overlay"]["steps"] for d in st.get("draws", [])]
    rows.append(f"t {f / 10:.1f}: " + ",".join(f"{f32(d.get('opacity', 'f32:3f800000')):.2f}" for d in ds))
print(f"build: {len(rows)} frames")
print("  " + "; ".join(rows))
