"""A person as a figure's folder, `P.Figure` reads it: the body of `body.py` with skin, eyes, hair and clothes, its rig, its face and its card.

    girl = Person("girl", age=7, gender=0, **{"nose point-up": .6}).style(head=1.25, eyes=1.5)
    girl.skin("young_caucasian_female").eyes(iris="#4a6b3a").wear("braid01", tint="#8a3d1c").wear("shoes02")
    girl.write("figures/girl")
"""
from __future__ import annotations

import functools
import json
from pathlib import Path

import numpy as np
from PIL import Image

import body as B
from body import OURS

NUDE = (np.r_[1778:1794, 8450:8466],)


@functools.lru_cache(None)
def shelf():
    """What the packs have to wear, by name."""
    out = {}
    for d in B.PACKS:
        for f in sorted(d.rglob("*.mhclo")) + sorted(d.rglob("*.mhmat")):
            out.setdefault((f.suffix[1:], f.stem.lower()), f)
    return out


def _find(kind, name):
    n = name.lower().replace(" ", "_")
    got = shelf().get((kind, n)) or next((f for (k, s), f in shelf().items() if k == kind and n in s), None)
    if got is None:
        raise KeyError(f"nothing to wear is called {name!r}: {', '.join(sorted(s for k, s in shelf() if k == kind))}")
    return got


def material(path):
    out = {}
    for line in open(path, errors="replace"):
        w = line.split()
        if w and w[0] in ("diffuseColor", "opacity", "shininess"):
            out[w[0]] = [float(x) for x in w[1:]]
        elif w and w[0] in ("diffuseTexture", "normalmapTexture", "bumpmapTexture", "transparent"):
            out[w[0]] = " ".join(w[1:])
    out["folder"] = Path(path).parent
    return out


def picture(path, size=2048):
    im = Image.open(path)
    im = im.convert("RGBA" if "A" in im.getbands() or im.mode == "P" and "transparency" in im.info else "RGB")
    if max(im.size) > size:
        im = im.resize([max(1, round(s * size / max(im.size))) for s in im.size], Image.LANCZOS)
    return np.asarray(im)[::-1]  # its first row lowest


def hexed(c):
    return np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)]) / 255 if isinstance(c, str) else np.asarray(c, float)


def linear(c):
    c = np.asarray(c, float)
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def tinted(im, tint, much=1.0):
    """A picture in another colour: its light and dark stay."""
    rgb = im[..., :3].astype(float) / 255
    grey = rgb @ (.3, .59, .11)
    solid = im[..., 3] > 40 if im.shape[2] == 4 else np.ones(grey.shape, bool)
    out = grey[..., None] / max(grey[solid].mean(), .02) * hexed(tint)
    rgb = rgb * (1 - much) + np.clip(out, 0, 1) * much
    return np.concatenate([(rgb * 255 + .5).astype(np.uint8), im[..., 3:]], 2)


class Mesh:
    """A part as it is drawn: points in our space, faces of four corners (a triangle has its last one twice), picture coordinates by corner, the
    weights of each point by bone, the shapes of the face, and its look."""

    def __init__(self, P, F, uv, W, keys, look, pictures=None, divide=1):
        self.P, self.F, self.uv, self.W, self.keys, self.look, self.pictures, self.divide = P, F, uv, W, keys, look, pictures or {}, divide


def cut_out(m, n=8, least=.45):
    """A mesh whose picture has holes as one that has them itself: the engine draws no cut-out picture on a mesh that bends. Each face that the
    picture cuts is divided n times each way, and the cells that lie in a hole are left out."""
    im = m.pictures[m.look["picture"]]
    h, w = im.shape[:2]
    a = im[..., 3].astype(float) / 255
    t = (np.arange(n) + .5) / n
    s, r = (x.ravel() for x in np.meshgrid(t, t, indexing="ij"))
    share = np.stack([(1 - s) * (1 - r), s * (1 - r), s * r, (1 - s) * r], 1)  # of the four corners, at the middle of each cell
    uv = np.einsum("ck,fkd->fcd", share, m.uv)
    solid = a[np.clip((uv[..., 1] % 1 * h).astype(int), 0, h - 1), np.clip((uv[..., 0] % 1 * w).astype(int), 0, w - 1)] > least
    whole, some = solid.all(1), solid.any(1) & ~solid.all(1)
    g = np.arange(n + 1) / n
    gs, gr = (x.ravel() for x in np.meshgrid(g, g, indexing="ij"))
    at = np.stack([(1 - gs) * (1 - gr), gs * (1 - gr), gs * gr, (1 - gs) * gr], 1)
    F, U = m.F[some], m.uv[some]
    mix = lambda X: np.concatenate([X, np.einsum("pk,fk...->fp...", at, X[F]).reshape(-1, *X.shape[1:])])  # noqa: E731
    i, j = (x.ravel() for x in np.meshgrid(np.arange(n), np.arange(n), indexing="ij"))
    c = np.stack([i * (n + 1) + j, (i + 1) * (n + 1) + j, (i + 1) * (n + 1) + j + 1, i * (n + 1) + j + 1], 1)
    first = len(m.P) + np.arange(len(F))[:, None, None] * (n + 1) ** 2
    cells, luv = (first + c[None])[solid[some]], np.einsum("pk,fkd->fpd", at, U)[:, c][solid[some]]
    P, new = mix(m.P), np.concatenate([m.F[whole], cells])
    W, keys = {k: mix(v) for k, v in m.W.items()}, {k: mix(v) for k, v in m.keys.items()}
    used, back = np.unique(new, return_inverse=True)
    look = {k: v for k, v in m.look.items() if k != "alpha"}
    solid_im = im[..., :3].astype(float)
    weight = a[..., None]
    for _ in range(6):  # colour runs on under the holes, or their black shows at the rims
        near = sum(np.roll(solid_im * weight, d, x) for d, x in ((1, 0), (-1, 0), (1, 1), (-1, 1))) / np.maximum(sum(np.roll(weight, d, x) for d, x in ((1, 0), (-1, 0), (1, 1), (-1, 1))), 1e-6)
        solid_im, weight = np.where(weight > .5, solid_im, near), np.maximum(weight, .51 * (sum(np.roll(weight, d, x) for d, x in ((1, 0), (-1, 0), (1, 1), (-1, 1))) > .4))
    return Mesh(P[used], back.reshape(new.shape), np.concatenate([m.uv[whole], luv]), {k: v[used] for k, v in W.items()}, {k: v[used] for k, v in keys.items()}, look,
                {**m.pictures, m.look["picture"]: np.clip(solid_im + .5, 0, 255).astype(np.uint8)}, divide=0)


class Person:
    def __init__(self, name, **numbers):
        self.name, self.body = name, B.Body(**numbers)
        self.meshes, self.gone, self.lines = {}, np.zeros(len(self.body.P), bool), {}
        self._skin = self.after = None

    def style(self, head=1.0, hands=1.0, feet=1.0, neck=1.0, jaw=1.0, cheeks=1.0, soften=0.0, features=None, **swell):
        """Away from life: a part larger about its joint, the features of the face (`Body.features`), its small forms gone."""
        b = self.body
        if soften:
            b.soften(soften)
        if features:
            b.features(**features)
        if jaw != 1 or cheeks != 1:
            b.jaw(jaw, cheeks)
        if neck != 1:
            b.swell(["neck01"], (neck, 1, neck))
            b.swell(["head"], (1 / neck, 1, 1 / neck))
        if head != 1:
            b.swell(["head"], head)
        for bone, k in (("wrist", hands), ("foot", feet), *swell.items()):
            if np.any(np.asarray(k) != 1):
                for s in "LR":
                    b.swell([f"{bone}.{s}"], k)
        b.floor()
        return self

    # -- what covers it ---------------------------------------------------------------------
    @functools.cached_property
    def rig(self):
        return B.rig_of(self.body.P)

    @functools.cached_property
    def shapes(self):
        return self.after(B.carried(self.body.P, 40)) if self.after else B.carried(self.body.P)

    def _part(self, group):
        P, vt, g = self.body.P, B.base()[1], B.base()[2][group]
        F = g[..., 0]
        return np.unique(F), F, vt[g[..., 1]]

    def skin(self, name="young_caucasian_female", tint=None, much=1.0, rough=.48, edit=None):
        im = picture(material(_find("mhmat", name))["folder"] / material(_find("mhmat", name))["diffuseTexture"]) if isinstance(name, str) else name
        if tint is not None:
            im = tinted(im, tint, much)
        if edit is not None:
            im = edit(im)
        self._skin = im, rough
        return self

    def eyes(self, iris="#5a4632", size=.0, pupil=.38, white="#e3dcd3", ring=.55):
        """Two balls with a painted iris that each turn in their socket, and a clear front."""
        P = self.body.P
        ims = {s: iris_picture(iris, pupil=pupil, white=white, ring=ring, look=.60 + size, nose=-1 if s == "L" else 1) for s in "LR"}
        names = self.rig[0]
        for s, (c, r) in B.balls(P).items():
            c, r = OURS(c), r * .1
            for part, clear in (("eye", False), ("cornea", True)):
                V, F, uv = eyeball(r, clear, look=.60 + size)
                W = {f"eye.{s}": np.ones(len(V))}
                look = dict(rough=.12 if clear else .35, picture=None if clear else "iris")
                self.meshes[f"{part}.{s}"] = Mesh(V + c, F, uv, W, {}, look, {} if clear else {"iris": ims[s]}, divide=0)
            setattr(self, "eye_" + s, (c, r))
        self._names = names
        return self

    def wear(self, name, tint=None, much=1.0, rough=.7, texture=None, push=0.0, hide=True, divide=1, call=None, opacity=None):
        """Something of MakeHuman's packs, put on this body: it goes with the points of the body that its maker tied it to."""
        path = _find("mhclo", name)
        ties, scale, obj, mat, drop, part = [], {}, None, None, [], ""
        for line in open(path, errors="replace"):
            w = line.split()
            if not w or w[0].startswith("#"):
                continue
            if w[0] == "obj_file":
                obj = w[1]
            elif w[0] in ("x_scale", "y_scale", "z_scale"):
                scale[w[0][0]] = int(w[1]), int(w[2]), float(w[3])
            elif w[0] == "material":
                mat = " ".join(w[1:])
            elif w[0] in ("verts", "delete_verts"):
                part = w[0]
            elif part == "delete_verts":
                t = " ".join(w).replace(" - ", "-").split()
                for x in t:
                    a, _, b = x.partition("-")
                    if a.isdigit():
                        drop += range(int(a), int(b or a) + 1)
            elif part == "verts" and w[0].lstrip("-").isdigit():
                ties.append([int(w[0])] * 3 + [1, 0, 0, 0, 0, 0] if len(w) == 1 else [float(x) for x in w[:9]])
        T = np.array(ties, float)
        of, w, off = T[:, :3].astype(int), T[:, 3:6], T[:, 6:9]
        P = self.body.P
        s = np.array([abs(P[a, i] - P[b, i]) / r for i, (a, b, r) in ((i, scale.get(k, (0, 0, 0))) for i, k in enumerate("xyz"))]) if len(scale) == 3 else np.ones(3)
        mix = lambda X: np.einsum("nk,nk...->n...", w, X[of])  # noqa: E731
        V = mix(P) + off * s
        _, vt, g = B.parse_obj(path.parent / obj)
        F = np.concatenate(list(g.values()))
        W = np.maximum(mix(self.rig[3]), 0)
        W /= np.maximum(W.sum(1, keepdims=True), 1e-9)
        keys = {k: OURS(D) for k, d in self.shapes.items() if np.abs(D := mix(d)).max() > 2e-3}
        if push:
            n = B.normals(V, F[..., 0])
            V = V + n * push * 10
        m = material(path.parent / mat) if mat and (path.parent / mat).exists() else {}
        if texture:
            m = material(_find("mhmat", texture))
        look, pics = dict(rough=rough, color=[float(x) for x in m.get("diffuseColor", (.6, .6, .6))]), {}
        if "diffuseTexture" in m and (m["folder"] / m["diffuseTexture"]).exists():
            im = picture(m["folder"] / m["diffuseTexture"], 1024 if len(F) < 3000 else 2048)
            if tint is not None:
                im = tinted(im, tint, much)
            if im.shape[2] == 4 and (im[..., 3] < 128).mean() > .01:
                look["alpha"] = "cut"
            else:
                im = im[..., :3]
            pics["color"] = im
            look["picture"] = "color"
        elif tint is not None:
            look["color"] = list(linear(hexed(tint)))
        if "normalmapTexture" in m and (m["folder"] / m["normalmapTexture"]).exists():
            pics["normal"] = picture(m["folder"] / m["normalmapTexture"], 1024)[..., :3]
        call = call or path.stem
        names = self.rig[0]
        made = Mesh(OURS(V), F[..., 0], vt[F[..., 1]], {n: W[:, i] for i, n in enumerate(names) if W[:, i].max() > 1e-3}, keys, look, pics, divide)
        self.meshes[call] = cut_out(made, 12 if len(F) < 600 else 8 if len(F) < 3000 else 5) if look.get("alpha") else made
        if hide and drop:
            self.gone[drop] = True
        return self

    # -- the folder -------------------------------------------------------------------------
    def _body(self):
        P = self.body.P
        at, F, uv = self._part("body")
        keep = ~self.gone[F].any(1)
        F, uv = F[keep], uv[keep]
        im, rough = self._skin or (np.full((4, 4, 3), 170, np.uint8), .5)
        names, _, _, D = self.rig
        used = np.unique(F)
        to = np.zeros(len(P), int)
        to[used] = np.arange(len(used))
        keys = {k: OURS(d[used]) for k, d in self.shapes.items()}
        return Mesh(OURS(P[used]), to[F], uv, {n: D[used, i] for i, n in enumerate(names) if D[used, i].max() > 1e-3}, keys, dict(rough=rough, picture="skin"), {"skin": im}, divide=1)

    def write(self, folder, hidden=()):
        folder = Path(folder)
        folder.mkdir(parents=True, exist_ok=True)
        meshes = {"body": self._body(), **{k: m for k, m in self.meshes.items() if k not in hidden}}
        names, ups, heads, _ = self.rig
        heads = OURS(heads)
        write_figure(folder, meshes, names, ups, heads)
        (folder / f"{folder.name}.card.toml").write_text(self.card())
        return folder

    def card(self, surface=None, inside=()):
        """`surface`: the points that are seen, where they aren't this body's; `inside`: the meshes that lie in the mouth."""
        P = OURS(self.body.P)
        skin = np.unique(B.base()[2]["body"][..., 0])
        S = P[skin] if surface is None else surface
        names, _, heads, _ = self.rig
        H = dict(zip(names, OURS(heads)))
        eye, r = self.eye_L
        r_eye = self.eye_R[0]
        front = lambda z, w=.02: S[(np.abs(S[:, 0]) < w) & (np.abs(S[:, 2] - z) < .012)][:, 1].min()  # noqa: E731
        lip = OURS(self.body.P[np.unique(np.nonzero(np.abs(B.face_shapes()["mouthPucker"]).max(1) > .05)[0])])
        lip = lip[np.abs(lip[:, 0]) < .01]
        mouth = float(np.median(lip[:, 2]))
        chin = float(S[(np.abs(S[:, 0]) < .012) & (S[:, 1] < front(mouth) + .03) & (S[:, 2] < mouth) & (S[:, 2] > mouth - .12)][:, 2].min()) if len(S) else mouth - .05
        top = float(S[:, 2].max())
        chest, belly = (H["spine01"][2] * .35 + H["spine02"][2] * .65), H["spine05"][2] + .04
        side = lambda z, far=.45: S[(np.abs(S[:, 2] - z) < .015) & (S[:, 0] > 0) & (S[:, 0] < far * (H["upperleg01.L"][0] * 4))][:, 0].max()  # noqa: E731
        hipz = float(H["upperleg01.L"][2])
        num = lambda v: "[" + ", ".join(f'"{x}"' if isinstance(x, str) else f"{float(x):.4g}" for x in v) + "]"  # noqa: E731
        rows = [f"# {self.name}: made by tools/people from " + self.__dict__.get("made", "MakeHuman's body and its artists' packs (CC0 but where the pack says otherwise)."),
                'sides = ["L", "R"]', 'key_sides = ["Left", "Right"]', f"face_middle = {num([0, eye[1] + .03, (eye[2] + mouth) / 2 + .01])}",
                'clear = ["cornea.L", "cornea.R"]', *(["inside = " + json.dumps(list(inside))] if inside else []), 'breath = ["spine02 turn.x -.025", "clavicle.* ~turn.y -.03"]', "", "[body]", 'hips = "root"',
                'chest = [["spine05", 0.15], ["spine03", 0.25], ["spine02", 0.3], ["spine01", 0.3]]', 'neck = [["neck01", 0.5], ["neck02", 0.5]]', 'head = [["neck01", 0.12], ["neck02", 0.13], ["neck03", 0.15], ["head", 0.6]]',
                'shoulder = "clavicle.*"', 'arm = "upperarm01.*"', 'forearm = "lowerarm01.*"', 'hand = "wrist.*"', 'leg = "upperleg01.*"', 'shin = "lowerleg01.*"', 'foot = "foot.*"', 'twist = { "lowerarm02.*" = 0.6 }', "",
                "[eyes]", f'left = {num(["eye.L", *eye])}', f'right = {num(["eye.R", *r_eye])}', "reach = [28, 20, 24]", f"glint = [\"eye.*\", {r * 1.04:.4g}, {r * .10:.4g}]", *([f"glint_out = {min(.6 * np.sin(self.look), .45):.3g}"] if hasattr(self, "look") else []), "", "[fingers]"]
        rows += [f'{n} = ["finger{i}-1.*", "finger{i}-2.*", "finger{i}-3.*"]' for i, n in ((2, "index"), (3, "middle"), (4, "ring"), (5, "pinky"), (1, "thumb"))]
        rows += ["", "[places]", f'mouth = {num(["head", 0, front(mouth) - .004, mouth])}', f'chin = {num(["head", 0, front(chin + .012) - .002, chin])}',
                 f'forehead = {num(["head", 0, front(eye[2] + (top - eye[2]) * .5) - .004, eye[2] + (top - eye[2]) * .5])}']
        for s, x in (("left", 1), ("right", -1)):
            rows.append(f'"{s} cheek" = {num(["head", x * eye[0] * 1.35, front(mouth) + .028, (eye[2] + mouth) / 2 - .005])}')
        head = S[(S[:, 2] < eye[2]) & (S[:, 2] > eye[2] - .04) & (np.abs(S[:, 0]) < .11 * top)]
        for s, x in (("left", 1), ("right", -1)):  # the rim of the ear, or the hair over it
            q = head[(head[:, 0] * x).argmax()]
            rows.append(f'"{s} ear" = {num(["head", q[0] * .94, q[1], q[2]])}')
        z = (H["neck01"][2] + H["head"][2]) / 2
        rows.append(f'nape = {num(["neck02", 0, S[(np.abs(S[:, 0]) < .02) & (np.abs(S[:, 2] - z) < .012)][:, 1].max() + .002, z])}')
        rows += [f'chest = {num(["spine01", 0, front(chest) - .006, chest])}', f'belly = {num(["root", 0, front(belly) - .006, belly])}']
        for s, x in (("left", 1), ("right", -1)):
            rows.append(f'"{s} hip" = {num(["root", x * (side(hipz + .06) - .01), H["root"][1] - .02, hipz + .06])}')
        for s, k in (("left", "L"), ("right", "R")):
            f = H[f"foot.{k}"]
            rows.append(f'"{s} foothold" = {num(["", f[0] * .9, f[1], f[2]])}')
        rows += ["", "[stands]", '"left hand" = { at = "left side", relaxed = 1.0 }', '"right hand" = { at = "right side", relaxed = 1.0 }', '"left foot" = { at = "left foothold" }', '"right foot" = { at = "right foothold" }', ""]
        for n, of in getattr(self, "hangs", {}).items():
            rows += [f'[hangs."{n}"]', *(f"{k} = {json.dumps(v)}" for k, v in of.items()), ""]
        if size := getattr(self, "flesh", None):
            rows += ["[flesh]", f"size = {size:.3g}   # as wide a face as so many men's: how far light goes into the skin", *(["meshes = " + json.dumps(self.lit)] if hasattr(self, "lit") else []), ""]
        for n, of in (self.parts[2] if hasattr(self, "parts") else {}).items():
            rows += [f"[cloth.{n}]", 'mesh = "figure"', f'part = "{n}"', f'of = "{of}"', ""]
        rows.append("[face]")
        done = set()
        for n in B.FACE:
            stem = n[:-4] if n.endswith("Left") and f"{n[:-4]}Right" in B.FACE else n[:-5] if n.endswith("Right") and f"{n[:-5]}Left" in B.FACE else None
            if stem in (None, "jaw", "mouth"):
                rows.append(f'{n} = ["key:{n} 1"]')
            elif stem not in done:
                done.add(stem)
                rows.append(f'{stem} = ["key:{stem}* 1"]')
        rows += ['browInnerLift = ["key:browInnerLift* 1"]', 'mouthNarrow = ["key:mouthNarrow* .6"]', 'browIn = ["key:browIn* 1"]' if "browInLeft" in self.shapes else 'browIn = ["key:browDown* .4"]', 'mouthRollOut = ["key:mouthRollOut 1"]' if "mouthRollOut" in self.shapes else 'mouthRollOut = ["key:mouthRollUpper -.5", "key:mouthRollLower -.6"]', ""]
        return "\n".join(rows)


def write_figure(folder, meshes, names, ups, heads):
    """The three files of a figure's folder that aren't its card."""
    name = Path(folder).name
    kids = {}
    for i, u in enumerate(ups):
        kids.setdefault(u, []).append(i)
    keys = {k: 0.0 for m in meshes.values() for k, d in m.keys.items() if np.abs(d).max() > 1e-6 and not k.endswith(".mid")}
    bones, order = [], []

    def go(i):
        order.append(i)
        for j in kids.get(i, ()):
            go(j)
    for r in kids[None]:
        go(r)
    for i in order:
        rest = np.eye(4)
        rest[:3, 3] = heads[i]
        long = max([.02, *(float(np.linalg.norm(heads[j] - heads[i])) for j in kids.get(i, ()))])
        bones.append(dict(name=names[i], parent=None if ups[i] is None else names[ups[i]], rest=rest.tolist(), length=long, deform=True, inherit_rotation=True, inherit_scale="FULL", local_location=True, connected=False,
                          mode="QUATERNION", location=[0, 0, 0], quaternion=[1, 0, 0, 0], euler=[0, 0, 0], scale=[1, 1, 1], constraints=[], props={}))
    bones.append(dict(bones[0], name="keys", parent=None, rest=np.eye(4).tolist(), deform=False, props=keys))
    A, meta, looks, pictures, drivers = {}, {}, {}, {}, []
    for n, m in meshes.items():
        F = m.F
        tri = F[:, 2] == F[:, 3]
        sizes = np.where(tri, 3, 4).astype(np.int32)
        take = np.ones(F.shape, bool)
        take[tri, 3] = False
        E = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 3]], F[:, [3, 0]]]), 1)
        E = np.unique(E[E[:, 0] != E[:, 1]], axis=0)
        groups = list(m.W)
        p, g, w = [], [], []
        for i, b in enumerate(groups):
            at = np.nonzero(m.W[b] > 1e-3)[0]
            p.append(at), g.append(np.full(len(at), i)), w.append(m.W[b][at])
        p, g, w = map(np.concatenate, (p, g, w))
        o = np.lexsort((g, p))
        a = dict(points=m.P.astype(np.float64), face_sizes=sizes, corners=F[take].astype(np.int32), uv=m.uv[take].astype(np.float32), slot=np.zeros(len(F), np.int32), smooth_faces=np.ones(len(F), bool), edges=E.astype(np.int32),
                 crease=np.zeros(len(E), np.float32), sharp=np.zeros(len(E), bool), hidden=np.zeros(len(m.P), bool), weight_point=p[o].astype(np.int32), weight_group=g[o].astype(np.int32), weight=w[o])
        mine = [(k, d) for k, d in m.keys.items() if np.abs(d).max() > 1e-6]
        for i, (k, d) in enumerate(mine):
            at = np.nonzero(np.abs(d).max(1) > 1e-6)[0]
            a[f"key{i}.at"], a[f"key{i}.by"] = at.astype(np.int32), d[at]
            drivers.append(dict(owner="keys:" + n, path=f'key_blocks["{k}"].value', index=0, type="SCRIPTED", expr="x * (1 - x) * 4" if k.endswith(".mid") else "x", mute=False, mods=[], keys=dict(extend="CONSTANT", k=[]),
                                vars=[dict(name="x", type="SINGLE_PROP", targets=[dict(id=None, path=f'pose.bones["keys"]["{k.removesuffix(".mid")}"]', bone="keys", channel=None, space=None, mode=None)])]))
        stages = [dict(kind="skin", volume=False)] + ([dict(kind="subdivide", levels=m.divide, limit=False, uv="PRESERVE_BOUNDARIES", boundary="ALL", creases=False)] if m.divide else [])
        if hasattr(m, "parts"):
            a["part"] = m.parts[1].astype(np.int32)
        meta[n] = dict(groups=groups, stages=stages, **({"parts": list(m.parts[0])} if hasattr(m, "parts") else {}), keys=[(k, 0.0, -1.0, 2.0) for k, _ in mine], materials=[n], matrix=np.eye(4).tolist())
        A |= {f"{n}/{k}": v for k, v in a.items()}
        look = dict(materials={n: dict(color=list(m.look.get("color", (.6, .6, .6))), rough=m.look["rough"], metal=m.look.get("metal", 0.0))}, low=[0, 0], tiles=[1, 1], tint=[*m.look.get("color", (1, 1, 1)), 1], both=m.look.get("both", True))
        if m.look.get("picture"):
            look["picture"], look["tint"] = f"{n}/color", [1, 1, 1, 1]
            pictures[f"{n}/color"] = m.pictures[m.look["picture"]]
        for k in ("normal", "rough", "flesh"):
            if k in m.pictures:
                pictures[f"{n}/{k}"] = m.pictures[k]
        if "alpha" in m.look:
            look["alpha"] = m.look["alpha"]
        looks[n] = look
    json.dump(dict(name=name, world=np.eye(4).tolist(), bones=bones, actions={}, drivers=drivers, shapes={}, licence={}), open(Path(folder) / f"{name}.rig.json", "w"))
    np.savez_compressed(Path(folder) / f"{name}.skin.npz", meta=json.dumps(meta), **A)
    np.savez_compressed(Path(folder) / f"{name}.look.npz", meta=json.dumps(looks), **pictures)


# -- eyes ---------------------------------------------------------------------------------------------
def eyeball(r, clear, look=.62, rings=28, around=32):
    """A ball that looks along -y, its iris a shallow dish within `look` radians of its middle; or the clear front over it, that bulges."""
    a = np.concatenate([np.linspace(0, look * 1.15, rings // 2, endpoint=False), np.linspace(look * 1.15, np.pi, rings // 2 + 1)]) if not clear else np.linspace(0, look * 1.35, rings // 2)
    t = np.arange(around) / around * 2 * np.pi
    flat = np.cos(look) * r
    out = []
    for x in a:
        if clear:
            k = np.clip(1 - x / (look * 1.35), 0, 1)
            q = r * (.994 + .112 * k * k * (3 - 2 * k))  # it rises out of the ball: at its rim it would show through a lid
            y, s = -q * np.cos(x), q * np.sin(x)
        elif x < look:
            s = r * np.sin(look) * x / look
            y = -(flat - .05 * r * (1 - (x / look) ** 2))
        else:
            y, s = -r * np.cos(x), r * np.sin(x)
        out.append(np.stack([s * np.cos(t), np.full(around, y), s * np.sin(t)], 1))
    V = np.concatenate(out)
    i, j = np.meshgrid(np.arange(len(a) - 1), np.arange(around), indexing="ij")
    k = (j + 1) % around
    F = np.stack([i * around + j, (i + 1) * around + j, (i + 1) * around + k, i * around + k], -1).reshape(-1, 4)
    rad = np.minimum(a / look * .25, .25 + (a - look) / (np.pi - look) * .24) if not clear else a / a.max() * .4
    U = np.concatenate([np.stack([.5 + q * np.cos(t), .5 + q * np.sin(t)], 1) for q in rad])
    return V, F, U[F]


def iris_picture(color, pupil=.38, white="#e3dcd3", ring=.55, size=768, look=.60, nose=0):
    """The iris fills the middle half of the picture, the white of the eye the rest; `look`, how wide the iris is seen from the ball's middle. The upper
    lid's shade is in it, for a lid goes down with the eye, and on the side of the `nose` the red of the corner."""
    y, x = np.mgrid[:size, :size] / (size - 1) - .5
    q, a = np.hypot(x, y) / .25, np.arctan2(y, x)
    rng = np.random.default_rng(3)
    ways = sum(w * np.sin(a * k + p + 3 * q * s) for k, w, p, s in zip(rng.integers(20, 130, 14), rng.uniform(.4, 1, 14), rng.uniform(0, 7, 14), rng.uniform(-1, 1, 14))) / 14
    c = hexed(color)
    inner = np.clip((q - pupil) / (1 - pupil), 0, 1)
    iris = c[None, None] * (.75 + .55 * np.clip(1 - inner * 1.4, 0, 1) + .38 * ways)[..., None] + np.array([.16, .10, .03]) * np.clip(1 - np.abs(inner - .12) / .16, 0, 1)[..., None] * .5
    iris *= (1 - ring * np.clip((q - .84) / .14, 0, 1) ** 1.5)[..., None]
    step = lambda lo, hi: np.clip((q - lo) / (hi - lo), 0, 1)[..., None]  # noqa: E731
    iris = iris * step(pupil * .94, pupil * 1.04) + .012 * (1 - step(pupil * .94, pupil * 1.04))
    ball = hexed(white) * (1 - np.array([.02, .16, .18]) * np.clip((q - 1.25) / .75, 0, 1)[..., None])
    turn = np.where(q < 1, q * look, look + (q - 1) * (np.pi - look) / .96)  # how far from the middle of the look, and that by its two ways
    high, side = (turn * v / np.maximum(q * .25, 1e-6) for v in (-y, x))
    soft = lambda t, lo, hi: (u := np.clip((t - lo) / (hi - lo), 0, 1)) * u * (3 - 2 * u)  # noqa: E731
    if nose:
        red = (.62 * soft(side * nose, .72, 1.02))[..., None]
        ball = ball * (1 - red) + np.array([.80, .50, .46]) * red
    ball = ball * (1 - .22 * soft(np.abs(side), .55, 1.0))[..., None]
    im = iris * (1 - step(.95, 1.05)) + ball * step(.95, 1.05)
    im = im * (1 - .50 * soft(high, .02, .46)[..., None] * (.90, 1, 1))
    return (np.clip(im, 0, 1) * 255 + .5).astype(np.uint8)[::-1]
