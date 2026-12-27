"""Stands a generator's mesh as the picture has it, so that every route's thing is seen from the same places, and says what is wrong with it.

    python3 stood.py in.glb picture.png cut.png out.glb [--up 12] [--fix yaw,pitch,roll]

`cut.png`: where in the picture the thing is. It is set down on what it would rest on; `--up`: how far above the thing's level the picture's eye is, about, where
that search begins. `leans` in the report: how far that is from the file's own upright. The result is glTF, y up, front +z, as large as the thing in the picture's
frame (its longer side there 1), standing on 0, with the colours, gloss and relief as they came (PNG or JPEG). Beside it out.json, the report.
"""
import argparse
import io
import json
import sys
import time
from pathlib import Path

import numpy as np
from numba import njit, prange
from PIL import Image

sys.path.insert(0, next(str(p) for p in (Path(__file__).resolve().parent / "gen", Path(__file__).resolve().parent.parent / "people/generate") if p.exists()))  # study 15's reader
import glb  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
FOV = 40.0  # the drawer always draws so


@njit(cache=True)
def shown(xy, z, faces, size):
    who, near = np.full((size, size), -1, np.int32), np.full((size, size), np.inf, np.float32)
    for f in range(len(faces)):
        a, b, c = faces[f]
        x0, y0, x1, y1, x2, y2 = xy[a, 0], xy[a, 1], xy[b, 0], xy[b, 1], xy[c, 0], xy[c, 1]
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-12:
            continue
        for j in range(max(0, int(np.floor(min(y0, y1, y2)))), min(size - 1, int(np.ceil(max(y0, y1, y2)))) + 1):
            for i in range(max(0, int(np.floor(min(x0, x1, x2)))), min(size - 1, int(np.ceil(max(x0, x1, x2)))) + 1):
                px, py = i + .5, j + .5
                u = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area
                v = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area
                if u >= -1e-6 and v >= -1e-6 and u + v <= 1 + 1e-6:
                    d = u * z[a] + v * z[b] + (1 - u - v) * z[c]
                    if d < near[j, i]:
                        near[j, i], who[j, i] = d, f
    return who, near


def turn(yaw, pitch, roll=0.0):
    """From the thing's axes (x right, y up, z towards us) to the eye's, for an eye `yaw` round it and `pitch` above it."""
    a, b, c = np.radians((yaw, pitch, roll))
    y = np.array([[np.cos(a), 0, -np.sin(a)], [0, 1, 0], [np.sin(a), 0, np.cos(a)]])
    x = np.array([[1, 0, 0], [0, np.cos(b), -np.sin(b)], [0, np.sin(b), np.cos(b)]])
    z = np.array([[np.cos(c), -np.sin(c), 0], [np.sin(c), np.cos(c), 0], [0, 0, 1]])
    return z @ x @ y


def placed(P, R, box, wide, high):
    """The points before the eye, so large and so placed that their outline's box is `box` (x0, y0, x1, y1 in pixels of a `wide` by `high` picture)."""
    Q = P @ R.T
    half = np.tan(np.radians(FOV / 2)) * 2 / wide  # of a pixel, at distance 1
    want = np.array(box, float)
    far, at = 3.0 * np.ptp(Q, 0).max(), np.zeros(2)
    mid = (Q.max(0) + Q.min(0)) / 2
    Q = Q - mid
    for _ in range(8):
        d = far - Q[:, 2]
        x, y = (Q[:, 0] + at[0]) / d / half + wide / 2, high / 2 - (Q[:, 1] + at[1]) / d / half
        now = np.array([x.min(), y.min(), x.max(), y.max()])
        big = max(now[2] - now[0], now[3] - now[1]) / max(want[2] - want[0], want[3] - want[1])
        at += np.array([(want[0] + want[2]) - (now[0] + now[2]), (now[1] + now[3]) - (want[1] + want[3])]) / 2 * half * far
        far *= big
        at *= 1.0
    d = far - Q[:, 2]
    return np.stack([(Q[:, 0] + at[0]) / d / half + wide / 2, high / 2 - (Q[:, 1] + at[1]) / d / half], 1), d, (mid, far, at)


@njit(cache=True)
def dotted(xy, z, size):
    """Which point each pixel sees, of a cloud dense enough to cover it."""
    who, near = np.full((size, size), -1, np.int32), np.full((size, size), np.inf, np.float32)
    for k in range(len(z)):
        i, j = int(xy[k, 0]), int(xy[k, 1])
        if 0 <= i < size and 0 <= j < size and z[k] < near[j, i]:
            near[j, i], who[j, i] = z[k], k
    return who


class Pose:
    def __init__(self, P, F, luma, picture, cut, small=128, many=220_000):
        area = np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1)
        rng = np.random.default_rng(1)
        f = rng.choice(len(F), many, p=area / area.sum())
        s = rng.random((many, 2))
        s = np.where(s.sum(1, keepdims=True) > 1, 1 - s, s)
        self.P = P[F[f, 0]] + (P[F[f, 1]] - P[F[f, 0]]) * s[:, :1] + (P[F[f, 2]] - P[F[f, 0]]) * s[:, 1:]
        self.luma, self.small = luma[f], small
        w, h = picture.size
        k = small / max(w, h)
        frame = Image.new("RGB", (small, small)), Image.new("L", (small, small))
        size = (round(w * k), round(h * k))
        frame[0].paste(picture.resize(size, Image.LANCZOS)), frame[1].paste(cut.resize(size, Image.LANCZOS))
        self.on = np.asarray(frame[1]) > 127
        self.photo = np.asarray(frame[0], np.float32) @ np.array([.3, .59, .11], np.float32)
        self.size = size
        j, i = np.nonzero(self.on)
        self.box = i.min(), j.min(), i.max() + 1, j.max() + 1

    def __call__(self, yaw, pitch, roll=0.0, full=False):
        xy, z, where = placed(self.P, turn(yaw, pitch, roll), self.box, *self.size)
        who = dotted(xy, z, self.small)
        there = who >= 0
        both = there & self.on
        same = both.sum() / max((there | self.on).sum(), 1)
        a, b = self.photo[both], self.luma[who[both]]
        like = float(np.corrcoef(a, b)[0, 1]) if both.sum() > 50 and b.std() > 1e-3 and a.std() > 1e-3 else 0.0
        return (same, like, where) if full else same + .5 * max(like, 0)

    def best(self, middle=0, wide=180):
        """`middle`, `wide`: only from this side of the file's front, and so far from it: a bear's outline from behind is much like its front's."""
        seen = {(y, p): self(y, p) for y in range(0, 360, 15) if abs((y - middle + 180) % 360 - 180) <= wide for p in (-10, 5, 20, 35)}
        found = None
        for start in sorted(seen, key=seen.get, reverse=True)[:5]:
            now, much, step = np.array([*start, 0.0]), seen[start], 8.0
            while step > .4:
                tries = [now + step * np.array(d) for d in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1))]
                marks = [self(*t) for t in tries]
                if max(marks) > much + 1e-4:
                    much, now = max(marks), tries[int(np.argmax(marks))]
                else:
                    step /= 2
            if found is None or much > found[0]:
                found = much, now
        return found


@njit(cache=True)
def _root(up, i):
    while up[i] != i:
        up[i] = up[up[i]]
        i = up[i]
    return i


@njit(cache=True)
def pieces(F, many):
    up = np.arange(many)
    for f in range(len(F)):
        a = _root(up, F[f, 0])
        for k in (1, 2):
            b = _root(up, F[f, k])
            up[b] = a
    out = np.empty(len(F), np.int64)
    for f in range(len(F)):
        out[f] = _root(up, F[f, 0])
    return out


def report(P, F, N, luma, seed=0):
    """What is wrong with a form: its pieces, holes, what no eye sees from outside, and how much of a light from one side is in its colours."""
    key = np.round((P - P.min(0)) / np.ptp(P, 0).max() * 2e5).astype(np.int64)
    key = key[:, 0] * 400009 * 400009 + key[:, 1] * 400009 + key[:, 2]
    _, first, back = np.unique(key, return_index=True, return_inverse=True)
    T = back.reshape(-1)[F]
    ok = (T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 2] != T[:, 0])
    T, V = T[ok], P[first]
    cross = np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]])
    area = np.linalg.norm(cross, axis=1) / 2
    of = pieces(T, len(V))
    _, of = np.unique(of, return_inverse=True)
    each = np.sort(np.bincount(of, area))[::-1]
    e = np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), 1)
    e = e[:, 0] * len(V) + e[:, 1]
    _, many = np.unique(e, return_counts=True)
    # Places on the surface, seen from all round: what no eye reaches is inside.
    rng = np.random.default_rng(seed)
    f = rng.choice(len(T), 30000, p=area / area.sum())
    s = rng.random((len(f), 2))
    s = np.where(s.sum(1, keepdims=True) > 1, 1 - s, s)
    at = V[T[f, 0]] + (V[T[f, 1]] - V[T[f, 0]]) * s[:, :1] + (V[T[f, 2]] - V[T[f, 0]]) * s[:, 1:]
    mid, big = (V.max(0) + V.min(0)) / 2, np.linalg.norm(np.ptp(V, 0))
    outside = np.zeros(len(f), bool)
    k = np.arange(48) + .5
    y = 1 - 2 * k / 48
    ways = np.stack([np.sqrt(1 - y * y) * np.cos(2.39996 * k), y, np.sqrt(1 - y * y) * np.sin(2.39996 * k)], 1)
    size = 768
    for w in ways:
        a = np.cross((0, 1, 0) if abs(w[1]) < .9 else (1, 0, 0), w)
        a /= np.linalg.norm(a)
        b = np.cross(w, a)
        look = lambda Q: (np.stack([(Q - mid) @ a / big + .5, (Q - mid) @ b / big + .5], 1) * size, big - (Q - mid) @ w)  # noqa: B023,E731
        xy, z = look(V)
        _, near = shown(xy, z, T, size)
        q, d = look(at)
        i, j = np.clip(q[:, 0].astype(int), 1, size - 2), np.clip(q[:, 1].astype(int), 1, size - 2)
        front = np.max([near[j + dj, i + di] for dj in (-1, 0, 1) for di in (-1, 0, 1)], 0)
        outside |= d < front + .004 * big
    n = cross[f] / np.maximum(np.linalg.norm(cross[f], axis=1, keepdims=True), 1e-20)
    light = luma[np.flatnonzero(ok)[f]][outside]
    A = np.c_[np.ones(outside.sum()), n[outside]]
    fit = np.linalg.lstsq(A, light, rcond=None)[0]
    return dict(triangles=len(F), points=len(V), pieces=int(len(each)), loose_share=round(float(1 - each[0] / each.sum()), 4), open_edges=round(float((many == 1).mean()), 5), crossed_edges=round(float((many > 2).mean()), 5),
                never_seen=round(float(1 - outside.mean()), 3), light_from_one_side=round(float(np.linalg.norm(fit[1:]) / max(fit[0], 1e-6)), 3), light_from=[round(float(v), 2) for v in fit[1:] / max(np.linalg.norm(fit[1:]), 1e-9)])


def level(Q, F, up, most=40):
    """The turn that sets a thing down on what it would rest on, of the places near to how the picture has it: of its hull's faces the one that its weight
    stands over. `up`: the height of the picture's eye that the search begins with."""
    from scipy.spatial import ConvexHull
    a, b, c = Q[F[:, 0]], Q[F[:, 1]], Q[F[:, 2]]
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
    weight = ((a + b + c) / 3 * area[:, None]).sum(0) / area.sum()
    guess = turn(0, up).T
    down = guess.T @ np.array([0, -1.0, 0])
    h = ConvexHull(Q)
    best = None
    for f, (n, d) in zip(h.simplices, zip(h.equations[:, :3], h.equations[:, 3])):
        angle = np.degrees(np.arccos(np.clip(n @ down, -1, 1)))
        if angle > most or (best and angle >= best[0]):
            continue
        foot = weight - n * (n @ weight + d)
        x, y, z = Q[f]
        w = np.linalg.lstsq(np.c_[np.stack([x, y, z]), np.ones(3)].T, np.r_[foot, 1], rcond=None)[0]
        if w.min() > -1e-3:
            best = angle, -n
    y = best[1] if best else -down
    z = np.array([0, 0, 1.0]) - y * y[2]
    z /= np.linalg.norm(z)
    return np.stack([np.cross(y, z), y, z])


class Whole(glb.Glb):
    """The file's one mesh with its material's pictures; several materials are told and the first with a picture is taken."""

    def picture(self, use):
        if use is None:
            return None
        t = self.json["textures"][use["index"]]
        i = t.get("extensions", {}).get("EXT_texture_webp", {}).get("source", t.get("source"))
        im = self.json["images"][i]
        return Image.open(io.BytesIO(self.view(im["bufferView"])))

    def pictures(self):
        used = [p.get("material", 0) for m in self.json["meshes"] for p in m["primitives"]]
        mats = self.json.get("materials", [{}])
        m = next((mats[i] for i in used if "baseColorTexture" in mats[i].get("pbrMetallicRoughness", {})), mats[used[0]])
        p = m.get("pbrMetallicRoughness", {})
        return m, dict(colour=self.picture(p.get("baseColorTexture")), gloss=self.picture(p.get("metallicRoughnessTexture")), relief=self.picture(m.get("normalTexture")), occlusion=self.picture(m.get("occlusionTexture"))), len(set(used))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("file", type=Path), a.add_argument("picture", type=Path), a.add_argument("cut", type=Path), a.add_argument("out", type=Path)
    a.add_argument("--up", type=float, default=0), a.add_argument("--fix"), a.add_argument("--around", default="0:180", help="the side of the file where its front is known to be, and how far from it to look, in degrees")
    a = a.parse_args()
    t0 = time.time()
    g = Whole(a.file)
    refused = [x for x in g.json.get("extensionsRequired", []) if x not in ("EXT_texture_webp", "KHR_texture_transform", "KHR_mesh_quantization")]
    if refused:
        raise SystemExit(f"{a.file}: needs {refused}")
    P, F, N, uv = g.mesh()
    m, pictures, mats = g.pictures()
    N = glb.normals_of(P, F) if N is None else N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    if pictures["colour"] is not None:
        c = np.asarray(pictures["colour"].convert("L").resize((1024, 1024), Image.BOX), np.float32)
        mid = uv[F].mean(1) % 1.0001
        luma = c[np.clip((mid[:, 1] * 1024).astype(int), 0, 1023), np.clip((mid[:, 0] * 1024).astype(int), 0, 1023)]
    else:
        luma = np.full(len(F), 128, np.float32)
    said = dict(file=a.file.name, bytes=a.file.stat().st_size, materials=mats, size=[round(float(v), 4) for v in np.ptp(P, 0)], lowest=round(float(P[:, 1].min()), 4), middle=[round(float(v), 4) for v in (P.max(0) + P.min(0)) / 2],
                pictures={k: [*v.size, v.mode, v.format] for k, v in pictures.items() if v is not None}, extensions=g.json.get("extensionsUsed", []), skins=len(g.json.get("skins", [])), meshes=len(g.json["meshes"]))
    said |= report(P, F, N, luma)
    if pictures["gloss"] is not None:
        r = np.asarray(pictures["gloss"].convert("RGB").resize((256, 256), Image.BOX), float)
        used = r.sum(2) > 0
        said |= dict(rough=[round(float(v) / 255, 2) for v in np.percentile(r[..., 1][used], (10, 50, 90))], metal=round(float(r[..., 2][used].mean()) / 255, 2))
    pose = Pose(P, F, luma, Image.open(a.picture).convert("RGB"), Image.open(a.cut).convert("L"))
    way = np.array([float(v) for v in a.fix.split(",")]) if a.fix else pose.best(*map(float, a.around.split(":")))[1]
    same, like, _ = pose(*way, full=True)
    _, _, (mid, far, at) = placed(P, turn(*way), pose.box, *pose.size)
    said |= dict(yaw=round(float(way[0]) % 360, 1), pitch=round(float(way[1]), 1), roll=round(float(way[2]), 1), outline=round(float(same), 3), colours_alike=round(like, 3))
    # To the picture's frame, then set down as it stands by itself, turned to where the picture looks from.
    R = turn(*way)
    Q = P @ R.T - mid
    wide = pose.size[0]
    half = np.tan(np.radians(FOV / 2)) * 2 / wide
    one = max(pose.box[2] - pose.box[0], pose.box[3] - pose.box[1]) * half * far  # the outline's longer side
    L = level(Q, F, a.up)
    said["eye_above"] = round(float(np.degrees(np.arcsin(np.clip((L @ np.array([0, 0, 1.0]))[1], -1, 1)))), 1)  # how high the picture's eye is above the thing's own level
    said["leans"] = round(float(np.degrees(np.arccos(np.clip((L @ R @ np.array([0, 1.0, 0]))[1], -1, 1)))), 1)  # how far the file's own upright is from how it stands
    Q, n = Q @ L.T / one, N @ R.T @ L.T
    Q -= [(Q[:, 0].max() + Q[:, 0].min()) / 2, Q[:, 1].min(), (Q[:, 2].max() + Q[:, 2].min()) / 2]
    said["stands"] = [round(float(v), 3) for v in np.ptp(Q, 0)]
    w = glb.Writer()
    prim = {"attributes": {"POSITION": w.array(Q.astype(np.float32), "VEC3", bounds=True, target=34962), "NORMAL": w.array(n.astype(np.float32), "VEC3", target=34962)}, "indices": w.array(F.astype(np.uint32).ravel(), "SCALAR", target=34963), "material": 0}
    look = {"metallicFactor": m.get("pbrMetallicRoughness", {}).get("metallicFactor", 1.0), "roughnessFactor": m.get("pbrMetallicRoughness", {}).get("roughnessFactor", 1.0)}
    mat = {"name": "thing", "pbrMetallicRoughness": look, "doubleSided": True}
    w.json |= {"images": [], "textures": [], "samplers": [{}]}
    if uv is not None:
        prim["attributes"]["TEXCOORD_0"] = w.array(uv.astype(np.float32), "VEC2", target=34962)
        for k, where, name in (("colour", look, "baseColorTexture"), ("gloss", look, "metallicRoughnessTexture"), ("relief", mat, "normalTexture")):
            if pictures[k] is not None:
                b = io.BytesIO()
                pictures[k].convert("RGB").save(b, "PNG", compress_level=3) if k != "colour" else pictures[k].convert("RGB").save(b, "JPEG", quality=97, subsampling=0)
                w.json["images"].append({"mimeType": "image/png" if k != "colour" else "image/jpeg", "bufferView": w.view(b.getvalue())})
                w.json["textures"].append({"source": len(w.json["images"]) - 1, "sampler": 0})
                where[name] = {"index": len(w.json["textures"]) - 1}
                if k == "relief":
                    where[name]["scale"] = m["normalTexture"].get("scale", 1.0)
    w.json |= {"materials": [mat], "meshes": [{"name": "thing", "primitives": [prim]}], "nodes": [{"name": "thing", "mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0}
    a.out.parent.mkdir(parents=True, exist_ok=True)
    w.write(a.out)
    said["seconds"] = round(time.time() - t0)
    a.out.with_suffix(".json").write_text(json.dumps(said))
    # What was matched, side by side, for the eye.
    side = 480
    big = Pose(P, F, luma, Image.open(a.picture).convert("RGB"), Image.open(a.cut).convert("L"), side)
    xy, z, _ = placed(P, R, big.box, *big.size)
    who, _ = shown(xy, z, F, side)
    draw = np.where(who >= 0, luma[who], 200).astype(np.uint8)
    photo = np.asarray(Image.open(a.picture).convert("L").resize(big.size, Image.LANCZOS))
    page = np.full((side, 2 * side), 200, np.uint8)
    page[: photo.shape[0], : photo.shape[1]], page[:, side:] = photo, draw
    Image.fromarray(page[: big.size[1]]).save(a.out.with_suffix(".jpg"), quality=85)
    print(json.dumps(said), flush=True)


if __name__ == "__main__":
    main()
