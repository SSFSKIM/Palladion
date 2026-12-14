"""Builds a pinned-corpus case and prints, per frame, the keys of the leaves drawn (visible
root-to-leaf in the wire model) and the snapshot's draw count."""
import json, os, subprocess, sys, tempfile
from pathlib import Path
from palladion.timeline.tests import base_outcomes as B
from palladion.timeline.tests import listdiff as LD
from palladion.timeline.tests.wiremodel import Model
E = __import__("palladion.timeline.solve", fromlist=["tool"]).tool()  # pld-ir as the solve finds it
name = sys.argv[1]
case = LD.cases()[name]
scene = LD.scene_of(case)
wire = scene.to_wire()
tmp = Path(tempfile.mkdtemp(prefix="srcase"))
(tmp / "s.wire").write_bytes(wire)
subprocess.run([E, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")], check=True, capture_output=True)
end = int(sys.argv[2]) if len(sys.argv) > 2 else 200
for f in range(0, end, int(sys.argv[3]) if len(sys.argv) > 3 else 10):
    snap = json.loads(subprocess.run([E, "snapshot", str(tmp / "s.pldn"), "--frame", str(f)], capture_output=True, text=True).stdout)
    draws = [d for st in snap["overlay"]["steps"] for d in st.get("draws", [])]
    print(f, len(draws), sorted(d["entity"] for d in draws))
