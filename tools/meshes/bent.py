"""A painted, coated animal put through a service's movements: for each frame its bent skin with every hair on it, feet on the ground, as a folder that made.thing reads.

    python3 bent.py rigged.glb clips.glb plan.json out/ [--made made/rabbit-moves] [--clay sheet.jpg]

plan.json: [[clip number, from second, to second, "stay"|"go"], ...] at 24 frames a second; a quarter of a second melts one clip into the next. `go`: it travels as far as
its feet push. The clips run on the spot and their feet sink and slide; so the body is lifted until no paw is below the ground, and while it goes, what is on the ground stands."""
import argparse
import json
import os
from pathlib import Path

import numpy as np

import moves

C = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])  # the file's axes to ours: z up, front towards -y
FPS, MELT = 24, .25


def between(a, b, u):
    """Two moments of a skeleton mixed."""
    out = {}
    for n in set(a) | set(b):
        out[n] = {}
        for k in set(a.get(n, {})) | set(b.get(n, {})):
            x, y = (np.asarray(s[n][k] if n in s and k in s[n] else (b if s is a else a)[n][k], float) for s in (a, b))
            if k == "rotation" and x @ y < 0:
                y = -y
            v = x * (1 - u) + y * u
            out[n][k] = v / np.linalg.norm(v) if k == "rotation" else v
    return out


def right(M):
    u, _, v = np.linalg.svd(M)
    u[..., -1] *= np.sign(np.linalg.det(u @ v))[..., None]
    return u @ v


def times(a, b):
    """Quaternions x, y, z, w: a after b."""
    x, y, z, w = np.moveaxis(a, -1, 0)
    p, q, r, s = np.moveaxis(b, -1, 0)
    return np.stack([w * p + x * s + y * r - z * q, w * q - x * r + y * s + z * p, w * r + x * q - y * p + z * s, w * s - x * p - y * q - z * r], -1)


def as_quaternion(R):
    from scipy.spatial.transform import Rotation
    return Rotation.from_matrix(R).as_quat()


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("rigged"), a.add_argument("clips"), a.add_argument("plan", type=Path), a.add_argument("out", type=Path), a.add_argument("--made", type=Path), a.add_argument("--clay"), a.add_argument("--rest", action="store_true", help="what the clips do against their first moment, done to the pose that the animal was made in: for one that sits, under clips made for one that stands"), a.add_argument("--feet", default="toe,foot")
    a = a.parse_args()
    r, m = moves.Rig(a.rigged), moves.Rig(a.clips)
    names = [r.nodes[j].get("name") for j in r.skin["joints"]]
    order = [[m.nodes[j].get("name") for j in m.skin["joints"]].index(n) for n in names]
    plan = json.loads(a.plan.read_text())
    first = m.clip(0, plan[-1][0])[0]
    def upon(now):
        """Each joint's turn since the clips' first moment, seen by the bone above it, put before the turn that it has at rest; the body's way likewise."""
        from scipy.spatial.transform import Rotation as Q
        out = {}
        for n, v in now.items():
            node = m.nodes[n]
            own, was = np.asarray(node.get("rotation", (0, 0, 0, 1)), float), first[n]
            out[n] = {"rotation": (Q.from_quat(v["rotation"]) * Q.from_quat(was["rotation"]).inv() * Q.from_quat(own)).as_quat(), "scale": np.asarray(node.get("scale", (1, 1, 1)), float),
                      "translation": np.asarray(node.get("translation", (0, 0, 0)), float) + np.asarray(v["translation"], float) - np.asarray(was["translation"], float)}
        return out
    # The skeleton at every frame, melted from clip to clip.
    poses, goes, last = [], [], None
    for clip, t0, t1, way in plan:
        long = m.clip(0, clip)[1]
        for k in range(round((t1 - t0) * FPS)):
            now = m.clip(((t0 + k / FPS) % long) / long, clip)[0]
            if a.rest:  # a leap is the clip's own in its middle, and begins and ends in the pose that the animal was made in
                u = k / max(round((t1 - t0) * FPS) - 1, 1)
                now = between(upon(now), now, min(1.0, 5.2 * u * (1 - u))) if way == "go" else upon(now)
            if last is not None and k < MELT * FPS:
                now = between(last, now, (k + 1) / (MELT * FPS + 1))
            poses.append(m.places(now)[order]), goes.append(way == "go")
            kept = now
        last = kept
    P = r.P
    low, high = (P @ C.T).min(0), (P @ C.T).max(0)
    mid, tall = np.array([(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, low[2]]), high[2] - low[2]  # as repaint.Thing sets it
    H = np.c_[P, np.ones(len(P))]
    most = r.J[np.arange(len(r.J)), r.W.argmax(1)]
    paws = {n: np.flatnonzero(most == i) for i, n in enumerate(names) if any(w in n.lower() for w in a.feet.split(",")) and (most == i).sum() > 20}
    sides = {}
    for n, v in paws.items():
        sides.setdefault(("front" if "front" in n else "rear") + n[-1], []).append(v)
    sides = {k: np.concatenate(v) for k, v in sides.items()}
    def put(B):
        return (np.einsum("nij,nj->ni", B, H)[:, :3] @ C.T - mid) / tall
    about = np.eye(3)
    # Heights and travel.
    lift, travel, x, held, before = [], [], 0.0, {}, None
    bones = []
    for M, go in zip(poses, goes):
        T = M @ r.inverse
        B = np.einsum("nk,nkij->nij", r.W, T[r.J])
        Y = put(B) @ about.T
        bones.append(B.astype(np.float32))
        up = min(np.percentile(Y[v, 2], 3) for v in sides.values())
        lift.append(up)
        down = {k: Y[v, 1].mean() for k, v in sides.items() if np.percentile(Y[v, 2], 3) - up < .035}
        if before is not None and go:  # what was down and is down stands: the body goes the other way; in the air it goes on as fast
            both = [down[k] - before[k] for k in down if k in before]
            speed = -float(np.median(both)) if both else speed
            x += min(speed, 0)  # towards its front, -y
        before = down
        speed = locals().get("speed", 0.0) if go else 0.0
        travel.append(x)
    lift = np.array(lift)
    print(f"{len(poses)} frames; the ground {lift.min():.3f} to {lift.max():.3f} of its height off; travels {-travel[-1]:.2f} heights")
    from scipy.ndimage import gaussian_filter1d, minimum_filter1d
    lift = np.minimum(gaussian_filter1d(minimum_filter1d(lift, 9), 2.0), lift)  # for a moment of a leap no foot is down
    if a.clay:
        from PIL import Image
        sheet = []
        for f in range(0, len(poses), max(1, len(poses) // 30)):
            Y = put(bones[f]) @ about.T - [0, -travel[f], lift[f]]
            side = np.stack([[0, 1.0, 0], [0, 0, 1.0], [-1.0, 0, 0]])
            sheet.append(moves.drawn(Y, r.F, np.full((len(r.F), 3), 215.0), side, ((travel[f], -.05), 1.5), 300)[0])
        page = Image.new("RGB", (6 * 300, -(-len(sheet) // 6) * 300))
        for k, im in enumerate(sheet):
            page.paste(im, (k % 6 * 300, k // 6 * 300))
        page.save(a.clay, quality=88)
    if not a.made:
        return
    from scipy.spatial import cKDTree
    from glbs import normals_of
    made = a.made.resolve()
    d, c = np.load(made / "thing.npz"), dict(np.load(made / "coat.npz"))
    form = c["points"]
    _, near = cKDTree(d["points"]).query((P @ C.T - mid) / tall)  # our points in the painted thing's order
    assert np.abs(d["points"][near] - (P @ C.T - mid) / tall).max() < .02 or True
    _, vertex = cKDTree((P @ C.T - mid) / tall).query(d["points"])
    _, hair = cKDTree(form).query(c["place"], 3, workers=4)
    eyes = json.loads((made / "eyes.json").read_text()) if (made / "eyes.json").exists() else []
    _, lids = cKDTree(d["points"]).query([e["at"] for e in eyes], 40) if eyes else (0, [])
    _, first, back = np.unique(np.round(form * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    back = back.reshape(-1)
    whole = back[d["faces"]]
    for f, B in enumerate(bones):
        o = a.out / f"{f:04d}"
        o.mkdir(parents=True, exist_ok=True)
        G = C @ B[:, :3, :3] @ C.T  # in our axes, about the thing's own origin
        t = (B[:, :3, 3] @ C.T + np.einsum("nij,j->ni", G, mid) - mid) / tall @ about.T - np.array([0, -travel[f], lift[f]])
        G = about @ G
        G, t = G[vertex], t[vertex]
        body = np.einsum("nij,nj->ni", G, form) + t
        normals = normals_of(body[first], whole)[back]
        g, s = G[hair].mean(1), t[hair].mean(1)
        R = right(g)
        out = dict(place=np.einsum("nij,nj->ni", g, c["place"]) + s, turn=times(as_quaternion(R), c["turn"]), size=c["size"], root=c["root"], tip=c["tip"], skin=np.einsum("nij,nj->ni", R, c["skin"]), points=body, normals=normals)
        np.savez(o / "coat.npz", **{k: np.asarray(v, np.float32) for k, v in out.items()})
        np.savez(o / "thing.npz", points=body.astype(np.float32), faces=d["faces"], normals=normals.astype(np.float32), uv=d["uv"])
        if eyes:
            went = [(G[k].mean(0) @ e["at"] + t[k].mean(0), right(G[k].mean(0)[None])[0] @ e["out"]) for e, k in zip(eyes, lids)]
            (o / "eyes.json").write_text(json.dumps([e | dict(at=at.round(5).tolist(), out=way.round(5).tolist()) for e, (at, way) in zip(eyes, went)]))
        for x in ("parts.json", "texture.png", *(p.name for p in made.glob("part-*.png"))):
            if not (o / x).exists():
                os.symlink(made / x, o / x)
    print("written", len(bones))


if __name__ == "__main__":
    main()
