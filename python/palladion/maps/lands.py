"""Lands of an author's own on a map: provinces, districts, the states of another century, countries that never were (`Lands`)."""

from __future__ import annotations

import functools
import json
import math
from pathlib import Path
from typing import Callable

import numpy as np

from . import borders
from .areas import Areas, Border, Lines, area, inside
from .coast import fitted

UNIT = 1e-6    # degrees: a tenth of a metre
_STEP = .1     # degrees: a longer edge is bent as the Earth is
_LEAST = 3e-8  # radii: a point worth less than 20 cm isn't kept
#: How far a coarse outline may be from the coast that it stands for, in degrees of latitude.
_COAST = .6


class Lands(Areas):
    """Lands of your own, for a map to draw instead of the countries or over them: provinces, districts, states of another century, invented ones.

        do = P.Lands("provinces.geojson", name="CTP_KOR_NM")
        korea = P.WorldMap(region=do, color_by={"경기도": 13.6, "서울특별시": 9.4})      # a map of these alone
        parts = world.lay(do)                                                          # or over the countries of a map of the world
        scene.play(P.FadeIn(parts), parts["경기도"].animate.set_fill(P.RED))

    `source` is a file of GeoJSON or TopoJSON, what `json` or `geopandas` read of one, or outlines by name in degrees, longitude first:
    `P.Lands({"North": [(0, 0), (12, 1), (9, 14)], "South": [...]})`, a list of outlines for a land of several parts or with a hole.
    `name` is the property that holds a land's name, or a function of its properties; `name=dict(en="name_eng", ko="name")` has several languages,
    the first of them the one its lands are asked for by, though all are known. Two areas of one name are one land, so `name="province"` makes provinces of
    a file of districts. `only=lambda p: p["from"] <= 1392 <= p["to"]` chooses among them by their properties, which `do.about("경기도")` gives later.

    `fit_coast=True` is for coarse outlines, as those of historical atlases are: they end at the map's own coast. States of several years are several
    of these, one laid as another goes: `scene.play(P.FadeOut(before), P.FadeIn(world.lay(after)))`."""

    def __init__(self, source, *, name=None, only: Callable[[dict], bool] | None = None, fit_coast: bool = False):
        shapes = _shapes(source)
        if only is not None:
            shapes = [s for s in shapes if only(s[0])]
        if not shapes:
            raise ValueError(f"P.Lands: there is no area in {_said(source)}" + (" that `only=` lets through" if only is not None else ""))
        read = _namer(name, shapes)
        self._names: dict[str, dict] = {}
        self._about: dict[str, dict] = {}
        rings = []
        for about, polygons in shapes:
            names = read(about)
            code = next(iter(names.values()))
            self._names.setdefault(code, names)
            self._about.setdefault(code, about)
            rings.append((code, polygons))
        self.codes = list(self._names)
        number = {c: i for i, c in enumerate(self.codes)}
        flat = [(number[code], r) for code, polygons in rings for p in _even(polygons) for r in _wound(p)]
        if fit_coast:
            flat = [(k, r) for k, found in fitted(flat) for r in found]
        owners = np.array([k for k, _ in flat])
        at = np.concatenate([np.rint(r / UNIT).astype(np.int64) for _, r in flat])
        which = np.repeat(np.arange(len(flat)), [len(r) for _, r in flat])
        at, which = borders.with_corners(at, which, 3)
        at, which = borders.denser(at, which, round(_STEP / UNIT))
        lines = borders.lines_of(at, which, owners, UNIT)
        if not lines:
            raise ValueError(f"P.Lands: the outlines in {_said(source)} hold no area")
        worth = borders.worth([p for _, _, p in lines], UNIT)
        kept = [d >= _LEAST for d in worth]
        points, detail = [p[k] for (_, _, p), k in zip(lines, kept)], [d[k] for d, k in zip(worth, kept)]
        named = [Border(i, *(tuple(self.codes[k] for k in side) for side in (a, b))) for i, (a, b, _) in enumerate(lines)]
        super().__init__(np.concatenate(points), np.r_[0, np.cumsum([len(p) for p in points])], np.concatenate(detail), named, UNIT)
        self.codes = [c for c in self.codes if c in self.ways]

    def __repr__(self) -> str:
        return f"<P.Lands: {', '.join(self.codes[:4])}{f' and {len(self.codes) - 4} more' if len(self.codes) > 4 else ''}>"

    def __len__(self) -> int:
        return len(self.codes)

    def __iter__(self):
        return iter(self.codes)

    @functools.cached_property
    def _known(self) -> dict[str, str]:
        from .atlas import key

        out: dict[str, str] = {}
        for code in self.codes:
            out.setdefault(key(code), code)
        for code in self.codes:
            for n in self._names[code].values():
                out.setdefault(key(n), code)
        return out

    def find(self, name: str) -> str | None:
        from .atlas import key

        return name if name in self.ways else self._known.get(key(name))

    def near(self, name: str) -> list[str]:
        from .atlas import near

        return near(name, [n for c in self.codes for n in self._names[c].values()])

    def name(self, code: str) -> str:
        return code

    def called(self, code: str, language: str) -> str:
        names = self._names[code]
        return names.get(language) or names.get(language[:2]) or code

    def about(self, name: str) -> dict:
        """What the file says of a land."""
        if (code := self.find(name)) is None:
            raise ValueError(f"no land named {name!r} in {self!r}")
        return self._about[code]

    @functools.cache
    def label(self, code: str) -> tuple[float, float]:
        """The middle of its largest part, or where that is widest, if the middle lies out of it."""
        return _widest(self.rings(code))


# -- reading -------------------------------------------------------------------------------------------------------------

def _said(source) -> str:
    return repr(str(source)) if isinstance(source, (str, Path)) else f"the {type(source).__name__} that was given"


def _shapes(source) -> list[tuple[dict, list]]:
    """The areas of a source: of each its properties and its polygons, lists of rings of which the first is the outer one."""
    if isinstance(source, (str, Path)):
        from palladion.shader import source as files

        path = files.found(source, "P.Lands", Path.cwd())
        if path.suffix.lower() in (".shp", ".gpkg", ".kml", ".zip"):
            raise ValueError(f"P.Lands reads GeoJSON and TopoJSON, not {path.suffix}: `ogr2ogr -t_srs EPSG:4326 lands.geojson {path.name}` makes one of it")
        try:
            data = json.loads(path.read_bytes())
        except ValueError as e:
            raise ValueError(f"P.Lands: {path.name} is no JSON ({e})") from None
    elif hasattr(source, "__geo_interface__"):
        data = source.__geo_interface__
    else:
        data = source
    if not isinstance(data, dict):
        raise TypeError(f"P.Lands takes a file of GeoJSON, its dict, or outlines by name, {{\"North\": [(0, 0), (12, 1), (9, 14)]}}, not {type(data).__name__}")
    if not isinstance(data.get("type"), str):
        return [({"name": str(n)}, _nested(n, outline)) for n, outline in data.items()]
    if data["type"] == "Topology":
        data = _untied(data)
    out = []
    for f in {"FeatureCollection": lambda: data["features"], "Feature": lambda: [data]}.get(data["type"], lambda: [dict(geometry=data, properties={})])():
        if polygons := _polygons(f.get("geometry")):
            out.append((dict(f.get("properties") or {}) | ({"id": f["id"]} if "id" in f and "id" not in (f.get("properties") or {}) else {}), polygons))
    return out


def _polygons(g) -> list:
    if not g:
        return []
    if g["type"] == "GeometryCollection":
        return [p for one in g["geometries"] for p in _polygons(one)]
    return [g["coordinates"]] if g["type"] == "Polygon" else list(g["coordinates"]) if g["type"] == "MultiPolygon" else []


def _untied(topology: dict) -> dict:
    """The features of a TopoJSON file, whose lines are each there once."""
    by, off = ((topology.get("transform") or {}).get(k, v) for k, v in (("scale", (1, 1)), ("translate", (0, 0))))
    arcs = [np.asarray([p[:2] for p in a], float) for a in topology["arcs"]]
    if "transform" in topology:
        arcs = [np.cumsum(a, axis=0) * by + off for a in arcs]

    def ring(numbers):
        parts = [arcs[i] if i >= 0 else arcs[~i][::-1] for i in numbers]
        return np.concatenate([parts[0], *(p[1:] for p in parts[1:])])

    def features(g):
        if g["type"] == "GeometryCollection":
            return [f for one in g["geometries"] for f in features(one)]
        each = {"Polygon": lambda: [ring(r) for r in g["arcs"]], "MultiPolygon": lambda: [[ring(r) for r in p] for p in g["arcs"]]}.get(g["type"])
        return [dict(type="Feature", properties=g.get("properties") or {}, geometry=dict(type=g["type"], coordinates=each()), **({"id": g["id"]} if "id" in g else {}))] if each else []

    return dict(type="FeatureCollection", features=[f for o in topology["objects"].values() for f in features(o)])


def _nested(name, outline) -> list:
    """The polygons of an outline, or of several: one that lies in another is a hole of it."""
    try:
        rings = [np.asarray(outline, float)] if np.ndim(outline[0][0]) == 0 else [np.asarray(r, float) for r in outline]
        good = all(r.ndim == 2 and r.shape[1] >= 2 for r in rings)
    except (TypeError, ValueError, IndexError):
        good = False
    if not good:
        raise ValueError(f"P.Lands: the outline of {name!r} is a list of points, (longitude, latitude) in degrees, or a list of such lists")
    if len(rings) == 1:
        return [rings]
    held = [[k for k, o in enumerate(rings) if k != i and inside(r[:1, :2], [_as_lines(o)])[0]] for i, r in enumerate(rings)]
    out = {i: [r] for i, r in enumerate(rings) if len(held[i]) % 2 == 0}
    for i, r in enumerate(rings):
        if i not in out:
            out[max((k for k in held[i] if k in out), key=lambda k: len(held[k]))].append(r)
    return list(out.values())


def _as_lines(ring: np.ndarray) -> Lines:
    at = np.radians(np.asarray(ring, float)[:, :2])
    return Lines(at, np.zeros(len(at)), at, np.array([0, len(at)]))


def _namer(name, shapes) -> Callable[[dict], dict[str, str]]:
    """What gives a land's names by language, the first the one it goes by."""
    first = shapes[0][0]
    if name is None:
        name = next((k for k in first if k.lower() == "name"), None) or next((k for k in ("name_en", "NAME_EN", "id") if k in first), None)
        if name is None:
            if not first and len(shapes) == 1:
                return lambda p: {"": "land"}
            raise ValueError(f"P.Lands(name=...): which property is a land's name? There are {_listed(first)}")
    if callable(name):
        return lambda p: {"": str(name(p))}
    asked = name if isinstance(name, dict) else {"": name}

    def read(p: dict) -> dict[str, str]:
        out = {language: str(p[k]).strip() for language, k in asked.items() if p.get(k) not in (None, "")}
        if not out:
            raise ValueError(f"P.Lands(name={name!r}): one of the areas has no such name. It has {_listed(p)}; `only=` leaves areas out")
        return out

    return read


def _listed(properties: dict) -> str:
    some = [f"{k}={str(v)[:24]!r}" for k, v in properties.items() if v not in (None, "")]
    return ", ".join(some[:12]) + (f" and {len(some) - 12} more" if len(some) > 12 else "") if some else "none at all"


def _even(polygons: list) -> list[list[np.ndarray]]:
    """Rings in degrees, open, each going on over 180 degrees where it does."""
    out = []
    for polygon in polygons:
        rings = []
        for ring in polygon:
            r = np.asarray([p[:2] for p in ring] if not isinstance(ring, np.ndarray) else ring[:, :2], float)
            if not np.isfinite(r).all() or (np.abs(r[:, 1]) > 90.0001).any() or (np.abs(r[:, 0]) > 540).any():
                bad = r[~np.isfinite(r).all(1) | (np.abs(r[:, 1]) > 90.0001) | (np.abs(r[:, 0]) > 540)][0]
                raise ValueError(f"P.Lands: ({bad[0]:g}, {bad[1]:g}) is no (longitude, latitude) in degrees. A file in metres of some projection is made one in degrees by "
                                 "`ogr2ogr -t_srs EPSG:4326 out.geojson in.geojson`")
            r = np.c_[r[:, 0], np.clip(r[:, 1], -90, 90)]
            step = np.diff(r[:, 0])
            pole = np.minimum(np.abs(r[:-1, 1]), np.abs(r[1:, 1])) > 89.9
            jump = (np.abs(step) > 180) & (np.abs(step) < np.where(pole, 359, 359.9999))  # over 180 degrees, not round the Earth
            if jump.any():
                r[1:, 0] -= np.cumsum(np.where(jump, np.sign(step) * 360, 0))
            if len(r) > 1 and np.array_equal(r[0], r[-1]):
                r = r[:-1]
            if len(r) > 2:
                rings.append(r)
            elif not rings:
                break
        if rings:
            out.append(rings)
    return out


def _wound(polygon: list[np.ndarray]) -> list[np.ndarray]:
    """The outer ring clockwise and its holes the other way."""
    return [r if (area(r) < 0) == (i == 0) else r[::-1] for i, r in enumerate(polygon)]


# -- the name's place ----------------------------------------------------------------------------------------------------

def _widest(rings: Lines) -> tuple[float, float]:
    size = []
    for a, b in zip(rings.starts, rings.starts[1:]):
        x, y = rings.at[a:b].T
        size.append(abs(np.dot(np.roll(x, -1) - x, np.sin(y) + np.sin(np.roll(y, -1)))))
    k = int(np.argmax(size))
    ring = rings.at[rings.starts[k]:rings.starts[k + 1]]
    detail = rings.detail[rings.starts[k]:rings.starts[k + 1]]
    if rings.turns is not None and rings.turns[k]:
        return 0.0, math.copysign(90.0, float(ring[-1, 1]))
    if len(ring) > 600:
        ring = ring[detail >= np.partition(detail, -600)[-600]]
    middle = (ring.min(0) + ring.max(0)) / 2
    by = np.array([max(math.cos(middle[1]), .05), 1.0])
    p = (ring - middle) * by
    q = np.roll(p, -1, axis=0)
    clockwise, holes = area(ring) < 0, []
    cross = p[:, 0] * q[:, 1] - q[:, 0] * p[:, 1]
    whole = cross.sum() / 2
    centre = ((p + q) * cross[:, None]).sum(0) / (6 * whole) if abs(whole) > 0 else np.zeros(2)
    for i, (a, b) in enumerate(zip(rings.starts, rings.starts[1:])):  # what is cut out of it keeps a name away as its outline does
        hole = rings.at[a:b][:: max((b - a) // 100, 1)]
        if i != k and len(hole) > 2 and (area(hole) < 0) != clockwise:
            hole = hole - [2 * math.pi * round((hole[:, 0].mean() - middle[0]) / (2 * math.pi)), 0]
            if (hole.min(0) >= ring.min(0)).all() and (hole.max(0) <= ring.max(0)).all():
                holes.append((hole - middle) * by)
    p, q = np.concatenate([p, *holes]), np.concatenate([q, *(np.roll(h, -1, axis=0) for h in holes)])

    def room(at: np.ndarray) -> np.ndarray:
        """How far each place is from the outline, below 0 out of it."""
        s = q - p
        off = at[:, None] - p
        t = np.clip((off * s).sum(2) / np.maximum((s * s).sum(1), 1e-30), 0, 1)
        far = np.sqrt((((off - t[..., None] * s) ** 2).sum(2)).min(1))
        over = (p[:, 1] > at[:, None, 1]) != (q[:, 1] > at[:, None, 1])
        x = p[:, 0] + (at[:, None, 1] - p[:, 1]) * s[:, 0] / np.where(s[:, 1] == 0, 1, s[:, 1])
        return np.where((over & (at[:, None, 0] < x)).sum(1) % 2 == 1, far, -far)

    here, half = centre, np.ptp(p, axis=0) / 2
    found = room(here[None])[0]
    for i in range(5):  # finer nets about the best place so far
        u = np.linspace(-1, 1, 21)
        net = np.stack(np.meshgrid(u, u), axis=-1).reshape(-1, 2) * half + (here if i else 0)
        r = room(net)
        if r.max() > found:
            here, found = net[r.argmax()], r.max()
        half = half / 5
    if room(centre[None])[0] > .55 * found:  # the middle, where it does as well
        here = centre
    lon, lat = np.degrees(here / by + middle)
    return float((lon + 180) % 360 - 180), float(lat)


__all__ = ["Lands"]
