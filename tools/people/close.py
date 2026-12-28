"""A figure from near, without the engine, in the light of `seen.View`: `close.py <out.jpg> <figure folder> <joint>[,dx,dy,dz]@<wide>@<turn,turn,...> ...`.

Each look is a row: as it is, and beside it which part each place is of: our skin flesh-coloured, what the head's generated mesh keeps blue, each garment a
colour of its own, a garment's inner wall pink. The shift and the width are shares of the figure's height. A rag, a gap or a wrong part shows here first."""
import copy
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import seen as S
import skin

PARTS = [(.8, .6, .05), (.1, .5, .1), (.5, .1, .5), (.8, .05, .45), (.9, .5, .05), (.05, .45, .4), (.4, .4, .4)]


def painted(m, color, on=slice(None)):
    q = copy.copy(m)
    q.F, q.uv, q.pictures, q.look = m.F[on], m.uv[on], {}, dict(color=color, rough=.5)
    return q


def main():
    out, folder = Path(sys.argv[1]), Path(sys.argv[2])
    meshes = {k: m for k, m in skin.read(folder)[0].items() if not k.startswith("cornea")}
    z, j = np.load(folder / f"{folder.name}.skin.npz"), np.load(folder / "joints.npz", allow_pickle=True)
    joints, tall = dict(zip(map(str, j["names"]), j["at"])), max(m.P[:, 2].max() for m in meshes.values())
    parts = [painted(m, {"face": (.6, .4, .3), "head": (.05, .15, .7)}.get(k, (.9, .9, .9))) for k, m in meshes.items() if k != "figure"]
    of = z["figure/part"]
    parts += [painted(meshes["figure"], PARTS[i % len(PARTS)], of == i) for i in range(len(json.loads(str(z["meta"]))["figure"]["parts"])) if (of == i).any()]
    rows = []
    for look in sys.argv[3:]:
        where, wide, turns = look.split("@")
        joint, *off = where.split(",")
        at = joints[joint] + np.array([float(x) for x in off] or [0, 0, 0]) * tall
        rows.append(np.concatenate([S.View(ms, at, float(wide) * tall, size=640, turn=float(t), light=light).picture for t in turns.split(",") for ms, light in ((list(meshes.values()), .45), (parts, .7))], 1))
    wide = max(r.shape[1] for r in rows)
    Image.fromarray(np.concatenate([np.pad(r, ((0, 0), (0, wide - r.shape[1]), (0, 0))) for r in rows])).save(out, quality=88)


if __name__ == "__main__":
    main()
