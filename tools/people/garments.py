"""`garments.py <figure folder> <kept.pkl> "<what they wear>"`: names the garments of a figure that stands already once more, and writes the body under
them (`cloth.py`), without making it anew. `kept.pkl`: what `actor.py --keep` left of it."""
import json
import pickle
import re
import sys
from pathlib import Path

import numpy as np

import cloth
import paint
import seen as S
import wrap as W
from actor import face_colours
from people import Mesh

folder, kept, wear = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
under, _, meshes, *_ = pickle.load(open(kept, "rb"))
name, body, j = folder.name, meshes["figure"], np.load(folder / "joints.npz")
joints, height = dict(zip(j["names"], j["at"])), float(max(m.P[:, 2].max() for m in meshes.values()) - body.P[:, 2].min())
names, faces, found = cloth.parts(body, W._lab(face_colours(body)), paint.told(body, "flesh"), joints, height, wear)
z = dict(np.load(folder / f"{name}.skin.npz"))
meta = json.loads(str(z["meta"]))
sizes, corners = z["figure/face_sizes"], z["figure/corners"]
assert (sizes == 3).all()
T = corners.reshape(-1, 3)
thin = Mesh(z["figure/points"], np.c_[T, T[:, 2]], np.zeros((len(T), 4, 2)), {}, {}, {})
z["figure/part"], meta["figure"]["parts"] = cloth.told_again((body.P, S.triangles(body)[0]), faces, thin).astype(np.int32), names
z["meta"] = json.dumps(meta)
np.savez_compressed(folder / f"{name}.skin.npz", **z)

np.savez_compressed(folder / f"{name}.under.npz", **under)
card = folder / f"{name}.card.toml"
s = re.sub(r'\[cloth\.[^\]]*\]\nmesh = .*\npart = .*\nof = .*\n\n', "", card.read_text())
rows = "".join(f'[cloth.{n}]\nmesh = "figure"\npart = "{n}"\nof = "{of}"\n\n' for n, of in found.items())
card.write_text(s.replace("[face]\n", rows + "[face]\n", 1))
