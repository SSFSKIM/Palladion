"""`try_head.py <head.glb> <out.jpg> <height> <age> <gender>`: a generated head with our face in it, at rest and with the shapes it speaks and shows with."""
import sys
import time

import numpy as np
from PIL import Image

import actor as A
import seen as S
import wrap as W
from body import OURS

t = time.time()
say = lambda *a: print(f"{time.time() - t:5.1f} s", *a, flush=True)  # noqa: E731
face = W.Face(A.glb.static(sys.argv[1], float(sys.argv[3])), log=say)
m = face.mesh
p, face, h, balls, *_ = A.headed(face, dict(age=float(sys.argv[4]), gender=float(sys.argv[5])), picture=sys.argv[6] if len(sys.argv) > 6 else None, log=say)
say("the face is made")
rest = h.rest
P = OURS(p.body.P)
rest.W, rest.keys = {}, {}
bones, keys = A.carried_to(rest, P, W.skin_faces(), p.rig[3], {k: OURS(d) for k, d in p.shapes.items() if ".mid" not in k}, .12 * face.wide)
rest.keys = keys
rest.W = {k: 0 * rest.P[:, 0] for k in h.face.W}
h.joined(rest)
A.play.rested([h.face, rest, *(q for q in p.meshes.values() if q.keys)], _[-1])
say("the rest goes along:", len(h.face.F), "faces of ours,", len(rest.F), "of theirs,", h.gone.sum(), "gone")
meshes = [rest, h.face, *(q for k, q in p.meshes.items() if "cornea" not in k)]
c, w = np.median(face.at[W.OVAL], 0), np.ptp(face.at[W.OVAL], axis=0)[[0, 2]].max() * 1.45
rows = []
looks = [{}, dict(eyeBlink=1), dict(eyeBlink=.5, browInnerUp=1, browOuterUp=1), dict(jawOpen=.7), dict(mouthSmile=1, cheekSquint=.8, eyeSquint=.6), dict(mouthPucker=.75, jawOpen=.2, mouthFunnel=.4), dict(eyeWide=1, jawOpen=.5, browOuterUp=1, browInnerUp=1), dict(browDown=1, browIn=1, mouthFrown=1, noseSneer=.4)]
for turn in (0, 50):
    row = []
    for by in looks:
        row.append(S.View([A.shaped(q, **by) for q in meshes], c, w, turn=turn, size=900 if turn == 0 else 900, light=.55).picture)
    rows.append(row)
sheet = np.concatenate([np.concatenate(rows[0][:4], 1), np.concatenate(rows[0][4:], 1), np.concatenate(rows[1][:4], 1), np.concatenate(rows[1][4:], 1)], 0)
Image.fromarray(sheet).resize((sheet.shape[1] * 5 // 9, sheet.shape[0] * 5 // 9), Image.LANCZOS).save(sys.argv[2], quality=88)
grey = [A.Mesh(q.P, q.F, q.uv, {}, q.keys, dict(color=(.5, .5, .5) if i else (.35, .4, .5), rough=.5)) for i, q in enumerate(meshes)]
sheet = np.concatenate([np.concatenate([S.View([A.shaped(q, **by) for q in grey], c, w, turn=u, size=900, light=.9).picture for by in looks[:4]], 1) for u in (0, 50)], 0)
Image.fromarray(sheet).resize((sheet.shape[1] * 5 // 9, sheet.shape[0] * 5 // 9), Image.LANCZOS).save(sys.argv[2].replace(".jpg", "-grey.jpg"), quality=88)
say("drawn")
