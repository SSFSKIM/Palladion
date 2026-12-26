"""A figure's file: its rig, its meshes and how they look, as `tools/figures/blend_*.py` wrote them."""
import functools
import json
import os
import tomllib
from pathlib import Path

import numpy as np

from . import draft
from .bones import Rig
from .skins import Skins, _around


def _finer(sizes, uv, levels):
    """The corners' coordinates of a mesh divided so often, in the order of `divide._once`."""
    for _ in range(levels):
        before, after = _around(sizes)
        face = np.repeat(np.arange(len(sizes)), sizes)
        middle = np.stack([np.bincount(face, uv[:, c], len(sizes)) for c in range(2)], 1) / sizes[:, None]
        uv = np.stack([uv, (uv + uv[after]) / 2, middle[face], (uv + uv[before]) / 2], 1).reshape(-1, 2)
        sizes = np.full(len(uv) // 4, 4)
    return uv


class FigureFile:
    def __init__(self, folder):
        self.folder = Path(folder)
        name = self.folder.name
        self.rig = Rig(json.load(open(self.folder / f"{name}.rig.json")))
        self.skins = Skins(self.folder / f"{name}.skin.npz", self.rig)
        beside, ours = self.folder / f"{name}.card.toml", Path(__file__).parent / "cards" / f"{name}.card.toml"
        self.card = beside if beside.exists() else ours
        look = self.folder / f"{name}.look.npz"
        self.pictures = dict(np.load(look)) if look.exists() else {}
        self.looks = json.loads(str(self.pictures.pop("meta"))) if self.pictures else {}

    @functools.lru_cache(None)
    def _floats(self, picture):
        return self.pictures[picture].astype(np.float32)

    @functools.cached_property
    def _clear(self):
        return tomllib.loads(Path(self.card).read_text()).get("clear", ())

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
        if f"{mesh}/rough" in self.pictures:
            of = self.pictures[f"{mesh}/rough"]
            rough = float(of[of > 0].mean()) / 255 if of.any() else rough  # 0 is where no face lies
        kw = dict(rough=min(max(rough, .3), .8))
        if mesh in self._clear:
            kw |= dict(rough=.14, shines=6., clear=True)
        kw |= dict(alpha=look.get("alpha"), tint=look.get("tint", (1, 1, 1, 1)))
        if (own := look.get("picture", f"{mesh}/color")) in self.pictures:
            kw |= dict(uv=((uv - look["low"]) / look["tiles"])[fan], picture=self._floats(own))
        else:
            kw |= dict(color=np.array([k.get("color", (.5,) * 3) for k in kinds])[slots[fan[:, 0]]])
        return way, draft.Part(corners[fan], **kw)


def opened(name):
    """A figure by name, a folder or one of `PALLADION_FIGURES`; or an asset, a person or a creature that was asked for by words."""
    if hasattr(name, "asset_id"):
        from palladion.assets.figures import folder

        name = folder(name)
    return _opened(name)


@functools.lru_cache(4)
def _opened(name):
    among = [Path(d).expanduser() for d in os.environ.get("PALLADION_FIGURES", "~/.local/share/palladion/figures").split(os.pathsep)]
    for p in (Path(name).expanduser(), *(d / name for d in among)):
        if (p / f"{p.name}.rig.json").exists():
            return FigureFile(p)
    there = sorted({f.parent.name for d in among for f in d.glob("*/*.rig.json")})
    raise FileNotFoundError(f"no figure is called {name!r}: it is a folder with a {Path(name).name}.rig.json in it, or the name of one in {', '.join(map(str, among))} (PALLADION_FIGURES), "
                            f"where {', '.join(there) + ' are' if there else 'none is'}")
