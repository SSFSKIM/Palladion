"""A solid figure in a scene: its rig, told what its act comes to as expressions of the time, and the meshes that it bends (`record.py`)."""

from __future__ import annotations

import functools

import numpy as np

from palladion import expr as X
from palladion.core import Group, Surface, rigs
from palladion.three_d.coloring import SpaceHandle, surface_look
from palladion.three_d.images import ImagePaint

from . import record


def moves(v) -> bool:
    """Whether a value goes with the time or with what a node is."""
    if not isinstance(v, X.Expr):
        return False
    stack, seen = [v], set()
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        if e.op in (X.Op.Time, X.Op.Read, X.Op.Column):
            return True
        stack.extend(e.args)
    return False


@functools.lru_cache(None)
def _skins(file, name, levels):
    """A mesh's skin and its faces, as bytes that every figure of this file shares."""
    look = file.looks.get(name, {})
    k = record.skin(file.skins, name, levels, look.get("low", (0, 0)), look.get("tiles", (1, 1)))
    sizes, corners, _ = file.skins.cage(name)
    start = np.cumsum(sizes) - sizes
    fan = np.concatenate([np.stack([start[sizes > i + 1], start[sizes > i + 1] + i, start[sizes > i + 1] + i + 1], 1) for i in range(1, int(sizes.max()) - 1)])
    rest = file.skins.points(name, file.rig({}, 1), "cage")[0]
    m = file.skins.meshes[name]
    if m.own:
        rest = record._moved(m.own[0], rest)
    slots = [int(s) for s in np.unique(m.slot)]
    return record.skin_bytes(k), [record.mesh_bytes(q) for q in k.mesh] if k.mesh else None, (rest.reshape(-1), corners[fan].reshape(-1).astype(np.uint32), np.zeros(0)), slots


class OnStage(SpaceHandle):
    """`act`: an Acting. `levels`: how often the faces of its meshes are divided, else as their artist has it. `bones`: those that `bone(name)`
    gives a place for something to go with."""

    def __init__(self, act, *, levels=None, bones=(), key=None):
        F = act.figure
        self.act, self.figure = act, F
        told = act.inputs(X.time())
        live = [k for k, v in told.items() if moves(v)]
        start = act.inputs(0.0)
        first = {k: float(np.asarray(v, float).ravel()[0]) for k, v in start.items()}
        fixed = {k: v for k, v in first.items() if k not in live}
        meshes = [n for n in F.file.skins.meshes if n not in F.card.hidden]
        R = record.Recording(F, {k: first[k] for k in live}, lambda told: F.rig(F.said(fixed | told, 1), 1), meshes, bones)
        self.recording = R
        fields, readings = R.fields()
        by = {repr(k): told[k] for k in live}
        self.program = record.program_bytes(fields)
        rig = rigs.Rig(self.program, {i: by[n] for i, n in enumerate(fields["inputs"])}, readings, key="rig")
        node = Group(rig, key=key, type_name="Figure")
        self.rig, self.surfaces = rig, {}
        for part, name in enumerate(meshes):
            skin, own, rest, slots = _skins(F.file, name, levels)
            for i, slot in enumerate(slots):
                s = rigs.BentSurface(rigs.Bent(rig, part, skin, own[i] if own else None, 0 if own else i), mesh=rest, uvs=np.zeros(2 * len(rest[0]) // 3), key=f"{name}/{slot}" if len(slots) > 1 else name, type_name="Mesh")
                self._look(s, name, slot)
                self.surfaces[s.key] = s
                node.add(s)
        for b in bones:
            v = rig.reading(b)
            g = Group(key="bone " + b)
            g.translation, g.rotation, g.scale = tuple(v[:3]), (v[4], v[5], v[6], v[3]), tuple(v[7:])
            node.add(g)
            self.surfaces["bone " + b] = g
        super().__init__(node)

    def bone(self, name):
        """What goes with a bone: a node to add to."""
        return self.surfaces["bone " + name]

    def _points(self):
        return np.concatenate([s.mesh[0].reshape(-1, 3) for s in self.surfaces.values() if isinstance(s, Surface)])

    def _look(self, node, name, slot):
        """As its file has it: a picture or a colour, and how rough it is."""
        file = self.figure.file
        look = file.looks.get(name, {})
        of = list(look.get("materials", {}).values()) or [{}]
        k = of[slot] if slot < len(of) and isinstance(of[slot], dict) else {}
        own, tint = look.get("picture", f"{name}/color"), look.get("tint", (1, 1, 1, 1))
        node.double_sided = bool(look.get("both", False))
        rough = min(max(float(k.get("rough", .5)), .05), 1.0)
        if f"{name}/rough" in file.pictures:
            rough = float(file.pictures[f"{name}/rough"].mean()) / 255
        encoded = lambda c: tuple(float(v) for v in np.where(np.asarray(c, float) <= .0031308, 12.92 * np.asarray(c, float), 1.055 * np.maximum(np.asarray(c, float), 0) ** (1 / 2.4) - .055))  # noqa: E731
        color = _picture(file, own, look.get("alpha") is not None) if own in file.pictures else encoded(k.get("color", tint[:3]))
        surface_look(node, "Figure", material=None, color=color, default=(.6, .6, .6), metalness=float(k.get("metal", 0.0)), roughness=rough)
        if "cornea" in name:
            node.opacity = .12
        elif own not in file.pictures and tint[3] < 1:
            node.opacity = float(tint[3])


@functools.lru_cache(None)
def _picture(file, name, through):
    """A picture of the file, whose first row is its lowest, as an image paint has it; its alpha where that is said to let light `through`."""
    a = file.pictures[name][::-1]
    return ImagePaint(np.ascontiguousarray(a) if through and a.shape[2] == 4 else np.concatenate([a[..., :3], np.full((*a.shape[:2], 1), 255, np.uint8)], 2))
