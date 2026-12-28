"""Brings a mesh within its limits: fewer triangles, those first whose loss shows least, a new layout of its pictures, and the
pictures painted anew from the rich mesh, with the relief that the triangles no longer have."""

from __future__ import annotations

from typing import Any, NamedTuple

import numpy as np

from . import NotMade, meshopt
from .bake import Rich, Thin, Worn, meaning, opened, painted, smaller, written
from .clean import places
from .glb import Drawn, Glb, picture_size, shown, textures
from .rays import across, dot, unit

LAID = ("POSITION", "NORMAL", "TANGENT", "TEXCOORD_", "COLOR_0")  # made anew with a new layout; all else goes along by the point
PAINTED = {"baseColorTexture", "metallicRoughnessTexture", "normalTexture", "occlusionTexture", "emissiveTexture"}
REUSED = 4  # a layout whose triangles lie over one another so many times repeats its pictures, and is kept
ANOTHER = 0.05  # of its size: what strays further from what was bought is another thing
BESIDE = 4  # points of a picture between two pieces of its layout
LOOSER = 2  # one that comes out so much too large is still painted smaller, since the points lost to more ground would show more


class Piece(NamedTuple):
    """A primitive as the file has it, once however often it is drawn."""

    drawn: Drawn
    times: int
    local: np.ndarray  # its points in the mesh's own space

    @property
    def material(self) -> int | None:
        return self.drawn.primitive.get("material")


def pieces(g: Glb) -> list[Piece]:
    found: dict[int, list[Drawn]] = {}
    for d in g.drawn():
        if len(d.faces):
            found.setdefault(id(d.primitive), []).append(d)
    return [Piece(ds[0], len(ds), g.table(ds[0].primitive["attributes"]["POSITION"]).astype(float)) for ds in found.values()]


def _spread_out(rows: np.ndarray, most: int = 8) -> np.ndarray:
    """Rows of many numbers in few, as far from one another as before, nearly."""
    if rows.shape[1] <= most:
        return rows
    return rows @ (np.random.default_rng(0).normal(size=(rows.shape[1], most)) / most ** 0.5)


def _going_along(g: Glb, p: Piece, scale: float) -> list[np.ndarray]:
    """What moves a point, in metres: where the weights of two points differ, or how far they go in a shape, the surface bends."""
    at, out = p.drawn.primitive["attributes"], []
    skin = [(g.table(at[f"JOINTS_{k}"]).astype(np.int64), g.table(at[f"WEIGHTS_{k}"]).astype(float))
            for k in range(8) if f"JOINTS_{k}" in at and f"WEIGHTS_{k}" in at]
    if skin:
        many = max(int(j.max()) for j, _ in skin) + 1
        turn = np.random.default_rng(1).normal(size=(many, 8)) / 8 ** 0.5
        out.append(sum((w[:, :, None] * turn[j]).sum(1) for j, w in skin) * scale * 0.05)
    moves = [g.table(t["POSITION"]).astype(float) for t in p.drawn.primitive.get("targets", ()) if "POSITION" in t]
    if moves:
        out.append(_spread_out(np.concatenate(moves, 1)) * _stretch(p) * 0.5)
    return out


def _stretch(p: Piece) -> float:
    """How many metres of the scene one of the mesh's own is."""
    own = np.linalg.norm(np.ptp(p.local, axis=0))
    return float(np.linalg.norm(np.ptp(p.drawn.points, axis=0)) / own) if own else 1.0


def meant(g: Glb, its: list[Piece], *, tint: bool = False) -> str | None:
    """Why a mesh is taken as somebody's work, in the author's words; None for a plain one, as a generator gives it: each form
    standing once, a picture or none for each of ``PAINTED``, laid over it once. Only that is mended, laid anew and painted anew, and all
    of it relies on this one answer. What glTF can say beyond was meant, and nothing here would carry it: such a mesh keeps its
    points, its layout, its materials and its pictures, and has only fewer triangles where it must."""
    if any(p.times > 1 for p in its):
        return "one form of it stands in several places"
    for p in its:
        if p.material is None:
            continue
        m = g.doc["materials"][p.material]
        its_name, uses = f"its material {m['name']!r}" if m.get("name") else "a material of it", _uses(g, p.material)
        if "KHR_materials_anisotropy" in m.get("extensions", {}):
            return f"{its_name} shines along a direction of its layout"
        for name, use in uses:
            texture = g.doc["textures"][use["index"]]
            if name not in PAINTED:
                return f"{its_name} has a {name}"
            if "KHR_texture_transform" in use.get("extensions", {}):
                return f"{its_name} moves its picture over the surface"
            if "sampler" in texture and g.doc["samplers"][texture["sampler"]].get("magFilter") == 9728:
                return f"{its_name} shows the points of its picture as squares"
            if shown(texture) is None:
                return f"{its_name} has a picture of a kind that isn't read here (KTX2)"
            if _repeats(_uv(g, p.drawn, use), p.drawn.faces):
                return f"{its_name} repeats its picture as tiles"
        if not tint and uses and "COLOR_0" in p.drawn.primitive["attributes"] and (g.table(p.drawn.primitive["attributes"]["COLOR_0"]) < 0.999).any():
            return f"{its_name} has its picture tinted by the colours of its points"
    return None


def _repeats(uv: np.ndarray | None, faces: np.ndarray) -> bool:
    """Whether triangles use the same place of a picture again and again."""
    if uv is None:
        return False
    t = uv[faces]
    a, b = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
    room = min(1.0, float(np.prod(np.ptp(uv[faces.ravel()], axis=0))))
    return bool(np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum() / 2 > REUSED * max(room, 1e-9))


def _uv(g: Glb, d: Drawn, use: dict) -> np.ndarray | None:
    """Where each point lies in a picture, as the material uses it: the set that it names, moved as it says."""
    n = use.get("extensions", {}).get("KHR_texture_transform", {}).get("texCoord", use.get("texCoord", 0))
    at = d.primitive["attributes"].get(f"TEXCOORD_{n}")
    return None if at is None else g.table(at).astype(float) @ _move(use)[:, :2].T + _move(use)[:, 2]


def _move(use: dict) -> np.ndarray:
    t = use.get("extensions", {}).get("KHR_texture_transform", {})
    (x, y), a, (w, h) = t.get("offset", (0, 0)), t.get("rotation", 0), t.get("scale", (1, 1))
    c, s = np.cos(a), np.sin(a)
    return np.array([[c * w, s * h, x], [-s * w, c * h, y]])


def fewer(g: Glb, all_: list[Piece], faces: list[np.ndarray], own: list[bool], most: int, apart: frozenset[str] = frozenset()) -> tuple[list[np.ndarray], float]:
    """Each piece's triangles over its own points, ``most`` in all, counted as often as they are drawn; and how far they stray."""
    if apart:
        # An eye is tiny beside the body but fills the frame in a close-up. Give each its own measure and keep it
        # whole when it fits in a tenth of the budget. What it doesn't take goes to the rest of the body.
        groups = [[i for i, p in enumerate(all_) if p.drawn.part == name] for name in sorted(apart)]
        body = [i for i, p in enumerate(all_) if p.drawn.part not in apart]
        room = max(most // 10, (most - sum(len(faces[i]) for i in body)) // len(groups))
        out, far = faces.copy(), 0.0
        for group in [*groups, body]:
            limit = most if group is body else room
            if sum(len(faces[i]) for i in group) > limit:
                reduced, stray = fewer(g, *([v[i] for i in group] for v in (all_, faces, own)), limit)
                far = max(far, stray)
                for i, f in zip(group, reduced):
                    out[i] = f
            most -= sum(len(out[i]) for i in group)
        return out, far
    points, tris, extra, back, shift = [], [], [], [], 0
    whole_size = float(np.linalg.norm(np.ptp(np.concatenate([p.drawn.points for p in all_]), axis=0)))
    for p, f, keep in zip(all_, faces, own):
        along = _going_along(g, p, whole_size)
        if keep:
            along += [_flat(g, p)]
            one, first = np.arange(len(p.drawn.points)), np.arange(len(p.drawn.points))
        else:  # points that the file splits for its pictures or its normals alone are one again
            sort = places(p.drawn.points)
            if held := _held(g, p):
                sort = np.unique(np.concatenate([sort[:, None], np.round(np.concatenate(held, 1), 4)], 1), axis=0, return_inverse=True)[1].reshape(-1)
            _, first, one = np.unique(sort, return_index=True, return_inverse=True)
        points.append(p.drawn.points[first])
        extra.append(np.concatenate(along, 1)[first] if along else np.zeros((len(first), 0)))
        tris.append(one.reshape(-1)[f] + shift)
        back.append((shift, first))
        shift += len(first)
    wide = max(e.shape[1] for e in extra)
    others = np.concatenate([np.pad(e, ((0, 0), (0, wide - e.shape[1]))) for e in extra]) if wide else None
    points, tris = np.concatenate(points), np.concatenate(tris)
    starts, times = [s for s, _ in back], np.array([p.times for p in all_])
    piece = lambda t: np.searchsorted(starts, t[:, 0], side="right") - 1  # noqa: E731
    there, options, alone = piece(tris), meshopt.PRUNE | meshopt.REGULARIZE_LIGHT, []
    aim = most * len(tris) // int(times[piece(tris)].sum())
    for again in range(6):
        few = [meshopt.thinned(points, t, min(len(t), max(24, most // max(50, 4 * len(alone)))), attributes=others, options=options)[0]
               for t in (tris[there == k] for k in alone)]
        got, strayed = meshopt.thinned(points, tris[~np.isin(there, alone)], max(aim - sum(map(len, few)), 0), attributes=others, options=options)
        got = np.concatenate([got, *few])
        many = int(times[piece(got)].sum())
        lost = sorted(set(there.tolist()) - set(piece(got).tolist()))
        if many <= most and not lost:
            break
        alone += lost  # so small beside the rest that it went as a whole, a lamp's glass or a part: it is thinned by its own measure
        if many > most:
            aim, options = int(aim * most / many * 0.99), options | (meshopt.PERMISSIVE if again > 1 else 0)
    else:
        raise NotMade(f"it can't be thinned below {many} triangles, and the limit is {most}: its pieces are too many to join")
    of = piece(got)
    if strayed > ANOTHER * whole_size:
        raise NotMade(f"{len(tris)} triangles, and the limit is {most}: so few would stray from it by {strayed / whole_size:.0%} of its size")
    return [first[got[of == i] - s] for i, (s, first) in enumerate(back)], strayed


def _held(g: Glb, p: Piece) -> list[np.ndarray]:
    at = p.drawn.primitive["attributes"]
    held = [g.table(at[k]).astype(float) for k in sorted(at) if not k.startswith(LAID)]
    return held + [g.table(a).astype(float) for t in p.drawn.primitive.get("targets", ()) for k, a in sorted(t.items()) if k == "POSITION"]


def _flat(g: Glb, p: Piece) -> np.ndarray:
    """Its first coordinates in metres of its surface."""
    at = p.drawn.primitive["attributes"].get("TEXCOORD_0")
    if at is None:
        return np.zeros((len(p.local), 2))
    uv, f = g.table(at).astype(float), p.drawn.faces
    a, b = uv[f[:, 1]] - uv[f[:, 0]], uv[f[:, 2]] - uv[f[:, 0]]
    n = across(p.drawn.points, f)
    flat = np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum()
    return uv * (np.sqrt(dot(n, n)).sum() / flat) ** 0.5 if flat > 0 else uv * 0


def _corners(g: Glb, p: Piece, faces: np.ndarray, turned: np.ndarray, patch: np.ndarray, crease: float) -> Rich:
    """The rich surface in the mesh's own space, each triangle its own."""
    at = p.drawn.primitive["attributes"]
    if "NORMAL" in at:
        normals = g.table(at["NORMAL"]).astype(float)[faces]
        away = turned[:, None] & (dot(normals, across(p.local, faces)[:, None]) < 0)
    else:
        normals, away = _smooth(p, faces, crease), np.zeros(faces.shape, bool)
    normals = np.where(away[..., None], -normals, normals)
    uvs = {int(k[9:]): g.table(a).astype(float)[faces] for k, a in at.items() if k.startswith("TEXCOORD_")}
    tangents = None
    normal_map = next((u for n, u in _uses(g, p.material) if meaning(n) == "normal"), None)
    if normal_map is not None and "TANGENT" in at:
        tangents = g.table(at["TANGENT"]).astype(float)[faces]
        tangents[..., 3] *= np.where(away, -1, 1)
    elif normal_map is not None and (uv := _uv(g, p.drawn, normal_map)) is not None:
        flat = np.arange(faces.size).reshape(-1, 3)
        tangents = meshopt.tangents(p.local[faces].reshape(-1, 3), normals.reshape(-1, 3), uv[faces].reshape(-1, 2), flat).astype(float)
    colours = None
    if "COLOR_0" in at:
        c = g.table(at["COLOR_0"]).astype(float)
        colours = (np.concatenate([c, np.ones((len(c), 1))], 1) if c.shape[1] == 3 else c)[faces]
    f4 = lambda v: None if v is None else v.astype("f4")  # noqa: E731
    return Rich(p.local[faces], f4(normals), f4(tangents), {n: f4(v) for n, v in uvs.items()}, f4(colours), patch)


def _smooth(p: Piece, faces: np.ndarray, crease: float) -> np.ndarray:
    one = places(p.local)
    _, first = np.unique(one, return_index=True)
    return meshopt.normals(p.local[first], one[faces], crease).astype(float)


def _uses(g: Glb, material: int | None) -> list[tuple[str, dict]]:
    return [] if material is None else list(textures(g.doc["materials"][material]))


def _worn(g: Glb, use: dict, name: str, seen: dict) -> Worn:
    texture = g.doc["textures"][use["index"]]
    if (source := shown(texture)) not in seen:
        seen[source] = opened(g.picture(source))
    sampler = g.doc["samplers"][texture["sampler"]] if "sampler" in texture else {}
    return Worn(seen[source], use.get("texCoord", 0), (sampler.get("wrapS", 10497), sampler.get("wrapT", 10497)), meaning(name),
                float(use.get("scale", 1)) if meaning(name) == "normal" else 1.0)


def laid_anew(g: Glb, its: list[tuple[Piece, np.ndarray, np.ndarray, np.ndarray, np.ndarray]], material: int | None, most: int,
              strayed: float, relief: bool, crease: float) -> None:
    """Writes the pieces that wear one material, a plain one (``meant``), with their new triangles, a new layout and its pictures.
    They are all that wear it, since it is changed in place. Of each piece: its rich triangles, which of them were turned over, which
    close a hole, and the thin ones."""
    uses, seen = _uses(g, material), {}
    rich = [_corners(g, p, f, turned, patch, crease) for p, f, turned, patch, _ in its]
    coloured = any(r.colours is not None and (r.colours < 0.999).any() for r in rich)
    # A texture used twice can be tinted as the base colour and untinted as emission.
    keys = [(u["index"], u.get("texCoord", 0), meaning(n), coloured and n == "baseColorTexture") for n, u in uses]
    worn = {k: _worn(g, u, n, seen) for k, (n, u) in zip(keys, uses)}
    bumps = [k for k in worn if k[2] == "normal"]
    relief = relief or bool(bumps)  # one that is there goes along
    paints = [k for k in worn if k not in bumps]
    if coloured:  # painted() multiplies the first picture by the colours of the points
        base = next((k for k in paints if k[3]), None)
        if base is None:
            base = "colours"
            worn[base] = Worn(np.full((1, 1, 3), 255, "u1"), 0, (10497, 10497), "paint")
        paints = [base, *(k for k in paints if k != base)]

    # Normals first, since a hard edge is where the layout may best be cut.
    made = []
    for p, *_, thin in its:
        corner = _smooth(p, thin, crease).reshape(-1, 3)
        one, first, back = np.unique(np.concatenate([thin.reshape(-1, 1), np.round(corner, 4)], 1), axis=0, return_index=True, return_inverse=True)
        made.append((one[:, 0].astype(np.int64), unit(corner[first]), back.reshape(-1, 3)))
    if paints or relief:
        there = max((_density(w, r) / _stretch(p) for w in worn.values() for r, (p, *_) in zip(rich, its) if w.pixels.size > 4), default=0.0)
        wanted = max(there, 2 / _edge(rich, its)) if relief or coloured else there  # and what the triangles themselves show
        made, width, height, density = _layout(its, made, most, wanted)
    thins = []
    for (p, *_), m in zip(its, made):
        source, normal, faces, *uv = m
        points = p.local[source]
        if not uv:
            thins.append((source, Thin(points, faces, normal, None, None)))
            continue
        t = meshopt.tangents(points, normal, uv[0], faces).reshape(-1, 4)
        one, first, back = np.unique(np.concatenate([faces.reshape(-1, 1), np.round(t, 3)], 1), axis=0, return_index=True, return_inverse=True)
        old = one[:, 0].astype(np.int64)
        thins.append((source[old], Thin(points[old], back.reshape(-1, 3), normal[old], t[first].astype(float), uv[0][old])))
    if paints or relief:
        reach = [max(4 * strayed, 2e-3 * _wide(p)) / _stretch(p) for p, *_ in its]
        out, normal_map = painted([(r, t, d) for r, (_, t), d in zip(rich, thins, reach)], [worn[k] for k in paints],
                                  worn[bumps[0]] if bumps else None, width, height, relief=relief, colours=coloured,
                                  times=2 if there > 1.3 * density else 1)
        material = _dressed(g, material, uses, keys, dict(zip(paints, out)), normal_map)
    for (p, *_), (source, t) in zip(its, thins):
        write(g, p, source, t.faces, normals=t.normals, tangents=t.tangents, uv=t.uv, material=material)


def _wide(p: Piece) -> float:
    return float(np.linalg.norm(np.ptp(p.drawn.points, axis=0)))


def _density(w: Worn, r: Rich) -> float:
    """Points of a picture on a unit of the mesh's length."""
    if w.uv_set not in r.uvs:
        return 0.0
    t = r.uvs[w.uv_set] * w.pixels.shape[1::-1]
    a, b = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
    n = np.cross(r.points[:, 1] - r.points[:, 0], r.points[:, 2] - r.points[:, 0])
    area = np.sqrt(dot(n, n)).sum()
    return float((np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum() / area) ** 0.5) if area > 0 else 0.0


def _edge(rich: list[Rich], its) -> float:
    """How long a side of the rich mesh's triangles is, about, in metres."""
    corners = [r.points * _stretch(p) for r, (p, *_) in zip(rich, its)]
    n = [np.cross(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0]) for c in corners]
    return max(float(sum(np.sqrt(dot(v, v)).sum() for v in n) / sum(map(len, n))) ** 0.5, 1e-9)


def _layout(its, made, most: int, wanted: float) -> tuple[list, int, int, float]:
    """Cuts the surface open and lays it flat, all pieces in one picture of ``wanted`` points a metre, or as many as ``most`` a side
    allow: the pieces with their coordinates, the picture's width and height, and its points a metre. It is packed at about
    the size that it is painted at: a picture that shrinks afterwards takes the ground between two pieces with it, and at a point or
    less of it each wears its neighbour's colour along the cut. The work grows with the square of a piece, so a large one is told in
    blocks, which also go side by side: 3 seconds for what took 70, with a few cuts more."""
    import xatlas

    atlas, told, area = xatlas.Atlas(), [], 0.0
    for i, ((p, *_), (source, normal, faces)) in enumerate(zip(its, made)):
        points = p.drawn.points[source]
        n = across(points, faces)
        area += float(np.sqrt(dot(n, n)).sum()) / 2
        for block in _blocks(points[faces].mean(1), np.arange(len(faces))):
            used, f = np.unique(faces[block], return_inverse=True)
            atlas.add_mesh(points[used].astype("f4"), f.reshape(-1, 3).astype("u4"), normal[used].astype("f4"))
            told.append((i, used, block))
    chart, pack = xatlas.ChartOptions(), xatlas.PackOptions()
    chart.max_cost = 8.0
    pack.padding, pack.bilinear = BESIDE, True
    side = max(area, 1e-18) ** 0.5
    wanted = max(wanted, 16 / side)
    density = min(wanted, 0.87 * most / side)
    for _ in range(6):
        pack.texels_per_unit = density
        atlas.generate(chart_options=chart, pack_options=pack)
        if (over := max(atlas.width, atlas.height) / most) <= LOOSER:
            break
        density *= 0.97 / over
    size = np.array([atlas.width, atlas.height])
    scale = min(most / size.max(), wanted / density)
    width, height = (int(min(most, max(4, np.ceil(s * scale / 4 - 1e-9) * 4))) for s in size)
    out = []
    for i, (source, normal, faces) in enumerate(made):
        olds, new, uvs, shift = [], np.zeros_like(faces), [], 0
        for k, (of, used, block) in enumerate(told):
            if of == i:
                old, f, uv = atlas[k]
                olds.append(used[old])
                uvs.append(uv.astype(float))
                new[block] = f.astype(np.int64) + shift
                shift += len(old)
        old = np.concatenate(olds)
        out.append((source[old], normal[old], new, np.concatenate(uvs) * size * scale / (width, height)))
    return out, width, height, density * scale


def _blocks(middle: np.ndarray, which: np.ndarray, most: int = 8000) -> list[np.ndarray]:
    """Halves of halves, each across its longer way, of no more than ``most`` triangles."""
    if len(which) <= most:
        return [which]
    m = middle[which]
    order = which[np.argsort(m[:, int(np.argmax(np.ptp(m, axis=0)))], kind="stable")]
    half = len(order) // 2
    return _blocks(middle, order[:half], most) + _blocks(middle, order[half:], most)


def _dressed(g: Glb, material: int | None, uses, keys, pictures: dict, normal_map: np.ndarray | None) -> int:
    """The material with its new pictures in the places of the old ones."""
    doc = g.doc
    if material is None:
        doc.setdefault("materials", []).append({})
        material = len(doc["materials"]) - 1
        g.doc["materials"][material]["pbrMetallicRoughness"] = {"metallicFactor": 1.0, "roughnessFactor": 1.0}
    m, new = doc["materials"][material], {}

    def texture(pixels: np.ndarray, name: str) -> int:
        doc.setdefault("images", []).append({"bufferView": g.hold(written(pixels)), "mimeType": "image/png", "name": name})
        doc.setdefault("samplers", []).append({"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071})
        doc.setdefault("textures", []).append({"source": len(doc["images"]) - 1, "sampler": len(doc["samplers"]) - 1})
        return len(doc["textures"]) - 1

    for k, (name, use) in zip(keys, uses):
        if k not in new:
            new[k] = texture(normal_map if k[2] == "normal" else pictures[k], name)
        use["index"] = new[k]
        for k_ in ("texCoord", "scale"):
            use.pop(k_, None)
    if normal_map is not None and "normalTexture" not in m:
        m["normalTexture"] = {"index": texture(normal_map, "normalTexture")}
    if "colours" in pictures:
        m.setdefault("pbrMetallicRoughness", {})["baseColorTexture"] = {"index": texture(pictures["colours"], "baseColorTexture")}
    return material


def write(g: Glb, p: Piece, source: np.ndarray, faces: np.ndarray, *, normals=None, tangents=None, uv=None, material=None) -> None:
    """A primitive with new triangles over points that it has: ``source`` says which each is. What isn't given goes along."""
    q = p.drawn.primitive
    old = q["attributes"]
    anew = normals is not None
    at = {k: g.selected(a, source) if g.authored_skin and k.startswith("_") else g.put(_as_stored(g, a)[source])
          for k, a in old.items() if not (anew and k.startswith(LAID[1:]))}
    if anew:
        at["NORMAL"] = g.put(normals.astype("f4"))
    if tangents is not None:
        at["TANGENT"] = g.put(tangents.astype("f4"))
    if uv is not None:
        at["TEXCOORD_0"] = g.put(uv.astype("f4"))
    q["attributes"] = at
    if "targets" in q:
        q["targets"] = [{k: g.put(_as_stored(g, a)[source]) for k, a in t.items() if not (anew and k == "TANGENT")} for t in q["targets"]]
    q["indices"] = g.put(faces.ravel().astype("u4" if len(source) > 65535 else "u2"), corners=True)
    q["mode"] = 4
    if material is not None:
        q["material"] = material


def mended(g: Glb, p: Piece, faces: np.ndarray, turned: np.ndarray | None = None) -> tuple[Piece, np.ndarray]:
    """Writes a piece with other triangles over the points and the pictures it has: the piece and its triangles then. A normal that
    lay on the back of one that was turned over goes with it."""
    at = p.drawn.primitive["attributes"]
    away = np.zeros(faces.shape, bool)
    if turned is not None and "NORMAL" in at:
        away = turned[:, None] & (dot(g.table(at["NORMAL"]).astype(float)[faces], across(p.local, faces)[:, None]) < 0)
    both, one = np.unique(faces * 2 + away, return_inverse=True)
    source, faces = both // 2, one.reshape(-1, 3)
    write(g, p, source, faces)
    if away.any():
        at = p.drawn.primitive["attributes"]
        for k, sign in (("NORMAL", -1), ("TANGENT", (1, 1, 1, -1))):
            if k in at:
                v = g.table(at[k])
                at[k] = g.put(np.where((both % 2 == 1)[:, None], v * np.asarray(sign, "f4"), v).astype("f4"))
    return p._replace(drawn=p.drawn._replace(points=p.drawn.points[source], faces=faces), local=p.local[source]), faces


def pictures_within(g: Glb, most: int) -> None:
    """Brings the pictures that are larger than the limit within it, each where it is worn."""
    uses: dict[int, tuple[set, list]] = {}
    for p in pieces(g):
        for name, use in _uses(g, p.material):
            source = shown(g.doc["textures"][use["index"]])
            if source is not None and max(picture_size(g.picture(source))) > most:
                means, where = uses.setdefault(source, (set(), []))
                means.add(meaning(name))
                where.append((_uv(g, p.drawn, use), p.drawn.faces))
    for source, (means, where) in uses.items():
        if len(means) > 1:
            raise NotMade(f"one picture of it is worn as {' and as '.join(sorted(means))}, so it can't be made smaller, and the limit is {most}")
        where = [(uv, f) for uv, f in where if uv is not None]
        # Laid out over its sides, a picture may go on there in several ways, and all of it counts.
        within = all(-1e-4 <= uv[f].min() and uv[f].max() <= 1 + 1e-4 for uv, f in where)
        image = g.doc["images"][source]
        image["bufferView"] = g.hold(written(smaller(opened(g.picture(source)), *means, most, where if within else [])))
        image["mimeType"] = "image/png"
        for t in g.doc["textures"]:  # what was a WebP is a PNG now, and the one that stood in for it goes
            if shown(t) == source:
                t.pop("extensions", None)
                t["source"] = source


def _as_stored(g: Glb, accessor: int) -> np.ndarray:
    """A table with its numbers as the file has them, for ``put``; one that says its whole numbers are shares becomes floats."""
    a = g.table(accessor)
    return a.astype("f4") if a.dtype.kind == "f" else np.ascontiguousarray(a)
