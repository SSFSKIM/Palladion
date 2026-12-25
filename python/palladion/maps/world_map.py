"""`WorldMap` and `Globe`: the Earth as a drawing. A map is a layer whose parts are outlines that go through one formula
(`projection`) of a few trackers (`WorldMap.state`): what it looks at, how near, how it leans, and how much of each flat map
there is in it. Its data come in when the scene is handed over, as fine as the closest view of the film asks."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import MappedPath, Tracker
from palladion.expr import Expr
from palladion.mobject import Mobject, VGroup, at_line
from palladion.mobject.handle import is_view, settling
from palladion.mobject.layer import Layer
from palladion.mobject.values import fold
from palladion.plot.functions import ParametricFunction
from palladion.mobject.tracker import ValueTracker
from palladion.paint import RadialGradient
from palladion.theme.constants import UL
from palladion.theme.default import current_theme

from . import atlas as at
from . import looking, outline
from . import projection as pr
from .atlas import Lines
from .looking import Aim, share

#: What a map is painted with where nothing else is said, on a dark ground and on a light one: quiet, so that what the voice
#: speaks of is what a viewer sees first.
DARK = {"land": "#3b4d63", "water": "#0f1c2e", "line": "#7f95ae"}
LIGHT = {"land": "#f4f0e6", "water": "#cfdde6", "line": "#a9a392"}

_SAID = ("projection", "look_at", "zoom", "tilt", "roll", "turn", "middle", "radius")


#: How thick the air looks, in the frame's units.
AIR = .3


def _step(v, lo: float, hi: float):
    t = pr.held((v - lo) / (hi - lo), 0.0, 1.0)
    return t * t * (3 - 2 * t)


class Place:
    """A place on the Earth: a town by its name in any of 26 languages, `P.Place("Seoul")`, `P.Place("Paris, United States")`, or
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
                                 + (f"; did you mean {' or '.join(map(repr, like))}?" if like else "")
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

    def __init__(self, what: str, **style):
        super().__init__(_blank())
        self.what = what
        ParametricFunction._init_style(self, **style)

    def __repr__(self) -> str:
        return f"<{self.what} of a map>"

    def _has_own_points(self) -> bool:
        return True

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

    def __init__(self, code: str, **style):
        about = at.text()["countries"][code]
        super().__init__(about["name"], **style)
        self.code, self.about = code, about
        self.node.label = about["name"]


class _Shared:
    """What a map and the views of it have in common."""

    def __init__(self):
        self.flats: set[str] = set()     # every flat map it is ever seen as
        self.views: list[dict] = []      # the views it is ever seen in, and some on the way between them
        self.last: dict = {}             # the numbers of the latest


class WorldMap(Layer):
    """The Earth as a flat map, in a projection of your choice, or as a globe.

        world = P.WorldMap("equal earth", within=page.area("map"))
        scene.play(world["Korea"].animate.set_fill(P.RED))
        scene.play(world.animate.set(look_at="Korea", zoom=1), run_time=4)

    `projection`: "globe", "equal earth", "natural earth", "winkel tripel", "mollweide", "mercator" or "equirectangular".
    `look_at`: a country, a group of them ("Asia", "European Union"), a `P.Place`, a list of these, or "world"; `zoom` 1 fills
    the room with that. `tilt` leans the view back, `roll` turns it, `turn` turns the Earth about its axis (radians, eastwards).
    `middle` is the longitude in the middle of a flat map, in degrees, or what stands there. `region`: the lands that are drawn;
    left out, all. `borders_by`: in whose eyes borders are drawn ("Korea"); left out, by who holds what. All of the view is given
    later by `set`, still or in motion: `world.animate.set(projection="globe")`."""

    def __init__(self, projection: str = "equal earth", *, look_at=None, zoom: float | None = None, tilt: float = 0, roll: float = 0,
                 turn=0, middle=0, radius: float | None = None, within=None, region=None, borders_by: str = "", land=None,
                 water=None, line=None, lakes: bool = True, key: str | None = None, **layer):
        by = borders_by
        if by and by not in at.text()["views"]:
            code = at.country(by)
            by = (at.text()["countries"][code]["iso"] or [""])[0] if code else by
            by = {"KR": "KO"}.get(by, by)
            if by not in at.text()["views"]:
                raise ValueError(f"borders_by={borders_by!r}: Natural Earth knows how borders are seen by {', '.join(at.text()['views'])}")
        self.atlas = at.atlas(by)
        self.region = None if region is None else self._codes(region)
        theme = current_theme()
        ground = DARK if sum(theme.background.to_rgb()) < 1.5 else LIGHT
        self._colors = {"land": land or ground["land"], "water": water or ground["water"], "line": line or ground["line"]}
        super().__init__(key=key, **layer)
        self.node.type_name = "WorldMap"
        self._shared = _Shared()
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
        self._air = MapPath("the air", fill_color=lit["air"], fill_opacity=1, **quiet)
        self._shade = MapPath("the light", fill_color=lit["shade"], fill_opacity=1, blend="multiply", **quiet)
        self._rim = MapPath("the air's edge", fill_color=lit["rim"], fill_opacity=1, blend="screen", **quiet)
        self.sea = MapPath("the sea", fill_color=c["water"], fill_opacity=0 if region is not None else 1, **quiet)
        self._rest = MapPath("the land", fill_color=c["land"], fill_opacity=1, **quiet)
        self.countries = VGroup()
        self.lakes = MapPath("the lakes", fill_color=c["water"], fill_opacity=1, **quiet)
        self.borders = MapPath("the borders", stroke_color=c["line"], stroke_width=1.0, fill_opacity=0)
        self.disputed = MapPath("the disputed borders", stroke_color=c["line"], stroke_width=1.2, fill_opacity=0)
        self._of: dict[str, Country] = {}
        self._filling = True  # its parts are in its own coordinates, wherever it is
        self.add(self._air, self.sea, self._rest, self.countries, *([self.lakes] if lakes else []), self.borders, self.disputed, self._shade, self._rim)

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
        falls = [(0, "#ffffff"), (.38, "#f3f5f8"), (.62, "#cfd6e0"), (.80, "#97a4b8"), (.92, "#5f6f88"), (1, "#3a4861")]
        return dict(
            shade=RadialGradient({at_: (c, n) for at_, c in falls}, focus=.62 * UL, mix="linear"),
            air=RadialGradient({0: ("#5fa8ff", 0), 1 / over - .002: ("#5fa8ff", 0), 1 / over: ("#7db6f5", .42 * b), .6 / over + .4: ("#5a97e0", .13 * b), 1: ("#4a86d8", 0)}),
            rim=RadialGradient({0: ("#8cc4ff", 0), 1 - inside: ("#8cc4ff", 0), 1: ("#9ccfff", .3 * edge.value)}, center=(.03, -.03)))

    # -- its lands ------------------------------------------------------------------------------------------------------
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

    def _drawn(self) -> list[str]:
        return self.atlas.codes if self.region is None else self.region

    def _land(self, code: str) -> Country:
        here = self._of.get(code)
        if here is None:
            if self.region is not None and code not in self.region:
                raise ValueError(f"{at.text()['countries'][code]['name']!r} is not in this map's region")
            here = self._of[code] = Country(code, fill_color=self._colors["land"], fill_opacity=1, stroke_width=0, stroke_opacity=0)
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
            with settling():
                self.insert(self._submobjects.index(before), here)
        return here

    @property
    def coast(self) -> MapPath:
        """The line between land and sea, which a map draws once it is asked for: `world.coast.set_stroke(P.WHITE, 1)`."""
        return self._part("_coast", lambda: MapPath("the coast", stroke_color=self._colors["line"], stroke_width=1.0, fill_opacity=0), self.borders)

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
        if isinstance(look, Place):
            return looking.round_place(*look.radians)
        if isinstance(look, (list, tuple)):
            if any(isinstance(o, Place) for o in look):
                near = [np.array([o.radians]) if isinstance(o, Place) else self._places(o) for o in look]
                return np.concatenate(near)
            return looking.places_of(self.atlas, self._codes(look))
        if isinstance(look, str) and not at.country(look) and at.group(look):
            name = next((k for k in looking.FRAMES if at.group(k) == at.group(look)), None)
            return looking.places_of(self.atlas, self._codes(look), name)
        if isinstance(look, str) and not at.country(look) and at.town(look):
            return looking.round_place(*Place(look).radians)
        return looking.places_of(self.atlas, self._codes(look))

    def _numbers(self, said: dict) -> dict:
        middle = said["middle"]
        if not isinstance(middle, (int, float)):
            here = self._places(middle)
            c = at.ball(here).sum(0)
            middle = math.degrees(math.atan2(c[1], c[0]))
        aim = Aim(said["projection"], self._places(said["look_at"]), said["zoom"], said["tilt"], said["roll"], said["turn"],
                  math.radians(middle), said["radius"], said["room"], self._frame)
        out = looking.numbers(aim)
        if aim.flat:
            self._shared.flats.add(aim.projection)
        return out

    def set(self, **said):
        """Gives the map another view, at once or in motion."""
        if at_line.plays(self, lambda: self.animate(run_time=0).set(**said)):
            return self
        if "within" in said:
            area = said.pop("within")
            said["room"] = None if area is None else (area.x0, area.y0, area.x1, area.y1)
        unknown = [k for k in said if k not in self.said]
        if unknown:
            raise TypeError(f"WorldMap.set({unknown[0]}=...): it takes {', '.join(_SAID)}")
        if "projection" in said:
            said["projection"] = pr.known(said["projection"])
            if "look_at" not in said and "zoom" not in said and said["projection"] != self.said["projection"]:
                said |= dict(zoom=None) if said["projection"] == "globe" else dict(look_at=None, zoom=None)
            if "zoom" in said and said["zoom"] is None:  # the whole again, and upright
                said = dict(tilt=0, roll=0) | said
        if "look_at" in said and "turn" not in said:
            said["turn"] = 0
        real = self._real if is_view(self) else self
        before = real.said["projection"]
        real.said = self.said = {**real.said, **said}
        to, known = self._numbers(self.said), self._shared
        known.views += looking.sampled(known.last, to, before, self.said["projection"], self._frame) if is_view(self) else [to]
        known.last = to
        if is_view(self):
            start = {n: t._real.node.read("value", 0, captured=True) for n, t in self.state.items()}
            along = looking.ways(start, to, before, self.said["projection"], self._frame)
            for n, t in self.state.items():
                t._set_tracked((fold(to[n]), 0.0))
                t.__dict__["_ways"] = {"value": lambda r, f=along[n]: (X.lift(f(r)), 0.0)}
        else:
            for n, t in self.state.items():
                t.set_value(to[n])
        return self

    def _takes_room(self, area):
        return self.set(within=area)

    # -- the hand-over --------------------------------------------------------------------------------------------------
    def _view(self, of=None) -> pr.View:
        v = {n: t.node.read("value", 0) for n, t in self.state.items()}
        shares = {n: v[share(n)] for n in sorted(self._shared.flats)}
        w, h = self._frame
        return pr.view(lon=v["lon"] - v["turn"], lat=v["lat"], size=v["size"], tilt=v["tilt"], roll=v["roll"], shares=shares, cut=v["cut"],
                       eye=looking.EYE, half=(w / 2, h / 2), error=looking.ERROR, ball=not shares)

    def _hand_over(self) -> None:
        super()._hand_over()
        whole = self._view()
        live, held = _Kept(), _Kept()
        now, frame = live.view(whole), held.view(whole)
        x, y = self.state["x"].node.read("value", 0), self.state["y"].node.read("value", 0)
        x, y = live.keep((x, y))
        make = _Maker(now, frame, looking.finest(self._shared.views, self._frame), (x, y), self._shared.flats,
                      sorted({round(float(v["cut"]), 2) for v in self._shared.views if any(v[share(n)] for n in pr.FLAT_MAPS)}))
        for code, h in self._of.items():
            make.lines(h, self.atlas.rings(code))
        rest = [c for c in self._drawn() if c not in self._of]
        if self.region is None:
            rest += [c for c in self.atlas._mine if c not in self.atlas.codes]
        make.lines(self._rest, _joined([self.atlas.rings(c) for c in rest]))
        lakes = at.water("lake")
        make.lines(self.lakes, lakes)
        for name in ("borders", "disputed", "coast"):
            if (part := self.__dict__.get("_" + name) if name == "coast" else getattr(self, name)) is not None:
                make.lines(part, self.atlas.lines(name))
        make.sea(self.sea)
        r = self._light[2].node.read("value", 0)
        make.disc(self._shade), make.disc(self._rim), make.disc(self._air, 1 + AIR / r)
        self.node._holds = held.trackers, [t.node for t in self.state.values()]


class Globe(WorldMap):
    """The Earth as a globe, `radius` large: `P.WorldMap(projection="globe")`."""

    def __init__(self, radius: float | None = None, **kw):
        super().__init__("globe", radius=radius, **kw)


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
        x0, y0, _ = pr.seen(self.now, [self.now.edge * 1.0000001 * w for w in self.now.e])

        def wider(t):
            x, y = ring(t)
            return (x0 + (x - x0) * larger, y0 + (y - y0) * larger) 

        part._take(outline.verbs_of(np.array([0, len(data)]), True), data, (self._moved(wider),))

    def sea(self, part: MapPath) -> None:
        data = outline.sea_rows(self.flat)
        part._take(outline.verbs_of(np.array([0, len(data)]), True), data, (self._moved(outline.sea_formula(self.now, self.flat)),))


def settle(core) -> None:
    """The numbers by which points come and go hold for a whole frame, wherever the view moves (`WorldMap._hand_over`)."""
    stack = [core.root]
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        if (holds := n.__dict__.get("_holds")) is None or core.timeline is None:
            continue
        held, state = holds
        if not any(s._clips or isinstance(fold(s.base("value")[0]), Expr) for s in state):
            continue
        for t in held:
            values = tuple(t.base("value"))
            t.step("value", lambda s, values=values: values, during=core.timeline, hold=True)


__all__ = ["Country", "Globe", "Place", "WorldMap"]
