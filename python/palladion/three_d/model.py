"""`Model`: a glTF file as ordinary objects, its parts by name (C5). The file's own form ends in `gltf.py`."""

from __future__ import annotations

import difflib
import os
from pathlib import Path

import numpy as np

from palladion import files
from palladion.core import Group, ImagePaint, PaintUse, Surface
from palladion.core.bodies import all_bound
from palladion.core.nodes import SurfaceMap
from palladion.expr import call_site
from palladion.mobject.frame import quaternion_matrix
from palladion.mobject.owner import Owner
from palladion.theme import constants as C

from . import gltf
from .clear import Clear, ClearParts, clear_of, encoded, make_clear
from .closing import closed, thickness
from .coloring import say_all_closed
from .depth import Deep
from .emission import put
from .motion import ModelMotion
from .coloring import SpaceHandle
from .solids import _Closed

# What `without=` may name: what a file can have and is not drawn yet.
_LACKS = ("textures", "KTX2 textures", "a third set of texture coordinates", "vertex colors", "points", "lines", "unlit materials", "specular-glossiness materials", "specular",
          *(x.replace("_", " ") for x in gltf._LAYERS))
_HELD = {"skeletons": "held as the file is saved", "morph targets": "held as the file is saved",
         "hidden parts": "which `.set_opacity(1)` shows",
         "partly clear materials": "drawn as wholly clear", "slightly clear materials": "drawn as matte",
         "images and light of their own on clear materials": "whose mean colour and roughness stand for them",
         "open clear parts": "drawn as thin sheets, since a body that light bends in is closed"}


# What a motion moves that is not drawn moving yet.
_HELD_STILL = ("skeletons", "morph targets", "materials")


class _Motions:
    """The animations of a file, read when asked for; a model's copies share them."""

    def __init__(self, names: tuple, read):
        self.names, self.read = names, read


class _AsSaved:
    def __repr__(self) -> str:
        return "as saved"


_AS_SAVED = _AsSaved()  # an emission that nobody states: None takes the file's own away


class ModelWarning(UserWarning):
    """MODEL_NOT_CARRIED (a registered warning code), at the author's line."""

    def __init__(self, message: str):
        self.code, self.text = "MODEL_NOT_CARRIED", message
        super().__init__(message)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


def _refuse(code: str, message: str, fix: str | None = None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError(code, message, *call_site(), fix=fix)


def _listed(found: dict, held: bool = True) -> str:
    def places(names):
        more = f" and {len(names) - 4} more" if len(names) > 4 else ""
        return f" ({', '.join(names[:4])}{more})" if names else ""

    return ", ".join(what + places(names) + (f", {_HELD[what]}" if held and what in _HELD else "") for what, names in found.items())


def _near(word: str, names: list) -> list:
    return difflib.get_close_matches(word, names, 4, 0.5) or [
        n for n in names if word.casefold() in n.casefold()][:4] or names[:8]


def _some(names: list, near: list) -> str:
    return ", ".join(map(repr, near)) + (" ..." if len(names) > len(near) else "")


class _Named:
    """A part of a model: found by its name, and those it holds by theirs."""

    _name: str | None = None

    @property
    def name(self) -> str | None:
        """Its name in the file."""
        return self._name

    def _below(self, path: tuple = ()):
        """`(path of names, part)` of every part it holds, in the file's order; several of one name beside one another are
        `name`, `name#2`, ..."""
        held = [m for m in self._submobjects if isinstance(m, _Named)]
        for m, called in zip(held, _keys(m._name for m in held)):
            yield (*path, called), m
            yield from m._below((*path, called))

    def __getitem__(self, value):
        """The part of that name, `arm["housing"]`; where several have it, by the names it hangs from, `arm["left/wheel"]`.
        A number or a slice counts the parts, as in Manim."""
        if not isinstance(value, str):
            return super().__getitem__(value)
        want = value.strip("/")
        found = [(p, m) for p, m in self._below() if ("/" + "/".join(p)).endswith("/" + want)]
        if len(found) > 1 and (whole := [f for f in found if "/".join(f[0]) == want]):
            found = whole
        if len(found) == 1:
            return found[0][1]
        if found:
            _refuse("MODEL_PART_UNKNOWN", f"{len(found)} parts are named {value!r}: "
                    + ", ".join(repr("/".join(p)) for p, _ in found[:6]) + (" ..." if len(found) > 6 else ""),
                    "Say which, with the names it hangs from.")
        names = list(dict.fromkeys(p[-1] for p, _ in self._below()))
        _refuse("MODEL_PART_UNKNOWN", f"no part is named {value!r}"
                + (f"; there is {_some(names, _near(want.split("/")[-1], names))}" if names else ": it has none"),
            "Take a name that `print(model.parts())` lists.")

    def parts(self) -> str:
        """Its parts by name, those a part holds under it, with what each is made of, as text to print."""
        def about(m) -> str:
            if not isinstance(m, ModelSurface):
                return ""
            said = [w for w in (m.material_name if m.material_name != m._name else None, "hidden" if m._hidden else None) if w]
            return f" ({', '.join(said)})" if said else ""

        return "\n".join("  " * (len(p) - 1) + p[-1] + about(m) for p, m in self._below())

    def made_of(self, material: str) -> Group:
        """Every part that wears the file's material of that name, as a group: `car.made_of("paint").set_color(P.RED)`."""
        worn = [m for m in self.get_family() if isinstance(m, ModelSurface)]
        if found := [m for m in worn if m.material_name == material]:
            return self.get_group_class()(*found)
        names = sorted({m.material_name for m in worn if m.material_name is not None})
        _refuse("MODEL_PART_UNKNOWN", f"no part is made of {material!r}: "
                + (f"there is {_some(names, _near(material, names))}" if names else "the file names no materials"),
                "Take a name that `print(model.parts())` shows in brackets, or a part by its own name.")


class ModelSurface(_Named, _Closed):
    """What a model draws in one material, whose name in the file is `material_name`. `material` is the `ShaderMaterial` it is
    given in its place, as on any surface."""

    material_name: str | None = None
    _hidden = False  # in the file, by itself or by what it hangs from

    def _called(self) -> str:
        return f"the model's part {self._name!r}"


class ModelPart(ClearParts, Deep, _Named, Owner):
    """Several parts and surfaces of a model that move as one."""

    _made_at, point_at = SpaceHandle._made_at, SpaceHandle.point_at

    def _has_own_points(self) -> bool:
        return False

    @property
    def closed(self) -> bool:
        """Whether all that is drawn of it bounds bodies (`SurfaceHandle.closed`). Set, it says so of each mesh, one in several
        materials as a whole: `model.closed = True` fills one that has a hole, which else is cut as a sheet."""
        return all_bound([m.node for m in self.get_family() if isinstance(m, ModelSurface)])

    @closed.setter
    def closed(self, value) -> None:
        say_all_closed([m for m in self.get_family() if isinstance(m, ModelSurface)], value)

    @property
    def material(self):
        """The `ShaderMaterial` that all of it is made of, or None. Setting one makes every surface in it of that."""
        worn = [m.material for m in self.get_family() if isinstance(m, ModelSurface)]
        return worn[0] if worn and all(m is worn[0] for m in worn) else None

    @material.setter
    def material(self, value) -> None:
        for m in self.get_family():
            if isinstance(m, ModelSurface):
                m.material = value


def _wear_inside(node, m: gltf.Material, called: str, over: np.ndarray, left: dict) -> None:
    """Makes `node` clear as its file says. What its light has become is stated for the way through the body itself, in place of so
    many metres of the file, so that a model made larger keeps its look, as a named one does. `over`: its size and turn in the file."""
    i, tint = m.inside, m.color
    thin = not i.thick
    if not thin and (closed(node.mesh).open or not closed(node.mesh).thickness):
        thin = True
        found = left.setdefault("open clear parts", [])
        if called not in found:
            found.append(called)
    if i.after < np.inf:
        share = (i.thick if thin else thickness(closed(node.mesh).mesh, over)) / i.after
        tint = tuple(c * max(a, 1e-30) ** share for c, a in zip(tint, i.tint))
    make_clear(node, called, Clear(ior=i.ior, tint=encoded([max(c, 1e-30) for c in tint]), roughness=m.roughness, thin=thin))


def _surface(piece: gltf.Piece, name: str, key: str, hidden: bool, over: np.ndarray, left: dict) -> ModelSurface:
    m = piece.material
    uvs, uvs2, tangents = piece.skin
    node = Surface(mesh=piece.mesh, uvs=uvs, uvs2=uvs2, tangents=tangents, double_sided=m.double_sided, key=key, type_name="ModelSurface")
    node.base_color, node.opacity, node.metalness, node.roughness = (
        m.color, 0.0 if hidden else m.opacity, m.metalness, m.roughness)
    if m.specular != 1:
        node.specular = m.specular
    for word, value in m.over:
        setattr(node, word, value)
    node.closed, node.skin = piece.body, piece.together
    if any(m.emission):
        put(node, m.emission, m.strength)
    if m.unlit:
        node.domain = Surface.DOMAINS["display"]
    if m.through is not None:
        (node.translucency, node.translucent_color), node.own_through = m.through, False
    laid: dict = {}
    for image in m.images:  # one definition for the images that are one picture in one place
        same = id(image.pixels), image.place, image.wrap, image.pixelated
        if same not in laid:
            laid[same] = ImagePaint(image.pixels, pixelated=image.pixelated, wrap=image.wrap)
            node.add(laid[same])
        node.maps += (SurfaceMap(image.kind, PaintUse(laid[same], image.place), image.uv_set, image.strength, image.alpha),)
        if image.kind == "color" and m.cut:
            node.maps += (SurfaceMap("cut", PaintUse(laid[same], image.place), image.uv_set),)
            node.cut = m.cut
    if m.inside is not None:
        _wear_inside(node, m, name, over, left)
    made = ModelSurface(node)
    made._name, made.material_name, made._hidden = name, m.name or None, hidden
    return made


def _keys(names) -> list:
    """A key of its own for each: its name, and for those after the first of one name `name#2`, `name#3`, ..."""
    names = list(names)
    taken, out = set(names), []
    seen: dict = {}
    for n in names:
        k, key = seen.get(n, 0) + 1, n
        while k > 1 and (key := f"{n}#{k}") in taken:
            k += 1
        seen[n] = k
        taken.add(key)
        out.append(key)
    return out


def _made(part: gltf.Part, key: str, found: dict, left: dict, hidden: bool = False, over: np.ndarray | None = None):
    hidden = hidden or not part.shown
    over = (np.identity(3) if over is None else over) @ (quaternion_matrix(part.rotation) * np.array(part.scale))
    name = part.name or f"node {part.number}"
    if len(part.pieces) == 1 and not part.children:
        made = _surface(part.pieces[0], name, key, hidden, over, left)
    else:
        called = [p.material.name or f"surface {i + 1}" for i, p in enumerate(part.pieces)]
        called += [p.name or f"node {p.number}" for p in part.children]
        keys = _keys(called)
        held = [_surface(p, n, k, hidden, over, left) for p, n, k in zip(part.pieces, called, keys)]
        held += [_made(p, k, found, left, hidden, over) for p, k in zip(part.children, keys[len(held):])]
        made = ModelPart(Group(key=key, type_name="ModelPart"), *held)
        made._name = name
    # Whoever plays the file's animations finds the part and its place in the file by its number there.
    found[part.number] = made, {"translation": part.translation, "rotation": part.rotation, "scale": part.scale}
    node = made.node
    node.translation, node.rotation, node.scale = part.translation, part.rotation, part.scale
    return made


class Model(ModelPart):
    """`Model("robot.glb", height=2)`: a glTF file (`.glb`, or `.gltf` with its files beside it) as objects of the scene.

    Its parts are the file's, by name: `robot["arm"].animate.rotate(...)`, `robot["head"].set_color(P.RED)`;
    `print(robot.parts())` lists them. It stands as in the file, the file's own origin at the scene's, its up along z and
    its front towards -y; `height=` (or `width=`, `depth=`, along x and y) makes it that large.

    What a file holds and is not drawn yet stops the build, and names what to write to bring the model without it.
    `without=("textures",)` brings each material in its plain colour, with no metal and no light of its own where an image
    says how much. Its cameras and lamps are not brought: the scene has its own.

    A part's own light is read and said as any thing's: `robot["eye"].emission`, `robot["eye"].animate.set(emission_strength=6)`.
    `Model(..., emission_strength=0)` says it of every part that shines, `emission=` and `unlit=True` of all parts. A material that the
    file calls unlit is; `without=("unlit materials",)` brings it lit.

    `clear="ruby"`, or a `P.Clear`, makes all of it a clear solid that bends what is seen through it, a cut stone say, in place of the
    file's materials; `lamp.made_of("glass").set(clear="glass")` does it to the parts in one material. What a file itself has as
    glass, `KHR_materials_transmission` with its volume and its index, comes with it.

    An asset that the script asks for by words goes where a file goes: `Model(scene.thing("kettle", "an enamel kettle", width=.24))`.
    `Model("fern")` is a ready one by its name, where the script has no file called so: `python3 -m palladion.library` lists them.

    `scene.play(robot.motion("walk"))` plays an animation of the file; `print(robot.motions())` lists them."""

    def __init__(self, file, *, height=None, width=None, depth=None, clear=None, without=(), emission=_AS_SAVED, emission_strength=None,
                 unlit: bool | None = None, key: str | None = None):
        without = (without,) if isinstance(without, str) else tuple(without)
        if unknown := [w for w in without if w not in _LACKS]:
            raise ValueError(f"Model(without={unknown[0]!r}): one of {', '.join(map(repr, _LACKS))}")
        from palladion import library
        from palladion.assets import Asset

        asset = file if isinstance(file, Asset) else None  # asked for by words: the thing, or what stands for it until then
        script, name = files.beside(call_site()[0]), asset.asset_id if asset is not None else os.fspath(file)
        named = asset is None and isinstance(file, str) and library.NAME.fullmatch(file) and not (script.parent / file).is_file()
        try:
            if named:
                asset = library.model(file)
            if asset is not None:
                data, beside_it = asset._shown()
                found = gltf.read(data, lambda beside: beside_it[os.path.normpath(beside)].read_bytes(), without=without)
            else:
                found = gltf.read(files.read(file, script), lambda beside: files.read(Path(file).parent / beside, script),
                                  without=without)
        except (files.FileUnread, gltf.GltfError, library.NotThere) as e:
            if isinstance(e, library.NotThere):
                _refuse("MODEL_INVALID", f"Model({name!r}): {e.why}.", e.fix)
            if named and asset is None:
                _refuse("MODEL_INVALID", f"Model({name!r}): there is no such file beside the script, and no ready one is called so.", library.instead(name, acts=False))
            _refuse("MODEL_INVALID", f"Model({name!r}): {e}.")
        if found.lacks:
            words = tuple(found.lacks)
            _refuse("MODEL_NOT_DRAWN_YET", f"Model({name!r}) has {_listed(found.lacks)}, which "
                    f"{'are' if len(words) > 1 or words[0].endswith('s') else 'is'} not drawn yet.",
                    f"Write without={words!r} for the model without {'them' if len(words) > 1 else 'it'}, or save the file "
                    "without.")
        kept = _keys(p.name or f"node {p.number}" for p in found.parts)
        numbered: dict = {}
        super().__init__(Group(key=key, type_name="Model"), *(_made(p, k, numbered, found.left) for p, k in zip(found.parts, kept)))
        self._parts_moved = numbered
        if not any(isinstance(m, ModelSurface) for m in self.get_family()):
            _refuse("MODEL_INVALID", f"Model({name!r}): it holds nothing that is drawn.")
        self._name, self._motions = Path(name).stem, _Motions(found.motions, found.motion)
        if asset is not None and width is None and depth is None and height is None:
            if (by := asset.scaled) != 1:
                self.scale(by, about_point=C.ORIGIN)
        self._sized(name, width=width, depth=depth, height=height)
        light = {k: v for k, v in (("emission_strength", emission_strength), ("unlit", unlit)) if v is not None}
        if emission is not _AS_SAVED:
            light["emission"] = emission
        if light:
            self._shines(**light)
        self._at_rest()
        if clear is not None:
            self.clear = clear_of(clear)
        if found.left:
            from palladion.ir.diagnostics import warn_at

            warn_at(ModelWarning(f"Model({name!r}): not brought from the file: {_listed(found.left)}."), *call_site())

    def motions(self) -> str:
        """The file's animations by name, with their lengths in seconds, as text to print."""
        said = []
        for i, n in enumerate(_keys(self._motions.names)):
            m = self._read_motion(i, n, _HELD_STILL)
            late = f", from {m.start:.4g} s on in the file" if m.start > 0.05 else ""
            said.append(f"{n} ({m.seconds:.4g} s{late})" + (
                f": moves {_listed(m.lacks, held=False)}, not drawn moving yet" if m.lacks else ""))
        return "\n".join(said)

    def motion(self, name: str | None = None, *, run_time=None, times=1, without=(), **kwargs) -> ModelMotion:
        """The file's animation of that name (which may go unsaid where there is one), to play:
        `scene.play(robot.motion("walk", times=3), robot.animate.shift(4*P.RIGHT))`.

        It takes as long as in the file, from its first key to its last; `run_time=` says otherwise, and `times=` plays it
        that often in that time. It places each part it moves as the file does, whatever moved, turned or scaled that part
        before, and they stay as it leaves them.

        One that bends a mesh on a skeleton, or from shape to shape, stops the build, since that is not drawn yet;
        `without=("skeletons",)` plays the rest of it."""
        names = _keys(self._motions.names)
        without = (without,) if isinstance(without, str) else tuple(without)
        if unknown := [w for w in without if w not in _HELD_STILL]:
            raise ValueError(f"motion(without={unknown[0]!r}): one of {', '.join(map(repr, _HELD_STILL))}")
        if not names:
            _refuse("MODEL_PART_UNKNOWN", f"{self._name!r} has no animations in its file.")
        if name is None and len(names) == 1:
            name = names[0]
        if name not in names:
            _refuse("MODEL_PART_UNKNOWN", (f"no animation is named {name!r}" if name is not None else
                                           f"{self._name!r} has {len(names)} animations")
                    + f"; there is {_some(names, _near(str(name), names))}", "Take a name that `print(model.motions())` lists.")
        if not times > 0:
            raise ValueError(f"motion(times={times!r}): a number above 0")
        m = self._read_motion(names.index(name), name, without)
        if kept := {w: v for w, v in m.lacks.items() if w not in without}:
            words = tuple(kept)
            _refuse("MODEL_NOT_DRAWN_YET", f"the animation {name!r} moves {_listed(kept, held=False)}, which is not drawn moving "
                    "yet.", f"Write without={words!r} for the rest of it, or move the parts yourself.")
        if not m.curves:
            _refuse("MODEL_NOT_DRAWN_YET", f"the animation {name!r} moves nothing else.")
        return ModelMotion(self, name, m.curves, times=times,
                           run_time=run_time if run_time is not None else max(m.seconds, 1e-3) * times, **kwargs)

    def _read_motion(self, i: int, name: str, without) -> gltf.Motion:
        try:
            return self._motions.read(i, without)
        except gltf.GltfError as e:
            _refuse("MODEL_INVALID", f"{self._name!r}, animation {name!r}: {e}.")

    def _at_rest(self) -> None:
        """Tells each surface where it stands in the model as it was brought in."""
        from palladion.mobject.frame import linear_of

        def below(m, to: np.ndarray) -> None:
            own = np.eye(4)
            own[:3, :3], own[:3, 3] = linear_of(m.node).astype(float), [float(c) for c in m.node.base("translation")]
            to = to @ own
            if isinstance(m, ModelSurface):
                m.node.rest = to
            for part in m._submobjects:
                below(part, to)

        below(self, np.eye(4))

    def _sized(self, name: str, **sizes) -> None:
        given = {k: v for k, v in sizes.items() if v is not None}
        if not given:
            return
        if len(given) > 1:
            raise TypeError(f"Model: one of width=, depth= and height=, not {' and '.join(given)}: it keeps its shape")
        (side, size), = given.items()
        way = {"width": C.RIGHT, "depth": C.UP, "height": C.OUT}[side]
        seen = [m for m in self.get_family() if isinstance(m, ModelSurface) and not m._hidden]
        all_ = self.get_group_class()(*seen) if seen else self
        now = float((np.asarray(all_.get_critical_point(way), float) - np.asarray(all_.get_critical_point(-way), float)) @ way)
        if not size > 0:
            raise ValueError(f"Model({side}={size!r}): a length above 0")
        if now <= 0:
            _refuse("MODEL_INVALID", f"Model({name!r}, {side}={size!r}): it is flat that way, so no scale gives it that size.")
        self.scale(size / now, about_point=C.ORIGIN)


__all__ = ["Model"]
