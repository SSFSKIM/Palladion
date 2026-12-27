"""Writes ``recipes/person/person.npz``: what of MakeHuman's body the recipe ``person`` needs, a face that acts, as
small tables. Run once, by hand, when what is taken changes:

    python scripts/make_person_data.py <folder>

The folder holds what MakeHuman gives away under CC0: ``base.obj``, ``rig.default.json`` and ``weights.default.json`` (its body, as
MPFB 2 carries them), ``faceunits/*.target`` (the asset pack "Faceunits 01"), ``teeth_base.{obj,mhclo}`` with ``teeth.png``,
``tongue01.{obj,mhclo}`` with ``tongue01_diffuse.png`` (its system assets), and ``marks.npz``:
where MediaPipe's 468 marks lie on the body, as three points and their shares each (the medians over pictures of five bodies)."""

from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components, dijkstra

from palladion_materializer.recipes.person import surface as S

OVAL = [10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378, 400, 377, 152, 148, 176, 149, 150, 136, 172, 58, 132, 93, 234, 127,
        162, 21, 54, 103, 67, 109]


def ours(p):
    """Decimetres, y up, facing z, to the engine's metres."""
    return np.stack([p[..., 0], -p[..., 2], p[..., 1]], -1) * .1


def obj(path):
    v, vt, groups, now = [], [], {}, "all"
    for line in open(path, errors="replace"):
        w = line.split()
        if not w:
            continue
        if w[0] == "v":
            v.append([float(x) for x in w[1:4]])
        elif w[0] == "vt":
            vt.append([float(x) for x in w[1:3]])
        elif w[0] in ("g", "o"):
            now = w[1] if len(w) > 1 else "all"
        elif w[0] == "f":
            c = [tuple(int(x) - 1 for x in y.split("/")[:2]) for y in w[1:]]
            groups.setdefault(now, []).append((c + c[-1:])[:4])
    vt = np.array(vt)
    vt[:, 1] = 1 - vt[:, 1]
    return np.array(v), vt, {k: np.array(g) for k, g in groups.items()}


def three(f):
    t = np.concatenate([f[:, :3], f[:, [0, 2, 3]]])
    return t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0])]


def goes_with(bone: str, parents) -> str | None:
    """The neck, the head, or neither."""
    if bone.startswith("neck"):
        return "neck"
    while bone and bone != "head":
        bone = parents[bone]
    return bone


def main(folder: Path) -> None:
    raw, vt, groups = obj(folder / "base.obj")
    p, n = ours(raw), len(raw)
    skin = groups["body"]
    rig = json.loads((folder / "rig.default.json").read_text())
    rig = rig.get("bones", rig)
    parents = {k: b.get("parent") or None for k, b in rig.items()}
    of = {"neck": np.zeros(n), "head": np.zeros(n)}
    total = np.zeros(n)
    for bone, rows in json.loads((folder / "weights.default.json").read_text())["weights"].items():
        if rows and bone in rig:
            r = np.array(rows)
            np.add.at(total, i := r[:, 0].astype(int), r[:, 1])
            if name := goes_with(bone, parents):
                np.add.at(of[name], i, r[:, 1])
    of = {k: w / np.maximum(total, 1e-9) for k, w in of.items()}

    # The eyes' balls: a ball with a bulge before it.
    balls = []
    for s in "lr":
        q = p[np.unique(groups[f"helper-{s}-eye"][..., 0])]
        r = np.ptp(q[:, 0]) / 2
        balls.append([(q[:, 0].max() + q[:, 0].min()) / 2, q[:, 1].max() - r, (q[:, 2].max() + q[:, 2].min()) / 2, r])
    balls = np.array(balls)

    # What of the skin is never seen: the bag of the mouth, what is behind the lids, the ends of the nostrils.
    t, eyes = three(skin[..., 0]), three(np.concatenate([groups["helper-l-eye"], groups["helper-r-eye"]])[..., 0])
    from palladion_materializer.recipes.rays import Rays

    inner = S.seen(p, t, Rays(p, np.concatenate([t, eyes])), ways=300, off=3e-4) < .012
    is_skin = np.zeros(n, bool)
    is_skin[t] = True
    inner &= is_skin & (of["head"] > .3)
    mean = S.mean_of(t, n)
    inner &= mean @ inner.astype(float) > .3

    marks = np.load(folder / "marks.npz")
    corner, share = marks["corners"][:468], marks["shares"][:468]
    at = (p[corner] * share[..., None]).sum(1)

    # The rim of each lid as one sees it from in front, from the outer corner to the inner one.
    rims = []
    for k, s in enumerate("lr"):
        c, r = balls[k, :3], balls[k, 3]
        face = S.Surface(p, t, np.zeros((len(t), 3, 2)))
        f = three(groups[f"helper-{s}-eye"][..., 0])
        v = S.View([face, S.Surface(p, f, np.zeros((len(f), 3, 2)))], c, 3.2 * r, 900)
        ball = ((v.face >= 0) & (v.of[v.face] == 1)).reshape(900, 900)
        xs = np.flatnonzero(ball.sum(0) > 1)
        outer, sign = (xs.max(), -1) if s == "l" else (xs.min(), 1)
        inner_ = xs.min() if s == "l" else xs.max()
        lines = [[], []]
        for x in range(outer, inner_ + sign, sign):
            y = np.flatnonzero(ball[:, x])
            if len(y):
                lines[0].append((x + .5, y.min() - 1.0)), lines[1].append((x + .5, y.max() + 2.0))
        near = S.Near(p, t)
        got = [v.lift(np.array(line))[0] for line in lines]
        ends = [(got[0][i] + got[1][i]) / 2 for i in (0, -1)]
        for g in got:
            g[0], g[-1] = ends
            far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(g, axis=0), axis=1))]
            line = np.stack([np.interp(np.linspace(0, far[-1], 25), far, g[:, i]) for i in range(3)], 1)
            f_, s_ = near(line)
            rims.append((t[f_], s_))

    # The mask: what of the skin of the head takes the place of a generated face.
    middle = at[OVAL].mean(0)
    ring = ((at[OVAL] - middle) * .985 + middle)[:, [0, 2]]
    q = p[:, [0, 2]]
    a, b = ring, np.roll(ring, -1, 0)
    inside = (((a[:, 1] > q[:, None, 1]) != (b[:, 1] > q[:, None, 1])) & (q[:, None, 0] < (b[:, 0] - a[:, 0]) * (q[:, None, 1] - a[:, 1]) / (b[:, 1] - a[:, 1] + 1e-15) + a[:, 0])).sum(1) % 2 == 1
    way = S.normals(p, t)
    lids = (np.linalg.norm(p[:, None] - balls[None, :, :3], axis=2) < 1.45 * balls[:, 3]).any(1)  # their edges look down and back
    mask = is_skin & inside & (inner | lids | (p[:, 1] < at[[234, 454], 1].max() + .01) & (way[:, 1] < -.1)) & (of["head"] + of["neck"] > .5)
    faces = skin[..., 0]
    keep = mask[faces].all(1)
    of_ = connected_components(coo_matrix((np.ones(3 * keep.sum()), (faces[keep][:, :3].ravel(), faces[keep][:, 1:].ravel())), (n, n)), directed=False)[1]
    keep &= of_[faces[:, 0]] == np.bincount(of_[faces[keep][:, 0]]).argmax()
    # Of what is behind a lid only its first rows are kept: the ball fills the rest.
    lining = inner & (np.linalg.norm(p[:, None] - balls[None, :, :3], axis=2) < 1.3 * balls[:, 3]).any(1)
    deep = lining & ~(S.mean_of(t, n) @ (~lining).astype(float) > 0)
    deep &= ~(S.mean_of(t, n) @ (~deep).astype(float) > .3)
    keep &= ~deep[faces].any(1)
    # The rest falls apart into the head around, and what only shows from below: the ends of the nostrils, which belong to it.
    out = ~keep & (of["head"][faces] > .5).all(1) & (np.linalg.norm(p[faces].mean(1)[:, None] - balls[None, :, :3], axis=2) > 1.5 * balls[:, 3]).all(1)
    of_ = connected_components(coo_matrix((np.ones(3 * out.sum()), (faces[out][:, :3].ravel(), faces[out][:, 1:].ravel())), (n, n)), directed=False)[1]
    nose = np.linalg.norm(p[faces].mean(1) - at[2], axis=1) < .03
    keep |= out & nose & (np.bincount(of_[faces[out][:, 0]], minlength=n)[of_[faces[:, 0]]] < 400)
    inner |= np.isin(np.arange(n), faces[out & nose & keep]) & (way[:, 1] > -.1)

    heads = is_skin & (of["head"] + of["neck"] > .02)
    part = np.where(keep, 1, np.where(heads[faces].all(1) & ~deep[faces].any(1), 0, -1))
    faces, uv, part = faces[part >= 0], vt[skin[..., 1]][part >= 0], part[part >= 0]
    used, faces = np.unique(faces, return_inverse=True)
    faces = faces.reshape(-1, 4)
    new = np.full(n, -1)
    new[used] = np.arange(len(used))

    # How far each point of the mask is from its edge, along the skin.
    e = S.edges(faces[part == 1])
    count = np.sort(np.concatenate([faces[part == 1][:, [i, (i + 1) % 4]] for i in range(4)]), 1)
    count, times = np.unique(count[count[:, 0] != count[:, 1]], axis=0, return_counts=True)
    ps = p[used]
    rim = count[times == 1]
    rim = np.unique(rim[~inner[used][rim].any(1) & ~lining[used][rim].any(1)])
    far = np.linalg.norm(ps[e[:, 0]] - ps[e[:, 1]], axis=1)
    edge = dijkstra(coo_matrix((np.r_[far, far], (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (len(ps),) * 2).tocsr(), indices=rim, min_only=True)
    edge = np.where(np.isfinite(edge), edge, -1)

    shapes = {}
    for path in sorted((folder / "faceunits").glob("*.target")):
        rows = np.array([r.split() for r in open(path) if r.strip() and r[0] != "#"], float)
        d = np.zeros((n, 3))
        d[rows[:, 0].astype(int)] = ours(rows[:, 1:])
        shapes[path.stem] = d

    # Teeth and tongue, on the body by what their makers tied them to.
    worn = {}
    for name, stem in (("teeth", "teeth_base"), ("tongue", "tongue01")):
        ties, scale, now = [], {}, ""
        for row in open(folder / f"{stem}.mhclo", errors="replace"):
            w = row.split()
            if not w or w[0].startswith("#"):
                continue
            if w[0] in ("x_scale", "y_scale", "z_scale"):
                scale["xyz".index(w[0][0])] = int(w[1]), int(w[2]), float(w[3])
            elif w[0] in ("verts", "delete_verts"):
                now = w[0]
            elif now == "verts" and w[0].lstrip("-").isdigit():
                ties.append([int(w[0])] * 3 + [1, 0, 0, 0, 0, 0] if len(w) == 1 else [float(x) for x in w[:9]])
        ties = np.array(ties)
        to, w, off = ties[:, :3].astype(int), ties[:, 3:6], ties[:, 6:9] * [abs(raw[scale[k][0], k] - raw[scale[k][1], k]) / scale[k][2] for k in range(3)]
        _, its, gs = obj(folder / f"{stem}.obj")
        f = np.concatenate(list(gs.values()))
        worn[name] = ((p[to] * w[..., None]).sum(1) + ours(off), f[..., 0], its[f[..., 1]], {k: (d[to] * w[..., None]).sum(1) for k, d in shapes.items()})

    out = {"points": ps.astype("f4"), "faces": faces.astype("u2"), "part": part.astype("u1"), "inner": inner[used], "lining": lining[used], "edge": edge.astype("f4"),
           "marks": new[corner].astype("i4"), "marks_share": share.astype("f4"), "rims": np.array([new[c] for c, _ in rims], "i4"), "rims_share": np.array([s for _, s in rims], "f4"),
           "balls": balls.astype("f4")}
    u, i = np.unique(uv.reshape(-1, 2).round(5), axis=0, return_inverse=True)
    out["uv"], out["uv_of"] = u.astype("f4"), i.reshape(-1, 4).astype("u2")
    row = lambda k, d: {f"{k}.at": (at_ := np.flatnonzero(np.abs(d).max(1) > 4e-5)).astype("u2"), f"{k}.by": np.round(d[at_] * 1e5).astype("i2")}  # noqa: E731
    out["shapes"] = np.array(list(shapes))
    for k, d in shapes.items():
        out |= row(k, d[used])
    for name, (x, f, its, moves) in worn.items():
        u, i = np.unique(its.reshape(-1, 2).round(5), axis=0, return_inverse=True)
        out |= {f"{name}/points": x.astype("f4"), f"{name}/faces": f.astype("u2"), f"{name}/uv": u.astype("f4"), f"{name}/uv_of": i.reshape(-1, 4).astype("u2")}
        for k, d in moves.items():
            out |= row(f"{name}/{k}", d)

    picture = lambda path, size: np.asarray(Image.open(folder / path).convert("RGB").resize(size, Image.LANCZOS))  # noqa: E731
    out["teeth/picture"], out["tongue/picture"] = picture("teeth.png", (512, 512)), picture("tongue01_diffuse.png", (128, 128))
    at_ = Path(__file__).parents[1] / "src/palladion_materializer/recipes/person/person.npz"
    np.savez_compressed(at_, **out)
    print(f"{at_}: {at_.stat().st_size / 1e6:.2f} MB; {len(ps)} points, faces by part {np.bincount(part)}, {int(inner[used].sum())} inside, "
          f"teeth {len(worn['teeth'][1])}, tongue {len(worn['tongue'][1])}, balls {balls.round(4).tolist()}")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
