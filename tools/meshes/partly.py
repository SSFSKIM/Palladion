"""What a service's cutter made of a thing: every part in its own colour, whole and pulled apart, from the front and from behind.   python3 apart.py out.jpg a.glb ... [--high 560]"""
import argparse
import colorsys
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from moves import drawn, glb, local

a = argparse.ArgumentParser(description=__doc__)
a.add_argument("out"), a.add_argument("files", nargs="+"), a.add_argument("--high", type=int, default=560), a.add_argument("--front", default="z")
a = a.parse_args()
rows = []
for f in a.files:
    front, f = (f[0], f[2:]) if f[1:2] == "=" else (a.front, f)
    g = glb.Glb(Path(f))
    nodes, parts = g.json["nodes"], []

    def walk(i, m):
        n = nodes[i]
        m = m @ local(n)
        for k, p in enumerate(g.json["meshes"][n["mesh"]]["primitives"] if "mesh" in n else ()):
            acc = g.json["accessors"][p["attributes"]["POSITION"]]
            P = np.asarray(g.array(p["attributes"]["POSITION"]), float)
            if acc.get("normalized"):
                P = P / {5120: 127, 5121: 255, 5122: 32767, 5123: 65535}[acc["componentType"]] if np.abs(P).max() > 1.001 else P
            parts.append((n.get("name") or g.json["meshes"][n["mesh"]].get("name") or str(i), P @ m[:3, :3].T + m[:3, 3], np.asarray(g.array(p["indices"])).reshape(-1, 3).astype(np.int64)))
        for c in n.get("children", ()):
            walk(c, m)
    for i in g.json["scenes"][g.json.get("scene", 0)]["nodes"]:
        walk(i, np.eye(4))
    fw, up = {"z": np.array([0, 0, 1.0]), "x": np.array([1.0, 0, 0])}[front], np.array([0, 1.0, 0])
    P = np.concatenate([p for _, p, _ in parts])
    at = np.cumsum([0] + [len(p) for _, p, _ in parts])
    F = np.concatenate([x + o for (_, _, x), o in zip(parts, at)])
    of = np.repeat(np.arange(len(parts)), [len(x) for _, _, x in parts])
    tint = np.array([colorsys.hsv_to_rgb(i * .381 % 1, .35 + .4 * (i % 2), 1) for i in range(len(parts))]) * 255
    mid = (P.max(0) + P.min(0)) / 2
    away = P + np.repeat(np.stack([((p.max(0) + p.min(0)) / 2 - mid) * .8 for _, p, _ in parts]), np.diff(at), axis=0)
    line = []
    for Q in (P, away):
        for w in (fw, -fw):
            side = np.stack([np.cross(up, w), up, w])
            V = Q @ side.T
            big = float(np.ptp(V[:, :2], 0).max()) * 1.05
            line.append(drawn(Q, F, tint[of], side, (((V[:, 0].max() + V[:, 0].min()) / 2, V[:, 1].min()), big), a.high)[0])
    ImageDraw.Draw(line[0]).text((4, 2), f"{'/'.join(Path(f).parts[-3:-1])}: {len(parts)} parts, {len(F)} triangles", fill=(255, 255, 255))
    print(f, len(parts), [(n, len(x)) for n, _, x in parts][:60])
    rows.append(line)
page = Image.new("RGB", (4 * a.high, len(rows) * a.high))
for y, line in enumerate(rows):
    for x, im in enumerate(line):
        page.paste(im, (x * a.high, y * a.high))
page.save(a.out, quality=88)
