"""What a figure is made of: its rig, its meshes, how they look, and its card. `Record` is what the engine and the rehearsal ask for; one maker of it
reads a folder, as `vrm.py` and `tools/figures/blend_*.py` write them, and another is a script (`made.py`)."""
import functools
import json
import os
import tomllib
from pathlib import Path

import numpy as np

from . import draft
from .bones import Rig
from .skins import Skins, _around

AT_REST = np.eye(4).tolist()
UNDER = "cloth: body"


def bone(name, parent, rest, length, **more) -> dict:
    """A bone as a rig's data has it: `rest` its 4 x 4 at rest in the figure's space."""
    return dict(name=name, parent=parent, rest=np.asarray(rest, float).tolist(), length=float(length), deform=True, inherit_rotation=True, inherit_scale="FULL", local_location=True, connected=False,
                mode="QUATERNION", location=[0, 0, 0], quaternion=[1, 0, 0, 0], euler=[0, 0, 0], scale=[1, 1, 1], constraints=[], props={}) | more


def rig_data(name, bones, keys, halfway=None, **more) -> dict:
    """The rig of bones alone. `keys`: the shape keys of each mesh by its name; each is a number of a bone of their own, that drives it in all that have it: "keys", or with
    a number after that where a bone of the figure is called so. `halfway`: of a mesh, keys that are the middle of another, {"shut.mid": "shut"}: a lid turns about its ball,
    so at half it is off the straight way by so much. Such a key has no number of its own; which is one its file says, or the script, and never its name."""
    there, holds = {b["name"] for b in bones}, "keys"
    while holds in there:
        holds = f"keys {int(holds[5:] or 1) + 1}"
    whole = {(n, k): (halfway or {}).get(n, {}).get(k) for n, of in keys.items() for k in of}
    props = {whole[n, k] or k: 0.0 for n, of in keys.items() for k in of}
    drivers = [dict(owner="keys:" + n, path=f'key_blocks["{k}"].value', index=0, type="SCRIPTED", expr="x * (1 - x) * 4" if whole[n, k] else "x", mute=False, mods=[], keys=dict(extend="CONSTANT", k=[]),
                    vars=[dict(name="x", type="SINGLE_PROP", targets=[dict(id=None, path=f'pose.bones["{holds}"]["{whole[n, k] or k}"]', bone=holds, channel=None, space=None, mode=None)])]) for n, of in keys.items() for k in of]
    return dict(name=name, world=AT_REST, bones=[*bones, bone(holds, None, AT_REST, bones[0]["length"], deform=False, props=props, holds_keys=True)], actions={}, drivers=drivers, shapes={}, **more)


def mesh_data(m: dict, called, material: str, volume=False) -> tuple[dict, dict]:
    """A mesh's arrays and what is said of it, as `Skins` has them: `m` has points, normals, faces of three, uv for each corner, for each point its bones and their
    weights, and keys as `[(name, how far each point goes)]`. `called`: the name of a bone."""
    F, count = m["faces"], len(m["points"])
    pairs = np.unique(np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1), axis=0)
    used = np.unique(m["bones"][m["weights"] > 0])
    number = {b: i for i, b in enumerate(used)}
    p, j = np.nonzero(m["weights"] > 0)
    a = dict(points=m["points"], face_sizes=np.full(len(F), 3, np.int32), corners=F.ravel().astype(np.int32), uv=m["uv"].astype(np.float32), slot=np.zeros(len(F), np.int32), smooth_faces=np.ones(len(F), bool), edges=pairs.astype(np.int32),
             crease=np.zeros(len(pairs), np.float32), sharp=np.zeros(len(pairs), bool), hidden=np.zeros(count, bool), weight_point=p.astype(np.int32), weight_group=np.array([number[b] for b in m["bones"][p, j]], np.int32), weight=m["weights"][p, j],
             normals=m["normals"].astype(np.float32))
    mine = [(k, d) for k, d in m["keys"] if np.abs(d).max() > 1e-6]
    for i, (_, d) in enumerate(mine):
        at = np.nonzero(np.abs(d).max(1) > 1e-7)[0]
        a[f"key{i}.at"], a[f"key{i}.by"] = at.astype(np.int32), d[at]
    return a, dict(groups=[called(b) for b in used], stages=[dict(kind="skin", volume=volume)], keys=[(k, 0.0, 0.0, 1.0) for k, _ in mine], materials=[material], matrix=AT_REST)


def welded(P, N, keys=(), alike=.5, goes=None) -> tuple[np.ndarray, np.ndarray]:
    """A model has a point once for each corner whose picture or normal differs; here one of one place and one normal is one again, so that its two sides go
    together and are shaded as one. Which are kept, and which of these each is. `alike`: the cosine up to which two normals are one. `goes`:
    the share that each bone has in each point; two that go with other bones are two, so that what is laid edge to edge comes apart."""
    what = np.round(np.concatenate([P, *keys], 1) * 2e4).astype(np.int64)
    _, of = np.unique(what, axis=0, return_inverse=True)
    of = of.ravel()
    order = np.argsort(of, kind="stable")
    new, cut = np.empty(len(P), int), np.nonzero(np.diff(of[order], prepend=-1))[0]
    firsts = []
    for a, b in zip(cut, [*cut[1:], len(order)]):
        here = []
        for q in order[a:b]:
            for r in here:
                if N[firsts[r]] @ N[q] > alike and (goes is None or np.abs(goes[firsts[r]] - goes[q]).max() < 1e-3):
                    new[q] = r
                    break
            else:
                new[q] = len(firsts)
                here.append(len(firsts))
                firsts.append(q)
    return np.array(firsts), new


def _finer(sizes, uv, levels):
    """The corners' coordinates of a mesh divided so often, in the order of `divide._once`."""
    for _ in range(levels):
        before, after = _around(sizes)
        face = np.repeat(np.arange(len(sizes)), sizes)
        middle = np.stack([np.bincount(face, uv[:, c], len(sizes)) for c in range(2)], 1) / sizes[:, None]
        uv = np.stack([uv, (uv + uv[after]) / 2, middle[face], (uv + uv[before]) / 2], 1).reshape(-1, 2)
        sizes = np.full(len(uv) // 4, 4)
    return uv


class Record:
    """A figure's `name`; its `rig` and the `skins` that it bends; `says`, its card's tables; of each mesh its `looks`, and the `pictures` these name; `key`, which is
    another when any of it is; and `apart`, the meshes that are here for their size and for rehearsal alone, since a scene draws what they stand for."""

    name: str
    key: tuple
    rig: Rig
    skins: Skins
    says: dict
    looks: dict
    pictures: dict
    apart: tuple = ()

    @functools.lru_cache(None)
    def _floats(self, picture):
        return self.pictures[picture].astype(np.float32)

    @functools.lru_cache(None)
    def drawn(self, mesh, levels=1):
        """A mesh for `draft`: its division so often, and the part."""
        m = self.skins.meshes[mesh]
        sizes, corners, own = self.skins.cage(mesh)
        divided = any(s["kind"] == "subdivide" for s in m.meta["stages"]) and levels
        uv, slots = m.uv[own].astype(float), m.slot[np.searchsorted(np.cumsum(m.face_sizes), own, "right")]
        way = None
        if divided:
            uv = _finer(sizes, uv, levels)
            slots = np.repeat(slots, 4 ** levels)
            way = self.skins.division(mesh, levels)
            sizes, corners = way.sizes, way.corners
        start = np.cumsum(sizes) - sizes
        fan = np.concatenate([np.stack([start[sizes > k + 1], start[sizes > k + 1] + k, start[sizes > k + 1] + k + 1], 1) for k in range(1, int(sizes.max()) - 1)])
        look = self.looks.get(mesh, {})
        kinds = [look.get("materials", {}).get(n) or {} for n in m.meta["materials"]] or [{}]
        rough = float(np.mean([k.get("rough", .5) for k in kinds]))
        if (named := look.get("rough", f"{mesh}/rough")) in self.pictures:
            of = self.pictures[named]
            rough = float(of[of > 0].mean()) / 255 if of.any() else rough  # 0 is where no face lies
        kw = dict(rough=min(max(rough, .3), .8))
        if mesh in self.says.get("clear", ()):
            kw |= dict(rough=.14, shines=6., clear=True)
        kw |= dict(alpha=look.get("alpha"), tint=look.get("tint", (1, 1, 1, 1)))
        if (own := look.get("picture", f"{mesh}/color")) in self.pictures:
            kw |= dict(uv=((uv - look["low"]) / look["tiles"])[fan], picture=self._floats(own))
        else:
            kw |= dict(color=np.array([k.get("color", (.5,) * 3) for k in kinds])[slots[fan[:, 0]]])
        return way, draft.Part(corners[fan], **kw)


#: The files of a figure's folder, each after the figure's name and a dot. One that is read from now on belongs here too, or the library refuses it.
PARTS = ("rig.json", "skin.npz", "look.npz", "under.npz", "card.toml")


class FigureFile(Record):
    def __init__(self, folder, held: dict[str, Path] | None = None, ready: str | None = None):
        """`held`: its files by what follows its name, `rig.json`, where they lie in no folder of its own but in the store, each called by its digest;
        then these alone are read. `ready`: which of the library's it is."""
        self.folder, self.held, self.ready = Path(folder), held, ready
        name = self.name = self.folder.name
        at = lambda what: self.folder / f"{name}.{what}" if held is None else held[what]  # noqa: E731
        self.rig = Rig(json.loads(at("rig.json").read_text()))
        self.skins = Skins(dict(np.load(at("skin.npz"), allow_pickle=False)), self.rig)
        under = at("under.npz") if held is None or "under.npz" in held else None
        if under is not None and under.exists():  # the body under its clothes, which these meet and nobody sees
            U = np.load(under, allow_pickle=False)
            n, W = len(U["points"]), U["weights"]
            m = dict(points=U["points"].astype(float), normals=np.zeros((n, 3)), faces=U["faces"].astype(np.int64), uv=np.zeros((3 * len(U["faces"]), 2)), bones=np.tile(np.arange(W.shape[1]), (n, 1)), weights=W, keys=[])
            self.skins.hide(UNDER, *mesh_data(m, [str(b) for b in U["bones"]].__getitem__, UNDER))
        beside, ours = at("card.toml"), Path(__file__).parent / "cards" / f"{name}.card.toml"
        self.card = beside if held is not None or beside.exists() else ours
        self.says = tomllib.loads(self.card.read_text())
        look = at("look.npz") if held is None or "look.npz" in held else None
        self.pictures = dict(np.load(look)) if look is not None and look.exists() else {}
        self.looks = json.loads(str(self.pictures.pop("meta"))) if self.pictures else {}

    @functools.cached_property
    def key(self):
        """What the files are, without reading them whole."""
        if self.held is not None:
            return tuple((what, p.name) for what, p in sorted(self.held.items()))
        return tuple((f.name, f.stat().st_size, f.stat().st_mtime_ns) for f in sorted({*self.folder.iterdir(), self.card}) if f.is_file())


def opened(name):
    """A figure by name: a folder, one of `PALLADION_FIGURES`, or a ready one of the library; or an asset, a person or a creature that was asked for by words."""
    from palladion import library

    if hasattr(name, "asset_id"):
        from palladion.assets.figures import folder

        name = folder(name)
    file = _opened(name)
    if file.ready:
        library.taken.add(file.ready)
    return file


@functools.lru_cache(4)
def _opened(name):
    from palladion import library

    among = [Path(d).expanduser() for d in os.environ.get("PALLADION_FIGURES", "~/.local/share/palladion/figures").split(os.pathsep)]
    for p in (Path(name).expanduser(), *(d / name for d in among)):
        if (p / f"{p.name}.rig.json").exists():
            return FigureFile(p)
    if (ready := library.figure(str(name))) is not None:
        return ready
    there = sorted({f.parent.name for d in among for f in d.glob("*/*.rig.json")})
    said = library.instead(name, acts=True) + " " if isinstance(name, str) and library.NAME.fullmatch(name) else ""
    raise FileNotFoundError(f"no figure is called {name!r}. {said}One of your own is a folder with a {Path(name).name}.rig.json in it, or the name of one in {', '.join(map(str, among))} (PALLADION_FIGURES), "
                            f"where {', '.join(there) + ' are' if there else 'none is'}")
