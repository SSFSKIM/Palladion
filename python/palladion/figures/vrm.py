"""A VRM or a glTF figure as a figure's file, with a first draft of its card.

    python3 -m palladion.figures figure.glb <folder>/<name> [--height 1.2] [--turn 180]

VRM 1 and 0 are read, and any glTF with a skin; of a glTF without VRM's names for the bones the card is a list of its bones, to be written by hand.
`--height` is how high it stands in metres, `--turn` by how many degrees to its left it is turned, for a file that doesn't face its z. Bones get the
names that VRM gives them (`leftUpperArm`), the others keep the file's. At rest every bone stands straight in the figure's space, which faces -y
with its left at x and up at z. Shape keys are numbers of a control `keys`."""
from __future__ import annotations

import argparse
import json
import re
import struct
import subprocess
import warnings
from pathlib import Path

import numpy as np

from . import files
from . import turns as T
from .words import FACE, SIDED

_TYPES = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
_WIDE = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


class Glb:
    """A binary glTF: its JSON, and its arrays by number."""

    def __init__(self, path):
        b = Path(path).read_bytes()
        if b[:4] != b"glTF":
            raise ValueError(f"{path} is no binary glTF")
        n = struct.unpack("<I", b[12:16])[0]
        self.json = json.loads(b[20:20 + n])
        self.body = b[28 + n:]

    def view(self, i):
        v = self.json["bufferViews"][i]
        return self.body[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]

    def array(self, i):
        a = self.json["accessors"][i]
        kind, k = np.dtype(_TYPES[a["componentType"]]), _WIDE[a["type"]]

        def read(of, n, kind, k):
            v = self.json["bufferViews"][of["bufferView"]]
            step = v.get("byteStride") or kind.itemsize * k
            at = v.get("byteOffset", 0) + of.get("byteOffset", 0)
            raw = np.frombuffer(self.body, np.uint8, (n - 1) * step + kind.itemsize * k, at)
            return np.lib.stride_tricks.as_strided(raw, (n, kind.itemsize * k), (step, 1)).copy().view(kind)

        out = read(a, a["count"], kind, k) if "bufferView" in a else np.zeros((a["count"], k), kind)
        if s := a.get("sparse"):
            at = read(s["indices"], s["count"], np.dtype(_TYPES[s["indices"]["componentType"]]), 1)[:, 0]
            out[at] = read(s["values"], s["count"], kind, k)
        if a.get("normalized"):
            out = np.maximum(out / np.iinfo(kind).max, -1.0)
        return out[:, 0] if k == 1 else out

    def picture(self, texture):
        """A texture's picture, h x w x 4 of 8 bits."""
        g = self.json
        t = g["textures"][texture]
        im = g["images"][t.get("source", t.get("extensions", {}).get("EXT_texture_webp", {}).get("source"))]
        data = self.view(im["bufferView"])
        run = lambda *a: subprocess.run([*a], input=data, capture_output=True, check=True).stdout  # noqa: E731
        size = run("ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height", "-of", "csv=p=0", "-i", "pipe:0").decode().strip().split(",")
        return np.frombuffer(run("ffmpeg", "-v", "error", "-i", "pipe:0", "-f", "rawvideo", "-pix_fmt", "rgba", "-"), np.uint8).reshape(int(size[1]), int(size[0]), 4)


def _matrix(n):
    if "matrix" in n:
        return np.array(n["matrix"], float).reshape(4, 4).T
    M = np.eye(4)
    x, y, z, w = n.get("rotation", (0, 0, 0, 1))
    M[:3, :3] = T.from_quat(np.array([[w, x, y, z]]))[0] * np.array(n.get("scale", (1, 1, 1)))
    M[:3, 3] = n.get("translation", (0, 0, 0))
    return M


class Source:
    """What a VRM or glTF says, in the figure's own space."""

    def __init__(self, path, height: float | None = None, turn: float = 0.0):
        self.file = f = Glb(path)
        g = f.json
        x = g.get("extensions", {})
        self.vrm = x.get("VRMC_vrm") or x.get("VRM") or {}
        self.springs, self.loose = x.get("VRMC_springBone") or {}, self.vrm.get("secondaryAnimation", {})
        self.version = 1 if "VRMC_vrm" in x else 0 if "VRM" in x else None
        # glTF has y up; VRM 1 looks to its z, and VRM 0 the other way.
        self.turn = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], float)
        if self.version == 0:
            self.turn = np.diag([-1., -1, 1]) @ self.turn
        self.turn = T.about(2, np.radians([float(turn)]))[0] @ self.turn
        nodes = g["nodes"]
        self.parent = {c: i for i, n in enumerate(nodes) for c in n.get("children", ())}
        self.at = [None] * len(nodes)
        for i in range(len(nodes)):
            self._stands(i)
        hb = self.vrm.get("humanoid", {}).get("humanBones", {})
        self.human = {h["bone"]: h["node"] for h in hb} if isinstance(hb, list) else {k: v["node"] for k, v in hb.items()}
        if self.version == 0:  # its thumb's joints are called otherwise
            for s in ("left", "right"):
                a, b = (self.human.pop(f"{s}Thumb{k}", None) for k in ("Proximal", "Intermediate"))
                self.human |= {k: v for k, v in ((f"{s}ThumbMetacarpal", a), (f"{s}ThumbProximal", b)) if v is not None}
        self.names, taken = {}, set()
        for k, i in self.human.items():
            self.names[i] = k
            taken.add(k)
        for i, n in enumerate(nodes):
            if i not in self.names:
                name = base = n.get("name") or f"node {i}"
                k = 1
                while name in taken:
                    k += 1
                    name = f"{base} {k}"
                self.names[i] = name
                taken.add(name)
        self._meshes()
        if height is not None:
            z = np.concatenate([m["points"][:, 2] for m in self.meshes.values()])
            size = float(height) / float(np.ptp(z))
            self.turn = self.turn * size
            for m in self.meshes.values():
                m["points"], m["keys"] = m["points"] * size, [(k, d * size) for k, d in m["keys"]]

    def _stands(self, i):
        if self.at[i] is None:
            up = self.parent.get(i)
            self.at[i] = _matrix(self.file.json["nodes"][i]) if up is None else self._stands(up) @ _matrix(self.file.json["nodes"][i])
        return self.at[i]

    # -- meshes ----------------------------------------------------------------------------
    def _meshes(self):
        g, f = self.file.json, self.file
        self.meshes, self.key_names, self.used = {}, {}, set()
        for i, n in enumerate(g["nodes"]):
            if "mesh" not in n:
                continue
            m = g["meshes"][n["mesh"]]
            names = (m.get("extras") or {}).get("targetNames") or (m["primitives"][0].get("extras") or {}).get("targetNames") or []
            self.key_names[i] = names = names or self._called(i, n["mesh"], len(m["primitives"][0].get("targets", ())))
            for k, p in enumerate(m["primitives"]):
                name = m.get("name") or n.get("name") or f"mesh {n['mesh']}"
                if len(m["primitives"]) > 1:
                    name += "." + (g["materials"][p["material"]].get("name") or str(k)) if "material" in p else f".{k}"
                while name in self.meshes:
                    name += "'"
                self.meshes[name] = self._part(i, n, p, names) | dict(halfway={k: of for k, of in ((m.get("extras") or {}).get("halfway") or {}).items() if of in names and k in names})

    def _called(self, node, mesh, count):
        """Shape keys that the file gives no names get those of the expressions that are they alone."""
        out = [f"key {k}" for k in range(count)]
        for name, binds in self.expressions(plain=True).items():
            if len(binds) == 1 and binds[0][0] in (node, None) and binds[0][3] in (mesh, None) and binds[0][1] < count:
                out[binds[0][1]] = name
        return out

    def expressions(self, plain=False):
        """VRM's expressions: [(node or None, key, how much, mesh or None)], or by the keys' names."""
        out = {}
        if self.version == 1:
            e = self.vrm.get("expressions", {})
            for name, x in {**e.get("preset", {}), **e.get("custom", {})}.items():
                out[name] = [(b["node"], b["index"], b["weight"], None) for b in x.get("morphTargetBinds", ())]
        elif self.version == 0:
            same = dict(a="aa", i="ih", u="ou", e="ee", o="oh", joy="happy", sorrow="sad", fun="relaxed", blink_l="blinkLeft", blink_r="blinkRight", lookup="lookUp", lookdown="lookDown", lookleft="lookLeft", lookright="lookRight")
            for x in self.vrm.get("blendShapeMaster", {}).get("blendShapeGroups", ()):
                name = x.get("presetName", "unknown")
                name = x["name"] if name in ("unknown", "") else same.get(name, name)
                out[name] = [(None, b["index"], b["weight"] / 100, b["mesh"]) for b in x.get("binds", ())]
        if plain:
            return out
        nodes = self.file.json["nodes"]
        named = {}
        for name, binds in out.items():
            keys = {}
            for node, k, w, mesh in binds:
                for i in [node] if node is not None else [i for i in self.key_names if nodes[i]["mesh"] == mesh]:
                    keys[self.key_names[i][k]] = w
            if keys:
                named[name] = keys
        return named

    def _part(self, i, n, p, names):
        f, at = self.file, p["attributes"]
        if p.get("mode", 4) != 4:
            raise ValueError("a mesh that isn't of triangles")
        P = f.array(at["POSITION"]).astype(float)
        tris = (f.array(p["indices"]).astype(int) if "indices" in p else np.arange(len(P))).reshape(-1, 3)
        N = f.array(at["NORMAL"]).astype(float) if "NORMAL" in at else np.zeros_like(P)
        uv = f.array(at["TEXCOORD_0"]).astype(float) if "TEXCOORD_0" in at else np.zeros((len(P), 2))
        if "COLOR_0" in at and np.ptp(f.array(at["COLOR_0"]).astype(float).reshape(len(P), -1)[:, :3], axis=0).max() > 0:
            warnings.warn(f"{n.get('name', 'a mesh')!r} has colours by its points, which a figure doesn't show: give it them as a picture (bake them to a base colour texture)", stacklevel=2)
        keys = [f.array(t["POSITION"]).astype(float) if "POSITION" in t else np.zeros_like(P) for t in p.get("targets", ())]
        # To where the skin has the points while the bones stand as they do in the file.
        if "skin" in n:
            s = f.json["skins"][n["skin"]]
            J = s["joints"]
            back = f.array(s["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1).astype(float) if "inverseBindMatrices" in s else np.repeat(np.eye(4)[None], len(J), 0)
            M = np.stack([self.at[j] for j in J]) @ back
            joint, w = np.concatenate([f.array(at[k]).astype(int) for k in sorted(at) if k.startswith("JOINTS")], 1), np.concatenate([f.array(at[k]).astype(float) for k in sorted(at) if k.startswith("WEIGHTS")], 1)
            w = w / np.maximum(w.sum(1, keepdims=True), 1e-12)
            B = (M[joint] * w[..., None, None]).sum(1)
            bones = np.array(J)[joint]
        else:
            B, bones, w = np.repeat(self.at[i][None], len(P), 0), np.full((len(P), 1), i), np.ones((len(P), 1))
        go = np.einsum("ij,njk->nik", self.turn, B[:, :3, :3])
        P = np.einsum("nij,nj->ni", go, P) + B[:, :3, 3] @ self.turn.T
        N, keys = T.unit(np.einsum("nij,nj->ni", go, N)), [np.einsum("nij,nj->ni", go, k) for k in keys]
        firsts, new = files.welded(P, N, keys)
        faces = new[tris]
        keep = (faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 2] != faces[:, 0])
        self.used |= set(np.unique(bones[w > 0]).tolist())
        return dict(points=P[firsts], normals=N[firsts], faces=faces[keep], uv=uv[tris[keep]].reshape(-1, 2), bones=bones[firsts], weights=w[firsts], keys=[(names[k], d[firsts]) for k, d in enumerate(keys)],
                    material=f.json["materials"][p["material"]] if "material" in p else {})

    # -- the figure's file -------------------------------------------------------------------
    def bones(self):
        need = set()
        for i in {*self.used, *self.human.values()}:
            while i is not None and i not in need:
                need.add(i)
                i = self.parent.get(i)
        kids = {}
        for c, p in self.parent.items():
            kids.setdefault(p, []).append(c)
        place = lambda i: self.turn @ self.at[i][:3, 3]  # noqa: E731
        out = []
        for i in sorted(need, key=lambda i: (self._deep(i), i)):
            at, up = place(i), self.parent.get(i)
            rest = np.eye(4)
            rest[:3, 3] = at
            below = [np.linalg.norm(place(c) - at) for c in kids.get(i, ()) if c in need]
            out.append(files.bone(self.names[i], self.names[up] if up in need else None, rest, max([.02, *below])))
        return out

    def _deep(self, i):
        return 0 if i not in self.parent else 1 + self._deep(self.parent[i])

    def write(self, folder):
        from palladion_materializer import signs

        folder = Path(folder)
        folder.mkdir(parents=True, exist_ok=True)
        name = folder.name
        A, meta, looks, pictures = {}, {}, {}, {}
        for n, m in self.meshes.items():
            a, meta[n] = files.mesh_data(m, self.names.__getitem__, m["material"].get("name", ""))
            A |= {f"{n}/{k}": v for k, v in a.items()}
            looks[n] = self._look(m["material"], pictures)
        rig = files.rig_data(name, self.bones(), {n: [k for k, *_ in of["keys"]] for n, of in meta.items()}, {n: m["halfway"] for n, m in self.meshes.items()}, licence=self.vrm.get("meta", {}))
        if marks := signs.model(self.file.json, self.file.view):
            rig["signs"] = marks
        json.dump(rig, open(folder / f"{name}.rig.json", "w"), ensure_ascii=False)
        np.savez_compressed(folder / f"{name}.skin.npz", meta=json.dumps(meta), **A)
        np.savez_compressed(folder / f"{name}.look.npz", meta=json.dumps(looks), **pictures)
        card = folder / f"{name}.card.toml"
        if not card.exists():
            card.write_text(draft(self, name) if self.human else self._listed(rig["bones"]))
        return folder

    def _listed(self, bones):
        """A card of one whose bones no names tell apart: them, and where each begins."""
        rows, kids = [], {}
        for b in bones:
            kids.setdefault(b["parent"], []).append(b)
        low, high = (f(np.concatenate([m["points"] for m in self.meshes.values()])) for f in (lambda p: p.min(0), lambda p: p.max(0)))

        def row(b, deep):
            if b["name"] != "keys":
                rows.append(f"#   {'  ' * deep}{b['name']}: " + ", ".join(f"{b['rest'][i][3]:.3f}" for i in range(3)))
            for k in kids.get(b["name"], ()):
                row(k, deep + 1)
        for b in kids[None]:
            row(b, 0)
        keys = sorted({k for m in self.meshes.values() for k, d in m["keys"] if np.abs(d).max() > 1e-6})
        return "\n".join(["# Which of its bones stand for the words of a pose is yours to say: \"A figure of your own\" in the authors' guide.",
                          f"# At rest it fills {', '.join(f'{v:.3f}' for v in low)} to {', '.join(f'{v:.3f}' for v in high)}: x to its left, y behind it, z up. Its bones, each under what it hangs from, and where it begins:",
                          *rows, *([f"# Its shape keys: {', '.join(keys)}"] if keys else []), "", "[body]", ""])

    def _look(self, m, pictures):
        """A material as the figure's `look` has it. Its pictures lie on the mesh as its colour's does, or as the first of them that it has: one that lies otherwise is left out."""
        p, turns = m.get("pbrMetallicRoughness", {}), lambda t: t.get("extensions", {}).get("KHR_texture_transform", {})
        t, tint, shine, leans = p.get("baseColorTexture"), p.get("baseColorFactor", (1, 1, 1, 1)), p.get("metallicRoughnessTexture"), m.get("normalTexture")
        way = lambda t: (tuple(turns(t).get("scale", (1, 1))), tuple(turns(t).get("offset", (0, 0))), turns(t).get("texCoord", t.get("texCoord", 0)))  # noqa: E731
        first = next((x for x in (t, shine, leans) if x is not None), None)
        shine, leans = (None if x is None or way(x) != way(first) else x for x in (shine, leans))
        rough, metal = p.get("roughnessFactor", 1.0), p.get("metallicFactor", 1.0)
        out = dict(low=[0, 0], tiles=[1, 1], tint=list(tint), alpha={"MASK": "cut", "BLEND": "mix"}.get(m.get("alphaMode")), both=m.get("doubleSided", False))
        if any(glow := m.get("emissiveFactor", (0, 0, 0))) and "emissiveTexture" not in m:
            out["glows"] = [float(c) * m.get("extensions", {}).get("KHR_materials_emissive_strength", {}).get("emissiveStrength", 1.0) for c in glow]
        if t is not None:
            out["picture"] = key = f"picture {t['index']}"
            if key not in pictures:
                pictures[key] = self.file.picture(t["index"])
        if self.version == 0 or "VRMC_materials_mtoon" in m.get("extensions", {}):  # what is drawn as a cartoon has none
            shine = None
        if self.version is not None and shine is None:
            metal = 0.0
        if shine is not None:
            a = self.file.picture(shine["index"]).astype(np.float32)
            # 0 is where no face lies
            pictures.setdefault(key := f"rough {shine['index']} {rough:.4g}", np.clip(a[..., 1] * rough + .5, 1, 255).astype(np.uint8))
            out["rough"], rough = key, float(np.median(pictures[key])) / 255
            a = a[..., 2] * metal
            if np.percentile(a, 99) - np.percentile(a, 1) > 25:
                pictures.setdefault(key := f"metal {shine['index']} {metal:.4g}", np.clip(a + .5, 0, 255).astype(np.uint8))
                out["metal"] = key
            metal = float(np.median(a)) / 255
            if metal > .99 and rough > .99 and "metal" not in out:  # all white, a picture that says nothing: wool of dull metal is what it would be
                metal = 0.0
        elif "metallicRoughnessTexture" in p:  # it says how far a metal, and isn't read
            metal = 0.0
        if leans is not None:
            a = self.file.picture(leans["index"])[..., :3]
            if (much := leans.get("scale", 1.0)) != 1:
                v = (a.astype(np.float32) / 127.5 - 1) * (much, much, 1)
                a = np.clip((v / np.maximum(np.linalg.norm(v, axis=2, keepdims=True), 1e-6) + 1) * 127.5 + .5, 0, 255).astype(np.uint8)
            pictures.setdefault(key := f"normal {leans['index']} {much:.4g}", a)
            out["normal"] = key
        out["materials"] = {m.get("name", ""): dict(color=list(tint[:3]), rough=rough, metal=metal)}
        if first is not None:
            scale, off = (np.array(v, float) for v in way(first)[:2])
            out["low"], out["tiles"] = (-off / scale).tolist(), (1 / scale).tolist()
        return out


# -- a card's first draft ---------------------------------------------------------------------------
#: Names that makers give the shape keys of a face, without what stands between words; `*` for the side. The first that a figure has is taken.
KNOWN = {
    "eyeBlink": ("fcleyeclose*", "blink*", "eyeclose*"), "eyeWide": ("eyewide*", "eyeopen", "fcleyespread", "surprised"), "jawOpen": ("fclmtha", "lipa", "aa", "mouthopen", "mouseopen"),
    "mouthSmile": ("fclmthup", "fclmthfun", "mouthsmile", "lipup"), "mouthFrown": ("fclmthdown", "lipdown", "mouthfrown"), "mouthPucker": ("fclmthu", "lipu", "ou"), "mouthFunnel": ("fclmtho", "lipo", "oh"),
    "mouthStretch": ("fclmthi", "lipi", "ih"), "browOuterUp": ("eyebrowup*", "browup*", "fclbrwsurprised"), "browInnerLift": ("eyebrowup*", "browup*", "fclbrwsurprised"), "browDown": ("eyebrowdown*", "browdown*", "fclbrwangry"),
    "cheekPuff": ("cheekpop", "cheekpuff"), "eyeLookUp": ("lookup",), "eyeLookDown": ("lookdown",), "mouthNarrow": ("mouthshort", "fclmthsmall"), "mouthRollOut": (),
}
SHAPES = {
    "eyes": {"glad": ("fcleyejoy*", "fcleyejoy", "eyesmile"), "angry": ("fcleyeangry", "eyeangry"), "sad": ("fcleyesorrow",), "smile": ("fcleyefun",)},
    "brows": {"angry": ("fclbrwangry",), "sad": ("fclbrwsorrow",), "afraid": ("fclbrwsorrow",), "glad": ("fclbrwfun", "fclbrwjoy"), "up": ("fclbrwsurprised",)},
    "mouth": {"laugh": ("fclmthjoy",), "smile": ("fclmthfun", "fclmthup"), "snarl": ("fclmthangry",), "frown": ("fclmthsorrow", "fclmthdown"), "oh": ("fclmtho", "lipo", "oh")},
}


def _plain(name):
    return re.sub(r"[^a-z0-9]", "", re.sub(r"^.*Fcl_", "Fcl_", name).lower())


def found(names, keys):
    """The first of `names` that is among the figure's keys: (its card's name with `*`, whether it has sides) or None."""
    own = {_plain(k): k for k in keys}
    for n in names:
        if "*" not in n:
            if n in own:
                return own[n], None
            continue
        for l, r in (("l", "r"), ("left", "right")):
            if n.replace("*", l) in own and n.replace("*", r) in own:
                a, b = own[n.replace("*", l)], own[n.replace("*", r)]
                i = next(i for i in range(len(a)) if a[i] != b[i])
                return a[:i] + "*" + a[i + len(l):], (a[i:i + len(l)], b[i:i + len(r)])
    return None


def draft(s: Source, name: str) -> str:
    """The card that the file's own names come to; what they don't say is measured on the figure."""
    B = {s.names[i]: s.turn @ s.at[i][:3, 3] for i in s.human.values()}
    keys = {k: m for m in s.meshes.values() for k, d in m["keys"] if np.abs(d).max() > 1e-6}
    has = lambda *n: all(f"left{x}" in B and f"right{x}" in B for x in n)  # noqa: E731
    meta = s.vrm.get("meta", {})
    who = ", ".join(meta.get("authors", [])) or meta.get("author", "")
    out = [f"# {meta.get('name') or meta.get('title') or name}{', by ' + who if who else ''}. {meta.get('licenseUrl') or meta.get('otherLicenseUrl') or meta.get('licenseName', '')}".rstrip()]
    out += ["# Drafted from the file's own names; look at `sheet()` and change what looks wrong.", 'sides = ["left", "right"]']
    # Where the eyes are, by their bones or by what a blink moves.
    head, eyes = B["head"], {}
    if has("Eye"):
        eyes = {q: B[f"{q}Eye"] for q in ("left", "right")}
    elif (b := found(("fcleyeclose*", "blink*", "eyeclose*", "eyeblink*"), keys)) and b[1]:
        for q, letter in zip(("left", "right"), b[1]):
            k = b[0].replace("*", letter)
            eyes[q] = _moved(s, k)
    up = B["head"][2] - B.get("neck", B["head"] - (0, 0, .1))[2]
    if not eyes:
        o = np.array(s.vrm.get("lookAt", {}).get("offsetFromHeadBone", (0, .06, .08)), float)
        mid = head + s.turn @ o
        eyes = {"left": mid + (.032, 0, 0), "right": mid - (.032, 0, 0)}
    mid = (eyes["left"] + eyes["right"]) / 2
    apart = eyes["left"][0] - eyes["right"][0]
    mouth = found(("fclmtha", "lipa", "aa", "jawopen", "mouthopen"), keys)
    lips = _moved(s, mouth[0]) if mouth else mid - (0, 0, 1.1 * apart)
    front = lambda x, z: _front(s, x, z)  # noqa: E731
    v = lambda p: "[" + ", ".join(f"{x:.4g}" for x in p) + "]"  # noqa: E731
    fm = np.array([0, head[1] - .03, mid[2] - .3 * (mid[2] - lips[2])])
    chest = "upperChest" if "upperChest" in B else "chest" if "chest" in B else "spine"
    out += [f"face_middle = {v(fm)}", f'breath = ["{chest} turn.x -.025"{', "*Shoulder ~turn.y -.03"' if has("Shoulder") else ""}]']
    out += ["", "[body]", 'hips = "hips"', f'chest = "{chest}"']
    if "neck" in B:
        out += ['neck = "neck"', 'head = [["neck", 0.3], ["head", 0.7]]             # how much of the head\'s turn each takes']
    else:
        out += ['head = [["head", 1.0]]']
    if has("Shoulder"):
        out += ['shoulder = "*Shoulder"']
    out += ['arm = "*UpperArm"', 'forearm = "*LowerArm"', 'hand = "*Hand"', 'leg = "*UpperLeg"', 'shin = "*LowerLeg"', 'foot = "*Foot"', *(['toes = "*Toes"'] if has("Toes") else []), "", "[eyes]"]
    if has("Eye"):
        out += ['bone = "*Eye"', "moves = 0.45                                       # of how far a round eye would turn"]
    else:
        out += [f'left = ["head", {v(eyes["left"])[1:]}', f'right = ["head", {v(eyes["right"])[1:]}']
    fingers = {"index": "Index", "middle": "Middle", "ring": "Ring", "pinky": "Little"}
    row = lambda n, *parts: f"[{', '.join(names)}]" if len(names := [f'"*{n}{x}"' for x in parts if has(n + x)]) > 1 else None  # noqa: E731
    rows = {f: r for f, n in fingers.items() if (r := row(n, "Proximal", "Intermediate", "Distal"))}
    if {"index", "pinky"} <= set(rows):  # by which a hand knows how it lies
        rows |= {"thumb": r} if (r := row("Thumb", "Metacarpal", "Proximal", "Distal")) else {}
        out += ["", "[fingers]", *(f"{f} = {r}" for f, r in rows.items())]
    out += ["", "[places]                                          # a point of the figure at rest, and the bone it goes with"]
    hips = B["hips"]
    drop = mid[2] - lips[2]
    put = lambda n, bone, p: out.append(f'"{n}" = ["{bone}", {v(p)[1:]}')  # noqa: E731
    put("mouth", "head", front(0, lips[2])), put("chin", "head", front(0, lips[2] - .55 * drop)), put("forehead", "head", front(0, mid[2] + .75 * drop))
    if "neck" in B:  # half-way up the neck, and not on hair that hangs over it
        nape = (B["neck"] + head) / 2
        put("nape", "head", (0, nape[1] + float(np.clip(_front(s, 0, nape[2], -1)[1] - nape[1], .2 * abs(up), .7 * abs(up))), nape[2]))
    for q, x in (("left", 1), ("right", -1)):
        put(f"{q} cheek", "head", front(x * .62 * apart, mid[2] - .6 * drop))
    for q, x in (("left", 1), ("right", -1)):
        put(f"{q} ear", "head", _ear(s, x, mid[2] - .25 * drop, .6 * drop, 2.2 * apart, mid + (0, .8 * abs(up), 0)))
    top = B.get("leftUpperArm", B["head"])[2]
    put("chest", chest, front(0, top - .06)), put("belly", "hips", front(0, hips[2] + .35 * (top - hips[2])))
    for q, x in (("left", 1), ("right", -1)):
        put(f"{q} hip", "hips", (x * (abs(B[f"{q}UpperLeg"][0]) + .07), hips[1], hips[2]))
    if has("Foot"):
        for q in ("left", "right"):
            put(f"{q} foothold", "", B[f"{q}Foot"])
    if hanging := _hanging(s):
        out += ["", "[hangs]                                           # what hangs from it: how far each bone gives to the ground, how often it swings and how soon it stands still", *hanging]
    out += ["", "[stands]                                          # how it stands when nothing is said", *(f'"{q} hand" = {{ at = "{q} side", relaxed = 1.0 }}' for q in ("left", "right"))]
    if has("Foot"):
        out += [f'"{q} foot" = {{ at = "{q} foothold" }}' for q in ("left", "right")]
    out += ["", "[face]"]
    names, sides, lines = {_plain(k): k for k in keys}, None, []
    for c in dict.fromkeys(x[:-4] if x.endswith("Left") and x[:-4] in SIDED else x[:-5] if x.endswith("Right") and x[:-5] in SIDED else x for x in FACE):
        got = found((c.lower() + "*", c.lower(), *KNOWN.get(c, ())), keys)
        if got:
            sides = sides or got[1]
            lines.append(f'{c} = ["key:{got[0]} 1"]')
    for a, b, c in (("eyeLookOut", "lookleft", "lookright"), ("eyeLookIn", "lookright", "lookleft")):
        if b in names and c in names and not any(x.startswith(a) for x in lines):
            lines += [f'{a}Left = ["key:{names[b]} 1"]', f'{a}Right = ["key:{names[c]} 1"]']
    if any(x.startswith("eyeLookOutLeft") for x in lines):  # one key moves both eyes, and both ask for it
        lines = [re.sub(r" 1\"\]$", ' .5"]', x) if x.startswith(("eyeLookOut", "eyeLookIn")) else x for x in lines]
    if sides:
        out.insert(3, f"key_sides = {json.dumps(list(sides))}")
    out += lines
    for part, shapes in SHAPES.items():
        rows = [f'{n} = {{ "key:{g[0]}" = 1.0 }}' for n, c in shapes.items() if (g := found(c, keys))]
        if rows:
            out += ["", f"[shapes.{part}]", *rows]
    return "\n".join(out) + "\n"


def _hanging(s: Source) -> list:
    """What the file has on springs, as lines of a card. Its springs are told for steps of 1/60 s: how fast the end of a bone is drawn to its place,
    and which share of its speed a step takes away."""
    nodes, place = s.file.json["nodes"], lambda i, by=(0, 0, 0): s.turn @ (s.at[i] @ [*by, 1.0])[:3]
    chains = []
    for q in s.springs.get("springs", ()):
        balls = [s.springs["colliders"][c] for g in q.get("colliderGroups", ()) for c in s.springs["colliderGroups"][g]["colliders"]]
        chains.append((q.get("name", ""), q["joints"], [(c["node"], shape) for c in balls for shape in c.get("shape", {}).values()]))
    groups = s.loose.get("colliderGroups", ())
    for g in s.loose.get("boneGroups", ()):  # VRM 0: every bone that hangs from these
        balls = [(groups[c]["node"], dict(offset=[*(b["offset"][k] * f for k, f in zip("xyz", (1, 1, -1)))], radius=b["radius"])) for c in g.get("colliderGroups", ()) for b in groups[c]["colliders"]]
        for root in g.get("bones", ()):
            row = [root]
            while kids := nodes[row[-1]].get("children"):
                row.append(kids[0])
            chains.append((g.get("comment", ""), [dict(g, node=i, stiffness=g.get("stiffiness", 1)) for i in row], balls))
    names, out = set(), []
    for called, joints, balls in chains:
        joints = [j for j in joints if j["node"] in s.names]
        if len(joints) < 2:
            continue
        name = base = re.sub(r"(?<=[a-z])(?=[A-Z])|[_.]+", " ", called).lower().strip() or s.names[joints[0]["node"]]
        k = 1
        while name in names:
            k += 1
            name = f"{base} {k}"
        names.add(name)
        at = [place(j["node"]) for j in joints]
        long = max(float(np.mean([np.linalg.norm(b - a) for a, b in zip(at, at[1:])])), 1e-3)
        mean = lambda k, usual: float(np.mean([j.get(k, usual) for j in joints[:-1]]))  # noqa: E731
        stiff, drag, weight, thick = max(mean("stiffness", 1.0), .05), mean("dragForce", .5), mean("gravityPower", 0.0), mean("hitRadius", 0.0)
        beat = (60 * stiff / long) ** .5
        before = []
        for i, c in balls:
            a, b = place(i, c.get("offset", (0, 0, 0))), place(i, c.get("tail", c.get("offset", (0, 0, 0))))
            for t in (0, .5, 1) if "tail" in c else (0,):
                before.append([s.names[i], *(round(float(v), 4) for v in a + t * (b - a)), round(c.get("radius", 0) + thick, 4)])
        out.append(f"{json.dumps(name)} = {{ bones = {json.dumps([s.names[j['node']] for j in joints[:-1]], ensure_ascii=False)}, to = {json.dumps([round(float(v), 4) for v in at[-1]])}, "
                   f"gives = {json.dumps([round(weight / (weight + stiff), 3)] * (len(joints) - 1))}, swings = [{beat / (2 * np.pi):.3g}, {min(max(30 * drag / beat, .05), 1.5):.3g}]" + (f", before = {json.dumps(before, ensure_ascii=False)}" if before else "") + " }")
    return out


def _moved(s, key):
    """The middle of what a shape key moves, by how far."""
    P, W = [], []
    for m in s.meshes.values():
        for k, d in m["keys"]:
            if k == key:
                P.append(m["points"]), W.append(np.linalg.norm(d, axis=1))
    P, W = np.concatenate(P), np.concatenate(W)
    return (P * W[:, None]).sum(0) / W.sum()


def _ear(s, x, z, high, far, else_):
    """What stands out farthest to one side of a head about so high: an ear, or the hair over it. Nothing there: a place beside `else_`."""
    P = np.concatenate([m["points"] for m in s.meshes.values()])
    P = P[(np.abs(P[:, 2] - z) < high) & (x * P[:, 0] > 0) & (np.abs(P[:, 0]) < far)]
    if not len(P):
        return np.array([x * far / 2, else_[1], z])
    top = P[np.argmax(x * P[:, 0])]
    return np.array([.94 * top[0], top[1] - .06 * abs(top[0]), top[2]])


def _front(s, x, z, way=1):
    """The foremost place of the figure at x and z, or with -1 the hindmost."""
    y = np.inf
    for m in s.meshes.values():
        a, b, c = (m["points"][m["faces"][:, i]][:, [0, 2]] for i in range(3))
        A = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        A = np.where(np.abs(A) < 1e-14, np.inf, A)
        q = np.array([x, z])
        side = lambda p, r: (r[:, 0] - p[:, 0]) * (q[1] - p[:, 1]) - (r[:, 1] - p[:, 1]) * (q[0] - p[:, 0])  # noqa: E731, B023
        u, v = side(b, c) / A, side(c, a) / A
        on = (u >= 0) & (v >= 0) & (u + v <= 1)
        if on.any():
            Y = way * m["points"][:, 1][m["faces"][on]]
            y = min(y, (Y[:, 0] * u[on] + Y[:, 1] * v[on] + Y[:, 2] * (1 - u[on] - v[on])).min())
    return np.array([x, way * (y if np.isfinite(y) else -.1), z])


def main():
    said = argparse.ArgumentParser(prog="python3 -m palladion.figures", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    said.add_argument("file"), said.add_argument("folder"), said.add_argument("--height", type=float), said.add_argument("--turn", type=float, default=0.0)
    a = said.parse_args()
    folder = Source(a.file, a.height, a.turn).write(a.folder)
    print(f"{folder}: its card is {folder / folder.name}.card.toml")


if __name__ == "__main__":
    main()
