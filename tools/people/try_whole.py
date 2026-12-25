"""`try_whole.py <figures/name> <out.jpg>`: a figure's folder drawn at rest with its bones, bent at each joint in turn, to see what its skin does."""
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import seen as S
from people import Mesh

folder = Path(sys.argv[1])
n = folder.name
z = np.load(folder / f"{n}.skin.npz", allow_pickle=False)
meta = json.loads(str(z["meta"]))
looks = np.load(folder / f"{n}.look.npz", allow_pickle=False)
rig = json.load(open(folder / f"{n}.rig.json"))
bones = {b["name"]: b for b in rig["bones"]}
at = {k: np.array(b["rest"])[:3, 3] for k, b in bones.items()}


def turned(axis, deg):
    a, (x, y, z_) = np.radians(deg), np.array(axis) / np.linalg.norm(axis)
    K = np.array([[0, -z_, y], [z_, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K


def posed(turns):
    """Each bone's place when some are turned about axes of the world."""
    M = {}

    def of(k):
        if k in M:
            return M[k]
        up = bones[k]["parent"]
        A = of(up) if up else np.eye(4)
        R = np.eye(4)
        if k in turns:
            R[:3, :3] = turned(*turns[k])
            R[:3, 3] = at[k] - R[:3, :3] @ at[k]
        M[k] = A @ R
        return M[k]
    return {k: of(k) for k in bones}


def meshes(turns):
    M, out = posed(turns), []
    for name, m in meta.items():
        if "cornea" in name:
            continue
        P, sizes, corners = z[f"{name}/points"], z[f"{name}/face_sizes"], z[f"{name}/corners"]
        first = np.r_[0, np.cumsum(sizes)[:-1]]
        F = np.stack([corners[first + np.minimum(i, sizes - 1)] for i in range(4)], 1)
        uv = np.stack([z[f"{name}/uv"][first + np.minimum(i, sizes - 1)] for i in range(4)], 1)
        G = np.stack([M[g] for g in m["groups"]])
        q, g, w = z[f"{name}/weight_point"], z[f"{name}/weight_group"], z[f"{name}/weight"]
        X = np.einsum("nij,nj->ni", G[g][:, :3, :3], P[q]) + G[g][:, :3, 3]
        Q, k = np.stack([np.bincount(q, X[:, i] * w, len(P)) for i in range(3)], 1), np.bincount(q, w, len(P))
        Q = np.where(k[:, None] > 0, Q / np.maximum(k, 1e-9)[:, None], P)
        pic = f"{name}/color"
        out.append(Mesh(Q, F, uv, {}, {}, dict(picture="c" if pic in looks.files else None, rough=.5, color=(.5, .5, .5)), {"c": LOOK[pic]} if pic in looks.files else {}))
    return out


LOOK = {k: looks[k] for k in looks.files if k.endswith("/color")}
low, high = z["figure/points"].min(0), z["figure/points"].max(0)
tall = max(high[2], z["head/points"][:, 2].max() if "head/points" in z.files else 0) - low[2]
mid, wide = np.array([0, 0, low[2] + tall / 2]), tall * 1.1
rest = meshes({})
v = S.View(rest, mid, wide, size=1000)
im = Image.fromarray(v.picture)
d = ImageDraw.Draw(im)
for k, b in bones.items():
    if k != "keys" and b["parent"]:
        a, c = (tuple(v.pixels(x[None])[0, :2]) for x in (at[b["parent"]], at[k]))
        d.line([a, c], fill=(0, 255, 0), width=2)
        d.ellipse([c[0] - 3, c[1] - 3, c[0] + 3, c[1] + 3], fill=(255, 0, 0))
row = [np.asarray(im), S.View(rest, mid, wide, size=1000, turn=35).picture, S.View(rest, mid, wide, size=1000, turn=180).picture]
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)
arms = {"upperarm01.L": (Y, 45), "upperarm01.R": (Y, -45)}
row.append(S.View(meshes(arms), mid, wide, size=1000).picture)
row.append(S.View(meshes({"upperarm01.R": (X, 60), "lowerarm01.R": (X, 70), "upperarm01.L": (Y, -75), "lowerarm01.L": (Y, -60), "clavicle.L": (Y, -10), "neck02": (Z, 25), "head": (Z, 25)}), mid, wide, size=1000, turn=20).picture)
row.append(S.View(meshes({"upperleg01.L": (X, 70), "lowerleg01.L": (X, -80), "spine03": (X, -12), "spine02": (X, -10), "upperarm01.L": (Y, 30), "upperarm01.R": (Y, -30), "head": (X, -20)}), mid, wide, size=1000, turn=40).picture)
hand = at["wrist.R"] * .5 + at["finger3-1.R"] * .5
fist = {f"finger{i}-{j}.R": ((0, 1, 0), 0) for i in range(1, 6) for j in range(1, 4)}
row2 = [S.View(rest, hand, .16 * tall, size=1000, turn=u).picture for u in (0, 60)]
sheet = np.concatenate([np.concatenate(row[:3], 1), np.concatenate(row[3:], 1), np.concatenate([*row2, S.View(rest, at["head"] + (0, 0, .0), .42 * tall, size=1000, turn=25).picture], 1)], 0)
Image.fromarray(sheet).resize((1800, 1800), Image.LANCZOS).save(sys.argv[2], quality=88)
