"""`Sea`: water under a wind, as a formula of place and time (C5, `docs/doperpowers/specs/2026-12-25-water.md`).

It is made of three things that anyone may use: fields that a shader works out (`P.ShaderField`), a surface whose formula
reads them, and a material that reads the same. What is the sea's own is here and in `water.slang`: which waves there are,
where foam comes from, how the sheet lies before the camera.

A sea is known when its scene is whole: how strong its wind gets decides how long its tiles are, the camera where its sheet
lies. So all of it is made as the scene is handed over (`place`), and until then its node holds a flat plane, and what a
script asks of it is a tracker that gets its formula there."""

from __future__ import annotations

import hashlib
import math
import warnings
import weakref
from collections.abc import Callable
from dataclasses import dataclass, field, replace
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import Light, Surface
from palladion.core import lighting
from palladion.core import nodes as N
from palladion.core.fields import Axis, SampledField
from palladion.expr import trace
from palladion.mobject.membership import everything, reachable
from palladion.mobject.tracker import ValueTracker, at_opening
from palladion.mobject.values import fold, is_expr, point
from palladion.shader import PaintedMaterial, ShaderField, ShaderMaterial, ShaderSampler, ShaderTexture
from palladion.shader.source import PICTURES
from palladion.theme.colors import color as _color
from palladion.three_d.sky import ClearSky, Sky
from palladion.three_d.coloring import SurfaceHandle, surface_look
from palladion.three_d.materials import worn_material

from . import afloat, riding, splash, wakes
from . import spectrum as W
from .kept import kept
from .riding import shaped, slopes_of

SHADERS = Path(__file__).parent / "water.slang"
SETS, MOMENTS = 6, 16  # as water.slang has them
EARTH = 6.371e6
SHEET = (900, 1200)  # columns and rows of the sheet
PAST_PICTURE = 1.12  # how much further than the picture it reaches
TAKES = (.30, .055, .045)  # of red, green and blue, what a metre of clear sea water takes away, its bubbles and motes among it
START = 100.0  # seconds: the sea has been going for a while when a film begins
_ALL: weakref.WeakSet = weakref.WeakSet()


@dataclass(frozen=True)
class State:
    """A sea that has settled: a wind and what it has made of the water."""

    speed: float
    way: float
    fetch: float
    depth: float
    swell: float | None
    foam: float
    of: Callable | None = None  # the author's own spectrum

    def waves(self) -> W.Spectrum:
        if self.of is not None:
            return self.of if isinstance(self.of, W.Spectrum) else W.Spectrum(self.of, W.peak_of(self.of))
        s = W.wind_sea(self.speed, self.fetch, self.depth, self.way)
        high = self.swell
        return s if not high else s + W.swell(high, self.swell_length(s.peak, high), self.way + .5)

    @staticmethod
    def swell_length(peak: float, high: float) -> float:
        return max(60 * high, 1.6 * peak)


@dataclass(frozen=True)
class Asked:
    """A wave asked for by hand: `height` metres from trough to crest at the place `at` at a moment, `seconds` being the time since
    it."""

    height: float
    at: tuple[float, float]
    seconds: object
    length: float
    way: float


@dataclass(eq=False)
class _Story:
    """What a script has said of a sea so far, and what was made of it."""

    states: list = field(default_factory=list)
    asked: list = field(default_factory=list)
    asks: list = field(default_factory=list)  # (x, y, a tracker): how high the water stands there
    felt: list = field(default_factory=list)  # (a thing that doesn't float, how much of a wake it makes, its hull)
    kept: dict = field(default_factory=dict)  # arrays, by what they were made from

    def once(self, key, make: Callable):
        if key not in self.kept:
            self.kept[key] = make()
        return self.kept[key]


def _wind(wind, before: State | None = None) -> tuple[float, float]:
    """How fast and which way: a number blows along +x, or as it blew before."""
    v = getattr(wind, "velocity", wind)
    try:
        blows = np.atleast_1d(np.asarray(v, float))
    except (TypeError, ValueError):
        blows = np.zeros(0)
    if blows.ndim != 1 or len(blows) not in (1, 2, 3) or not np.isfinite(blows).all() or (len(blows) == 1 and blows[0] < 0):
        raise ValueError(f"wind={wind!r}: how fast it blows in m/s, a number from 0, or a vector (x, y) of the way it blows")
    if len(blows) == 1:
        return max(float(blows[0]), .3), 0.0 if before is None else before.way
    return max(float(np.hypot(*blows[:2])), .3), math.atan2(blows[1], blows[0])


def _positive(value, name: str, *, none: bool = True):
    if value is None and none:
        return None
    if isinstance(value, bool) or is_expr(value) or not isinstance(value, (int, float, np.integer, np.floating)) or not value > 0:
        raise ValueError(f"Sea({name}={value!r}): a number above 0")
    return float(value)


class Sea(SurfaceHandle):
    """Water that a wind moves: an open sea, a lake, a harbour. It lies at z = 0, and reaches to the horizon unless it has a
    `size=(width, length)` about `at`.

        sea = P.Sea(wind=14)
        ship.always.float_on(sea)

    `wind`: how fast it blows, in m/s ten metres up. 2 ripples it, 8 makes white caps here and there, 14 is rough, 24 a storm.
    A number blows along +x, a vector its own way. `fetch`: how many metres of open water it has blown over, which is what
    makes short steep waves (2e4) or long ones (3e5, the open sea); a lake's is its size. `depth`: how deep it is.
    `swell`: how high the long waves are that come from storms elsewhere, from trough to crest. `foam`: how much there is
    beside what such a wind makes. `color`: what comes back out of deep water. `spectrum`: your own sea, a function f(kx, ky) of
    wave numbers (1/m, arrays) giving how much of the height's variance (m2) each has. `shape_by`: a formula f(x, y) of your
    own that all waves ride on, a height or (dx, dy, dz). `current=(vx, vy)` carries the waves along and what drifts on them, a river's or a
    tide's, in m/s. `rain`, 0 to 1, leaves its rings. `ground`: what lies under clear water that has a size, a function f(x, y) giving
    how high it is, below 0 where it is under water, the same formula that draws the land beside it; `ground_color` a colour or a picture of it from above, and `clear` how many
    metres down one sees. `material`: another look than water's; a `P.PaintedMaterial` of several colours paints the water by how
    it leans and what is before the light, its last colour being foam. `sun=(direction, light)`:
    what shines through the crests, unless it is the scene's own sun.

    `sea.animate(run_time=20).set(wind=22)` lets the wind rise, and the same waves grow. `sea.add_wave(...)` asks for one."""

    def __init__(self, wind=8.0, *, fetch=None, depth=None, swell=None, size=None, at=(0.0, 0.0), color="#08242c", foam: float = 1.0,
                 chop: float = 1.0, current=(0.0, 0.0), rain: float = 0.0, ground: Callable | None = None, ground_color="#c9b88a",
                 clear: float = 14.0, spectrum: Callable | None = None, shape_by: Callable | None = None, material=None, sun=None,
                 resolution=SHEET, seed: int = 3, key: str | None = None):
        size = None if size is None else tuple(_positive(v, "size") for v in (size if isinstance(size, (tuple, list)) else (size, size)))
        speed, way = _wind(wind)
        fetch = _positive(fetch, "fetch") or (3e5 if size is None else max(size))
        depth = _positive(depth, "depth") or math.inf
        if swell is None:
            swell = .35 * W.wind_sea(speed, fetch, depth, way).height if size is None and spectrum is None else 0.0
        half = (50.0, 50.0) if size is None else (size[0] / 2, size[1] / 2)
        node = Surface(lambda u, v: (at[0] + (2 * u - 1) * half[0], at[1] + (2 * v - 1) * half[1], 0.0), samples=(resolution[0] + 1, resolution[1] + 1),
                       double_sided=True, casts_shadows=False, key=key, type_name="Sea")
        surface_look(node, "Sea", material=material, color=color, default="height")
        if material is None:
            node.roughness = .1  # its plain look, where a device runs no shader on a surface yet
        super().__init__(node)
        if ground is not None and size is None:
            raise ValueError("Sea(ground=...): the ground is known over a rectangle: give the sea a size=(width, length)")
        self.__dict__.update(
            _current=tuple(float(v) for v in tuple(current)[:2]), _rain=rain, _ground=ground, _ground_color=ground_color, _clear=float(clear),
            _story=_Story([State(speed, way, fetch, depth, float(swell), float(foam), spectrum)]), _size=size, _at=tuple(map(float, at)),
            _chop=float(chop), _shape_by=shape_by, _sun_given=sun, _resolution=resolution,
            _seed=int(seed), _going=ValueTracker(0.0))
        _ALL.add(self)

    def _taken_with(self) -> list:
        return [*super()._taken_with(), self._going]

    def _points(self) -> np.ndarray:
        """Its size as other things are laid beside it: that of a stretch of water about its middle."""
        w, h = (100.0, 100.0) if self._size is None else self._size
        x, y = self._at
        return np.array([(x + i * w / 2, y + j * h / 2, 0.0) for i in (-1, 1) for j in (-1, 1)])

    # -- what a script says of it --------------------------------------------------------------
    def set(self, *, wind=None, fetch=None, depth=None, swell=None, foam=None, spectrum=None) -> Sea:
        """Another wind, fetch, depth, swell or foam: at once, or with `.animate` as it goes from the one to the other, each
        wave growing or dying away where it is."""
        before = self._story.states[-1]
        change = {}
        if wind is not None:
            change["speed"], change["way"] = _wind(wind, before)
        for name, value in (("fetch", fetch), ("depth", depth)):
            if value is not None:
                change[name] = _positive(value, name)
        if foam is not None:
            change["foam"] = float(foam)
        if spectrum is not None:
            change["of"] = spectrum
        after = replace(before, **change)
        if swell is not None:
            after = replace(after, swell=float(swell))
        elif wind is not None and before.of is None and self._size is None and before.swell:
            grown = W.wind_sea(after.speed, after.fetch, after.depth).height / W.wind_sea(before.speed, before.fetch, before.depth).height
            after = replace(after, swell=before.swell * grown)
        states = self._story.states
        if len(states) == SETS:
            raise ValueError(f"{self!r}: a sea goes through {SETS} winds at most; for more, make another sea and fade it in")
        states.append(after)
        self._going.set_value(float(len(states) - 1))
        return self

    def add_wave(self, height: float, at=(0.0, 0.0), *, when=0.0, length=None, way=None) -> Sea:
        """A wave of its own among the others: `height` metres from trough to crest over the place `at` at the moment `when` (an
        item of the timeline, a point of it or a cue, or seconds). It comes up out of longer and shorter waves that meet
        there, as great waves do, and goes down again. `length` from crest to crest, twelve times the height unless stated,
        and `way` it runs, a vector or radians, the wind's unless stated."""
        if len(self._story.asked) == SETS:
            raise ValueError(f"{self!r}: {SETS} waves asked for by hand at most")
        way = self._story.states[-1].way if way is None else float(way) if np.ndim(way) == 0 else math.atan2(way[1], way[0])
        height = _positive(height, "height", none=False)
        x, y = (float(v) for v in tuple(at)[:2])
        self._story.asked.append(Asked(height, (x, y), X.time(since=when), _positive(length, "length") or 12 * height, way))
        return self

    def feels(self, thing, *, wake: float = 1.0) -> Sea:
        """Has the water give way to a thing that goes through it without floating on it: a whale that comes up, a stone that is
        thrown in, a wader's legs. It makes rings where it goes in and comes out, and a wake as it goes along, by its size, how
        deep it is and how fast it goes; `wake=2` twice as high. What floats (`x.always.float_on(sea)`) does so by itself."""
        from palladion.mobject.handle import Mobject, is_view

        if not isinstance(thing, Mobject) or is_view(thing):
            raise TypeError(f"sea.feels({thing!r}): a thing of the scene that goes through the water")
        if not (hull := wakes.hull_of(riding._parts(thing), riding._extent)):
            raise ValueError(f"sea.feels({thing!r}): how large it is isn't known at this line; say it where it has a size")
        self._story.felt = [f for f in self._story.felt if f[0] is not thing] + [(thing, _positive(wake, "wake", none=False), hull)]
        return self

    def point_at(self, at):
        """The point of its surface over (or under) `at`, at every moment: its third number is how high the water stands
        there."""
        x, y = (fold(v) for v in tuple(at)[:2])
        up = ValueTracker(0.0)
        self._story.asks.append((x, y, up))
        return point([x, y, up.value])

    def _groups(self, body: afloat.Body) -> list:
        """The waves as a body follows them, each lot with how much of it there is now."""
        story, now, chop = self._story, self._sets(), self._chop
        depth = min(story.states[0].depth, 1e5)
        tiles, seas = self._tiles()

        def strongest() -> afloat.Waves:
            rows = kept("strongest", (self._said(), depth, body), lambda: afloat.Waves.of(tiles, seas, chop, depth).carried(body).rows)
            return afloat.Waves(rows, chop, depth)

        out = [(story.once(("strongest", len(seas), body), strongest), now[0])]
        if asked := self._asked_tile():
            out.append((story.once(("asked for", len(story.asked), body), lambda: afloat.Waves.of_tile(*asked, chop, depth, in_step=True).carried(body)), now[1]))
        return out

    def _moves(self, groups: list, lean: bool = False, roughly: bool = False) -> Callable:
        """How the water whose place at rest is (x, y) is moved: what rides on a formula of the author's rides on it."""
        vx, vy = self._current

        def move(x, y) -> tuple:
            waves = afloat.moved(groups, x - vx * X.time() if vx else x, y - vy * X.time() if vy else y, lean=lean, roughly=roughly)
            return waves if self._shape_by is None else (*(a + b for a, b in zip(waves, shaped(self._shape_by, x, y))), *waves[3:])

        return move

    def _passed(self, x, y, body: afloat.Body, drifts: bool, seconds) -> tuple:
        """Which water a body that is placed at (x, y) goes through, by where that is at rest, the current aside."""
        vx, vy = self._current
        if drifts:
            rx, ry = x + vx * seconds if vx else x, y + vy * seconds if vy else y
        else:
            rx, ry = afloat.rest(self._moves(self._groups(body)), x, y)
        return rx - vx * X.time() if vx else rx, ry - vy * X.time() if vy else ry

    def _things(self, scene) -> None:
        """Finds what makes waves in it: `_goers`, by the ids of the things."""
        from palladion.mobject.membership import reachable

        there = reachable([*scene._handles, *scene._timeline_handles()])
        ids = {id(h) for h in there}
        found = {k: (how.hull, how.wake) for k, how in riding.goers(self, there, scene).items()}
        found |= {id(thing): (hull, much) for thing, much, hull in self._story.felt if id(thing) in ids}
        largest = sorted(found.items(), key=lambda f: -f[1][1] * math.prod(f[1][0].half) * (f[1][0].high - f[1][0].low))[:wakes.MOST]
        if len(found) > wakes.MOST and not self._story.__dict__.get("many"):
            self._story.many = True
            warnings.warn(f"{self!r}: {len(found)} things go through it, and the {wakes.MOST} largest make waves; float_on(sea, wake=0) and sea.feels say which", stacklevel=2)
        self.__dict__["_splashes"] = splash.of(self, there)
        self.__dict__["_goers"] = {k: self._story.once(("goer", k, *said), lambda: wakes.Goer(*said)) for k, said in largest}

    def _settled(self) -> None:
        """Says how the things go that it feels and that don't float, when the whole tree stands."""
        for thing, _, hull in self._story.felt:
            goer, parts = self.__dict__.get("_goers", {}).get(id(thing)), riding._parts(thing)
            if goer is None or not parts:
                continue
            node = max(parts, key=riding._across).node
            box = [node.read_box("points", k) for k in range(5)]
            x, y = .5 * (box[0] + box[3]), .5 * (box[1] + box[4])
            body = afloat.Body()
            level = self._moves(self._groups(body), lean=True)(*afloat.rest(self._moves(self._groups(body)), x, y))[2]
            goer.says(*self._passed(x, y, body, False, 0.0), level - box[2], *wakes.facing(hull, node))
        for liquid, part in self.__dict__.get("_splashes", ()):
            part.settled(liquid.node)

    def _bears(self, x, y, body: afloat.Body, drifts: bool, seconds) -> tuple:
        """How a body placed at (x, y) is carried after so many seconds, along x, y and up, and how it leans along x and y.
        What drifts is where the water is that was at rest about it; what is held has other water come to it."""
        groups, (vx, vy) = self._groups(body), self._current
        away = (vx * seconds if vx else 0.0, vy * seconds if vy else 0.0) if drifts else (0.0, 0.0)
        rx, ry = (x + away[0], y + away[1]) if drifts else afloat.rest(self._moves(groups), x, y, self._moves(groups, roughly=True))
        dx, dy, up, *lean = self._moves(groups, lean=True)(rx, ry)
        if self._shape_by is not None:
            lean = [a + b for a, b in zip(lean, slopes_of(self._shape_by, rx, ry, body.half))]
        return away[0] + dx, away[1] + dy, up, *lean

    # -- what is made of it ----------------------------------------------------------------------
    def _sets(self, moved=0.0) -> tuple[list, list]:
        """(amount, seconds) of the states of the sea and of the waves asked for, `moved` seconds from now."""
        states, going = self._story.states, self._going.value
        t = X.time() + START + moved
        shares = [1.0] if len(states) == 1 else [X.maximum(0.0, 1.0 - X.maximum(going - i, i - going)) for i in range(len(states))]
        return [(share, t) for share in shares], [(1.0, a.seconds + moved) for a in self._story.asked]

    def _tiles(self) -> tuple[W.Tiles, list]:
        story = self._story

        def make():
            seas = [story.once(("waves of", s), s.waves) for s in story.states]
            longest = max(max(W.ACROSS * sea.peak, 5.5 * State.swell_length(sea.peak, s.swell) if s.swell and s.of is None else 0.0)
                          for s, sea in zip(story.states, seas))
            tiles = W.Tiles(longest, story.states[0].way, self._seed)
            # What the waves of each state follow from; a spectrum of the author's own can't be told by its name.
            said = [None if s.of is not None else (replace(s, foam=0.0), longest, story.states[0].way, self._seed) for s in story.states]
            waves = [kept("waves", of, lambda sea=sea: [tiles.waves(i, sea) for i in range(4)]) for of, sea in zip(said, seas)]
            said = [(hashlib.sha256(b"".join(map(np.ndarray.tobytes, sea))).hexdigest(), longest, story.states[0].way) if of is None else of
                    for of, sea in zip(said, waves)]
            return tiles, waves, said

        return story.once(("tiles", len(story.states)), make)[:2]

    def _said(self) -> list:
        """By state what the waves of its tiles follow from: other waves have another."""
        self._tiles()
        return self._story.kept["tiles", len(self._story.states)][2]

    def _asked_tile(self):
        """The lattice of the waves asked for: its length, its turn, and the waves of each."""
        story = self._story

        def make():
            length = 24 * max(a.length for a in story.asked)
            turn = story.asked[0].way
            each = [(a.height, a.length, a.way, a.at, length, turn) for a in story.asked]
            return length, turn, [kept("designed", said, lambda said=said: W.designed(*said)) for said in each]

        return story.once(("asked", len(story.asked)), make) if story.asked else None

    def _place(self, scene, *, in_play: bool) -> None:
        story = self._story
        states, now = story.states, self._sets()
        tiles, seas = self._tiles()
        asked = self._asked_tile()
        depth = min(states[0].depth, 1e5)
        self.__dict__["_as_asked"] = [(up.node, up.node.value) for *_, up in story.asks]
        for x, y, up in story.asks:
            groups = self._groups(afloat.Body())
            up.node.value = up._components(self._moves(groups, lean=True)(*afloat.rest(self._moves(groups), x, y, self._moves(groups, roughly=True)))[2])
        self._things(scene)
        root = self.node
        while root.parent is not None:
            root = root.parent
        if root is scene.core.root or in_play:
            sun, given = self._sun(scene), worn_material(self.node)
            drawn = story.once(("drawn", len(states), len(story.asked), sun, id(given), *map(id, self._goers.values()), *((id(p), *p.wide()) for _, p in self._splashes)), lambda: self._drawn(scene, tiles, seas, asked, depth, now, sun, given))
            self.__dict__["_as_said"] = self.node.components, self.node.shader
            self.node.components, self.node.shader, looks, high = drawn
            splash.put(self, self._splashes, looks, [part.of_sea(self, high) for _, part in self._splashes], given is None)
            eye = scene.camera.node
            if not isinstance(eye.far, (int, float)) or eye.far < 2e5:  # it sees the horizon
                self.__dict__["_as_far"] = eye, eye.far
                eye.far = 2e5

    def _taken_away(self) -> None:
        """What was made of it for a film goes again, and what a script has said of it stands."""
        if (said := self.__dict__.pop("_as_said", None)) is not None:
            self.node.components, self.node.shader = said
        splash.taken(self)
        for _, part in self.__dict__.pop("_splashes", ()):
            part.taken_away()
        for node, value in self.__dict__.pop("_as_asked", ()):
            node.value = value
        for goer in self.__dict__.pop("_goers", {}).values():
            goer.taken_away()
        if (far := self.__dict__.pop("_as_far", None)) is not None:
            far[0].far = far[1]

    def _made(self) -> tuple:
        """The waves as fields that the card makes, for each tile how the water is moved and its slopes: the tiles' (length, turn, waves,
        sets), those fields, what copies of the slopes lose, and what is told of the waves."""
        story = self._story
        return story.once(("made", len(story.states), len(story.asked)), self._make)

    def _make(self) -> tuple:
        story, chop, states = self._story, self._chop, self._story.states
        (tiles, seas), asked, now, depth = self._tiles(), self._asked_tile(), self._sets(), min(states[0].depth, 1e5)
        kinds = [(length, turn, [sea[i] for sea in seas], now[0]) for i, (length, turn) in enumerate(zip(tiles.lengths, tiles.turns))]
        if asked:
            kinds.append((*asked, now[1]))
        # What is told of them, by state, and of the waves asked for each.
        peaks = [story.once(("waves of", s), s.waves).peak for s in states]

        def foamed(j: int) -> list:
            """The waves of a state that foam is found from."""
            return story.once(("folds", j, len(states)), lambda: [W.longer(c, l, peaks[j] / 28) for c, l in zip(seas[j][:3], tiles.lengths)])

        def broken(j: int) -> list:
            """The same as they draw the water together along that state's way."""
            return story.once(("breaks", j, len(states)), lambda: [W.breaking(c, l, a, states[j].way) for c, l, a in zip(foamed(j), tiles.lengths, tiles.turns)])

        told = [story.once(("told", j, len(states)), lambda: kept("figures", (said, chop, peaks[j], states[j].way), lambda: W.figures(seas[j], tiles.lengths, chop, foamed(j), broken(j))))
                for j, said in enumerate(self._said())]
        told_asked = [story.once(("told asked", j, len(story.asked)), lambda: kept("figures asked", (a.height, a.length, a.way, a.at, *asked[:2], chop), lambda: W.figures(
            [asked[2][j]], asked[:1], chop, [asked[2][j]], [W.breaking(asked[2][j], *asked[:2], a.way)], in_step=True))) for j, a in enumerate(story.asked)]
        fields, lost = [], np.zeros((5, 12))
        for i, (length, _, cs, sets) in enumerate(kinds):
            waves, those = story.once(("field", i, len(cs)), lambda: _field(np.stack(cs))), [(f, i) for f in told] if i < 4 else [(f, 0) for f in told_asked]
            most, lost[i, :10] = (np.max([f[what][at] for f, at in those], axis=0) for what in ("most", "lost"))
            fields.append([ShaderField(SHADERS, "Waves", x=(0, length, "repeat"), y=(0, length, "repeat"), cells=(W.N, W.N), range=(tuple(-m), tuple(m)),
                                       waves=waves.column("waves"), values=dict(sets=_filled(sets), length=length, depth=depth, chop=chop, what=what))
                           for what, m in enumerate(most)])
        return kinds, fields, lost, peaks, told, told_asked, broken

    def _bears_rows(self, x, y, across, drifts: bool, seconds) -> tuple:
        """The same as `_bears` for the rows of a table, on the card: a body `across` wide follows the mean of the water under it, at once."""
        kinds, fields, *_ = self._made()
        vx, vy = self._current
        under = [((a, z, c), f) for (_, a, *_), f in zip(kinds, fields) for c, z in [(math.cos(a), math.sin(a))]]

        def move(rx, ry, lean: bool = True) -> tuple:
            px, py = rx - vx * X.time() if vx else rx, ry - vy * X.time() if vy else ry
            dx = dy = up = lean_x = lean_y = 0.0
            for (_, z, c), (moved, slopes) in under:
                at = c * px + z * py, c * py - z * px
                m = moved(*at, width=across)
                dx, dy, up = dx + c * m[0] - z * m[1], dy + z * m[0] + c * m[1], up + m[2]
                if lean:
                    m = slopes(*at, width=across)
                    lean_x, lean_y = lean_x + c * m[0] - z * m[1], lean_y + z * m[0] + c * m[1]
            if self._shape_by is not None:
                dx, dy, up = (a + b for a, b in zip((dx, dy, up), shaped(self._shape_by, rx, ry)))
                if lean:
                    lean_x, lean_y = (a + b for a, b in zip((lean_x, lean_y), slopes_of(self._shape_by, rx, ry, (.5 * across,) * 2)))
            return dx, dy, up, lean_x, lean_y

        if drifts:
            away = vx * seconds if vx else 0.0, vy * seconds if vy else 0.0
            dx, dy, *more = move(x + away[0], y + away[1])
            return away[0] + dx, away[1] + dy, *more
        return move(*afloat.rest(lambda rx, ry: move(rx, ry, lean=False), x, y))

    def _drawn(self, scene, tiles, seas, asked, depth, now, sun, given) -> tuple:
        """The sheet's formula, and what it looks like."""
        story, chop, states = self._story, self._chop, self._story.states

        def mixed(values: list):
            """A number of each state as the sea has it now."""
            return values[0] if len(values) == 1 else sum((share * float(v) for (share, _), v in zip(now[0], values)), 0.0)

        kinds, fields, lost, peaks, told, told_asked, broken = self._made()
        # What folded before.
        t = X.time() + START
        every = max(.18, .03 * math.sqrt(max(peaks)))
        # Both shaders bring this tracker to the root. The surface supplies its own time to them once.
        moment = at_opening(X.floor(t / every))  # one choice in a frame; the time since it goes on
        begins = [story.once(("begins", j, len(states)), lambda: kept("begins", (said, chop, peaks[j], s.way, s.speed, s.foam), lambda: _fold(s, broken(j), tiles, chop)))
                  for j, (s, said) in enumerate(zip(states, self._said()))]
        ago = (moment + 1.0) * every - t
        then = self._sets(ago)
        boxed = [story.once(("small", i, len(states)), lambda: _field(np.stack([f["small"][i] for f in told]))) for i in range(3)]
        fourth = story.once(("small asked", len(story.asked)), lambda: _field(np.stack([f["small"][0] for f in told_asked]))) if asked else boxed[0]
        ways = [s.way for s in states]
        wind = mixed([math.cos(a) for a in ways]), mixed([math.sin(a) for a in ways])
        turns = [(math.cos(a), math.sin(a)) for a in (*tiles.turns[:3], asked[1] if asked else 0.0)]
        size = W.SMALL * MOMENTS // 4, W.SMALL * (7 if asked else 3)  # as water.slang has them
        boxes = ShaderTexture(SHADERS, "Before", size=size, values=dict(
            **{name: f.column("waves") for name, f in zip(("one", "two", "three", "four"), (*boxed, fourth))}, sets=_filled(then[0]), asked=_filled(then[1]),
            lengths=(*tiles.lengths[:3], asked[0] if asked else 0.0), turns=turns, way=wind, asked_way=turns[3], every=every, depth=depth, chop=chop))
        past = ShaderTexture(SHADERS, "BeforeCopies", size=(size[0], 2 * size[1]), boxes=boxes)
        # The sheet.
        high = max(1.1 * 4 * math.sqrt(f["variance"]) for f in told)
        top = max([high, *(a.height * .8 for a in story.asked)])
        eye, looks = self._before(scene)
        lay = _lay(eye, looks, top, self._size, self._at)
        goers = [*self._goers.values()]
        gone = wakes.Wakes(goers, scene.core.frame, depth, chop) if goers else None
        nu, nv = self._resolution
        parts = [part for _, part in self._splashes]
        for part in parts:
            part.of_sea(self, top)

        def surface(u, v):
            x, y, cell, away = _place(lay, u, v, nu, nv)
            p = [x, y, -away * away / (2 * EARTH)]
            if self._shape_by is not None:
                p = [a + b for a, b in zip(p, shaped(self._shape_by, x, y))]
            x, y = x - self._current[0] * X.time(), y - self._current[1] * X.time()
            for (moved, _), (_, a, *_) in zip(fields, kinds):
                c, z = math.cos(a), math.sin(a)
                m = moved(c * x + z * y, -z * x + c * y, width=cell)
                p = [p[0] + c * m[0] - z * m[1], p[1] + z * m[0] + c * m[1], p[2] + m[2]]
            if gone is not None:
                p = [a + b for a, b in zip(p, gone.lift(x, y, cell))]
            for part in parts:
                p = part.over(p, cell)
            return tuple(p)

        if given is None or isinstance(given, PaintedMaterial):
            slopes = [max(.5 * story.once(("waves of", s), s.waves).slopes - .5 * f["slopes"], .0012) for s, f in zip(states, told)]
            spare = kinds + [(0.0, 0.0)] * (5 - len(kinds))
            squeeze = np.stack([*(np.max([f["small_lost"][i] for f in told], axis=0) for i in range(3)),
                                np.max([f["small_lost"][0] for f in told_asked], axis=0) if asked else np.zeros(8)]) * chop**2

            def looks(kind: str, own: int = -1) -> ShaderMaterial:
                return ShaderMaterial(SHADERS, kind if given is None else "Painted" + kind, values=dict(numbers, own=own), **pictures)

            pictures = dict(smooth=ShaderSampler(wrap="repeat"), past=past, lace=story.once("lace", lambda: ShaderTexture(
                SHADERS, "Lace", size=(2048, 2048), cells=8)))
            numbers = dict(
                **{f"{name}{i}": fields[i if i < len(fields) else 0][j] for i in range(5) for j, name in enumerate(("moved", "slopes"))},
                turns=[(math.cos(k[1]), math.sin(k[1])) for k in spare], lengths=[k[0] for k in spare],
                slope_lost=[tuple(map(float, r)) for r in lost.reshape(-1, 4)],
                squeeze_lost=[tuple(map(float, r)) for r in squeeze.T], adrift=tuple(v * X.time() for v in self._current),
                rain=(self._rain, X.time()), **self._bed(),
                under=mixed(slopes), body=tuple(self.node.read("base_color", k) for k in range(3)), through="#2f8f86", sun=sun[0], sun_light=sun[1], top=top,
                foam=(mixed([b[0] for b in begins]), mixed([b[1] for b in begins]), 5.0, mixed([float(np.clip(.1 * math.sqrt(p), .12, 1.6)) for p in peaks])),
                clock=(t - moment * every, every), wind=wind,
                streaks=mixed([float(np.clip((s.speed - 9) / 11, 0, 1)) * min(s.foam, 1.0) for s in states]), shaped=self._shape_by is not None,
                cells=(1.0 / nu, 1.0 / nv), **_inks(given), **lay, **(gone.told() if gone is not None else story.once("no wakes", wakes.none)),
                **splash.told(parts, story))
            self._look, *splashed = [looks("Worked" if parts else "Stirred" if gone is not None else "Water"), *(looks("Splash", k) for k in range(len(parts)))]
            worn = [look.node for look in (self._look, *splashed)]
        else:
            worn = [self.node.shader] * (1 + len(parts))
        self.__dict__["report"] = (f"peak {np.round(peaks, 1)} m, tiles {np.round([k[0] for k in kinds], 2)}, top {top:.2f} m, every {every:.2f} s, "
                                   f"fold {np.round(begins, 3).tolist()}")
        return trace(surface, 2), worn[0], worn[1:], top

    def _bed(self) -> dict:
        """What the water's shader is told of the ground."""
        n = 512 if self._ground is not None else 1
        colour = self._ground_color
        if not (isinstance(colour, (str, Path)) and Path(colour).suffix.lower() in PICTURES):
            colour = np.full((1, 1, 4), 255, np.uint8)
            colour[..., :3] = np.round(np.array(_color(self._ground_color)) * 255)

        def field():
            w, h = self._size or (1.0, 1.0)
            f = SampledField(Axis(n, -w / 2, w / max(n - 1, 1)), Axis(n, -h / 2, h / max(n - 1, 1)))
            z = np.zeros((n, n))
            if self._ground is not None:
                x, y = np.meshgrid(self._at[0] + np.linspace(-w / 2, w / 2, n), self._at[1] + np.linspace(-h / 2, h / 2, n))
                z = _heights(self._ground, x, y)
            f.constant("height", z)
            return f

        takes = tuple(a * 14 / self._clear for a in TAKES) if self._ground is not None else (-1.0, 0.0, 0.0)
        return dict(ground=self._story.once("ground", field).column("height"), bed=colour, even=ShaderSampler(), clear=takes)

    def _before(self, scene) -> tuple:
        """The camera as the sheet is laid before it: its place, and how far round, how far down, half how high and half how wide
        it looks."""
        camera, node = scene.camera, scene.camera.node
        w, h = scene.core.frame_size
        half = X.tan(0.5 * node.read("vertical_fov"))
        looks = (camera.azimuth, camera.elevation, half, half * (w / h))
        return [node.read("translation", k) for k in range(3)], looks

    def _sun(self, scene) -> tuple:
        """Towards the sun, and its light in lux: the strongest far lamp of the scene."""
        if self._sun_given is not None:
            (a, b, c), light = self._sun_given
            n = math.sqrt(a * a + b * b + c * c)
            return (a / n, b / n, c / n), tuple(map(float, light))
        found, stack = [], [scene.core.root]
        while stack:
            n = stack.pop()
            if isinstance(n, Light) and n.light_kind == N.LIGHT_KINDS["directional"]:
                strong = n.base("illuminance")
                found.append((float(strong) if isinstance(strong, (int, float)) else 1.0, len(found), n))
            stack.extend(n.children)
        if not found:
            return (0.0, 0.0, 1.0), (0.0, 0.0, 0.0)
        sun = max(found, key=lambda f: f[:2])[2]
        x, y, z, w = (sun.read("rotation", k) for k in range(4))
        lux = sun.read("illuminance")
        return (2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)), tuple(sun.read("color", k) * lux for k in range(3))


def _filled(sets: list) -> list:
    return [*sets, *[(0.0, 0.0)] * (SETS - len(sets))]


def _field(stack: np.ndarray) -> SampledField:
    """The waves of a tile, for each state of the sea, as a shader reads them."""
    f = SampledField(Axis(stack.shape[2], 0, 1), Axis(stack.shape[1], 0, 1), Axis(stack.shape[0], 0, 1))
    f.constant("waves", np.stack([stack.real, stack.imag], -1))
    return f


def _fold(s: State, waves: list, tiles: W.Tiles, chop: float) -> tuple[float, float]:
    """How narrow the water has to be drawn together to break, and how soft that bound is: so that as much of the sea breaks as
    under such a wind (Monahan and O'Muircheartaigh 1980: 3.84e-6 U^3.41 of it is white, half of which what folded before)."""
    cover = min(3.84e-6 * s.speed**3.41 * .6 * s.foam, .4)
    if cover <= 0:
        return -9.0, .02
    narrow = W.squeezed(waves, tiles.lengths, chop)
    return float(np.quantile(narrow, cover)), max(.3 * float(narrow.std()), 1e-3)


def _heights(ground: Callable, x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """How high the ground is at places: by a function of arrays, or by a formula, as one gives a surface of the land."""
    from palladion.layout.ink import _Over

    try:
        z = np.asarray(ground(x, y))
        if z.dtype != object:
            return np.broadcast_to(z.astype(float), x.shape)
    except (TypeError, ValueError):
        pass
    of, = trace(lambda u, v: (ground(u, v),), 2)
    return np.broadcast_to(np.asarray(_Over([x.ravel(), y.ravel()], {}).value(of, None), float), (x.size,)).reshape(x.shape)


def _inks(given: PaintedMaterial | None) -> dict:
    """The colours of water that is painted: a material of several has them, and from one the others follow."""
    if given is None:
        return dict(colors=[(0.0, 0.0, 0.0)] * 8, edges=[1.0] * 8, softness=.1, count=0)
    many = given._many
    if many:
        colors, edges, count = given.value("colors"), given.value("edges"), many
    else:
        one = given.value("colors")[0][:3] if not given._own else (.1, .3, .4)
        lighter = [tuple(v + (1.0 - v) * k for v in one) for k in (.4, .92)]
        colors, edges, count = [tuple(v * .5 for v in one), one, *lighter], [.22, .5], 4
    colors = [tuple(c[:3]) for c in colors[:count]]
    if count > 2:  # as many edges as lie between the colours of the water itself
        edges = list(edges[:count - 2]) if many else edges
    return dict(colors=colors + [colors[-1]] * (8 - count), edges=[*edges, *[1.0] * 8][:8], softness=given.value("softness"), count=count)


def _held(v, low, high):
    return X.minimum(X.maximum(v, low), high)


def _lay(eye, looks, top: float, size, at) -> dict:
    """The numbers of `water.slang`'s Sheet."""
    turn, down, half_high, half_wide = looks
    se, ce = X.sin(down), X.maximum(X.cos(down), 1e-3)
    h = eye[2]
    high = X.maximum(h, .5 * top + .05)  # rows are laid out as from here
    reach = PAST_PICTURE * half_high
    first = X.maximum(se + reach * ce, .02) * high / X.maximum(h - top, .15 * high)
    sees = 3570.0 * (X.sqrt(X.maximum(h, 0.0) + .01) + math.sqrt(top)) + 50.0  # the horizon
    if size is not None:
        dx, dy = eye[0] - at[0], eye[1] - at[1]
        sees = X.minimum(sees, X.sqrt(dx * dx + dy * dy) + math.hypot(*size) / 2 + 1.0)
    last = X.minimum(X.maximum((se - reach * ce) * _held((h - top) / high, .3, 1.0), high / sees), .98 * first)
    return dict(foot=(eye[0], eye[1]), ahead=(-X.cos(turn), -X.sin(turn)), looks=(se, ce, PAST_PICTURE * half_wide, high),
                rows=((se - first) / ce, (se - last) / ce, last / first, .8 * top),
                within=(float(at[0]), float(at[1]), *((0.0, 0.0) if size is None else (size[0] / 2, size[1] / 2))), within_turn=(1.0, 0.0))


def _place(lay: dict, u, v, nu: int, nv: int):
    """Sheet.place of `water.slang` as a formula: x, y, how wide a cell is there, and how far from under the camera."""
    (se, ce, wide, high), (b0, b1, flat, past) = lay["looks"], lay["rows"]
    q = X.sqrt(X.sqrt(flat))
    r = 1.0 + (q - 1.0) * v
    r2 = r * r
    b = b0 + (b1 - b0) * ((1.0 - r2 * r2) / (1.0 - flat))
    down = X.maximum(se - b * ce, 1e-7)
    before = 1.0 - v
    before = before * before
    far = high * (ce + b * se) / down - past * before * before
    side = wide * high / down
    aside = (2.0 * u - 1.0) * (side + past)
    (ax, ay), (fx, fy) = lay["ahead"], lay["foot"]
    along = high / (down * down) * ((b1 - b0) * ce / (1.0 - flat) * 4.0 * r2 * r * (1.0 - q)) / nv  # from a row to the next
    cell = X.maximum(2.0 * (side + past) / nu, .6 * along)
    x, y = fx + ax * far + ay * aside, fy + ay * far - ax * aside
    ox, oy, sx, sy = lay["within"]
    if sx:
        x, y = _held(x, ox - sx, ox + sx), _held(y, oy - sy, oy + sy)
    return x, y, cell, X.sqrt(far * far + aside * aside)


def begin(scene) -> None:
    """A sea lies before the camera, so a scene that shows one has a camera of its own from the start. And half of what one
    sees of water is the sky: a scene that says nothing about light has a clear one with a few clouds, and its sun."""
    if not _ALL:
        return
    handles = {id(m): m for m in everything([*scene._handles, *scene._timeline_handles()])}
    here = [sea for sea in list(_ALL) if id(sea) in handles]
    if not here:
        return
    scene.camera._posed = True
    ours = here[0]._story.kept.get("sky")
    stands = any(isinstance(n, Surface) and n.casts_shadows for m in handles.values() if m.node is not None for n, _ in lighting.preorder(m.node))
    if scene.sky is not None and scene.sky is not ours:
        if isinstance(scene.sky, Sky):
            scene.sky._over_water(stands)
        return
    own = {id(m) for m in (ours, *ours._placed_members())} if ours is not None else set()
    lit = any(isinstance(n, Light) for i, m in handles.items() if i not in own and m.node is not None for n, _ in lighting.preorder(m.node))
    if lit and ours is not None:
        scene._handles[:] = [m for m in scene._handles if m is not ours]
        scene.sky = None
    elif not lit and ours is None:
        # A background that the script has said stays what one sees behind the water.
        scene.sky = here[0]._story.once("sky", lambda: ClearSky(clouds=.35, haze=1.5, seen=not scene._own_background))
    if isinstance(scene.sky, Sky):
        scene.sky._over_water(stands)


def place(scene) -> None:
    """Makes what is asked of the seas of `scene`, as it is handed over."""
    riding.place(scene)
    if not _ALL:
        return
    # A later play attaches its surfaces only during presence, after this hook. Prepare their
    # shaders now, but leave attachment to the timeline so they don't appear a frame early.
    played = {id(m) for m in reachable(scene._timeline_handles()) if isinstance(m, Sea)}
    for sea in list(_ALL):
        sea._place(scene, in_play=id(sea) in played)


def settle(scene) -> None:
    """What floats goes on its waves, and what goes through the water says how."""
    riding.settle(scene)
    for sea in list(_ALL):
        sea._settled()


def done(scene) -> None:
    riding.taken_away(scene)
    for sea in list(_ALL):
        sea._taken_away()
