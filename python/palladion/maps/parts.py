"""The parts of a map: outlines as drawings (`MapPath`), a land (`Country`), and lands together, by name (`Landed`): a map's own, or an author's laid over
them (`LaidLands`)."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import MappedPath
from palladion.mobject import Mobject, VGroup, VMobject, at_line
from palladion.mobject.handle import is_view, settling
from palladion.mobject.layer import Layer
from palladion.plot.functions import ParametricFunction

from . import looking
from .areas import Areas, Lines, ball
from .coloring import Data


def _blank() -> MappedPath:
    """An outline that waits for its data."""
    return MappedPath([0, 1, 1, 4], np.zeros((3, 1), np.float32), (X.param(0), X.param(0)), type_name="MapPath")


class MapPath(Mobject):
    """Lines or areas of a map, a drawing like any other: `set_fill`, `set_stroke`, `shadow=`, `glow=`, `animate`."""

    _VECTOR = True
    _BOUNDARY_ANCHORS = True
    _reads_varying = True
    _CLOSED = True

    def __init__(self, what: str, on=None, lines=None, **style):
        super().__init__(_blank())
        self.what, self._on, self._lines = what, on, lines  # its map, and what gives its data
        self._stands = None  # or, of what is no line of the data, what gives it as it stands
        ParametricFunction._init_style(self, **style)

    def __repr__(self) -> str:
        return f"<{self.what} of a map>"

    def _has_own_points(self) -> bool:
        return True

    def _refuses_point_reads(self) -> str:
        return (f"{self!r} is drawn anew in every frame, as fine as it is seen: take a drawing of it as it stands, "
                "`shape = world[\"Korea\"].copy()`, and read that")

    def _shape(self, finer: float = 1.0) -> list[np.ndarray]:
        """Its lines as they stand at this line of the script, in the map's own coordinates."""
        if self._stands is not None:
            return self._stands()
        lines = self._lines() if self._lines is not None else None
        return [] if lines is None or not len(lines) else self._on._stands(lines, finer)

    def _base_box(self, which: str):
        if self._on is None:
            return None
        key = tuple(self._on._shared.last.values())
        if self.__dict__.get("_boxed_at", (None,))[0] != key:
            at_ = [p for p in self._shape() if len(p)]
            at_ = np.concatenate(at_) if at_ else np.zeros((1, 2))
            self._boxed_at = key, ([*map(float, at_.min(0)), 0.0], [*map(float, at_.max(0)), 0.0])
        return self._boxed_at[1]

    def _frozen(self) -> VMobject:
        """A copy of it: as it stands, a drawing of its own that is on no map, to lift out, to scale, to become something else."""
        closed = self._lines().closed if self._lines is not None else self._CLOSED
        return VMobject().set_points(self._curves(self._shape(3.0), closed)).match_style(self)

    @staticmethod
    def _curves(shape: list, closed: bool) -> np.ndarray:
        curves = []
        if closed:
            shape = _in_order(shape)
        for p in shape:
            p = np.c_[p, np.zeros(len(p))]
            a, b = (p, np.roll(p, -1, axis=0)) if closed else (p[:-1], p[1:])
            curves.append(np.stack([a + (b - a) * t for t in (0, 1 / 3, 2 / 3, 1)], axis=1).reshape(-1, 3))
        return np.concatenate(curves) if curves else np.zeros((0, 3))

    def _reveal(self, start, end) -> list:
        from palladion.timeline.animation import Change

        return [Change(self.node, prop, lambda p, cur, f=f: (X.minimum(X.maximum(X.lift(f(p)), 0.0), 1.0),))
                for prop, f in (("trim_start", start), ("trim_end", end)) if f is not None]

    def _take(self, verbs, data, formula) -> None:
        n = self.node
        made = MappedPath(verbs, data, formula[0], keep=formula[1] if len(formula) > 1 else None)
        n.verbs, n.data, n.map, n.keep = made.verbs, made.data, made.map, made.keep
        if n.keep is not None:
            n.trim_mode = made.trim_mode


class Country(MapPath):
    """A country, or another land, of a map."""

    _bare = False  # whether it shows nothing of its own until it is given a colour

    def __init__(self, on, lands: Areas, code: str, **style):
        name = lands.name(code)
        super().__init__(name, on, lambda: lands.rings(code), **style)
        self.lands, self.code, self.about = lands, code, lands.about(code)
        self.node.label = name

    def set_fill(self, color=None, opacity=None, *a, **kw):
        """As any shape's. On a map with a `ground`, a land shows none of its own until it is given one, and the ground through it. One of `lay(P.Lands(...))`
        shows none either until then."""
        if opacity is None and color is not None:
            if self._on._grounds:
                opacity = .6
            elif self._bare and self._now(self.get_fill_opacity) == 0:
                opacity = 1
        return super().set_fill(color, opacity, *a, **kw)

    def set_stroke(self, color=None, width=None, opacity=None, *a, **kw):
        """As any shape's: a land has no line of its own until it is given a width, which is then there to see."""
        if opacity is None and width is not None:
            if self._now(self.get_stroke_opacity) == 0:
                opacity = 1
        return super().set_stroke(color, width, opacity, *a, **kw)

    def _now(self, read) -> float | None:
        """A number of it as the script has come to it; None where it follows something."""
        v = getattr(self._real if is_view(self) else self, read.__name__)()
        return float(v) if isinstance(v, (int, float)) else None

    def true_size(self) -> VMobject:
        """A copy of it, `scene.add(piece := world["Greenland"].true_size())`, with the shape it has from above and the size it would have at the map's
        equator: what a flat map does to a land far from there is gone, so two lands can be laid side by side."""
        out, on = self.copy(), self._on
        middle = looking.places_of(self.lands, [self.code])
        up = ball(middle).sum(0)
        lon, lat = math.atan2(up[1], up[0]), math.atan2(up[2], math.hypot(up[0], up[1]))
        view = {n: x if isinstance(x, (int, float)) else 0.0 for n, x in on._shared.last.items()}
        size = view["size"] * looking.at_equator(view)
        lines = self.lands.rings(self.code)

        def above(places):  # Lambert's: true to areas everywhere, and to shapes about its middle
            n = ball(places)
            east, north = n @ (-math.sin(lon), math.cos(lon), 0), n @ (-math.sin(lat) * math.cos(lon), -math.sin(lat) * math.sin(lon), math.cos(lat))
            far = np.sqrt(2 / np.maximum(1 + n @ (math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat)), 1e-6))
            return np.c_[east * far, north * far] * size

        (left, low, _), (right, top, _) = self._base_box("points")
        own = above(middle)
        rings = [r[d * size > looking.ERROR / 3] for r, d in zip(np.split(above(lines.at), lines.starts[1:-1]), np.split(lines.detail, lines.starts[1:-1]))]
        moved = np.array([left + right, low + top]) / 2 - (own.min(0) + own.max(0)) / 2
        return out.set_points(self._curves([r + moved for r in rings if len(r) > 2], True))

    true_size.plain_read = True

    def _base_box(self, which: str):
        """Of its main land and what lies about it, not of islands far away."""
        key = tuple(self._on._shared.last.values())
        if self.__dict__.get("_boxed_at", (None,))[0] != key:
            x, y = self._on._places_at(looking.places_of(self.lands, [self.code]))
            lo, hi = np.array([x.min(), y.min(), 0.0]), np.array([x.max(), y.max(), 0.0])
            edge = np.array([*self._on._frame, 0.0]) / 2
            if (np.minimum(hi, edge) >= np.maximum(lo, -edge)).all():  # what a viewer has of it
                lo, hi = np.maximum(lo, -edge), np.minimum(hi, edge)
            self._boxed_at = key, (lo.tolist(), hi.tolist())
        return self._boxed_at[1]


def _in_order(rings: list[np.ndarray]) -> list[np.ndarray]:
    """Rings as other shapes have theirs, so that a land becomes one of them without turning inside out: the largest first and
    anticlockwise, each from its rightmost point."""
    def area(p):
        return float(np.dot(p[:, 0], np.roll(p[:, 1], -1)) - np.dot(p[:, 1], np.roll(p[:, 0], -1)))

    rings = sorted(rings, key=lambda p: -abs(area(p)))
    if rings and area(rings[0]) < 0:
        rings = [p[::-1] for p in rings]
    out = []
    for p in rings:
        x, y = (p - (p.min(0) + p.max(0)) / 2).T
        out.append(np.roll(p, -int(np.argmax(np.where(x > 0, x - 2 * np.abs(y), -np.inf))), axis=0))
    return out


def _joined(parts: list[Lines]) -> Lines:
    parts = [p for p in parts if len(p)]
    if not parts:
        return Lines(np.zeros((0, 2)), np.zeros(0), np.zeros((0, 2)), np.zeros(1, np.int64), True, np.zeros(0, bool))
    counts = np.concatenate([p.count for p in parts])
    return Lines(np.concatenate([p.at for p in parts]), np.concatenate([p.detail for p in parts]),
                 np.concatenate([p.whence for p in parts]), np.r_[0, np.cumsum(counts)], parts[0].closed,
                 np.concatenate([p.turns if p.turns is not None else np.zeros(len(p), bool) for p in parts]))


class Landed:
    """What a map and lands laid over it have in common: lands by name, each a drawing of its own once it is asked for."""

    atlas: Areas                  # whose borders they are
    region: list[str] | None      # the lands that are drawn; None for all
    _of: dict[str, Country]       # those that were asked for
    countries: VGroup             # the same, as they are drawn
    _data: Data                   # the numbers that they are coloured by

    def _new(self, code: str) -> Country:
        raise NotImplementedError

    def _unpainted(self, land) -> None:
        """Takes from a land the colour that a number gave it."""
        raise NotImplementedError

    def _known(self, name: str) -> list[str] | None:
        """The lands that a name stands for; None for one that is unknown."""
        if code := self.atlas.find(name):
            if code not in self.atlas.codes:
                by = getattr(self.atlas, "by", "")
                raise ValueError(f"{name!r} has no land of its own in these borders" + (f" (borders_by={by!r})" if by else ""))
            return [code]
        codes = self.atlas.group(name)
        return None if codes is None else [c for c in codes if c in self.atlas.codes]

    def _codes(self, name) -> list[str]:
        """The lands that a name, or several, stands for."""
        if isinstance(name, Country):
            if name.lands is not self.atlas:
                raise ValueError(f"{name!r} is a land of other borders than these")
            return [name.code]
        if isinstance(name, (list, tuple, set, frozenset)):
            return [c for n in name for c in self._codes(n)]
        if not isinstance(name, str):
            raise TypeError(f"a land is given by its name, not {name!r}")
        if (codes := self._known(name)) is not None:
            return codes
        like = self.atlas.near(name)
        raise ValueError(f"no land named {name!r} is known" + (f"; did you mean {' or '.join(map(repr, like))}?" if like else ""))

    def _drawn(self) -> list[str]:
        return self.atlas.codes if self.region is None else self.region

    def _land(self, code: str) -> Country:
        here = self._of.get(code)
        if here is None:
            if self.region is not None and code not in self.region:
                raise ValueError(f"{self.atlas.name(code)!r} is not in this map's region")
            here = self._of[code] = self._new(code)
            with settling():
                self.countries.add(here)
        return here

    def __getitem__(self, name):
        if isinstance(name, (int, slice)):
            return super().__getitem__(name)
        codes = self._codes(name)
        return self._land(codes[0]) if len(codes) == 1 and not isinstance(name, (list, tuple)) else VGroup(*map(self._land, codes))

    @property
    def land(self) -> VGroup:
        """Every land of it."""
        return VGroup(*map(self._land, self._drawn()))

    def others(self, *lands) -> VGroup:
        """Every land but these."""
        but = {c for one in lands for c in ([h.code for h in one.get_family() if isinstance(h, Country)] if isinstance(one, Mobject) else self._codes(one))}
        return VGroup(*(self._land(c) for c in self._drawn() if c not in but))

    def _colour(self) -> None:
        """Paints every land by its number; one that has none any more is as it was."""
        real = self._real if is_view(self) else self
        colors = real._data.colors(real._codes)
        for code, c in {**dict.fromkeys(real._data.painted - colors.keys()), **colors}.items():
            if code in real._drawn():
                land = real._land(code)
                land = self._vs.view(land) if is_view(self) else land
                land.set_fill(c) if c is not None else real._unpainted(land)
        real._data.painted = set(colors)


class LaidLands(Landed, Layer):
    """Lands of an author's own over those of a map, `parts = world.lay(P.Lands(...))`: `parts["경기도"]` is one of them, a drawing, which shows no colour
    until it is given one; `parts.borders` are the lines between them and `parts.coast` those where they end; `parts.set(color_by={...})`, also in
    motion, colours them by a number each. All of it comes and goes as one, `P.FadeIn(parts)`."""

    def __init__(self, on, lands: Areas, *, line, **layer):
        super().__init__(**layer)
        self.on, self.atlas, self.region, self._of, self._data = on, lands, None, {}, Data()
        self._line = line
        self.countries = VGroup()
        self.borders, self.coast = (MapPath(what, on, lambda which=which: lands.lines(which), stroke_color=line, stroke_width=1.0, fill_opacity=0)
                                    for what, which in (("the borders", "borders"), ("the coast", "coast")))
        self._filling = True
        self.add(self.countries, self.borders, self.coast)
        self.node.label = "lands"

    def _new(self, code: str) -> Country:
        land = Country(self.on, self.atlas, code, fill_color=self._line, fill_opacity=0, stroke_width=0, stroke_opacity=0)
        land._bare = True
        return land

    def _unpainted(self, land) -> None:
        land.set_fill(opacity=0)

    def set(self, **said):
        if at_line.plays(self, lambda: self.animate(run_time=0).set(**said)):
            return self
        if self._data.take(said):
            self._colour()
        return super().set(**said) if said else self


__all__ = ["Country", "LaidLands", "Landed", "MapPath"]
