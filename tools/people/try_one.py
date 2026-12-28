"""`one.py` alone on what `actor.py --keep` left: try_one.py <keep.pkl> <out folder of the figure made from it>
"<what they wear>": rewrites its meshes there."""
import pickle
import re
import sys
import time
from pathlib import Path

import numpy as np

import actor
import cloth
import one
import relief
import seen as S
import sewn
from people import write_figure

t, out = time.time(), Path(sys.argv[2])
say = lambda *x: print(f"{time.time() - t:5.1f} s", *x, flush=True)  # noqa: E731
under, parts, meshes, names, st, near = pickle.load(open(sys.argv[1], "rb"))
was = {k: (of, meshes[k].P, S.triangles(meshes[k])[0]) for k, of in (("figure", parts), ("head", near))}
meshes = one.one(meshes, st, actor.sliced, actor.pieces, sys.argv[3], log=say)
was |= {k: (meshes[k].parts, meshes[k].P, S.triangles(meshes[k])[0]) for k in ("face", "figure")}
kinds, over = meshes["figure"].kinds, meshes["figure"].over
meshes = relief.light(meshes, 1.0, log=say)
for k, (of, *old) in was.items():
    meshes[k].parts = meshes[k].parts if k == "figure" and hasattr(meshes[k], "parts") else (of[0], cloth.told_again(old, of[1], meshes[k]))
meshes["figure"].over = over
sewn.kept(meshes, st, say)
meshes["figure"] = sewn.lined(meshes["figure"], kinds, st, say)
j = np.load(out / "joints.npz", allow_pickle=True)
write_figure(out, meshes, [str(n) for n in j["names"]], [None if u < 0 else int(u) for u in j["up"]], j["at"])
card = out / f"{out.name}.card.toml"
card.write_text(re.sub(r'(size = [^\n]*\n)meshes = [^\n]*', r'\1meshes = ["face", "head", "figure"]', card.read_text()))
say("written", out)
