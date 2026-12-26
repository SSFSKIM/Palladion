"""A desk lamp as a figure's file: a body without face, hands or feet, told what to do in the words of the others.

    PALLADION_FIGURES=<folder of figure files> python3 tools/figures/lamp.py <folder of figure files>/lamp

It writes a small glTF as any modeller would, reads that by `palladion.figures.vrm`, and puts a card beside it. Nothing of the lamp is known anywhere else."""
import json
import struct
import sys
import tempfile
from pathlib import Path

import numpy as np

from palladion.figures import vrm

RED, METAL, WHITE, GLOW = 0, 1, 2, 3
MATERIALS = [dict(name="lacquer", pbrMetallicRoughness=dict(baseColorFactor=[.55, .035, .02, 1], metallicFactor=0, roughnessFactor=.28)),
             dict(name="steel", pbrMetallicRoughness=dict(baseColorFactor=[.62, .60, .57, 1], metallicFactor=1, roughnessFactor=.3)),
             dict(name="enamel", pbrMetallicRoughness=dict(baseColorFactor=[.85, .82, .75, 1], metallicFactor=0, roughnessFactor=.4), doubleSided=True),
             dict(name="bulb", pbrMetallicRoughness=dict(baseColorFactor=[1, .9, .7, 1], metallicFactor=0, roughnessFactor=.3), emissiveFactor=[1, .78, .45], extensions=dict(KHR_materials_emissive_strength=dict(emissiveStrength=6)))]
#: Where each bone stands: the foot, the two arms' joints, the neck, and the tip of the cable that hangs behind. It faces -y, up is z.
FOOT, KNEE, ELBOW, NECK = np.array([0, .02, 0.]), np.array([0, .02, .035]), np.array([0, .13, .225]), np.array([0, -.03, .39])
BONES = {"foot": (None, FOOT), "lower arm": ("foot", KNEE), "upper arm": ("lower arm", ELBOW), "shade": ("upper arm", NECK),
         "cord 1": ("upper arm", ELBOW + (0, .012, .0)), "cord 2": ("cord 1", ELBOW + (0, .035, -.05)), "cord 3": ("cord 2", ELBOW + (0, .045, -.105)), "cord 4": ("cord 3", ELBOW + (0, .045, -.16))}
CARD = """# A desk lamp, made by `tools/figures/lamp.py`: a figure that is no person.
sides = ["left", "right"]
face_middle = [0.0, -0.13, 0.385]

[body]
hips = "foot"
chest = "lower arm"
neck = "upper arm"
head = [["shade", 1.0]]

[eyes]                                         # it looks with its whole shade
left = ["shade", 0.0, -0.10, 0.385]
right = ["shade", 0.0, -0.10, 0.385]
reach = [0.5, 0.5, 0.5]

[places]
bulb = ["shade", 0.0, -0.075, 0.385]

[hangs]
cord = { bones = ["cord 1", "cord 2", "cord 3", "cord 4"], to = [0.0, 0.17, 0.02], gives = [0.4, 0.5, 0.5, 0.5], falls = 0.0, swings = [2.4, 0.25] }
"""


class Shape:
    def __init__(self):
        self.parts = {}

    def add(self, bone, look, P, tris):
        ps, ts = self.parts.setdefault((bone, look), ([], []))
        ts.append(tris + sum(map(len, ps))), ps.append(P)

    def turned(self, bone, look, profile, at, along, n=48):
        """A profile `[(how far along, radius), ...]` turned about a line."""
        z = np.asarray(along, float) / np.linalg.norm(along)
        x = np.cross(z, (0, 0, 1) if abs(z[2]) < .9 else (1, 0, 0))
        x /= np.linalg.norm(x)
        y, a = np.cross(z, x), np.arange(n) / n * 2 * np.pi
        rows = [np.asarray(at) + s * z + r * (np.cos(a)[:, None] * x + np.sin(a)[:, None] * y) for s, r in profile]
        i, j = np.meshgrid(np.arange(len(rows) - 1), np.arange(n), indexing="ij")
        p, q = i * n + j, i * n + (j + 1) % n
        self.add(bone, look, np.concatenate(rows), np.stack([np.stack([p, q, q + n], -1), np.stack([p, q + n, p + n], -1)], 2).reshape(-1, 3))

    def rod(self, bone, look, a, b, r, n=20):
        long = np.linalg.norm(b - a)
        self.turned(bone, look, [(-r * .02, 1e-5), (0, r * .8), (r * .2, r), (long - r * .2, r), (long, r * .8), (long + r * .02, 1e-5)], a, b - a, n)

    def ball(self, bone, look, at, r, n=28):
        t = np.linspace(0, np.pi, 17)
        self.turned(bone, look, [(-r * np.cos(v), max(r * np.sin(v), 1e-5)) for v in t], at, (1, 0, 0), n)


def lamp() -> Shape:
    s, up = Shape(), (0, 0, 1)
    s.turned("foot", RED, [(0, 1e-5), (0, .082), (.004, .085), (.012, .085), (.018, .080), (.024, .062), (.029, .030), (.031, 1e-5)], FOOT, up, 64)
    for bone, a, b in (("lower arm", KNEE, ELBOW), ("upper arm", ELBOW, NECK)):
        for x in (-.011, .011):
            s.rod(bone, METAL, a + (x, 0, 0), b + (x, 0, 0), .0042)
    for bone, at in (("foot", KNEE), ("lower arm", ELBOW), ("upper arm", NECK)):
        s.turned(bone, RED, [(-.019, 1e-5), (-.019, .010), (-.017, .012), (.017, .012), (.019, .010), (.019, 1e-5)], at, (1, 0, 0), 32)
    ahead, back = np.array([0, -1., 0]), NECK + (0, .012, -.005)
    outside = [(-.012, 1e-5), (-.012, .014), (-.008, .019), (.022, .023), (.030, .030), (.055, .048), (.092, .066), (.108, .070), (.110, .0705)]
    s.turned("shade", RED, outside, back, ahead, 72)
    s.turned("shade", WHITE, [(.110, .0705), (.108, .0675), (.092, .063), (.055, .045), (.034, .030), (.030, 1e-5)], back, ahead, 72)
    s.turned("shade", GLOW, [(.034, .012), (.050, .014), (.062, .021), (.074, .0245), (.086, .021), (.094, .012), (.097, 1e-5)], back, ahead, 32)
    ends = [BONES[f"cord {i}"][1] for i in (1, 2, 3, 4)] + [np.array([0, .17, .02])]
    for i, (a, b) in enumerate(zip(ends, ends[1:])):
        s.rod(f"cord {i + 1}", METAL if i == 3 else WHITE, a, b, .0026 if i < 3 else .0034, 12)
        s.ball(f"cord {i + 1}", WHITE, a, .0026, 12)
    return s


def glb(shape: Shape) -> bytes:
    """As glTF has it: y up, looking along z."""
    turn = lambda P: np.stack([P[:, 0], P[:, 2], -P[:, 1]], 1).astype(np.float32)  # noqa: E731
    body, views, accessors, names = b"", [], [], list(BONES)

    def put(a, kind, **more):
        nonlocal body
        a = np.ascontiguousarray(a)
        views.append(dict(buffer=0, byteOffset=len(body), byteLength=a.nbytes))
        accessors.append(dict(bufferView=len(views) - 1, componentType={"f": 5126, "H": 5123, "I": 5125}[a.dtype.char], count=len(a), type=kind, **more))
        body += a.tobytes() + b"\0" * (-a.nbytes % 4)
        return len(accessors) - 1

    prims = {}
    for (bone, look), (ps, ts) in shape.parts.items():
        prims.setdefault(look, []).append((names.index(bone), np.concatenate(ps), np.concatenate(ts)))
    meshes = []
    for look, parts in sorted(prims.items()):
        P, starts = np.concatenate([p for _, p, _ in parts]), np.cumsum([0] + [len(p) for _, p, _ in parts])
        J = np.concatenate([np.tile(np.array([b, 0, 0, 0], np.uint16), (len(p), 1)) for b, p, _ in parts])
        T = np.concatenate([t + k for (_, _, t), k in zip(parts, starts)]).astype(np.uint32).ravel()
        meshes.append(dict(name=MATERIALS[look]["name"], primitives=[dict(attributes=dict(POSITION=put(turn(P), "VEC3"), JOINTS_0=put(J, "VEC4"), WEIGHTS_0=put(np.tile(np.array([1, 0, 0, 0], np.float32), (len(P), 1)), "VEC4")), indices=put(T, "SCALAR"), material=look)]))
    at = {n: turn(np.array([p]))[0].astype(float) for n, (_, p) in BONES.items()}
    back = np.repeat(np.eye(4, dtype=np.float32)[None], len(names), 0)
    back[:, 3, :3] = [-at[n] for n in names]  # columns first
    nodes = [dict(name=n, translation=(at[n] - (at[up] if up else 0)).tolist(), children=[i for i, m in enumerate(names) if BONES[m][0] == n]) for n, (up, _) in BONES.items()]
    nodes = [{k: v for k, v in n.items() if v != []} for n in nodes] + [dict(name=m["name"], mesh=i, skin=0) for i, m in enumerate(meshes)]
    g = dict(asset=dict(version="2.0", generator="tools/figures/lamp.py"), scene=0, scenes=[dict(nodes=[0, *range(len(names), len(nodes))])], nodes=nodes, meshes=meshes, materials=MATERIALS, extensionsUsed=["KHR_materials_emissive_strength"],
             skins=[dict(joints=list(range(len(names))), inverseBindMatrices=put(back.reshape(-1, 16), "MAT4"))], accessors=accessors, bufferViews=views, buffers=[dict(byteLength=len(body))])
    text = json.dumps(g).encode()
    text += b" " * (-len(text) % 4)
    return b"glTF" + struct.pack("<II", 2, 28 + len(text) + len(body)) + struct.pack("<I", len(text)) + b"JSON" + text + struct.pack("<I", len(body)) + b"BIN\0" + body


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = Path(sys.argv[1])
    with tempfile.TemporaryDirectory() as d:
        (Path(d) / "lamp.glb").write_bytes(glb(lamp()))
        vrm.Source(Path(d) / "lamp.glb").write(folder)
    (folder / f"{folder.name}.card.toml").write_text(CARD)
    print(folder)
