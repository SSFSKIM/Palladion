"""What a glTF 2.0 file holds, read by numpy into plain records (C5): its parts with their places, meshes and materials,
turned from glTF's axes (y up, in front +z) to the scene's (z up, in front -y) at every part.

Nothing of the renderer is here. A file is untrusted: every number is checked before it is used as a size or a place, so
a broken one ends in a `GltfError` that names where in the file, in time and memory bounded by the file's own size."""

from __future__ import annotations

import base64
import binascii
import json
import math
from collections.abc import Callable
from typing import NamedTuple
from urllib.parse import unquote

import numpy as np

from palladion.core.bodies import Skin
from palladion.core.meshes import BoundsBody
from palladion.core.nodes import LEANING

MOST = 1 << 27  # numbers in one table that the file does not hold itself (an accessor of zeros, copies of a part)
DEEP = 200  # parts within parts
_TYPES = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
_WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
_POINTS, _LINES, _LOOP, _STRIP, _TRIANGLES, _TRIANGLE_STRIP, _FAN = range(7)

# Of a material's extensions: the number (or colour) that says how much of it there is, and the value at which there is none.
# Those of _DRAWN are.
_DRAWN = ("clearcoat", "sheen", "anisotropy")
_LAYERS = {"clearcoat": ("clearcoatFactor", 0.0, 0.0), "transmission": ("transmissionFactor", 0.0, 0.0),
           "volume": ("thicknessFactor", 0.0, 0.0), "sheen": ("sheenColorFactor", (0.0, 0.0, 0.0), (0.0, 0.0, 0.0)),
           "iridescence": ("iridescenceFactor", 0.0, 0.0), "anisotropy": ("anisotropyStrength", 0.0, 0.0),
           "dispersion": ("dispersion", 0.0, 0.0), "ior": ("ior", 1.5, 1.5)}  # name, its default, without effect
_READ = {"KHR_materials_emissive_strength", "KHR_mesh_quantization", "EXT_mesh_gpu_instancing", "KHR_texture_transform",
         "KHR_materials_specular", "KHR_lights_punctual", "KHR_materials_variants", "KHR_node_visibility",
         "KHR_materials_diffuse_transmission", "KHR_texture_basisu", "EXT_texture_webp", "EXT_texture_avif",
         *(f"KHR_materials_{name}" for name in _LAYERS), "KHR_materials_unlit", "KHR_materials_pbrSpecularGlossiness"}


class GltfError(ValueError):
    """What is wrong with the file, and where in it."""


class Image(NamedTuple):
    """A picture on what a material is worn by."""

    kind: str  # core/nodes.py, SURFACE_MAPS
    pixels: np.ndarray  # rows from the top, 4 bytes each
    uv_set: int  # among `Material.uv_sets`
    place: tuple = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)  # where its square lies in the plane of u and v, v upwards
    wrap: tuple = ("repeat", "repeat")
    pixelated: bool = False
    strength: float = 1.0
    alpha: bool = False


class Inside(NamedTuple):
    """Of a material that light goes through (KHR_materials_transmission, _volume and _ior), what is behind its faces."""

    ior: float
    thick: float  # about how many metres; 0 of one sheet that stands for a wall
    tint: tuple  # linear, what white light has become `after` so many metres
    after: float  # infinite where nothing is lost on the way


class Material(NamedTuple):
    name: str | None = None
    color: tuple = (1.0, 1.0, 1.0)  # linear
    opacity: float = 1.0
    metalness: float = 1.0
    roughness: float = 1.0
    emission: tuple = (0.0, 0.0, 0.0)  # linear, times `strength`
    double_sided: bool = False
    images: tuple = ()
    uv_sets: tuple = ()  # the numbers of the coordinates they lie by
    cut: float = 0.0  # the alpha of the colour's image under which it has holes
    strength: float = 1.0  # of `emission`
    unlit: bool = False  # its colour as it is, whatever light there is, and no light of its own
    specular: float = 1.0
    over: tuple = ()  # what lies over it: a surface's words (images.OVER) and their numbers
    through: tuple | None = None  # of the light on a thin one, the share that goes on through it, and its colour
    inside: Inside | None = None  # it is clear, and `color` is what its faces do to light that goes through


class Piece(NamedTuple):
    """A mesh of one material: positions, three corners a triangle, a normal a position or none, each flat; and what its
    images lie by, `(uvs, uvs2, tangents)`, each flat or None. `body` is asked where something cuts it open: whether it bounds
    a body; `together`, what it and the others of its mesh bound together."""

    mesh: tuple
    material: Material
    body: BoundsBody
    skin: tuple = (None, None, None)
    together: Skin | None = None


class Part(NamedTuple):
    name: str | None
    number: int  # among the file's nodes
    translation: tuple
    rotation: tuple  # x, y, z, w
    scale: tuple
    pieces: tuple
    children: tuple
    shown: bool = True


class Contents(NamedTuple):
    parts: tuple  # the roots of the file's scene
    lacks: dict  # what it has and the renderer does not draw yet: what -> where
    left: dict  # what it has and a model does not bring: what -> where
    motions: tuple = ()  # the names of its animations
    motion: Callable | None = None  # number of one, what to leave out -> Motion


class Curve(NamedTuple):
    """How one quantity of a part goes over a motion's share from 0 to 1: samples evenly spread between knots, each
    stretch with as many."""

    number: int  # of the part, among the file's nodes
    prop: str  # translation, rotation, scale
    knots: np.ndarray
    samples: np.ndarray
    steps: bool  # each sample holds until the next; otherwise straight between them


class Motion(NamedTuple):
    start: float  # of its first key, on the file's clock
    seconds: float  # to its last
    curves: tuple
    lacks: dict  # what it moves that is not drawn moving yet: what -> where


def read(data: bytes, fetch: Callable[[str], bytes], *, without=()) -> Contents:
    """`fetch` gives the bytes of a file the glTF names beside itself. `without` names what to leave out of `lacks`."""
    return _File(data, fetch, frozenset(without)).contents()


def upright(v: np.ndarray) -> np.ndarray:
    """Rows of x, y, z in glTF's axes, in the scene's."""
    return np.stack([v[..., 0], -v[..., 2], v[..., 1]], -1)


class _File:
    def __init__(self, data: bytes, fetch, without):
        self.fetch, self.without, self.lacks, self.left = fetch, without, {}, {}
        self.binary = None
        self.doc = self._document(data)
        self._buffers: dict = {}
        self._images: dict = {}
        self._meshes: dict = {}
        self._together: dict = {}  # of the meshes that one of the file's is drawn by: what they bound together
        self._materials: dict = {}
        self.skinned: list = []  # (a node with a mesh on a skeleton, its joints)
        asset = self._at(self.doc, "asset", dict, "asset")
        version = str(asset.get("version"))
        if version.split(".")[0] != "2" or str(asset.get("minVersion", "2.0")) not in ("2.0", "2"):
            raise GltfError(f"asset.version is {asset.get('version')!r}: glTF 2.0 is read")
        required, used = ([str(x)[:80] for x in self._list(self.doc, k)] for k in ("extensionsRequired", "extensionsUsed"))
        if unknown := [x for x in required if x not in _READ]:
            raise GltfError(f"the file cannot be read without {', '.join(unknown)}: write it again without "
                            "compression or that extension")
        for x in used:
            if x not in _READ:
                self._note(self.left, x, None)

    # -- the file and its tables ------------------------------------------------------------------------------------
    def _document(self, data: bytes) -> dict:
        if data[:4] == b"glTF":
            if len(data) < 20 or int.from_bytes(data[4:8], "little") != 2:
                raise GltfError("not a binary glTF of version 2")
            size, at, chunks = int.from_bytes(data[8:12], "little"), 12, []
            if size > len(data):
                raise GltfError(f"the file ends early: {len(data)} of {size} bytes")
            while at + 8 <= size:
                n, kind = int.from_bytes(data[at:at + 4], "little"), data[at + 4:at + 8]
                if at + 8 + n > size:
                    raise GltfError("a part of the file runs past its end")
                chunks.append((kind, data[at + 8:at + 8 + n]))
                at += 8 + n
            if not chunks or chunks[0][0] != b"JSON":
                raise GltfError("a binary glTF whose first part is not its description")
            data = chunks[0][1]
            self.binary = next((c for kind, c in chunks[1:2] if kind == b"BIN\0"), None)

        def number(text):
            raise GltfError(f"{text} is no number of a glTF file")
        try:
            doc = json.loads(data.decode("utf-8-sig"), parse_constant=number)
        except GltfError:
            raise
        except (ValueError, RecursionError) as e:
            raise GltfError(f"neither a glTF nor a GLB file: {str(e)[:120]}") from None
        if not isinstance(doc, dict):
            raise GltfError("its description is not an object")
        return doc

    def _note(self, table: dict, what: str, where: str | None) -> None:
        found = table.setdefault(what, [])
        if where is not None and where not in found:
            found.append(where)

    def _at(self, holder: dict, name: str, kind, where: str):
        v = holder.get(name)
        if not isinstance(v, kind):
            raise GltfError(f"{where} is {'missing' if v is None else 'not what glTF has there'}")
        return v

    def _list(self, holder: dict, name: str, where: str = "") -> list:
        v = holder.get(name, [])
        if not isinstance(v, list):
            raise GltfError(f"{where}{name} is not a list")
        return v

    def _dict(self, holder: dict, name: str, where: str) -> dict:
        v = holder.get(name, {})
        if not isinstance(v, dict):
            raise GltfError(f"{where}.{name} is not an object")
        return v

    def _entry(self, table: str, i, where: str) -> dict:
        """The one numbered `i` of the file's `table`, which `where` asks for."""
        rows = self._list(self.doc, table)
        if isinstance(i, bool) or not isinstance(i, int) or not 0 <= i < len(rows):
            raise GltfError(f"{where} names {table}[{i!r}], and there are {len(rows)}")
        if not isinstance(rows[i], dict):
            raise GltfError(f"{table}[{i}] is not an object")
        return rows[i]

    def _whole(self, holder: dict, name: str, where: str, default=None) -> int:
        v = holder.get(name, default)
        if isinstance(v, bool) or not isinstance(v, int) or not 0 <= v < 1 << 53:
            raise GltfError(f"{where}.{name} is {v!r}, not a whole number of 0 or more")
        return v

    def _numbers(self, holder: dict, name: str, n: int, default, where: str) -> tuple:
        v = holder.get(name, default)
        if not isinstance(v, (list, tuple)) or len(v) != n or not all(self._finite(x) for x in v):
            raise GltfError(f"{where}.{name} is not {n} finite numbers")
        return tuple(float(x) for x in v)

    def _number(self, holder: dict, name: str, default: float, where: str) -> float:
        v = holder.get(name, default)
        if not self._finite(v):
            raise GltfError(f"{where}.{name} is {v!r}, not a finite number")
        return float(v)

    @staticmethod
    def _finite(x) -> bool:
        return isinstance(x, (int, float)) and not isinstance(x, bool) and abs(x) < 1e30

    def _named(self, uri: str, at: str) -> bytes:
        """The bytes a uri holds, or those of the file it names."""
        if uri[:5].lower() == "data:":
            head, _, body = uri.partition(",")
            if not head.endswith(";base64"):
                raise GltfError(f"{at}.uri holds its bytes in a form other than base64")
            try:
                return base64.b64decode(body, validate=True)
            except (binascii.Error, ValueError):
                raise GltfError(f"{at}.uri is broken base64") from None
        name = unquote(uri)
        if ":" in name or name.startswith(("/", "\\")) or "\0" in name:
            raise GltfError(f"{at} names {name[:80]!r}: a file beside the model is read, no address")
        return self.fetch(name)

    def _buffer(self, i: int, where: str) -> bytes:
        if i in self._buffers:
            return self._buffers[i]
        b = self._entry("buffers", i, where)
        size, uri = self._whole(b, "byteLength", f"buffers[{i}]"), b.get("uri")
        if uri is None:
            if i or self.binary is None:
                raise GltfError(f"buffers[{i}] holds no bytes and names no file")
            data = self.binary
        elif not isinstance(uri, str):
            raise GltfError(f"buffers[{i}].uri is not a name")
        else:
            data = self._named(uri, f"buffers[{i}]")
        if len(data) < size:
            raise GltfError(f"buffers[{i}] has {len(data)} of its {size} bytes")
        self._buffers[i] = data = memoryview(data)[:size]
        return data

    def _table(self, view: int, offset: int, count: int, width: int, kind, where: str) -> np.ndarray:
        """`count` rows of `width` numbers from a buffer view."""
        v = self._entry("bufferViews", view, where)
        at = f"bufferViews[{view}]"
        data = self._buffer(self._whole(v, "buffer", at), at)
        start, size = self._whole(v, "byteOffset", at, 0), self._whole(v, "byteLength", at)
        row = width * np.dtype(kind).itemsize
        step = self._whole(v, "byteStride", at, row)
        if start + size > len(data) or step < row and count > 1 or count and offset + step * (count - 1) + row > size:
            raise GltfError(f"{where} runs past the end of {at}")
        if not count:
            return np.zeros((0, width), kind)
        return np.ndarray((count, width), np.dtype(kind).newbyteorder("<"), data, start + offset, (step, np.dtype(kind).itemsize))

    def accessor(self, i, form: str, where: str, *, whole: bool = False) -> np.ndarray:
        """The rows of accessor `i`, as float64, or as whole numbers."""
        a = self._entry("accessors", i, where)
        at = f"accessors[{i}]"
        if a.get("type") != form:
            raise GltfError(f"{where} is made of {str(a.get('type'))[:20]!r}, not {form}")
        kind = a.get("componentType")
        if not isinstance(kind, int) or kind not in _TYPES or whole and kind not in (5121, 5123, 5125):
            raise GltfError(f"{where} is in numbers of type {str(kind)[:20]}, which glTF has not there")
        count, kind, width = self._whole(a, "count", at), _TYPES[kind], _WIDTH[form]
        if a.get("bufferView") is None:
            if count * width > MOST:
                raise GltfError(f"{at} asks for {count} rows of nothing")
            rows = np.zeros((count, width), kind)
        else:
            rows = self._table(a["bufferView"], self._whole(a, "byteOffset", at, 0), count, width, kind, at)
        if "sparse" in a:
            s = self._dict(a, "sparse", at)
            n, which, values = self._whole(s, "count", f"{at}.sparse"), self._dict(s, "indices", at), self._dict(s, "values", at)
            if which.get("componentType") not in (5121, 5123, 5125):
                raise GltfError(f"{at}.sparse.indices is not in whole numbers")
            places = self._table(which.get("bufferView"), self._whole(which, "byteOffset", at, 0), n, 1,
                                 _TYPES[which["componentType"]], f"{at}.sparse.indices")[:, 0]
            if n and places.max() >= count:
                raise GltfError(f"{at}.sparse.indices goes past its {count} rows")
            rows = rows.copy()
            rows[places] = self._table(values.get("bufferView"), self._whole(values, "byteOffset", at, 0), n, width, kind,
                                       f"{at}.sparse.values")
        if whole:
            return rows.astype(np.int64)
        with np.errstate(invalid="ignore"):  # a NaN that signals: refused below
            out = rows.astype(np.float64)
        if a.get("normalized") and kind is not np.float32:
            out = np.maximum(out / np.iinfo(kind).max, -1.0)
        if not np.isfinite(out).all():
            raise GltfError(f"{where} holds a value that is not finite (row {int(np.nonzero(~np.isfinite(out))[0][0])})")
        return out

    # -- its scene ----------------------------------------------------------------------------------------------------
    def contents(self) -> Contents:
        nodes = self._list(self.doc, "nodes")
        children = [self._links(n, i) for i, n in enumerate(nodes)]
        above: dict = {}
        for i, below in enumerate(children):
            for c in below:
                if c in above or c == i:
                    raise GltfError(f"nodes[{c}] hangs from two others" if c != i else f"nodes[{i}] hangs from itself")
                above[c] = i
        scenes = self._list(self.doc, "scenes")
        if scenes:
            which = self.doc.get("scene", 0)
            scene = self._entry("scenes", which, "scene")
            roots = self._list(scene, "nodes", f"scenes[{which}].")
            for r in roots:
                self._entry("nodes", r, f"scenes[{which}]")
            if len(scenes) > 1:
                self._note(self.left, "other scenes", None)
        else:
            roots = [i for i in range(len(nodes)) if i not in above]
        order, depth = [], {}
        for r in roots:
            if r in above or r in depth:
                raise GltfError(f"the scene starts at nodes[{r}], which " + ("hangs from another" if r in above else "it names twice"))
            depth[r] = 0
            order.append(r)
        for i in order:  # parents before children; one parent each, so it ends
            for c in children[i]:
                depth[c] = depth[i] + 1
                if depth[c] > DEEP:
                    raise GltfError(f"its parts hang from one another {DEEP} deep")
                order.append(c)
        self.above, self.shown = above, set(order)
        self.world: dict = {}
        for i in order:
            place = _matrix(*self._place(i))
            self.world[i] = self.world[above[i]] @ place if i in above else place
        looks = self._dict(self._dict(self.doc, "extensions", "file"), "KHR_materials_variants", "extensions")
        for k, v in enumerate(self._list(looks, "variants", "extensions.KHR_materials_variants.")):
            self._note(self.left, "material variants", str(v.get("name", k))[:80] if isinstance(v, dict) else str(k))
        made: dict = {}
        for i in reversed(order):
            made[i] = self._part(i, tuple(made[c] for c in children[i]))
        motions = [a.get("name") if isinstance(a, dict) else None for a in self._list(self.doc, "animations")]
        return Contents(tuple(made[r] for r in roots), self.lacks, self.left, tuple(
            n if isinstance(n, str) and n.strip() else f"animation {i}" for i, n in enumerate(motions)), self.motion)

    # -- its animations ---------------------------------------------------------------------------------------------------
    def motion(self, i: int, without=()) -> Motion:
        """One of the file's animations, from its first key to its last, those of what is left out among them."""
        a, at = self._entry("animations", i, "animations"), f"animations[{i}]"
        samplers = self._list(a, "samplers", f"{at}.")
        read, moves, lacks, clock = {}, {}, {}, []
        for k, c in enumerate(self._list(a, "channels", f"{at}.")):
            here = f"{at}.channels[{k}]"
            if not isinstance(c, dict):
                raise GltfError(f"{here} is not an object")
            s = c.get("sampler")
            if isinstance(s, bool) or not isinstance(s, int) or not 0 <= s < len(samplers) or not isinstance(samplers[s], dict):
                raise GltfError(f"{here}.sampler is not one of the {len(samplers)} there")
            times = self._times(samplers[s], f"{at}.samplers[{s}]")
            clock += [times[0], times[-1]]
            target = self._dict(c, "target", here)
            node, path = target.get("node"), target.get("path")
            if path == "pointer":
                self._note(lacks, "materials", None)
                continue
            if node is None:
                continue
            self._entry("nodes", node, f"{here}.target.node")
            if node not in self.shown:
                continue
            n = self.doc["nodes"][node]
            called = n.get("name") if isinstance(n.get("name"), str) and n["name"].strip() else f"node {node}"
            if path == "weights":
                self._note(lacks, "morph targets", called)
                continue
            if not isinstance(path, str) or path not in _PATHS:
                raise GltfError(f"{here}.target.path is {str(path)[:20]!r}")
            if self._holds_a_shape(node):
                self._note(lacks, "skeletons", called)
                if "skeletons" in without:
                    continue
            if (node, path) in moves:
                raise GltfError(f"{at} moves the {path} of nodes[{node}] twice")
            if "matrix" in n:
                raise GltfError(f"{here} moves nodes[{node}], which is placed by a matrix")
            if (s, path) not in read:
                read[s, path] = self._keys(samplers[s], times, path, f"{at}.samplers[{s}]")
            moves[node, path] = read[s, path]
        start, end = (float(min(clock)), float(max(clock))) if clock else (0.0, 0.0)
        made: dict = {}
        curves = []
        for (node, path), keys in moves.items():
            if id(keys) not in made:
                made[id(keys)] = _even(*keys, path, start, end)
            curves.append(Curve(node, path, *made[id(keys)]))
        return Motion(start, end - start, tuple(curves), lacks)

    def _holds_a_shape(self, node: int) -> bool:
        """Whether moving that part bends a mesh on a skeleton: some of the joints go with it and not the mesh, or not all."""
        def below(i) -> bool:
            while i is not None and i != node:
                i = self.above.get(i)
            return i is not None

        return any(len({below(i), *map(below, joints)}) > 1 for i, joints in self.skinned)

    def _times(self, s: dict, at: str) -> np.ndarray:
        times = self.accessor(s.get("input"), "SCALAR", f"{at}.input")[:, 0]
        if not len(times):
            raise GltfError(f"{at} has no keys")
        if (np.diff(times) <= 0).any():
            raise GltfError(f"{at}.input: its times do not rise")
        return times

    def _keys(self, s: dict, times: np.ndarray, path: str, at: str) -> tuple:
        """Its keys' times, its values in the scene's axes (with the slopes in and out of each), and its kind."""
        kind = s.get("interpolation", "LINEAR")
        if kind not in ("LINEAR", "STEP", "CUBICSPLINE"):
            raise GltfError(f"{at}.interpolation is {str(kind)[:20]!r}")
        values = self.accessor(s.get("output"), "VEC4" if path == "rotation" else "VEC3", f"{at}.output")
        each = 3 if kind == "CUBICSPLINE" else 1
        if len(values) != each * len(times):
            raise GltfError(f"{at} has {len(times)} times and {len(values)} values")
        order, signs = _PATHS[path]
        values = values[:, order] * signs
        if path == "rotation":
            middle = values[each // 2::each]
            size = np.linalg.norm(middle, axis=1)
            if size.min() < 1e-6:
                raise GltfError(f"{at}.output holds a turn of length 0")
            if kind == "LINEAR":
                values = values / size[:, None]
        return times, values, kind

    def _links(self, n, i: int) -> list:
        if not isinstance(n, dict):
            raise GltfError(f"nodes[{i}] is not an object")
        out = self._list(n, "children", f"nodes[{i}].")
        for c in out:
            self._entry("nodes", c, f"nodes[{i}].children")
        return out

    def _place(self, i: int) -> tuple:
        """Its translation, turn and scale in the scene's axes."""
        n, at = self.doc["nodes"][i], f"nodes[{i}]"
        if "matrix" in n:
            m = np.array(self._numbers(n, "matrix", 16, None, at)).reshape(4, 4).T
            if np.abs(m[3] - (0, 0, 0, 1)).max() > 1e-6:
                raise GltfError(f"{at}.matrix is no movement of a solid thing")
            t, (q, s) = m[:3, 3], _turn_and_scale(m[:3, :3], at)
        else:
            t = np.array(self._numbers(n, "translation", 3, (0, 0, 0), at))
            q = np.array(self._numbers(n, "rotation", 4, (0, 0, 0, 1), at))
            s = np.array(self._numbers(n, "scale", 3, (1, 1, 1), at))
            size = np.linalg.norm(q)
            if size < 1e-6:
                raise GltfError(f"{at}.rotation is of length 0")
            q = q / size
        return (*map(float, t[[0, 2, 1]] * (1, -1, 1)),), (float(q[0]), float(-q[2]), float(q[1]), float(q[3])), (
            float(s[0]), float(s[2]), float(s[1]))

    def _part(self, i: int, children: tuple) -> Part:
        n, at = self.doc["nodes"][i], f"nodes[{i}]"
        name = n.get("name") if isinstance(n.get("name"), str) and n["name"].strip() else None
        called = name or f"node {i}"
        t, q, s = self._place(i)
        pieces: tuple = ()
        if n.get("mesh") is not None:
            pieces = self._pieces(n["mesh"], n, i, called)
        if n.get("camera") is not None:
            self._note(self.left, "cameras", called)
        ext = self._dict(n, "extensions", at)
        if "KHR_lights_punctual" in ext:
            self._note(self.left, "lights", called)
        if "EXT_mesh_gpu_instancing" in ext and pieces:
            copies = self._copies(self._dict(ext, "EXT_mesh_gpu_instancing", at), at, i, pieces)
            pieces, children = (), (*copies, *children)
        shown = self._dict(ext, "KHR_node_visibility", at).get("visible", True) is not False
        if not shown:
            self._note(self.left, "hidden parts", called)
        return Part(name, i, t, q, s, pieces, children, shown)

    def _copies(self, ext: dict, at: str, i: int, pieces: tuple) -> list:
        given = self._dict(ext, "attributes", f"{at}.extensions.EXT_mesh_gpu_instancing")
        read = {k: self.accessor(given[k], form, f"{at}: {k} of its copies")
                for k, form in (("TRANSLATION", "VEC3"), ("ROTATION", "VEC4"), ("SCALE", "VEC3")) if k in given}
        counts = {len(v) for v in read.values()}
        if len(counts) != 1:
            raise GltfError(f"{at}: its copies are not one number of places, turns and sizes")
        n = counts.pop()
        if n > 100_000:
            raise GltfError(f"{at} is drawn {n} times: up to 100 000 copies of a part are read")
        t = upright(read.get("TRANSLATION", np.zeros((n, 3))))
        q = read.get("ROTATION", np.tile((0.0, 0, 0, 1), (n, 1)))
        size = np.linalg.norm(q, axis=1, keepdims=True)
        if n and size.min() < 1e-6:
            raise GltfError(f"{at}: a copy's turn is of length 0")
        q = (q / size)[:, [0, 2, 1, 3]] * (1, -1, 1, 1)
        s = read.get("SCALE", np.ones((n, 3)))[:, [0, 2, 1]]
        return [Part(f"copy {k}", i, tuple(t[k].tolist()), tuple(q[k].tolist()), tuple(s[k].tolist()), pieces, ()) for k in range(n)]

    # -- meshes ---------------------------------------------------------------------------------------------------------
    def _pieces(self, m, n: dict, i: int, called: str) -> tuple:
        mesh = self._entry("meshes", m, f"nodes[{i}].mesh")
        rows = self._list(mesh, "primitives", f"meshes[{m}].")
        weights = n.get("weights", mesh.get("weights"))
        skin = n.get("skin")
        out = []
        for k, p in enumerate(rows):
            at = f"meshes[{m}].primitives[{k}]"
            if not isinstance(p, dict):
                raise GltfError(f"{at} is not an object")
            given = self._dict(p, "attributes", at)
            mode = p.get("mode", _TRIANGLES)
            if mode not in (_TRIANGLES, _TRIANGLE_STRIP, _FAN) or isinstance(mode, bool):
                if mode not in range(7):
                    raise GltfError(f"{at}.mode is {str(mode)[:20]}, and glTF has 0 to 6")
                self._lacks("points" if mode == _POINTS else "lines", called)
                continue
            if any(k.startswith("COLOR_") for k in given):
                self._lacks("vertex colors", called)
            material = self._material(p.get("material"), at)
            leans = any(image.kind in LEANING for image in material.images)
            if "anisotropy" in dict(material.over) and not leans:  # by its tangents, or by those of its first u and v
                leans = True
                if not material.uv_sets and "TANGENT" not in given:
                    if "TEXCOORD_0" in given:
                        material = material._replace(uv_sets=(0,))
                    else:  # there is no way in which it could be drawn out
                        material, leans = material._replace(over=tuple(o for o in material.over if not o[0].startswith("anisotropy"))), False
            key = (m, k, i if skin is not None else None, json.dumps(weights), material.uv_sets, leans)
            if key not in self._meshes:
                self._meshes[key] = self._mesh(p, given, mode, at, weights, skin, i, called, material.uv_sets, leans)
                if self._meshes[key] is not None:
                    self._meshes[key] = *self._meshes[key], BoundsBody(self._meshes[key][0])
            if (found := self._meshes[key]) is not None:
                out.append(Piece(found[0], material, found[2], found[1]))
        if len(out) > 1:
            together = self._together.setdefault(tuple(id(p.mesh) for p in out), Skin())
            out = [p._replace(together=together) for p in out]
        return tuple(out)

    def _lacks(self, what: str, where: str) -> None:
        if what not in self.without:
            self._note(self.lacks, what, where)

    def _mesh(self, p: dict, given: dict, mode: int, at: str, weights, skin, i: int, called: str, uv_sets=(),
              leans: bool = False) -> tuple | None:
        """The mesh, and what its images lie by."""
        if "POSITION" not in given:
            return None  # glTF: such a one is not drawn
        points = self.accessor(given["POSITION"], "VEC3", f"{at}.attributes.POSITION")
        normals = self.accessor(given["NORMAL"], "VEC3", f"{at}.attributes.NORMAL") if "NORMAL" in given else None
        if normals is not None and len(normals) != len(points):
            raise GltfError(f"{at}: {len(points)} positions and {len(normals)} normals")
        rows = [self._texcoord(given, n, len(points), at) for n in uv_sets]
        rows += [None] * (2 - len(rows))
        # One that changes its shape has its tangents worked out, as one without any.
        still = not p.get("targets") and skin is None and normals is not None
        rows.append(self.accessor(given["TANGENT"], "VEC4", f"{at}.attributes.TANGENT") if leans and still and "TANGENT" in given else None)
        if rows[2] is not None and len(rows[2]) != len(points):
            raise GltfError(f"{at}: {len(points)} positions and {len(rows[2])} tangents")
        if p.get("targets"):
            points, normals = self._morphed(p, points, normals, weights, at, called)
        if skin is not None:
            points, normals = self._posed(skin, given, points, normals, at, i, called)
        if p.get("indices") is not None:
            corners = self.accessor(p["indices"], "SCALAR", f"{at}.indices", whole=True)[:, 0]
            if len(corners) and corners.max() >= len(points):
                raise GltfError(f"{at}.indices goes past its {len(points)} positions")
        else:
            corners = np.arange(len(points))
        faces = _faces(corners, mode)
        if not len(faces):
            return None
        used = np.zeros(len(points), bool)
        used[faces] = True
        if not used.all():  # one table of positions behind many meshes, each of which takes a few
            faces = (np.cumsum(used) - 1)[faces]
            points, normals = points[used], None if normals is None else normals[used]
            rows = [None if r is None else r[used] for r in rows]
        if normals is not None:
            normals = _unit_normals(normals, points, faces)
            flat = upright(normals).reshape(-1)
        else:
            flat = np.zeros(0)  # a normal a facet, as glTF has it
        if (t := rows[2]) is not None:
            length = np.linalg.norm(t[:, :3], axis=1, keepdims=True)
            rows[2] = None if length.min() < 1e-6 else np.column_stack([upright(t[:, :3] / length), np.where(t[:, 3] < 0, -1.0, 1.0)])
        return (upright(points).reshape(-1), faces.astype(np.uint32).reshape(-1), flat), tuple(
            None if r is None else r.reshape(-1) for r in rows)

    def _texcoord(self, given: dict, n: int, count: int, at: str) -> np.ndarray:
        """Set `n` of a mesh's u and v, v turned upwards."""
        if f"TEXCOORD_{n}" not in given:  # glTF lets a mesh lack what its material's images lie by; there is no place on them
            return np.zeros((count, 2))
        uv = self.accessor(given[f"TEXCOORD_{n}"], "VEC2", f"{at}.attributes.TEXCOORD_{n}")
        if len(uv) != count:
            raise GltfError(f"{at}: {count} positions and {len(uv)} texture coordinates")
        return np.column_stack([uv[:, 0], 1 - uv[:, 1]])

    def _morphed(self, p, points, normals, weights, at: str, called: str) -> tuple:
        """The shape at the weights the file is saved with."""
        targets = self._list(p, "targets", f"{at}.")
        weights = [0.0] * len(targets) if weights is None else weights
        if not isinstance(weights, list) or len(weights) != len(targets) or not all(self._finite(w) for w in weights):
            raise GltfError(f"{at} has {len(targets)} shapes to change into and other weights")
        self._note(self.left, "morph targets", called)
        for k, (t, w) in enumerate(zip(targets, weights, strict=True)):
            if not isinstance(t, dict):
                raise GltfError(f"{at}.targets[{k}] is not an object")
            if not w:
                continue
            if "POSITION" in t:
                points = points + w * self._like(t["POSITION"], points, f"{at}.targets[{k}].POSITION")
            if "NORMAL" in t and normals is not None:
                normals = normals + w * self._like(t["NORMAL"], normals, f"{at}.targets[{k}].NORMAL")
        return points, normals

    def _like(self, accessor, rows: np.ndarray, where: str) -> np.ndarray:
        found = self.accessor(accessor, "VEC3", where)
        if len(found) != len(rows):
            raise GltfError(f"{where} has {len(found)} rows, and the mesh {len(rows)}")
        return found

    def _posed(self, skin, given: dict, points, normals, at: str, i: int, called: str) -> tuple:
        """The shape its skeleton holds it in as the file is saved, in the coordinates of its own node."""
        s = self._entry("skins", skin, f"nodes[{i}].skin")
        where = f"skins[{skin}]"
        joints = self._list(s, "joints", f"{where}.")
        for j in joints:
            self._entry("nodes", j, where)
            if j not in self.world:
                raise GltfError(f"{where} is held by nodes[{j}], which the scene does not have")
        back = np.tile(np.identity(4), (len(joints), 1, 1))
        if s.get("inverseBindMatrices") is not None:
            m = self.accessor(s["inverseBindMatrices"], "MAT4", where)
            if len(m) < len(joints):
                raise GltfError(f"{where} has {len(joints)} joints and {len(m)} matrices")
            back = _UPRIGHT @ m[:len(joints)].reshape(-1, 4, 4).transpose(0, 2, 1) @ _UPRIGHT.T
        own = self.world[i]
        if abs(np.linalg.det(own[:3, :3])) <= 1e-12 * np.prod(np.linalg.norm(own[:3, :3], axis=0)):
            raise GltfError(f"nodes[{i}] is of size 0 and held by a skeleton")
        self._note(self.left, "skeletons", called)
        self.skinned.append((i, joints))
        moved = np.linalg.inv(own) @ np.stack([self.world[j] for j in joints]) @ back if joints else back
        blend, k = np.zeros((len(points), 4, 4)), 0
        while f"JOINTS_{k}" in given:
            which = self.accessor(given[f"JOINTS_{k}"], "VEC4", f"{at}.attributes.JOINTS_{k}", whole=True)
            much = self.accessor(given.get(f"WEIGHTS_{k}"), "VEC4", f"{at}.attributes.WEIGHTS_{k}")
            if len(which) != len(points) or len(much) != len(points):
                raise GltfError(f"{at}: its joints and weights are not one a position")
            if len(which) and which.max() >= len(joints):
                if (much[which >= len(joints)] != 0).any():
                    raise GltfError(f"{at}.attributes.JOINTS_{k} goes past the {len(joints)} joints of {where}")
                which = np.minimum(which, max(len(joints) - 1, 0))
            for c in range(4 if joints else 0):
                blend += much[:, c, None, None] * moved[which[:, c]]
            k += 1
        total = blend[:, 3, 3]
        if not k or not len(points) or np.abs(total).min() < 1e-9:
            raise GltfError(f"{at} is held by {where} and a position of it by no joint")
        blend /= total[:, None, None]
        p = upright(points)
        p = (blend[:, :3, :3] @ p[..., None])[..., 0] + blend[:, :3, 3]
        if normals is not None:  # the cofactors turn a normal as the shape turns
            m = blend[:, :3, :3]
            cofactor = np.stack([np.cross(m[:, 1], m[:, 2]), np.cross(m[:, 2], m[:, 0]), np.cross(m[:, 0], m[:, 1])], 1)
            normals = _back((cofactor @ upright(normals)[..., None])[..., 0])
        return _back(p), normals

    # -- materials --------------------------------------------------------------------------------------------------------
    def _material(self, i, where: str) -> Material:
        if i is None:
            return Material()
        if (key := repr(i)) in self._materials:
            return self._materials[key]
        m = self._entry("materials", i, f"{where}.material")
        at = f"materials[{i}]"
        name = m.get("name") if isinstance(m.get("name"), str) and m["name"].strip() else None
        called = name or f"material {i}"
        pbr = self._dict(m, "pbrMetallicRoughness", at)
        ext = self._dict(m, "extensions", at)
        mode = m.get("alphaMode", "OPAQUE")
        if mode not in ("OPAQUE", "MASK", "BLEND"):
            raise GltfError(f"{at}.alphaMode is {str(mode)[:20]!r}")
        images, uv_sets, gloss, over = [], [], 1.0, {}
        bare = "textures" in self.without
        for holder, slot, kind in ((pbr, "baseColorTexture", "color"), (pbr, "metallicRoughnessTexture", "metal_rough"),
                                   (m, "normalTexture", "normal"), (m, "occlusionTexture", "occlusion"),
                                   (m, "emissiveTexture", "emission")):
            if not bare and slot in holder:
                image = self._image(self._dict(holder, slot, at), kind, f"{at}.{slot}", uv_sets, called)
                if image is not None:
                    images.append(image._replace(alpha=kind == "color" and mode == "BLEND"))
        held = lambda v: min(max(v, 0.0), 1.0)  # noqa: E731
        through, unlit = None, False
        inside = self._inside(pbr, ext, images, called, at)
        for x in ext:
            kind = x.removeprefix("KHR_materials_")
            if kind in ("transmission", "volume") or kind == "ior" and inside is not None:
                continue  # a volume that no light gets into is not seen
            if kind == "diffuse_transmission":
                through = held(self._number(ext[x], "diffuseTransmissionFactor", 0.0, at)), tuple(
                    map(held, self._numbers(ext[x], "diffuseTransmissionColorFactor", 3, (1, 1, 1), at)))
                for slot, what in (("diffuseTransmissionTexture", "translucency"), ("diffuseTransmissionColorTexture", "translucent_color")):
                    if not bare and through[0] and slot in ext[x]:
                        image = self._image(self._dict(ext[x], slot, at), what, f"{at}.extensions.{x}.{slot}", uv_sets, called)
                        if image is not None:
                            images.append(image)
                through = through if through[0] else None
            elif kind in _LAYERS:
                amount, given, none = _LAYERS[kind]
                found = (self._numbers(ext[x], amount, 3, given, at) if isinstance(given, tuple)
                         else self._number(ext[x], amount, given, at))
                if found != none and kind in _DRAWN and kind not in self.without:
                    getattr(self, f"_{kind}")(ext[x], found, over, images, None if bare else uv_sets, f"{at}.extensions.{x}", called)
                elif found != none:
                    self._lacks(kind.replace("_", " "), called)
            elif kind == "specular":  # a white gloss; one of a colour isn't drawn yet
                if self._numbers(ext[x], "specularColorFactor", 3, (1, 1, 1), at) != (1.0, 1.0, 1.0) or "specularColorTexture" in ext[x]:
                    self._lacks("specular", called)
                gloss = max(self._number(ext[x], "specularFactor", 1.0, at), 0.0)
                if not bare and "specularTexture" in ext[x]:
                    image = self._image(self._dict(ext[x], "specularTexture", at), "specular", f"{at}.specularTexture", uv_sets, called)
                    if image is not None:
                        images.append(image)
            elif kind == "unlit":
                unlit = "unlit materials" not in self.without
            elif kind == "pbrSpecularGlossiness":
                self._lacks("specular-glossiness materials", called)
        color = self._numbers(pbr, "baseColorFactor", 4, (1, 1, 1, 1), at)
        alpha, cut = 1.0, 0.0
        if mode == "BLEND":
            alpha = color[3]
        elif mode == "MASK":
            least = self._number(m, "alphaCutoff", 0.5, at)
            if any(image.kind == "color" for image in images):
                cut = max(least, 0.0) / color[3] if color[3] > 0 else 2.0
                alpha, cut = (1.0, cut) if cut <= 1 else (0.0, 0.0)
            elif "baseColorTexture" not in pbr:  # with an image that is not read, all of it is there
                alpha = float(color[3] >= least)
        # Without its image a factor of 1 means "as the image has it", which is mostly no metal and no light.
        worn = {image.kind for image in images}
        metal = 0.0 if "metallicRoughnessTexture" in pbr and "metal_rough" not in worn else self._number(pbr, "metallicFactor", 1.0, at)
        light = (0.0, 0.0, 0.0) if "emissiveTexture" in m and "emission" not in worn else self._numbers(m, "emissiveFactor", 3, (0, 0, 0), at)
        strength = self._number(self._dict(ext, "KHR_materials_emissive_strength", at), "emissiveStrength", 1.0, at)
        out = Material(name, tuple(map(held, color[:3])), held(alpha), held(metal),
                       held(self._number(pbr, "roughnessFactor", 1.0, at)),
                       (0.0, 0.0, 0.0) if unlit else tuple(max(0.0, c) for c in light),
                       m.get("doubleSided") is True, tuple(i for i in images if not (unlit and i.kind == "emission")), tuple(uv_sets), cut,
                       max(0.0, strength), unlit, gloss, tuple(over.items()), through)
        if inside is not None:
            out = self._clear(out, inside, called)
        self._materials[key] = out
        return out

    def _said(self, x: dict, slots, kind: str, uv_sets, at: str, called: str) -> list:
        """The image that says `kind`, by the textures of the extension `x`: `slots` names each and which of its channels it is
        read for, and what no texture says stays at 1. None where the file has none or it can't be brought."""
        found = [] if uv_sets is None else [
            (image, part) for slot, part in slots
            if slot in x and (image := self._image(self._dict(x, slot, at), kind, f"{at}.{slot}", uv_sets, called)) is not None]
        if not found:
            return []
        first = found[0][0]
        if any(i.pixels.shape != first.pixels.shape or i[2:] != first[2:] for i, _ in found):
            self._lacks({"coat": "clearcoat"}.get(kind, kind), called)  # two that lie apart
            return []
        if len(found) == len(slots) and all(i.pixels is first.pixels for i, _ in found) and sum(len(p) for _, p in slots) == 4:
            return [first]
        pixels = np.full_like(first.pixels, 255)
        for i, part in found:
            pixels[..., part] = i.pixels[..., part]
        return [first._replace(pixels=pixels)]

    def _clearcoat(self, x: dict, amount: float, over: dict, images: list, uv_sets, at: str, called: str) -> None:
        over |= {"coat": amount, "coat_roughness": self._number(x, "clearcoatRoughnessFactor", 0.0, at)}
        images += self._said(x, (("clearcoatTexture", [0]), ("clearcoatRoughnessTexture", [1])), "coat", uv_sets, at, called)
        if uv_sets is not None and "clearcoatNormalTexture" in x:
            image = self._image(self._dict(x, "clearcoatNormalTexture", at), "coat_normal", f"{at}.clearcoatNormalTexture", uv_sets, called)
            images += [] if image is None else [image]

    def _sheen(self, x: dict, color: tuple, over: dict, images: list, uv_sets, at: str, called: str) -> None:
        over |= {"sheen": color, "sheen_roughness": self._number(x, "sheenRoughnessFactor", 0.0, at)}
        images += self._said(x, (("sheenColorTexture", [0, 1, 2]), ("sheenRoughnessTexture", [3])), "sheen", uv_sets, at, called)

    def _anisotropy(self, x: dict, amount: float, over: dict, images: list, uv_sets, at: str, called: str) -> None:
        over |= {"anisotropy": amount, "anisotropy_turn": self._number(x, "anisotropyRotation", 0.0, at)}
        images += self._said(x, (("anisotropyTexture", [0, 1, 2]),), "anisotropy", uv_sets, at, called)

    def _inside(self, pbr: dict, ext: dict, images: list, called: str, at: str) -> Inside | None:
        """What a material's extensions say of the light that goes through it; None where nothing, or little, does. One that lets
        half of it through or more is taken for clear, as a solid is clear or matte."""
        for x in ext:
            if not isinstance(ext[x], dict):
                raise GltfError(f"{at}.extensions.{x} is not an object")
        through, volume, bends = (ext.get(f"KHR_materials_{x}", {}) for x in ("transmission", "volume", "ior"))
        amount = min(max(self._number(through, "transmissionFactor", 0.0, at), 0.0), 1.0)
        if "transmission" in self.without or not amount:
            return None
        if "transmissionTexture" in through and "textures" not in self.without:
            worn = self._image(self._dict(through, "transmissionTexture", at), "transmission", f"{at}.extensions.KHR_materials_transmission", [], called)
            amount *= 1.0 if worn is None else float(worn.pixels[..., 0].mean()) / 255
        # Light goes into no metal, and one that is said by an image is taken by its mean.
        metal = self._number(pbr, "metallicFactor", 1.0, at)
        for image in images:
            if image.kind == "metal_rough":
                metal *= float(image.pixels[..., 2].mean()) / 255
        if "metallicRoughnessTexture" in pbr and not any(i.kind == "metal_rough" for i in images):
            metal = 0.0
        if metal >= 0.5:
            return None
        if amount < 0.5:
            self._note(self.left, "slightly clear materials", called)
            return None
        if amount < 0.98:
            self._note(self.left, "partly clear materials", called)
        thick = max(self._number(volume, "thicknessFactor", 0.0, at), 0.0)
        after = self._number(volume, "attenuationDistance", math.inf, at) if "attenuationDistance" in volume else math.inf
        if not after > 0:
            raise GltfError(f"{at}.extensions.KHR_materials_volume.attenuationDistance is {after:g}, and a way is longer than 0")
        ior = self._number(bends, "ior", 1.5, at)
        return Inside(min(max(ior, 1.0), 4.0) if ior else 1.5, thick,
                      tuple(min(max(c, 0.0), 1.0) for c in self._numbers(volume, "attenuationColor", 3, (1, 1, 1), at)), after)

    def _clear(self, m: Material, inside: Inside, called: str) -> Material:
        """`m` as a clear solid's, which has one colour and one roughness all over: the means of its images."""
        from palladion.core.lighting import mean_light

        color, rough = m.color, m.roughness
        for image in m.images:
            if image.kind == "color":
                color = tuple(float(c * k) for c, k in zip(color, mean_light(image.pixels, False), strict=True))
            elif image.kind == "metal_rough":
                rough *= float(image.pixels[..., 1].mean()) / 255
        if m.images or any(m.emission) or m.over:
            self._note(self.left, "images and light of their own on clear materials", called)
        return m._replace(color=color, roughness=rough, metalness=0.0, emission=(0.0, 0.0, 0.0), images=(), uv_sets=(), cut=0.0, strength=1.0, unlit=False,
                          specular=1.0, over=(), inside=inside)

    def _image(self, use: dict, kind: str, at: str, uv_sets: list, called: str) -> Image | None:
        """What a material's texture puts on it; None for one that is not read, which `lacks` then names."""
        t = self._entry("textures", use.get("index"), at)
        ext = self._dict(t, "extensions", at)
        source = next((ext[x].get("source") for x in ("EXT_texture_webp", "EXT_texture_avif") if isinstance(ext.get(x), dict)),
                      t.get("source"))
        if source is None:
            self._lacks("KTX2 textures", called)
            return None
        move = self._dict(self._dict(use, "extensions", at), "KHR_texture_transform", at)
        number = move.get("texCoord", use.get("texCoord", 0))
        if not isinstance(number, int) or isinstance(number, bool) or number < 0:
            raise GltfError(f"{at}.texCoord is {str(number)[:20]!r}")
        if number not in uv_sets:
            if len(uv_sets) == 2:
                self._lacks("a third set of texture coordinates", called)
                return None
            uv_sets.append(number)
        # The file's place on the image, from its upper left, is offset + turned (scale (u, v)), v downwards.
        x, y = self._numbers(move, "offset", 2, (0, 0), at)
        a, (w, h) = self._number(move, "rotation", 0.0, at), self._numbers(move, "scale", 2, (1, 1), at)
        c, s = math.cos(a), math.sin(a)
        m = np.array([[c * w, -s * h, s * h + x], [s * w, c * h, 1 - c * h - y], [0, 0, 1]])
        flat = abs(np.linalg.det(m)) < 1e-12
        back = np.linalg.inv(m) if not flat else np.identity(3)
        k = self._entry("samplers", t["sampler"], at) if t.get("sampler") is not None else {}
        wraps = {10497: "repeat", 33071: "pad", 33648: "reflect"}
        wrap = tuple(wraps.get(k.get(name, 10497)) for name in ("wrapS", "wrapT"))
        if None in wrap:
            raise GltfError(f"{at}: its sampler repeats in a way glTF does not have")
        strength = self._number(use, {"normal": "scale", "coat_normal": "scale", "occlusion": "strength"}.get(kind, "none"), 1.0, at)
        if kind in ("normal", "coat_normal") and strength < 0 or kind == "occlusion" and not 0 <= strength <= 1:
            raise GltfError(f"{at} has a strength of {strength:g}")
        return Image(kind, self._pixels(source, at), uv_sets.index(number),
                     tuple(float(v) for v in (back[0, 0], back[1, 0], back[0, 1], back[1, 1], back[0, 2], back[1, 2])),
                     wrap, k.get("magFilter") == 9728, strength if kind in ("normal", "coat_normal", "occlusion") else 1.0)

    def _pixels(self, i, where: str) -> np.ndarray:
        from palladion.shader.source import decoded

        image = self._entry("images", i, where)
        at = f"images[{i}]"
        if i in self._images:
            return self._images[i]
        if image.get("bufferView") is not None:
            v = self._entry("bufferViews", image["bufferView"], at)
            size = self._whole(v, "byteLength", at)
            data = self._table(image["bufferView"], 0, size, 1, np.uint8, at).tobytes()
        elif isinstance(image.get("uri"), str):
            data = self._named(image["uri"], at)
        else:
            raise GltfError(f"{at} has neither bytes nor a file")
        try:
            self._images[i] = found = decoded(bytes(data), at)
        except ValueError as e:
            raise GltfError(str(e)) from None
        return found


# In which order glTF's numbers are the scene's, and their signs.
_PATHS = {"translation": ([0, 2, 1], (1, -1, 1)), "rotation": ([0, 2, 1, 3], (1, -1, 1, 1)), "scale": ([0, 2, 1], (1, 1, 1))}
_FINE = 1e-4  # how far a motion's samples may lie from the file's curve: of the way it goes, or radians
_MANY = 1 << 13  # samples of a curve, at most
_KNOTS = 32  # keys off any even grid that a curve is still divided at
_WHOLE = np.array([0.0, 1.0])


def _at(times: np.ndarray, values: np.ndarray, kind: str, path: str, t: np.ndarray) -> np.ndarray:
    """The file's curve at the moments `t`, as glTF defines it."""
    k = np.clip(np.searchsorted(times, t, "right") - 1, 0, max(len(times) - 2, 0))
    if kind == "STEP" or len(times) == 1:
        last = np.clip(np.searchsorted(times, t, "right") - 1, 0, len(times) - 1)
        return values[last if kind != "CUBICSPLINE" else 3 * last + 1]
    span = times[k + 1] - times[k]
    u = np.clip((t - times[k]) / span, 0.0, 1.0)[:, None]
    if kind == "CUBICSPLINE":
        span = span[:, None]
        out = ((2 * u**3 - 3 * u**2 + 1) * values[3 * k + 1] + (u**3 - 2 * u**2 + u) * span * values[3 * k + 2]
               + (3 * u**2 - 2 * u**3) * values[3 * k + 4] + (u**3 - u**2) * span * values[3 * k + 3])
        if path == "rotation":
            size = np.linalg.norm(out, axis=1)[:, None]
            out = np.where(size > 1e-9, out / np.maximum(size, 1e-9), (0.0, 0.0, 0.0, 1.0))
        return out
    a, b = values[k], values[k + 1]
    if path == "rotation":
        dot = (a * b).sum(1, keepdims=True)
        b, dot = np.where(dot < 0, -b, b), np.minimum(np.abs(dot), 1.0)
        turn = np.arccos(dot)
        near = turn < 1e-4
        sine = np.where(near, 1.0, np.sin(turn))
        return np.where(near, a + (b - a) * u, (np.sin((1 - u) * turn) * a + np.sin(u * turn) * b) / sine)
    return a + (b - a) * u


def _even(times, values, kind: str, path: str, start: float, end: float) -> tuple:
    """`(knots, samples, whether each holds until the next)` of the curve from `start` to `end`: as many samples in each
    stretch between knots, evenly spread, as it takes to stay within `_FINE` of it. The knots are the ends alone where the
    keys lie on an even grid, as an animation program writes them, or are many; else the keys."""
    if end <= start or len(times) == 1:
        return _WHOLE, _at(times, values, kind, path, np.array([start, start])), False
    share = np.clip((times - start) / (end - start), 0.0, 1.0)
    knots, n, gaps = _WHOLE, 1, np.diff(times)
    parts = (end - start) / gaps.min()
    for m in (len(times) - 1, (end - start) / np.median(gaps), *(parts * k for k in range(1, 5))):
        m = round(min(m, _MANY + 1))
        off = np.abs(share * m - np.round(share * m)).max()  # of a step
        if 0 < m <= _MANY and off < .1 and off * (end - start) / m < 1e-3 and (np.diff(np.round(share * m)) > 0).all():
            share, n = np.round(share * m) / m, m  # a program's rounding of its times, less than a millisecond, is undone
            times = start + (end - start) * share
            break
    else:
        if len(times) <= _KNOTS:
            knots = np.unique([0.0, *share, 1.0])
        else:
            n = _MANY if kind == "STEP" else round(min(parts, _MANY))
    if kind == "STEP":
        u = np.interp(np.arange((len(knots) - 1) * n + 1) / n, np.arange(len(knots)), knots)
        return knots, _at(times, values, kind, path, start + (end - start) * (u + 1e-3 * np.append(np.diff(u), 0.0))), True
    much = np.ptp(values[1::3] if kind == "CUBICSPLINE" else values, axis=0).max()
    fine, whole = _FINE * (1.0 if path == "rotation" else max(much, 1e-4 * np.abs(values).max(), 1e-9)), len(knots) - 1
    while True:
        u = np.interp(np.arange(whole * n + 1) / n, np.arange(whole + 1), knots)
        even = _at(times, values, kind, path, start + (end - start) * u)
        if path == "rotation":  # neighbours on one side, so that the way between them is the short one
            even[1:] *= np.cumprod(np.where((even[1:] * even[:-1]).sum(1) < 0, -1.0, 1.0))[:, None]
        if whole * n * 2 > _MANY:
            return knots, even, False
        at = np.unique([*np.interp(np.arange(whole * n * 4 + 1) / (4 * n), np.arange(whole + 1), knots), *share])
        want = _at(times, values, kind, path, start + (end - start) * at)
        got = np.stack([np.interp(at, u, c) for c in even.T], 1)
        if path == "rotation":
            got /= np.maximum(np.linalg.norm(got, axis=1), 1e-9)[:, None]
            got *= np.where((got * want).sum(1) < 0, -1.0, 1.0)[:, None]
            off = 2 * np.linalg.norm(got - want, axis=1).max()
        else:
            off = np.abs(got - want).max()
        if off <= fine:
            return knots, even, False
        n *= 2


_UPRIGHT = np.array([[1.0, 0, 0, 0], [0, 0, -1, 0], [0, 1, 0, 0], [0, 0, 0, 1]])


def _back(v: np.ndarray) -> np.ndarray:
    """`upright` undone."""
    return np.stack([v[..., 0], v[..., 2], -v[..., 1]], -1)


def _matrix(t, q, s) -> np.ndarray:
    from palladion.mobject.frame import quaternion_matrix

    m = np.identity(4)
    m[:3, :3] = quaternion_matrix(q) * np.array(s)
    m[:3, 3] = t
    return m


def _turn_and_scale(m: np.ndarray, at: str) -> tuple:
    """A turn and a size along each axis whose product is `m`."""
    from palladion.mobject.frame import matrix_quaternion

    s = np.linalg.norm(m, axis=0)
    if s.max() == 0:
        return np.array((0.0, 0, 0, 1)), s
    none = s < 1e-12 * s.max()
    R = np.divide(m, s, out=np.zeros((3, 3)), where=~none)
    if none.any():  # flat along some axes: any turn that agrees with the others
        u, _, v = np.linalg.svd(R)
        d = np.where(none, 1.0, 0.0)
        R = R + (u @ np.diag([0.0 if k < 3 - none.sum() else 1.0 for k in range(3)]) @ v) * d
    if np.linalg.det(R) < 0:
        s, R = s * (-1, 1, 1), R * (-1, 1, 1)
    if np.abs(R.T @ R - np.identity(3)).max() > 1e-4:
        raise GltfError(f"{at}.matrix leans the part over (a shear), which glTF does not allow")
    u, _, v = np.linalg.svd(R)
    return np.array(matrix_quaternion(u @ v)), s


def _faces(corners: np.ndarray, mode: int) -> np.ndarray:
    if mode == _TRIANGLES:
        return corners[:len(corners) // 3 * 3].reshape(-1, 3)
    n = max(len(corners) - 2, 0)
    k = np.arange(n)
    if mode == _FAN:
        return np.stack([corners[k + 1], corners[k + 2], np.broadcast_to(corners[:1], n)], -1)
    return np.stack([corners[k], corners[k + 1 + k % 2], corners[k + 2 - k % 2]], -1)


def _unit_normals(normals: np.ndarray, points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    """The file's normals at length 1; where it has one of no length, that of the triangles about the point."""
    size = np.linalg.norm(normals, axis=1)
    lost = size < 1e-12
    out = normals / np.where(lost, 1.0, size)[:, None]
    if lost.any():
        a, b, c = (points[faces[:, k]] for k in range(3))
        face = np.cross(b - a, c - a)
        sums = np.zeros_like(points)
        for k in range(3):
            np.add.at(sums, faces[:, k], face)
        size = np.linalg.norm(sums, axis=1)
        sums = np.where((size > 0)[:, None], sums / np.where(size > 0, size, 1.0)[:, None], (0.0, 1.0, 0.0))
        out[lost] = sums[lost]
    return out
