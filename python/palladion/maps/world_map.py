"""`WorldMap` and `Globe`: the Earth as a drawing. A map is a layer whose parts are outlines that go through one formula
(`projection`) of a few trackers (`WorldMap.state`): what it looks at, how near, how it leans, and how much of each flat map
there is in it. Its data come in when the scene is handed over, as fine as the closest view of the film asks."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import MappedPath, Tracker
from palladion.expr import Expr
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Mobject, VGroup, VMobject, at_line
from palladion.mobject.handle import is_view, settling
from palladion.mobject.layer import Layer
from palladion.mobject.values import fold
from palladion.plot.functions import ParametricFunction
from palladion.plot.regions import at_base
from palladion.mobject.tracker import ValueTracker
from palladion.paint import RadialGradient
from palladion.theme.constants import UL
from palladion.theme.colors import Color, color
from palladion.theme.default import current_theme
from palladion.theme.palettes import DEFAULT_PALETTE

from . import atlas as at
from . import looking, marks, outline
from . import projection as pr
from .atlas import Lines
from .ground import GroundField, GroundPicture, _Relief, ground_of
from .coloring import Data
from .looking import Aim, share
from .marks import MapLabel, MapPin, MapPoint, Way

#: What a map is painted with where nothing else is said, on a dark ground and on a light one: quiet, so that what the voice
#: speaks of is what a viewer sees first.
DARK = {"land": "#3b4d63", "water": "#0f1c2e", "line": "#7f95ae"}
LIGHT = {"land": "#f4f0e6", "water": "#cfdde6", "line": "#bdb6a6"}

#: The borders of a map that says nothing of them: South Korea's view, which goes with most states' about every land that is disputed.
BORDERS_BY = "KO"

_SAID = ("projection", "look_at", "zoom", "tilt", "roll", "turn", "middle", "radius")


#: How thick the air looks, in the frame's units.
AIR = .3


def _step(v, lo: float, hi: float):
    t = pr.held((v - lo) / (hi - lo), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def _air_out(v: dict):
    """The air round a whole globe goes on into what lies about the room."""
    return AIR * (1 - _step(v["size"] / v["whole"], 1.0, 1.25))


class Place:
    """A place on the Earth: a town by its name in any of 26 languages, `P.Place("Seoul")`, `P.Place("Birmingham, United States")`, or
    `P.Place(lat=34.05, lon=-118.24)` in degrees."""

    def __init__(self, name: str | None = None, *, lat: float | None = None, lon: float | None = None):
        if (name is None) == (lat is None and lon is None) or (lat is None) != (lon is None):
            raise ValueError("P.Place takes a town's name, or lat= and lon= in degrees")
        self.row = None
        if name is not None:
            row = at.town(name)
            if row is None:
                like = at.towns_like(name)
                raise ValueError(f"P.Place({name!r}): no town of that name is known"
                                 + (f"; did you mean {' or '.join(map(repr, like))}?" if like else ".")
                                 + " Give any other place as P.Place(lat=..., lon=...)")
            self.row, lon, lat = row, row[2], row[3]
        if not -90 <= lat <= 90:
            raise ValueError(f"P.Place(lat={lat}): a latitude is between -90 and 90 degrees")
        self.name, self.lat, self.lon = name, float(lat), float(lon)

    @property
    def radians(self) -> tuple[float, float]:
        return math.radians(self.lon), math.radians(self.lat)

    def __repr__(self) -> str:
        return f"P.Place({self.name!r})" if self.name is not None else f"P.Place(lat={self.lat:g}, lon={self.lon:g})"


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

    def __init__(self, on, code: str, **style):
        about = at.text()["countries"][code]
        super().__init__(about["name"], on, lambda: on.atlas.rings(code), **style)
        self.code, self.about = code, about
        self.node.label = about["name"]

    def set_fill(self, color=None, opacity=None, *a, **kw):
        """As any shape's. On a map with a `ground`, a land shows none of its own until it is given one, and the ground through it."""
        if opacity is None and color is not None and self._on._grounds:
            opacity = .6
        return super().set_fill(color, opacity, *a, **kw)

    def set_stroke(self, color=None, width=None, opacity=None, *a, **kw):
        """As any shape's: a land has no line of its own until it is given a width, which is then there to see."""
        if opacity is None and width is not None:
            had = (self._real if is_view(self) else self).get_stroke_opacity()  # as the script has come to it
            if isinstance(had, (int, float)) and had == 0:
                opacity = 1
        return super().set_stroke(color, width, opacity, *a, **kw)

    def true_size(self) -> VMobject:
        """A copy of it, `scene.add(piece := world["Greenland"].true_size())`, with the shape it has from above and the size it would have at the map's
        equator: what a flat map does to a land far from there is gone, so two lands can be laid side by side."""
        out, on = self.copy(), self._on
        middle = looking.places_of(on.atlas, [self.code])
        up = at.ball(middle).sum(0)
        lon, lat = math.atan2(up[1], up[0]), math.atan2(up[2], math.hypot(up[0], up[1]))
        view = {n: x if isinstance(x, (int, float)) else 0.0 for n, x in on._shared.last.items()}
        size = view["size"] * looking.at_equator(view)
        lines = on.atlas.rings(self.code)

        def above(places):  # Lambert's: true to areas everywhere, and to shapes about its middle
            n = at.ball(places)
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
            x, y = self._on._places_at(looking.places_of(self._on.atlas, [self.code]))
            lo, hi = np.array([x.min(), y.min(), 0.0]), np.array([x.max(), y.max(), 0.0])
            edge = np.array([*self._on._frame, 0.0]) / 2
            if (np.minimum(hi, edge) >= np.maximum(lo, -edge)).all():  # what a viewer has of it
                lo, hi = np.maximum(lo, -edge), np.minimum(hi, edge)
            self._boxed_at = key, (lo.tolist(), hi.tolist())
        return self._boxed_at[1]


class Route(MapPath):
    """A way over the Earth along great circles: `earth.route("Seoul", "Paris", height=.1)`. `Create` draws it from its first place to its last,
    at one speed over the ground, `MoveAlongPath` moves something along it, `route.tip` is the drawn end."""

    def __init__(self, on, way: Way, **style):
        super().__init__("a route", None, None, **(dict(stroke_width=3, fill_opacity=0, stroke_color="#ffb545", cap_style="round") | style))
        self.way, self.on = way, on
        self.drawn = ValueTracker(0), ValueTracker(1)
        self._stands = self._still

    _CLOSED = False

    def _still(self) -> list[np.ndarray]:
        """What of it can be seen as it stands: its pieces between horizons and the map's edges."""
        view, x0, y0 = self.on._still()
        rows = self.way.rows(bool(view.shares)).T.astype(float)
        x, y, wide = marks.route_formula(view, self.way, 0.0, 1.0, lambda x, y: (x + x0, y + y0), _moved(self.on._inside(True), x0, y0))(*rows)
        cuts = np.flatnonzero(np.diff((wide > 0).astype(int)) | (np.diff(rows[1]) != 0)) + 1
        return [np.c_[a, b] for a, b, w in zip(np.split(x, cuts), np.split(y, cuts), np.split(wide, cuts)) if w[0] > 0 and len(a) > 1]

    def _reveal(self, start, end) -> list:
        from palladion.timeline.animation import Change

        return [Change(t.node, "value", lambda p, cur, f=f: (X.minimum(X.maximum(X.lift(f(p)), 0.0), 1.0), 0.0))
                for t, f in zip(self.drawn, (start, end)) if f is not None]

    def point_from_proportion(self, alpha) -> MapPoint:
        """Where a share of the way is, at each moment."""
        return self.on._mark(lambda t=alpha: self.way.at(t))

    def _point_along(self, alpha) -> tuple:
        """The same for a share that an animation counts, which is nobody else's to read."""
        view, x0, y0 = self.on._ready()
        x, y, _ = marks.on_map(view, *self.way.at(X.lift(alpha)))
        return self.on._placed(x + x0, y + y0)

    def _hand_over(self) -> None:
        super()._hand_over()
        now = self.on._ready()
        rows = self.way.rows(bool(now[0].shares))
        self._take(marks.route_verbs(rows), rows, (marks.route_formula(now[0], self.way, *(t.value for t in self.drawn), lambda x, y: self.on._placed(x + now[1], y + now[2])[:2],
                                                                       _moved(self.on._inside(), *now[1:])),))

    @property
    def tip(self) -> MapPoint:
        """The end of what is drawn of it, at each moment."""
        return self.point_from_proportion(X.maximum(self.drawn[0].value, self.drawn[1].value))


def _moved(inside, x0, y0):
    return None if inside is None else lambda x, y: inside(x + x0, y + y0)


class Dots(MapPath):
    """Many places of a map, a dot each, in one drawing: `earth.dots(lat=, lon=, radius=)`. Where `times` says when each comes, `dots.time`
    is the moment that is shown, a tracker in their own unit. `Create` goes through it from the first to the last."""

    def __init__(self, on, spots: np.ndarray, radius: np.ndarray, times: np.ndarray, grow: float, **style):
        super().__init__("dots", None, None, **(dict(fill_color="#ff6b3d", fill_opacity=.75, stroke_width=0) | style))
        self.on, self.spots, self.radii, self.times, self.grow = on, spots, radius, times, grow
        self.first, self.last = float(times.min()), float(times.max())
        #: Which moment is shown: those dots are there whose time has come, each grown when it has.
        self.time = ValueTracker(self.last)
        self._begun = ValueTracker(1)  # `Create`'s opening, in which the dots of the first moment grow
        self._stands = self._still

    def _still(self) -> list[np.ndarray]:
        view, x0, y0 = self.on._still()
        x, y, r = marks.dot_formula(view, self._shown(), 1.0, self.grow, self.first, _moved(self.on._inside(True), x0, y0))(*self.spots.T, self.radii, self.times)
        t = np.arange(24) * (math.pi / 12)
        return [np.c_[a + x0 + c * np.cos(t), b + y0 + c * np.sin(t)] for a, b, c in zip(x, y, r) if c > 0]

    def _shown(self) -> float:
        """Which moment this line of the script has come to; where only the build knows, the last."""
        from palladion.timeline.script_state import _ValueUnknown

        now, state = self.time.value, at_line.script()
        try:
            return float(at_base(now, "") if state is None else at_base(now, "", state._left_at, state._when))
        except (_ValueUnknown, DiagnosticError, NotImplementedError, ValueError):
            return self.last

    def _reveal(self, start, end) -> list:
        from palladion.timeline.animation import Change

        if end is None:
            return []
        def shown(p):
            return X.minimum(X.maximum(X.lift(end(p)), 0.0), 1.0)

        return [Change(self.time.node, "value", lambda p, cur: (self.first + (self.last - self.first) * shown(p), 0.0)),
                Change(self._begun.node, "value", lambda p, cur: (X.minimum(20 * shown(p), 1.0), 0.0))]

    def _hand_over(self) -> None:
        super()._hand_over()
        view, x0, y0 = self.on._ready()
        verbs, rows = marks.dot_rows(self.spots, self.radii, self.times)
        dot = marks.dot_formula(view, self.time.value, self._begun.value, self.grow, self.first, _moved(self.on._inside(), x0, y0))

        def place(lon, lat, radius, time, dx, dy):
            x, y, r = dot(lon, lat, radius, time)
            return self.on._placed(x + x0 + r * dx, y + y0 + r * dy)[:2]

        self._take(verbs, rows, (place,))


class _Shared:
    """What a map and the views of it have in common."""

    def __init__(self):
        self.map: WorldMap | None = None  # itself, for a stand-in of it that answers a read after a play
        self.marks: list[tuple] = []     # what stands on the map: two trackers and the place they are of
        self.flats: set[str] = set()     # every flat map it is ever seen as
        self.views: list[dict] = []      # the views it is ever seen in, and some on the way between them
        self.last: dict = {}             # the numbers of the latest
        self.now: tuple | None = None    # the numbers every outline reads, once the scene is handed over


class WorldMap(Layer):
    """The Earth as a flat map, in a projection of your choice, or as a globe.

        world = P.WorldMap("equal earth", within=page.area("map"))
        scene.play(world["Korea"].animate.set_fill(P.RED))
        scene.play(world.animate.set(look_at="Korea", zoom=1), run_time=4)

    `projection`: "globe", "equal earth", "natural earth", "winkel tripel", "mollweide", "mercator" or "equirectangular".
    `look_at`: a country, a group of them ("Asia", "European Union"), a `P.Place`, a list of these, or "world"; `zoom` 1 fills
    the room with that. `tilt` leans the view back, `roll` turns it, `turn` turns the Earth about its axis (radians, eastwards).
    `middle` is the longitude in the middle of a flat map, in degrees, or what stands there; left out, 0, or the middle of the
    region. `region`: the lands that are drawn; left out, all. `borders_by`: in whose eyes borders are drawn ("France"), or "control", by who holds what;
    left out, as most states recognise them. Disputed ones are dashed (`disputed`). All of the view is given
    later by `set`, still or in motion: `world.animate.set(projection="globe")`."""

    def __init__(self, projection: str = "equal earth", *, look_at=None, zoom: float | None = None, tilt: float = 0, roll: float = 0,
                 turn=0, middle=None, radius: float | None = None, within=None, region=None, borders_by: str | None = None, color_by=None,
                 palette=DEFAULT_PALETTE, color_range=None, land=None, water=None, line=None, lakes: bool = True, graticule: bool = False,
                 rivers: bool = False, relief=False, ground=None, language: str = "en", key: str | None = None, **layer):
        by = BORDERS_BY if borders_by is None else "" if borders_by == "control" else borders_by
        if by and by not in at.text()["views"]:
            code = at.country(by)
            by = (at.text()["countries"][code]["iso"] or [""])[0] if code else by
            by = {"KR": "KO"}.get(by, by)
            if by not in at.text()["views"]:
                raise ValueError(f"borders_by={borders_by!r}: Natural Earth knows how borders are seen by {', '.join(at.text()['views'])}, and by who holds them, 'control'")
        self.atlas = at.atlas(by)
        self.region = None if region is None else self._codes(region)
        self.language = language if at.tongue(language) >= 0 else "en"
        theme = current_theme()
        tones = DARK if sum(theme.background.to_rgb()) < 1.5 else LIGHT
        self._dark = tones is DARK
        self._colors = {"land": land or tones["land"], "water": water or tones["water"], "line": line or tones["line"]}
        super().__init__(key=key, **layer)
        self.node.type_name = "WorldMap"
        self._shared = _Shared()
        self._shared.map = self
        self.said = dict(projection=pr.known(projection), look_at=look_at if look_at is not None or region is None else region,
                         zoom=zoom if zoom is not None or region is None else 1.0, tilt=tilt, roll=roll, turn=turn, middle=middle, radius=radius,
                         room=None if within is None else (within.x0, within.y0, within.x1, within.y1))
        self._frame = (theme.frame_width, theme.frame_height)
        numbers = self._numbers(self.said)
        self._shared.views.append(numbers)
        self._shared.last = numbers
        self.state = {n: ValueTracker(v) for n, v in numbers.items()}
        c = self._colors
        quiet = dict(stroke_width=0, stroke_opacity=0)
        lit = self._lit()
        only = self.region and frozenset(self.region)
        lines = lambda name: lambda: self.atlas.lines(name, only)  # noqa: E731
        self._air = MapPath("the air", fill_color=lit["air"], fill_opacity=1, **quiet)
        self._shade = MapPath("the light", fill_color=lit["shade"], fill_opacity=1, blend="multiply", **quiet)
        self._rim = MapPath("the air's edge", fill_color=lit["rim"], fill_opacity=1, blend="screen", **quiet)
        self.sea = self._whole_earth("the sea", fill_color=c["water"], fill_opacity=0 if region is not None else 1, **quiet)
        self._rest = MapPath("the land", self, self._others, fill_color=c["land"], fill_opacity=1, **quiet)
        self.countries = VGroup()
        self._grounds: list[MapPath] = []
        self._emptied: MapPath | None = None  # under the first ground, the lands that were asked for before it
        self._before: tuple = ()
        self._mountains = None
        self.lakes = MapPath("the lakes", self, lambda: at.water("lake", by, only), fill_color=c["water"], fill_opacity=1, **quiet)
        self.borders = MapPath("the borders", self, lines("borders"), stroke_color=c["line"], stroke_width=1.0, fill_opacity=0)
        self.disputed = MapPath("the disputed borders", self, lines("disputed"), stroke_color=c["line"], stroke_width=1.2, fill_opacity=0)
        self._of: dict[str, Country] = {}
        self._room_clip: MapPath | None = None  # what keeps it in its room, unless its author cuts it otherwise
        self._filling = True  # its parts are in its own coordinates, wherever it is
        self._keep_in_room()
        # What lies beyond the horizon goes out over the edge of the disc, and is cut there.
        self._earth = Layer(self.sea, self._rest, self.countries, *([self.lakes] if lakes and ground is None else []), self.borders, self.disputed,
                            *([self._shade, self._rim] if region is None else []))
        self._edge = MapPath("the edge of the Earth", fill_color="#ffffff", fill_opacity=1, **quiet)
        self._earth.set_clip(self._edge)
        self._earth._filling = True
        self.add(self._air, self._earth)
        self._data = Data()
        if graticule:
            self.graticule  # noqa: B018
        if rivers:
            self.rivers  # noqa: B018
        if ground is not None:
            self.lay(ground)
        if relief is not False and relief is not None:
            self._mountains = _Relief(None if relief is True else relief)
            self.relief  # noqa: B018
        if color_by is not None:
            self.set(color_by=color_by, palette=palette, color_range=color_range)
        else:
            self._data.palette, self._data.range = palette, color_range

    def _lit(self) -> dict:
        """The light on a globe and the air round it: gradients over its disc, that go as the ball opens into a flat map, and the
        light also as one comes near, where a small part of the ball is lit evenly."""
        v = {n: t.node.read("value", 0) for n, t in self.state.items()}
        k = 1.0
        for n in pr.FLAT_MAPS:
            k = k - v[share(n)]
        r = v["size"] / pr.most(k, .01)
        round_ = ValueTracker(_step(k, .72, .98))
        near = ValueTracker(round_.value * (1 - _step(r, 5.0, 16.0)))
        size = ValueTracker(r)
        edge = ValueTracker(round_.value * (1 - _step(r, 14.0, 34.0)))
        self._light = [round_, near, size, edge]
        b, n, r = round_.value, near.value, size.value
        over = 1 + AIR / r  # how much larger than the ball the air is, seen from here
        inside = .34 / (r + .34)
        # Where the ball has opened one sees into it.
        deep, within = Color(tuple(.45 * c for c in color(self._colors["water"]).to_rgb())), 0 if self.region is not None else b
        falls = [(0, "#ffffff"), (.38, "#f3f5f8"), (.62, "#cfd6e0"), (.80, "#97a4b8"), (.92, "#5f6f88"), (1, "#3a4861")]
        thin = 1.0
        if not self._dark:  # on paper: a drawn ball, not a lit one
            falls, thin = [(0, "#ffffff"), (.5, "#fbfbfc"), (.72, "#eef1f4"), (.9, "#d3dbe4"), (1, "#b4c1cf")], .4
        return dict(
            shade=RadialGradient({at_: (c, n) for at_, c in falls}, focus=.62 * UL, mix="linear"),
            air=RadialGradient({0: (deep, within), 1 / over - .002: (deep, within), 1 / over: ("#7db6f5", .42 * thin * b), .6 / over + .4: ("#5a97e0", .13 * thin * b), 1: ("#4a86d8", 0)}),
            rim=RadialGradient({0: ("#8cc4ff", 0), 1 - inside: ("#8cc4ff", 0), 1: ("#9ccfff", .3 * edge.value)}, center=(.03, -.03)))

    # -- its lands ------------------------------------------------------------------------------------------------------
    def _whole_earth(self, what: str, **style) -> MapPath:
        """A part that covers all of the Earth."""
        part = MapPath(what, **style)
        part._stands = self._sea_stands
        return part

    def _sea_stands(self) -> list[np.ndarray]:
        v, x0, y0 = self._still()
        flat = bool(v.shares)
        x, y = outline.sea_formula(v, flat)(*outline.sea_rows(flat).T.astype(float))
        starts = outline.sea_starts(flat)
        rings = [np.c_[x[a:b] + x0, y[a:b] + y0] for a, b in zip(starts, starts[1:])]
        return [p for p in rings if np.ptp(p, axis=0).max() > 1e-6]

    def _codes(self, name) -> list[str]:
        """The countries that a name, or several, stands for."""
        if isinstance(name, Country):
            return [name.code]
        if isinstance(name, (list, tuple, set, frozenset)):
            return [c for n in name for c in self._codes(n)]
        if not isinstance(name, str):
            raise TypeError(f"a land is given by its name, not {name!r}")
        if code := at.country(name):
            if code not in self.atlas.codes:
                raise ValueError(f"{name!r} has no land of its own in these borders" + (f" (borders_by={self.atlas.by!r})" if self.atlas.by else ""))
            return [code]
        if codes := at.group(name):
            return [c for c in codes if c in self.atlas.codes]
        like = at.near(name)
        raise ValueError(f"no land named {name!r} is known" + (f"; did you mean {' or '.join(map(repr, like))}?" if like else ""))

    def _others(self) -> Lines:
        """The outlines of every land that nobody has asked for; with a ground, those too that were asked for after it."""
        rest = [c for c in self._drawn() if c not in (self._before if self._grounds else self._of)]
        if self.region is None:
            rest += [c for c in self.atlas._mine if c not in self.atlas.codes]
        return _joined([self.atlas.rings(c) for c in rest])

    def _drawn(self) -> list[str]:
        return self.atlas.codes if self.region is None else self.region

    def _land(self, code: str) -> Country:
        here = self._of.get(code)
        if here is None:
            if self.region is not None and code not in self.region:
                raise ValueError(f"{at.text()['countries'][code]['name']!r} is not in this map's region")
            here = self._of[code] = Country(self, code, fill_color=self._colors["land"], fill_opacity=0 if self._grounds else 1, stroke_width=0, stroke_opacity=0)
            with settling():
                self.countries.add(here)
        return here

    def __getitem__(self, name):
        if isinstance(name, (int, slice)):
            return super().__getitem__(name)
        codes = self._codes(name)
        return self._land(codes[0]) if len(codes) == 1 and not isinstance(name, (list, tuple)) else VGroup(*map(self._land, codes))

    def _part(self, name: str, make, before) -> MapPath:
        """A part that a map has once it is asked for."""
        here = self.__dict__.get(name)
        if here is None:
            here = self.__dict__[name] = make()
            self._put_in(here, before)
        return here

    def _put_in(self, part: MapPath, before) -> None:
        """Makes `part` one of the map's, under `before`: from the first frame, or, after a play, from this line on."""
        script = at_line.script()
        late = script is not None and script.holds(self) is not None
        with settling():
            self._earth.insert(self._earth._submobjects.index(before), part)
            if late:
                part.node.visible, part.node.waits, part._visible = 0.0, True, False
        if late:
            comes = part.animate(run_time=0)
            comes.visible = True
            script._scene()._at_line(comes)

    @property
    def coast(self) -> MapPath:
        """The line between land and sea, which a map draws once it is asked for: `world.coast.set_stroke(P.WHITE, 1)`."""
        return self._part("_coast", lambda: MapPath("the coast", self, lambda: self.atlas.lines("coast", self.region and frozenset(self.region)), stroke_color=self._colors["line"],
                                                    stroke_width=1.0, fill_opacity=0), self.borders)

    @property
    def rivers(self) -> MapPath:
        """The large rivers, once asked for."""
        return self._part("_rivers", lambda: MapPath("the rivers", self, lambda: at.water("river", self.atlas.by, self.region and frozenset(self.region)), stroke_color=self._colors["water"],
                                                     stroke_width=1.2, fill_opacity=0), self.borders)

    def lay(self, ground) -> MapPath:
        """Lays a picture of the Earth (its file, an array, `P.GroundPicture`) or numbers in colours (`P.GroundField`) under the borders and
        names and over the land, and gives it as a part of the map, which comes and goes as any: `heat = world.lay(field)`,
        `scene.play(FadeIn(heat))`. A country that has a colour of its own stays over it."""
        said = ground_of(ground)
        part = self._whole_earth("the ground", fill_color=said.paint(self), fill_opacity=1, stroke_width=0, stroke_opacity=0)
        part._said = said
        if not self._grounds:  # a land is under the ground from here on, and its own drawing empty until it has a colour
            self._before = tuple(self._of)
            self._emptied = MapPath("the land", self, lambda: _joined([self.atlas.rings(c) for c in self._before]), fill_color=self._colors["land"],
                                    fill_opacity=1, stroke_width=0, stroke_opacity=0)
            self._put_in(self._emptied, self.countries)
            for land in self._of.values():
                if land.get_fill_color() == color(self._colors["land"]):
                    if not at_line.plays(land, lambda land=land: land.animate(run_time=0).set_fill(opacity=0)):
                        land.set_fill(opacity=0)
        self._grounds.append(part)
        self._put_in(part, self.countries)
        return part

    lay.plain_read = True  # it acts at its line by itself

    @property
    def ground(self) -> MapPath | None:
        """What was laid under its borders last."""
        return self._grounds[-1] if self._grounds else None

    @property
    def relief(self) -> MapPath:
        """The light and the shade of mountains, once asked for, over the colours of the land: `world.relief`, or `relief=True`. A picture of
        your own in grey, finer for a part of the Earth, is `relief=P.GroundPicture("alps.png", box=(5, 43, 17, 49))`."""
        if self._mountains is None:
            self._mountains = _Relief()
        return self._part("_relief", lambda: self._whole_earth("the relief", fill_color=self._mountains.paint(self), fill_opacity=1, stroke_width=0, stroke_opacity=0),
                          self.lakes if self.lakes in self._earth._submobjects else self.borders)

    @property
    def graticule(self) -> MapPath:
        """The lines of the Earth's own net, every 15 degrees, once asked for: over the sea and under the land."""
        return self._part("_graticule", lambda: MapPath("the graticule", self, at.net, stroke_color=self._colors["line"], stroke_width=.8,
                                                        stroke_opacity=.35, fill_opacity=0), self._rest)

    @property
    def land(self) -> VGroup:
        """Every country of the map."""
        return VGroup(*map(self._land, self._drawn()))

    def others(self, *lands) -> VGroup:
        """Every country but these."""
        but = {c for one in lands for c in ([h.code for h in one.get_family() if isinstance(h, Country)] if isinstance(one, Mobject) else self._codes(one))}
        return VGroup(*(self._land(c) for c in self._drawn() if c not in but))

    # -- its view -------------------------------------------------------------------------------------------------------
    def _places(self, look):
        if look is None or isinstance(look, str) and look.lower() in ("world", "세계", "all"):
            return None
        if isinstance(look, Route):
            return np.stack(look.way.at(np.linspace(0, 1, 65))[:2], axis=1)
        if isinstance(look, Place):
            return looking.round_place(*look.radians)
        if isinstance(look, (list, tuple)):
            if not look:
                raise ValueError("look_at=[] names nothing to look at: \"world\" is all of it")
            each = [self._places(o) if isinstance(o, str) or not isinstance(o, Place) else np.array([o.radians]) for o in look]
            if any(p is None for p in each):
                raise ValueError(f"look_at={look!r}: the world is looked at alone, not beside other places")
            return np.concatenate(each)
        if isinstance(look, str) and not at.country(look) and at.group(look):
            name = next((k for k in looking.FRAMES if at.group(k) == at.group(look)), None)
            return looking.places_of(self.atlas, self._codes(look), name)
        if isinstance(look, str) and not at.country(look) and at.town(look):
            return looking.round_place(*Place(look).radians)
        return looking.places_of(self.atlas, self._codes(look))

    def _numbers(self, said: dict) -> dict:
        middle = 0 if said["middle"] is None and self.region is None else self.region if said["middle"] is None else said["middle"]
        if not isinstance(middle, (int, float)):
            here = self._places(middle)
            c = at.ball(here).sum(0)
            middle = math.degrees(math.atan2(c[1], c[0]))
        aim = Aim(said["projection"], self._places(said["look_at"]), said["zoom"], said["tilt"], said["roll"], said["turn"],
                  math.radians(middle), said["radius"], said["room"], self._frame, said.get("_size"))
        out = looking.numbers(aim)
        if aim.flat:
            self._shared.flats.add(aim.projection)
        return out

    def set(self, **said):
        """Gives the map another view, at once or in motion. `along=route`: in motion it goes along the route from its first place to its
        last, as near as it is or going to `zoom`; in a play with `P.Create(route)` it stays on the end of the line."""
        if at_line.plays(self, lambda: self.animate(run_time=0).set(**said)):
            return self
        if self._data.take(said):
            self._colour()
        if not said:
            return self
        if "within" in said:
            area = said.pop("within")
            said["room"] = None if area is None else (area.x0, area.y0, area.x1, area.y1)
        way = said.pop("along", None)
        unknown = [k for k in said if k not in _SAID and k != "room"]
        if unknown:
            raise TypeError(f"WorldMap.set({unknown[0]}=...): it takes {', '.join((*_SAID, 'along', 'within', 'color_by', 'palette', 'color_range'))}")
        if way is not None:
            if not isinstance(way, Route):
                raise TypeError(f"along={way!r}: the view goes along a route of the map, `way = earth.route(...)`")
            if "look_at" in said or said.get("projection", self.said["projection"]) != self.said["projection"]:
                raise ValueError("a view goes along a route in a play of its own: another `look_at=` or `projection=` comes before it or after")
            lon, lat = map(float, way.way.at(1.0)[:2])
            said["look_at"] = Place(lat=math.degrees(lat), lon=math.degrees(pr.turned(lon)))
            said["_size"] = None if "zoom" in said else self._shared.last["size"]
        elif {"look_at", "zoom", "projection", "room"} & said.keys():
            said["_size"] = None
        if "projection" in said:
            said["projection"] = pr.known(said["projection"])
            if (said["projection"] != "globe" == self.said["projection"] and self.said["zoom"] is None and self._places(said.get("look_at")) is not None
                    and not {"zoom", "middle"} & said.keys()):
                said |= dict(middle=said["look_at"], look_at=None, zoom=None)  # a globe seen whole opens into the whole map, with that in its middle
            if "look_at" not in said and "zoom" not in said and said["projection"] != self.said["projection"]:
                said |= dict(zoom=None) if said["projection"] == "globe" else dict(look_at=None, zoom=None)
            if "zoom" in said and said["zoom"] is None:  # the whole again, and upright
                said = dict(tilt=0, roll=0) | said
        if "look_at" in said and "turn" not in said:
            said["turn"] = 0
        real = self._real if is_view(self) else self
        # What one `.animate` says in several words is one way, from where its first word found the map.
        began = (real.said["projection"], self._shared.last, way)
        if is_view(self):
            began = self.__dict__.setdefault("_began", began)
            if way is None and not {"look_at", "projection"} & said.keys():
                way = began[2]
            self._began = began = (*began[:2], way)
        before, first, _ = began
        real.said = self.said = {**real.said, **said}
        flats = set(self._shared.flats)
        to, known = self._numbers(self.said), self._shared
        if way is not None and is_view(self):
            self._holds(way, first, to)
        known.views += looking.sampled(first, to, before, self.said["projection"], self._frame, way and way.way) if is_view(self) else [to]
        known.last = to
        real._keep_in_room()
        if known.flats != flats:  # what stands on it is now also seen on this flat map
            real._set_marks(real._view(), real.state["x"].value, real.state["y"].value)
        if is_view(self):
            start = {n: t._real.node.read("value", 0, captured=True) for n, t in self.state.items()}
            along = looking.ways(start, to, before, self.said["projection"], self._frame, way and way.way)
            for n, t in self.state.items():
                t._set_tracked((fold(to[n]), 0.0))
                t.__dict__["_way_there"] = {"value": lambda r, f=along[n]: (X.lift(f(r)), 0.0)}
        else:
            for n, t in self.state.items():
                t.set_value(to[n])
        return self

    @staticmethod
    def _holds(way, start: dict, to: dict) -> None:
        """Refuses to follow a way over the edge of a flat map, where the view would go on at the other side of the sheet."""
        if not any(v[share(n)] for v in (start, to) for n in pr.FLAT_MAPS):
            return
        lon = way.way.at(np.linspace(0, 1, 129))[0] - start["cut"]
        lon = lon - lon[0] + pr.turned(float(lon[0]))
        if (np.abs(lon) > math.pi).any():
            raise ValueError("this route goes over the edge of the flat map, where a view can't follow it: put another meridian in the map's middle, "
                             "`P.WorldMap(..., middle=180)`, or follow it on a globe")

    def _keep_in_room(self) -> None:
        """A map that is larger than the room it was given shows only in it, from the first time it is."""
        w, h = self._frame
        if self._clip is None and self._room_clip is None and any((v["wide"] < w or v["high"] < h) and v["size"] > 1.01 * v["whole"] for v in self._shared.views):
            with settling():
                self._room_clip = MapPath("the room", fill_color="#ffffff", fill_opacity=1, stroke_width=0, stroke_opacity=0)
                self.set_clip(self._room_clip)

    def _inside(self, still: bool = False):
        """How far a point of the map's own coordinates is within the room that cuts the map, below 0 outside; None where none does.
        `still`: by the numbers at this line of the script."""
        if self._clip is None or self._clip is not self._room_clip:
            return None
        v = {n: self.state[n].value for n in ("x", "y", "wide", "high", "size", "whole")} if not still else self._shared.last
        out = _air_out(v)
        return lambda x, y: pr.least(v["wide"] / 2 + out - abs(x - v["x"]), v["high"] / 2 + out - abs(y - v["y"]))

    def _colour(self) -> None:
        """Paints every land by its number; one that has none any more is land again."""
        real = self._real if is_view(self) else self
        colors = real._data.colors(real._codes)
        for code, c in {**dict.fromkeys(real._data.painted - colors.keys()), **colors}.items():
            if code in real._drawn():
                land = real._land(code)
                land = self._vs.view(land) if is_view(self) else land
                land.set_fill(c) if c is not None else land.set_fill(self._colors["land"], 0 if real._grounds else 1)
        real._data.painted = set(colors)

    def _takes_room(self, area):
        return self.set(within=area)

    # -- what stands on it ----------------------------------------------------------------------------------------------
    def _spot(self, of) -> tuple[float, float]:
        """The longitude and the latitude (radians) of a place, or of where the name of a land stands."""
        if isinstance(of, Country):
            return tuple(np.radians(of.about["label"]))
        if isinstance(of, str) and not (at.country(of) or at.group(of)):
            of = Place(of)
        if isinstance(of, Place):
            return of.radians
        codes = self._codes(of)
        spots = at.ball(np.radians([at.text()["countries"][c]["label"] for c in codes])).sum(0) if len(codes) > 1 else None
        if spots is None:
            return tuple(np.radians(at.text()["countries"][codes[0]]["label"]))
        return math.atan2(spots[1], spots[0]), math.atan2(spots[2], math.hypot(spots[0], spots[1]))

    def _mark(self, spot) -> MapPoint:
        """A point of the scene that stays on a place of the map. `spot`: gives its longitude, latitude and height."""
        a, b = ValueTracker(0), ValueTracker(0)
        self._shared.marks.append((a, b, spot))
        self._set_mark(a, b, spot, self._view(), self.state["x"].value, self.state["y"].value)
        return MapPoint(self._placed(*(a.node.read("value", i) for i in (0, 1))), b.node.read("value", 0), stands=b.node.read("value", 1))

    def _placed(self, x, y) -> tuple:
        """A point of the map's own coordinates in the scene."""
        n = self.node
        return tuple(n.read_world(i) * x + n.read_world(4 + i) * y + n.read_world(12 + i) for i in range(3))

    def _set_mark(self, a, b, spot, view, x0, y0) -> None:
        x, y, here = marks.on_map(view, *spot())
        left, low, right, top = self._room()
        within = pr.least(pr.least(x - left, right - x), pr.least(y - low, top - y))
        if (inside := self._inside()) is not None:
            here = pr.least(here, inside(x + x0, y + y0))
        a.node.value = fold(x + x0), fold(y + y0)
        b.node.value = fold(pr.least(here, within)), fold(here)

    def _room(self) -> tuple:
        """How far the frame reaches from the map's middle to each side."""
        w, h = self._frame
        x, y = self.state["x"].value, self.state["y"].value
        return -w / 2 - x, -h / 2 - y, w / 2 - x, h / 2 - y

    def point_at(self, place) -> MapPoint:
        """Where a place is in the scene, while the map turns, travels and unrolls: a town ("Seoul"), a `P.Place`, or the
        middle of a land ("Brazil"): an end for a line or an arrow. A drawing put there stays in sight when the place goes behind the globe;
        `pin` and `dots` take it along. `.seen` is above 0 where the place can be seen, and a land's point has its `.room`."""
        spot = (*map(float, self._spot(place)), 0.0)
        here = self._mark(lambda: spot)
        if isinstance(place, Country) or isinstance(place, str) and (at.country(place) or at.group(place)):
            here.room = self.state["size"].value * max(self.atlas.reach(c) for c in self._codes(place))
        return here

    def route(self, *places, height: float = 0, **style) -> Route:
        """The shortest way between places, along a great circle, `height` radii of the Earth high in its middle."""
        if len(places) < 2:
            raise ValueError("a route goes from one place to another: earth.route(\"Seoul\", \"Paris\")")
        return Route(self, Way([self._spot(p) for p in places], float(height)), **style)

    def label(self, place, text: str | None = None, *, language: str | None = None, dot: bool | None = None, **style) -> MapLabel:
        """A name that stays on its place and goes out of sight with it: a land's stands in its middle, a town's beside a dot."""
        land = isinstance(place, Country) or isinstance(place, str) and (at.country(place) or at.group(place))
        if text is None:
            text = self._name(place, language or self.language)
        if not self._dark:
            style = dict(color="#2a2e35", shadow=marks.PAPER) | style
        return MapLabel(self.point_at(place), text, dot=not land if dot is None else dot, **style)

    def pin(self, place, thing: Mobject) -> MapPin:
        """Puts a drawing of your own on a place: `pin = earth.pin("Seoul", P.Star(outer_radius=.1))`. It stays upright and as large as it is, with its own
        origin (where a new shape has its middle) on the place, and goes behind the globe with it."""
        return MapPin(self.point_at(place), thing)

    def dots(self, places=None, *, lat=None, lon=None, radius=.04, times=None, grow: float | None = None, **style) -> Dots:
        """A dot on each of many places, thousands of them in one drawing: earthquakes, stations, towns by how many live there.

            quakes = earth.dots(lat=lats, lon=lons, radius=.02 * 1.6 ** (magnitudes - 4.5), times=years)
            scene.play(P.Create(quakes), run_time=8)                       # each when its time has come
            scene.play(quakes.time.animate.set_value(2011), run_time=3)    # or up to a moment

        `places` is a list of towns and `P.Place`s, or `lat=` and `lon=` are arrays in degrees. `radius`, one or one for each, in the
        scene's units whatever the view is. `times`: when each comes, in any unit; left out, one after another. `grow`: how
        long before that it begins to grow, in that unit; left out, a twentieth of all. A colour, `glow=` and the like count for all of them."""
        if (places is None) == (lat is None and lon is None) or (lat is None) != (lon is None):
            raise ValueError("earth.dots takes a list of places, or lat= and lon= as arrays in degrees")
        if places is not None:
            places = [places] if isinstance(places, (str, Place, Country)) else places
            spots = np.array([self._spot(p) for p in places], float).reshape(-1, 2)
        else:
            lat, lon = (np.asarray(v, float).ravel() for v in (lat, lon))
            if len(lat) != len(lon) or not (np.isfinite(lat).all() and np.isfinite(lon).all()) or (np.abs(lat) > 90).any():
                raise ValueError(f"earth.dots: lat= ({len(lat)}) and lon= ({len(lon)}) are as many finite numbers in degrees, a latitude between -90 and 90")
            spots = np.radians(np.c_[lon, lat])
        if not len(spots):
            raise ValueError("earth.dots: there is no place in it")

        def each(name, v):
            v = np.asarray(v, float)
            if v.ndim > 1 or v.ndim and len(v) != len(spots) or not np.isfinite(v).all():
                raise ValueError(f"earth.dots({name}=...): a number, or a finite one for each of the {len(spots)} places")
            return np.broadcast_to(v, len(spots)).astype(float)

        times = each("times", np.arange(len(spots)) if times is None else times)
        grow = float(np.ptp(times) / 20 or 1) if grow is None else float(grow)
        if not grow > 0:
            raise ValueError(f"earth.dots(grow={grow:g}): how long one takes to grow is above 0")
        return Dots(self, spots, each("radius", radius), times, grow, **style)

    def _name(self, place, language: str) -> str:
        """What a place is called in a language."""
        code = place.code if isinstance(place, Country) else at.country(place) if isinstance(place, str) else None
        if code:
            return at.called(code, language)
        row = place.row if isinstance(place, Place) else at.town(place) if isinstance(place, str) else None
        if row is None:
            if isinstance(place, str):
                return place
            raise ValueError(f"{place!r} has no name of its own: give earth.label(place, \"its name\")")
        return at.town_called(row, language)

    # -- as it stands at a line of the script ---------------------------------------------------------------------------
    def _still(self) -> tuple[pr.View, float, float]:
        """The view that the script has come to, in numbers, with the map's middle."""
        v = {n: x if isinstance(x, (int, float)) else 0.0 for n, x in self._shared.last.items()}
        w, h = self._frame
        shares = {n: v[share(n)] for n in sorted(self._shared.flats) if v[share(n)]}
        return pr.view(lon=v["lon"] - v["turn"], lat=v["lat"], size=v["size"], tilt=v["tilt"], roll=v["roll"], shares=shares, cut=v["cut"],
                       eye=looking.EYE, half=(w / 2, h / 2), error=looking.ERROR, ball=not shares)._replace(out=0), v["x"], v["y"]

    def _places_at(self, places: np.ndarray) -> tuple:
        v, x0, y0 = self._still()
        n = at.ball(places).T if not v.shares else pr.on_sheet(v, pr.turned(places[:, 0] - v.cut), places[:, 1])
        x, y, _ = pr.seen(v, n)
        return x + x0, y + y0

    def _stands(self, lines: Lines, finer: float) -> list[np.ndarray]:
        v, x0, y0 = self._still()
        v = v._replace(fine=v.fine / finer, near=v.near if finer == 1 else math.inf)
        if v.shares:
            data, starts = outline.sheet_rows(lines, looking.stretch(v.shares), [v.cut])
            place, keep = outline.sheet_formula(v)
        else:
            data, starts = outline.globe_rows(lines), lines.starts
            place, keep = outline.globe_formula(v)
        data = data.T.astype(float)
        there = keep(*data) > 0
        x, y, wide = place(*data)
        out = []
        for a, b in zip(starts, starts[1:]):
            k = there[a:b]
            if k.sum() > 2 - (not lines.closed) and wide[a:b][k].any():
                out.append(np.c_[x[a:b][k] + x0, y[a:b][k] + y0])
        return out

    def _base_box(self, which: str):
        """The room it fills: of a map that is larger than the frame, the frame's part."""
        if self.region is not None:
            boxes = [self._land(c)._base_box(which) for c in self.region]
            return np.min([b[0] for b in boxes], axis=0).tolist(), np.max([b[1] for b in boxes], axis=0).tolist()
        v, x0, y0 = self._still()
        if v.shares:
            edge = np.linspace(-math.pi / 2, math.pi / 2, 61)
            x, y, _ = pr.seen(v, pr.on_sheet(v, np.r_[np.full(61, -math.pi), np.full(61, math.pi)], np.r_[edge, edge]))
        else:
            x, y = outline.sea_formula(v, False)(outline.sea_rows(False)[:, 0].astype(float))
        w, h = self._frame
        return ([max(float(x.min()) + x0, -w / 2), max(float(y.min()) + y0, -h / 2), 0.0],
                [min(float(x.max()) + x0, w / 2), min(float(y.max()) + y0, h / 2), 0.0])

    def _room_box(self):
        return self._base_box("points")

    def _placed_local_groups(self, anchors: bool) -> list:
        """The room it fills, with the map where it was moved to."""
        return self._member_groups(self._earth, super()._placed_local_groups(anchors))

    def copy(self) -> Layer:
        """The map as it stands at this line, as drawings that are on no map any more. A second map is another `P.WorldMap`."""
        return self._frozen()

    copy.plain_read = True

    def _frozen(self) -> Layer:
        """A copy of it: the map as it stands, as drawings that are on no map any more. A second map is another `P.WorldMap`."""
        script, real = at_line.script(), self._shared.map

        def now(m):  # as the plays before this line leave it
            return script.state(m) if script is not None and script.holds(m) is not None else m

        out = Layer()
        out._filling = True
        for p in real._earth._submobjects:
            for m in [p] if isinstance(p, MapPath) else p:
                here = now(m)
                if not here._shape():  # the light on a globe, and what is wholly out of sight
                    continue
                new = here._frozen()
                if any(m is g for g in real._grounds):
                    new.set_fill(m._said.paint(real, still=True))
                elif m is real.__dict__.get("_relief"):
                    new.set_fill(real._mountains.still(real))
                out.add(new)
        node = now(real).node
        out.node.translation, out.node.rotation, out.node.scale = node.base("translation"), node.base("rotation"), node.base("scale")
        return out

    # -- the hand-over --------------------------------------------------------------------------------------------------
    def _view(self, of=None) -> pr.View:
        v = {n: t.node.read("value", 0) for n, t in self.state.items()}
        shares = {n: v[share(n)] for n in sorted(self._shared.flats)}
        w, h = self._frame
        return pr.view(lon=v["lon"] - v["turn"], lat=v["lat"], size=v["size"], tilt=v["tilt"], roll=v["roll"], shares=shares, cut=v["cut"],
                       eye=looking.EYE, half=(w / 2, h / 2), error=looking.ERROR, ball=not shares)

    def _set_marks(self, view, x, y) -> None:
        for a, b, spot in self._shared.marks:
            self._set_mark(a, b, spot, view, x, y)

    def _ready(self) -> tuple:
        """The numbers of an instant that every outline and mark of the map reads, each worked out once: the view, and where its
        middle is. Nothing is said of the map any more once they are made."""
        if self._shared.now is None:
            live = _Kept()
            self._shared.now = live.view(self._view()), *live.keep((self.state["x"].value, self.state["y"].value))
            self._set_marks(*self._shared.now)
        return self._shared.now

    def _hand_over(self) -> None:
        super()._hand_over()
        now, x, y = self._ready()
        held = _Kept()
        frame = held.view(self._view())
        make = _Maker(now, frame, looking.finest(self._shared.views, self._frame), (x, y), self._shared.flats,
                      sorted({round(float(v["cut"]), 2) for v in self._shared.views if any(v[share(n)] for n in pr.FLAT_MAPS)}))
        for part in (*self._of.values(), *self._earth._submobjects):
            if isinstance(part, MapPath) and part._lines is not None:
                lines = part._lines()
                if part is self.disputed:  # as long as they look good where the film comes nearest
                    size = max(float(v["size"]) for v in self._shared.views)
                    lines = lines.dashed(max(.085 / size, 4e-4), max(.06 / size, 3e-4))
                make.lines(part, lines)
        make.sea(self.sea), make.sea(self._edge)
        for part in self._grounds:
            make.sea(part)
        if (relief := self.__dict__.get("_relief")) is not None:
            make.sea(relief)
            self._mountains.ready(looking.finest_seen(self._shared.views))
        if self._clip is not None and self._clip is self._room_clip:
            v = {n: self.state[n].value for n in ("x", "y", "wide", "high", "size", "whole")}
            out = _air_out(v)
            corners = np.array([[-1, -1], [1, -1], [1, 1], [-1, 1]], np.float32)
            self._clip._take(outline.verbs_of(np.array([0, 4]), True), corners,
                             (lambda a, b: (v["x"] + a * (v["wide"] / 2 + out), v["y"] + b * (v["high"] / 2 + out)),))
        r = self._light[2].node.read("value", 0)
        make.disc(self._shade), make.disc(self._rim), make.disc(self._air, 1 + AIR / r)
        self.node._holds = held.trackers, [t.node for t in self.state.values()]


class Globe(WorldMap):
    """The Earth as a globe, `radius` large: `P.WorldMap(projection="globe")`."""

    def __init__(self, radius: float | None = None, **kw):
        super().__init__("globe", radius=radius, **kw)


def _reads(name: str) -> property:
    return property(lambda self: self.said[name], lambda self, v: self.set(**{name: v}))


for _name in _SAID:  # what an author sets is there to read, `earth.tilt`, and to set, `earth.tilt = .3`
    setattr(WorldMap, _name, _reads(_name))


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


class _Kept:
    """Numbers of an instant, each worked out once in a tracker, whichever outlines read it."""

    def __init__(self):
        self.trackers: list[Tracker] = []

    def keep(self, values) -> tuple:
        out = [fold(v) for v in values]
        vary = [i for i, v in enumerate(out) if isinstance(v, Expr)]
        for a in range(0, len(vary), 2):
            pair = vary[a:a + 2]
            t = Tracker(type_name="MapNumber")
            t.value = tuple(out[i] for i in pair) + (0.0,) * (2 - len(pair))
            self.trackers.append(t)
            for j, i in enumerate(pair):
                out[i] = t.read("value", j)
        return tuple(out)

    def view(self, v: pr.View) -> pr.View:
        flat, shape = [], []
        for part in v:
            if isinstance(part, dict):
                shape.append(dict)
                flat += part.values()
            elif isinstance(part, tuple) and part and isinstance(part[0], tuple):
                shape.append((len(part), len(part[0])))
                flat += [x for row in part for x in row]
            else:
                shape.append(len(part) if isinstance(part, tuple) else 0)
                flat += part if isinstance(part, tuple) else [part]
        flat, out, i = self.keep(flat), [], 0
        for part, s in zip(v, shape):
            if s is dict:
                out.append(dict(zip(part, flat[i:i + len(part)])))
                i += len(part)
            elif isinstance(s, tuple):
                out.append(tuple(tuple(flat[i + r * s[1]:i + (r + 1) * s[1]]) for r in range(s[0])))
                i += s[0] * s[1]
            elif s:
                out.append(tuple(flat[i:i + s]))
                i += s
            else:
                out.append(flat[i])
                i += 1
        return pr.View(*out)


class _Maker:
    """Gives the parts of a map their data and formulas."""

    def __init__(self, now: pr.View, frame: pr.View, finest: np.ndarray, middle: tuple, flats: set, cuts: list):
        self.now, self.frame, self.finest, self.middle = now, frame, finest, middle
        self.flat = bool(now.shares)
        self.stretch, self.cuts = looking.stretch(flats), cuts
        formula = outline.sheet_formula if self.flat else outline.globe_formula
        self.formula = self._moved(formula(now, frame)[0]), formula(now, frame)[1]

    def _moved(self, f):
        def place(*columns):
            x, y, *more = f(*columns)
            return x + self.middle[0], y + self.middle[1], *more
        return place

    def lines(self, part: MapPath, lines: Lines) -> None:
        least = .8 * looking.at_places(self.finest, lines.at)
        lines = lines.finer_than(least / self.stretch(lines.at[:, 1]) if self.flat else least)
        if not len(lines):
            part.node.visible = False
            return
        if self.flat:
            data, starts = outline.sheet_rows(lines, self.stretch, self.cuts)
        else:
            data, starts = outline.globe_rows(lines), lines.starts
        part._take(outline.verbs_of(starts, lines.closed), data, self.formula)

    def disc(self, part: MapPath, larger=1.0) -> None:
        """The disc of the globe."""
        data = outline.sea_rows(False)
        ring = outline.sea_formula(self.now, False)
        x0, y0 = pr.middle(self.now)

        def wider(t):
            x, y = ring(t)
            return (x0 + (x - x0) * larger, y0 + (y - y0) * larger)

        part._take(outline.verbs_of(np.array([0, len(data)]), True), data, (self._moved(wider),))

    def sea(self, part: MapPath) -> None:
        data = outline.sea_rows(self.flat)
        part._take(outline.verbs_of(outline.sea_starts(self.flat), True), data, (self._moved(outline.sea_formula(self.now, self.flat)),))


def settle(core) -> None:
    """The numbers by which points come and go hold for a whole frame, wherever the view moves (`WorldMap._hand_over`)."""
    stack = [core.root]
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        if (holds := n.__dict__.get("_holds")) is None or core.timeline is None:
            continue
        held, state = holds
        if not any(s.clips("value") or isinstance(fold(s.base("value")[0]), Expr) for s in state):
            continue
        for t in held:
            values = tuple(t.base("value"))
            t.step("value", lambda s, values=values: values, during=core.timeline, hold=True)


__all__ = ["Country", "Globe", "GroundField", "GroundPicture", "Place", "WorldMap"]
