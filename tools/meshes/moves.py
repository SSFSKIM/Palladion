"""Bones in a GLB, seen: what each moves (colours) with the skeleton over it, then its clip at five moments, from the side and from the front, in clay.

    python3 moves.py out.jpg a.glb[:clip.glb[#k]] ... [--front x|z] [--high 420] [--bend 25]

A file without a clip is bent: every bone by `--bend` degrees at once about the axis across the thing, to see where the skin tears."""
import argparse
import colorsys
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, next(str(p) for p in (Path(__file__).resolve().parent / "gen", Path(__file__).resolve().parent.parent / "people/generate") if p.exists()))
import glb  # noqa: E402
from stood import shown  # noqa: E402


def spin(q):
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def local(n, now={}):
    m = np.eye(4)
    if "matrix" in n and not now:
        return np.array(n["matrix"], float).reshape(4, 4).T
    get = lambda k, d: np.array(now.get(k, n.get(k, d)), float)  # noqa: E731
    m[:3, :3] = spin(get("rotation", (0, 0, 0, 1))) * get("scale", (1, 1, 1))
    m[:3, 3] = get("translation", (0, 0, 0))
    return m


class Rig:
    def __init__(self, path):
        g = self.g = glb.Glb(path)
        self.nodes, self.skin = g.json["nodes"], g.json["skins"][0]
        prim = next(p for m in g.json["meshes"] for p in m["primitives"] if "JOINTS_0" in p["attributes"])
        a = prim["attributes"]
        self.P, self.F = np.asarray(g.array(a["POSITION"]), float), np.asarray(g.array(prim["indices"])).reshape(-1, 3).astype(np.int64)
        self.J, self.W = np.asarray(g.array(a["JOINTS_0"])).astype(int), np.asarray(g.array(a["WEIGHTS_0"]), float)
        self.W /= np.maximum(self.W.sum(1, keepdims=True), 1e-9)
        self.inverse = np.asarray(g.array(self.skin["inverseBindMatrices"]), float).reshape(-1, 4, 4).transpose(0, 2, 1)
        self.above = {c: i for i, n in enumerate(self.nodes) for c in n.get("children", ())}

    def places(self, now={}, more={}):
        out = {}

        def at(i):
            if i not in out:
                m = local(self.nodes[i], now.get(i, {})) @ more.get(i, np.eye(4))
                out[i] = at(self.above[i]) @ m if i in self.above else m
            return out[i]
        return np.stack([at(j) for j in self.skin["joints"]])

    def points(self, M):
        T = M @ self.inverse
        H = np.c_[self.P, np.ones(len(self.P))]
        return sum(self.W[:, k, None] * np.einsum("nij,nj->ni", T[self.J[:, k]], H)[:, :3] for k in range(self.J.shape[1]))

    def clip(self, t, which=0):
        """A clip's own values at `t` of its length (0 to 1)."""
        a, now, long = self.g.json["animations"][which], {}, 0
        for s in a["samplers"]:
            long = max(long, float(np.asarray(self.g.array(s["input"])).max()))
        for c in a["channels"]:
            s = a["samplers"][c["sampler"]]
            x, y = np.asarray(self.g.array(s["input"]), float).ravel(), np.asarray(self.g.array(s["output"]), float)
            if s.get("interpolation") == "CUBICSPLINE":
                y = y.reshape(len(x), 3, -1)[:, 1]
            k = min(int(np.searchsorted(x, t * long)), len(x) - 1)
            j = max(k - 1, 0)
            u = 0 if k == j else (t * long - x[j]) / (x[k] - x[j])
            b = y[k] if np.dot(y[k], y[j]) >= 0 or c["target"]["path"] != "rotation" else -y[k]
            now.setdefault(c["target"]["node"], {})[c["target"]["path"]] = y[j] * (1 - np.clip(u, 0, 1)) + b * np.clip(u, 0, 1)
        return now, long


def drawn(P, F, base, side, box, high):
    """In clay, orthographic; `side`: the axes across, up and towards us with signs."""
    V = P @ side.T
    lo, big = box
    k = (high - 20) / big
    xy = np.stack([high / 2 + (V[:, 0] - lo[0]) * k, high - 10 - (V[:, 1] - lo[1]) * k], 1).astype(np.float32)
    who, _ = shown(xy, (-V[:, 2]).astype(np.float32), F, high)
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    light = np.clip(np.abs(n[:, 2]) * .55 + np.clip(n @ np.array([-.4, .8, .45]), 0, 1) * .5 + .12, 0, 1)
    im = np.full((high, high, 3), 44.0)
    on = who >= 0
    im[on] = (base * light[:, None])[who[on]]
    return Image.fromarray(im.astype(np.uint8)), lambda p: np.stack([high / 2 + ((p @ side.T)[:, 0] - lo[0]) * k, high - 10 - ((p @ side.T)[:, 1] - lo[1]) * k], 1)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("out"), a.add_argument("files", nargs="+"), a.add_argument("--front", default="z"), a.add_argument("--high", type=int, default=420), a.add_argument("--bend", type=float, default=25)
    a = a.parse_args()
    rows = []
    for f in a.files:
        front, f = (f[0], f[2:]) if f[1:2] == "=" else (a.front, f)
        still, _, moving = f.partition(":")
        moving, _, which = moving.partition("#")
        which = int(which or 0)
        r = Rig(still)
        rest = r.points(r.places())
        fw = {"z": np.array([0, 0, 1.0]), "x": np.array([1.0, 0, 0])}[front]
        up = np.array([0, 1.0, 0])
        across = np.cross(up, fw)
        sides = np.stack([-fw, up, across]), np.stack([across, up, fw])  # from its left, from the front
        big = float(np.ptp(rest, 0).max()) * 1.12
        mid = (rest.max(0) + rest.min(0)) / 2
        boxes = [((s @ mid)[0], (rest @ s.T)[:, 1].min() - .03 * big, big) for s in sides]
        names = [r.nodes[j].get("name", str(j)) for j in r.skin["joints"]]
        most = r.J[np.arange(len(r.J)), r.W.argmax(1)][r.F[:, 0]]
        tint = np.array([colorsys.hsv_to_rgb(i * .381 % 1, .6, 1) for i in range(len(names))]) * 255
        joints = r.places()[:, :3, 3]
        area = np.linalg.norm(np.cross(rest[r.F[:, 1]] - rest[r.F[:, 0]], rest[r.F[:, 2]] - rest[r.F[:, 0]]), axis=1)
        share = np.bincount(most, area, len(names)) / area.sum()
        print(still, len(names), "bones", {n: round(float(s), 3) for n, s in zip(names, share)})
        m = Rig(moving) if moving else r
        moments = []
        if m.g.json.get("animations"):
            for t in (0, .2, .4, .6, .8):
                now, long = m.clip(t, which)
                moments.append(m.points(m.places(now)))
            print("   clip", m.g.json["animations"][which].get("name"), long, "s", len(m.g.json["animations"][which]["channels"]), "channels")
        else:
            for t in (-1, 1):
                c, s = np.cos(np.radians(a.bend * t)), np.sin(np.radians(a.bend * t))
                M = r.places()
                more = {}
                for j, w in zip(r.skin["joints"], M):
                    if j in r.above and r.above[j] in r.skin["joints"]:
                        x = np.linalg.inv(w[:3, :3]) @ across
                        x /= np.linalg.norm(x)
                        K = np.array([[0, -x[2], x[1]], [x[2], 0, -x[0]], [-x[1], x[0], 0]])
                        more[j] = np.eye(4)
                        more[j][:3, :3] = np.eye(3) + s * K + (1 - c) * K @ K
                moments.append(r.points(r.places({}, more)))
        for s, (x, low, _) in zip(sides, boxes):
            line = []
            im, on = drawn(rest, r.F, tint[most], s, ((x, low), big), a.high)
            d = ImageDraw.Draw(im)
            j = on(joints)
            inside = {c: r.skin["joints"].index(p) for c, p in ((k, r.above.get(n)) for k, n in enumerate(r.skin["joints"])) if p in r.skin["joints"]}
            for c, p in inside.items():
                d.line([tuple(j[p]), tuple(j[c])], fill=(255, 255, 255), width=2)
            for q in j:
                d.ellipse([q[0] - 3, q[1] - 3, q[0] + 3, q[1] + 3], fill=(255, 40, 30))
            d.text((4, 2), f"{'/'.join(Path(still).parts[-2:])}  {len(names)} bones", fill=(255, 255, 255))
            line.append(im)
            for p in moments:
                k = float(np.ptp(p, 0).max()) / float(np.ptp(rest, 0).max())
                p = p / k if k > 5 or k < .2 else p
                line.append(drawn(p, r.F if len(p) == len(rest) else m.F, np.full((len(m.F), 3), 215.0), s, ((x, low), big), a.high)[0])
            rows.append(line)
    n = max(map(len, rows))
    page = Image.new("RGB", (n * a.high, len(rows) * a.high))
    for y, line in enumerate(rows):
        for x, im in enumerate(line):
            page.paste(im, (x * a.high, y * a.high))
    page.save(a.out, quality=88)


if __name__ == "__main__":
    main()
