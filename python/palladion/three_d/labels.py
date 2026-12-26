"""Names on things in space (C3; docs/doperpowers/specs/2026-12-25-names-in-space.md): `scene.camera.labels`, `thing.point_at`.

The build plans all of a shot at once (package.fbs Names) and leaves each name's place, side and strength, and where its
leader ends, as the values of trackers. Here are the words, the leader and the dot, drawn flat in the frame and placed by
those trackers, and what is handed to the build when the scene is compiled."""

from __future__ import annotations

import difflib
import functools
import itertools
import math
from collections.abc import Mapping
from numbers import Real

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.core import Lines
from palladion.core import Tracker
from palladion.core import nodes as N
from palladion.expr import call_site
from palladion.geometry import Dot
from palladion.layout.areas import Area
from palladion.mobject import VGroup, VMobject, in_frame, world
from palladion.mobject.baseline import MIDDLE
from palladion.mobject.effects import Shadow
from palladion.mobject.frame import add, mul
from palladion.mobject.handle import Mobject, family_nodes, is_view
from palladion.mobject.membership import owner_of
from palladion.mobject.owner import Owner
from palladion.mobject.plain_reads import placing
from palladion.mobject.values import Vector, as_point, fold, is_expr
from palladion.tex.matrix import KeyedGroup
from palladion.theme.colors import Color, LiveColor, ManimColor, interpolate_color
from palladion.theme.default import current_theme

FONT_SIZE = 26
_LINE = 2.0  # a leader's width, in Manim's
_DOT = .05
_CLEAR = .075  # between the middle of a dot and the leader's end
_PAD = .08  # between the leader and the words
_SHELF = {"margins": .36, "beside": .22, "on": 0.0}  # how far a leader runs level, from the words
_DARK = "#0E1218", "#FFFFFF"  # what stands behind light ink, and behind dark ink
_IN, _STEP = .3, 1 / 12  # seconds: one part comes on in, and the next begins after
_SERIAL = itertools.count()


def _refuse(message: str, site=None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("NAMES_INVALID", message, *(call_site() if site is None else site)[:2])


class Spot(Vector):
    """A point of a thing, `skull.point_at((x, y, z))`: where it is at each moment, usable as any point that follows
    something, and a key of `scene.camera.labels({...})`."""

    _on = None  # the thing, and the point in its node's own space


def point_at(thing, at) -> Spot:
    """The point `at` of `thing`, in its own space as it was made: it goes with it however it moves, turns or grows."""
    if thing.node is None:
        _refuse(f"{thing!r}.point_at(...): a group has no space of its own: ask one of what it holds")
    p = [fold(v) for v in as_point(at, "a point of a thing")]
    if any(map(is_expr, p)):
        _refuse(f"{type(thing).__name__}.point_at(...): a point of the thing itself, which stays on it: three numbers")
    thing = vars(thing).get("_real", thing)
    return _spot_on(thing, thing._made_at(p))


def _spot_on(thing, own) -> Spot:
    """The point `own` in the space of `thing`'s node."""
    own, node = tuple(map(fold, own)), thing.node
    made = Spot([functools.reduce(add, [mul(node.read_world(4 * c + r), own[c]) for c in range(3) if is_expr(own[c]) or own[c]] + [node.read_world(12 + r)])
                 for r in range(3)])
    made._on = thing, own
    return made


def _is_point(of) -> bool:
    return isinstance(of, (tuple, list, np.ndarray)) and len(of) in (2, 3) and all(
        isinstance(fold(v), Real) or is_expr(fold(v)) for v in of)


class _Place:
    """What a name leads to, one part of it: a node with or without a point, a point of the world (`anchor`), or a place of
    the frame by formula. `trackers`: where the leader ends, and how much of it is seen; the build writes both."""

    def __init__(self, of, camera, who: str):
        from .copies import Copy

        self.at_rest = None  # a point of the world, which in a scene of flat drawings is one of the layout
        self.node = self.point = self.at = self.there = self.whole = self.copy = None
        self.given: list = []  # nodes of its own, which nothing else brings to the scene
        self.end, self.seen = Tracker(label="end"), Tracker(label="seen")
        on = getattr(of, "_on", None)
        if on is not None:
            (thing, own) = on
            self.node, self.point, self.whole = thing.node, own, _outermost(thing)
        elif getattr(of, "seen", None) is not None and not isinstance(of, Mobject):  # a town: what it is says when it is seen
            self._by_formula(_in_frame(camera, camera._glass(), of), of.seen, getattr(of, "room", 0.0))
        elif isinstance(of, Copy):
            copies = vars(of._copies).get("_real", of._copies)
            self.node, self.copy, self.whole = copies.node, copies.rows._row(of._number), _outermost(copies)
            if is_expr(self.copy):
                _refuse(f"{who} leads to a copy whose number changes: a name stays with one, field[17]")
        elif _is_point(of):
            self._at_point(as_point(of, "what a name leads to"))
            self.at_rest = of
        elif isinstance(of, Mobject):
            of = vars(of).get("_real", of)
            nodes = [of.node] if of.node is not None else family_nodes([of], "labels")
            solid = [n for n in nodes if _has_surface(n) or _has_line(n)]
            if len(solid) > 1:
                _refuse(f"{who} leads to {of!r}, a group of {len(solid)} things: give one of them, or several as a tuple, "
                        "{(wheel_1, wheel_2): \"Wheels\"}, for a leader to each")
            if solid and _has_surface(solid[0]):
                self.node, self.whole = solid[0], _outermost(of)
            elif solid:  # lines in space, of which nothing has a surface that the build could look for: the middle of the first
                self._at_point(_spot_on(line := next(m for m in of.get_family() if m._is_line()), line._middle()))
            elif nodes:
                self._by_formula(_in_frame(camera, world.seen_node(of), of.live.get_center()), 1.0, 0.0)
            else:
                _refuse(f"{who} leads to {of!r}, which draws nothing")
        else:
            _refuse(f"{who} leads to {of!r}: give a thing of the scene, a part of one, a point of it (thing.point_at((x, y, z))) "
                    "or a point of the world")

    def _at_point(self, p) -> None:
        self.node, self.point = GroupNode(type_name="Spot"), (0.0, 0.0, 0.0)
        self.node.translation = tuple(p)
        self.given.append(self.node)

    def _by_formula(self, at, seen, room) -> None:
        self.at, self.there = Tracker(label="place"), Tracker(label="there")
        self.at.value, self.there.value = tuple(at[:2]), (seen, room)
        self.given += [self.at, self.there]

    def record(self) -> N.NamePlace:
        return N.NamePlace(end=self.end, seen=self.seen, node=self.node, point=self.point, at=self.at, there=self.there, copy=self.copy)


def _in_frame(camera, node, p) -> tuple:
    """Where the camera sees the point `p` of the layout, `node` being drawn there: names stay out of what `camera.frame` moves."""
    camera._glass()
    a, b, c, d, e, f = (node.read_seen(i) for i in range(6))
    return a * p[0] + c * p[1] + e, b * p[0] + d * p[1] + f


def _in_space(node) -> bool:
    return isinstance(node, N.Surface | N.Camera | Lines) or node.embedding == N.Node.EMBEDDINGS["planar_in_world"] or any(map(_in_space, node.children))


def _has_surface(node) -> bool:
    return hasattr(type(node), "base_color") or any(map(_has_surface, node.children))


def _has_line(node) -> bool:
    return isinstance(node, Lines) or any(map(_has_line, node.children))


def _outermost(h):
    while (up := owner_of(h)) is not None:
        h = up
    return h


class _Words(Owner):
    """What an author gives as a name's words and is no one object, held as one."""


class Label(VGroup):
    """One name, `names["Aorta"]`: its words `label`, and for each part that it leads to a `Leader` in `leaders` and a dot in
    `dots`; `leader` and `dot` are the first ones. `seen` is 1 while its part can be seen and 0 while it is hidden, and goes
    from one to the other as the name does: a value like any other, `wall.set_opacity(1 - .8 * names["Pump"].seen)`."""

    def __init__(self, plan, index: int, words: Mobject, places: list, child_key):
        self._plan, self._index, self.label, self._places = plan, index, words, places
        self._at, self._show = Tracker(label="at"), Tracker(label="show")
        for t in self._written():
            t.planned(site=plan.site)
        ink = _ink(words)
        dark = _behind(ink)
        at, (side, show) = [self._at.read("value", k) for k in range(2)], [self._show.read("value", k) for k in range(2)]
        half = .5 * _extent(words, 0)
        self.leaders, self.dots, self._under = VGroup(), VGroup(), VGroup()
        for k, p in enumerate(places if plan.stand != "on" else ()):
            much = self._strength(show, [p])
            if plan.hidden_opacity > 0:  # no leader to what is out of the frame
                much = much * p.seen.read("value", 1)
            self._lead(k, p, at, side, half, much, ink, dark, child_key)
        _place_words(words, at)
        _strengthen(words, self._strength(show, places))
        if plan.edge and "shadow" not in (vars(words).get("_said_casts") or {}):
            words.set_shadow([Shadow(color=dark, opacity=.9, blur=.035, offset=(0, 0)), Shadow(color=dark, opacity=.55, blur=.1, offset=(0, 0))])
        super().__init__(*self._under, *self.leaders, *self.dots, words)
        for h in self:
            h._label_of = plan, index
            if getattr(h, "_settle_form", None) is None:
                h._settle_form = _settle

    leader = property(lambda self: self.leaders[0] if len(self.leaders) else None)
    dot = property(lambda self: self.dots[0] if len(self.dots) else None)

    @property
    def seen(self):
        return functools.reduce(X.maximum, [p.seen.read("value", 0) for p in self._places])

    def _written(self) -> list:
        return [self._at, self._show, *(t for p in self._places for t in (p.end, p.seen))]

    def _strength(self, show, places: list):
        """How much what leads to `places` shows: the plan's own strength, which goes as they do; of a name that stays, dimmed
        as they are hidden; and of one with several parts, each leader as its own is seen."""
        seen = functools.reduce(X.maximum, [p.seen.read("value", 0) for p in places])
        if self._plan.hidden_opacity > 0:
            return show * (self._plan.hidden_opacity + (1.0 - self._plan.hidden_opacity) * seen)
        return show if len(places) == len(self._places) else show * seen

    def _lead(self, k: int, p: _Place, at, side, half: float, much, ink, dark, child_key) -> None:
        """The dot on a part and the line from it to the words: up to the shelf, then level."""
        end = [p.end.read("value", i) for i in range(2)]
        edge = at[0] - side * (half + _PAD)
        elbow = edge - side * (_SHELF[self._plan.stand] - _PAD)
        across, up = elbow - end[0], at[1] - end[1]
        # The line starts clear of the dot, whose middle is where the elbow would be only for a part right beside its name.
        far = X.maximum(X.sqrt(across * across + up * up), 1e-3)
        first = X.minimum(_CLEAR / far, 1.0)
        corners = [as_point((end[0] + first * across, end[1] + first * up)), as_point((elbow, at[1])), as_point((edge, at[1]))]

        def line(color, width, opacity, name):
            m = VMobject(stroke_color=color, stroke_width=width, stroke_opacity=opacity, fill_opacity=0, cap_style="round",
                          joint_type="round", expression_points=True, key=child_key(f"{name}.{self._index}.{k}"))
            m.set_points_as_corners(corners)
            _strengthen(m, much)
            return m

        color = current_theme().color if ink is None else ink
        if self._plan.edge:
            self._under.add(line(dark, _LINE + 4.0, .5, "edge"))
        self.leaders.add(line(color, _LINE, .9, "leader"))
        spot = as_point(end)
        if self._plan.edge:
            rim = Dot(spot, radius=_DOT + .03, color=dark, fill_opacity=.6)
            _strengthen(rim, much)
            self._under.add(rim)
        dot = Dot(spot, radius=_DOT, color=color, key=child_key(f"dot.{self._index}.{k}"))
        _strengthen(dot, much)
        self.dots.add(dot)

    def _comes_on(self) -> list:
        """What fades in together, one after another: `(drawn, whether it is drawn on from its start)`."""
        lines = [(m, isinstance(m, VMobject) and not isinstance(m, Dot)) for m in (*self._under, *self.leaders)]
        return [[(m, grows) for m, grows in lines if not grows] + [(m, False) for m in self.dots], [x for x in lines if x[1]],
                [(self.label, False)]]


class Labels(KeyedGroup):
    """The names that `scene.camera.labels({...})` gives: `names["Aorta"]`, or `names[heart["aorta"]]`, is one (`Label`), to
    show, fade or colour like any object. `scene.play(P.FadeIn(names))` brings them on one after another, each its dot, its
    leader and its words."""

    def __init__(self, camera, names, *, around=None, within: Area | None = None, beside: bool = False, on: bool = False,
                 hidden_opacity: float = 0.0, font_size: float = FONT_SIZE, color=None, gap: float = .14, buff: float = .35,
                 edge: bool = True, key: str | None = None):
        super().__init__(key=key)
        self._plan = plan = _Plan(camera, around, within, "on" if on else "beside" if beside else "margins", hidden_opacity,
                                  gap, buff, edge)
        if beside and on:
            _refuse("labels(beside=True, on=True): beside their parts or on them, one of the two")
        self._of = _pairs(names)
        for k, (of, words) in enumerate(self._of):
            who = f"the name {words!r}"
            if isinstance(words, str):
                from palladion.text import Text

                words = Text(words, font_size=font_size, key=self.child_key(f"words.{k}"), **({} if color is None else {"color": color}))
            elif color is not None:
                words.set_color(color)
            if words.node is None:
                words = _Words(GroupNode(type_name="Words"), words)
            parts = of if isinstance(of, (tuple, list)) and not _is_point(of) else (of,)
            if not parts:
                _refuse(f"{who} leads to nothing")
            plan.rows.append(Label(plan, k, words, [_Place(p, camera, who) for p in parts], self.child_key))
        self.add(*plan.rows)
        in_frame.fix(self)

    def __getitem__(self, which):
        if isinstance(which, (int, np.integer, slice)):
            return super().__getitem__(which)
        for (of, words), row in zip(self._of, self._plan.rows, strict=True):
            if which is of or which is words or which is row.label or isinstance(which, str) and which == _said(words) or \
                    isinstance(of, (tuple, list)) and (any(which is p for p in of) or isinstance(which, tuple) and _alike(which, of)):
                return row
        known = [w for _, given in self._of if (w := _said(given)) is not None]
        near = difflib.get_close_matches(which, known, 4, .5) if isinstance(which, str) else []
        raise KeyError(f"no name {which!r} is among these: " + ", ".join(map(repr, near or known[:8])) + (" ..." if len(known) > 8 and not near else ""))

    def _comes_on(self) -> list:
        """`(drawn, whether it is drawn on from its start, how many steps after the first)`, for `FadeIn`."""
        return [step for k, row in enumerate(self._submobjects) if isinstance(row, Label) for step in _staged(row, 2 * k)]


def _staged(row: Label, first: int) -> list:
    return [(m, grows, first + i) for i, held in enumerate(row._comes_on()) for m, grows in held]


def stages(subject) -> list | None:
    """What `FadeIn(subject)` brings on part by part, for names; None of anything else."""
    if isinstance(subject, Label):
        return _staged(subject, 0)
    return subject._comes_on() if isinstance(subject, Labels) else None


def _alike(a, b) -> bool:
    return len(a) == len(b) and all(x is y or isinstance(x, Real) and isinstance(y, Real) and x == y for x, y in zip(a, b, strict=True))


def _said(words) -> str | None:
    said = words if isinstance(words, str) else getattr(words, "text", None) or getattr(words, "tex_string", None)
    return said if isinstance(said, str) else None


def _pairs(names) -> list:
    pairs = list(names.items() if isinstance(names, Mapping) else names)
    if not pairs:
        _refuse("scene.camera.labels({}): no names")
    taken = set()
    for pair in pairs:
        if not isinstance(pair, (tuple, list)) or len(pair) != 2:
            _refuse(f"scene.camera.labels takes {{part: words}} or (part, words) pairs, not {pair!r}")
        words = pair[1]
        if not isinstance(words, str) and (not isinstance(words, Mobject) or is_view(words)):
            _refuse(f"a name's words are text or a flat object, not {words!r}")
        if isinstance(words, Mobject):
            if id(words) in taken:
                _refuse(f"{words!r} names two things: give each its own, a copy() of it")
            taken.add(id(words))
    return [tuple(p) for p in pairs]


class _Plan:
    """What one call of `labels` asks of the build."""

    def __init__(self, camera, around, within, stand: str, hidden_opacity, gap, buff, edge: bool):
        self.site, self.serial, self.camera, self.stand, self.edge = call_site(), next(_SERIAL), camera, stand, edge
        for name, v in (("hidden_opacity", hidden_opacity), ("gap", gap), ("buff", buff)):
            if isinstance(v, bool) or not isinstance(v, Real) or not math.isfinite(v) or v < 0 or name == "hidden_opacity" and v > 1:
                _refuse(f"labels({name}={v!r}): a number " + ("from 0 to 1" if name == "hidden_opacity" else "of 0 or more, in units"))
        self.hidden_opacity, self.gap, self.buff = float(hidden_opacity), float(gap), float(buff)
        if within is None:
            t = current_theme()
            within = Area(-t.frame_x_radius + .3, -t.frame_y_radius + .3, t.frame_x_radius - .3, t.frame_y_radius - .3)
        elif not isinstance(within, Area):
            _refuse(f"labels(within={within!r}): an area, P.Area(left, bottom, right, top), or one of a grid's")
        self.area = within.x0, within.y0, within.x1, within.y1
        self.around = None if around is None else list(around) if isinstance(around, (tuple, list)) else [around]
        for h in self.around or ():
            if not isinstance(h, Mobject):
                _refuse(f"labels(around={h!r}): the thing, or things, that names keep clear of")
        self.rows: list[Label] = []

    def _clear_of(self) -> list:
        """The nodes the names keep clear of: what is named, whole."""
        things = self.around if self.around is not None else [p.whole for r in self.rows for p in r._places if p.whole is not None]
        nodes = {id(n): n for h in things for n in ([h.node] if h.node is not None else family_nodes([h], "labels")) if _has_surface(n)}
        return list(nodes.values())

    def hand_over(self, compiler, held: dict) -> None:
        """Gives the build the names of which the scene reaches something: `held`, the words by name's index."""
        rows = [r for r in self.rows if r._index in held]
        core = compiler.core
        if core.timeline is None and not core.intervals():  # a still scene: what the build plans is a clip, which has a time
            core.timeline = core.beat(0, label="names", site=self.site)
        if self.camera.node.parent is None and not any(map(_in_space, core.root.children)):
            for p in (p for r in rows for p in r._places if p.at_rest is not None):
                p.node, p.point, p.given = None, None, []
                p._by_formula(_in_frame(self.camera, self.camera._glass(), as_point(p.at_rest)), 1.0, 0.0)
        for r in rows:
            own = [*r._written(), *(n for p in r._places for n in p.given)]
            core.enroll(*own)
            for n in own:  # an expression that reads one would bring it; not all of them are read
                if n.parent is None:
                    core.root.add(n)
        core.place_names(N.Names(
            names=tuple(N.Name(words=held[r._index].node, at=r._at, show=r._show, places=tuple(p.record() for p in r._places)) for r in rows),
            area=self.area, around=tuple(self._clear_of()), stand=self.stand, keeps_hidden=self.hidden_opacity > 0,
            gap=self.gap, buff=self.buff, site=self.site))


def _settle(compiler) -> None:
    """Every reached part of a name asks for this; each compile hands its names over once, in the order they were made."""
    if vars(compiler).get("_names_handed"):
        return
    compiler._names_handed = True
    plans: dict = {}
    for h in compiler._declaring_handles():
        if (of := vars(h).get("_label_of")) is None:
            continue
        plan, index = of
        held = plans.setdefault(id(plan), (plan, {}))[1]
        words = plan.rows[index].label
        if h is words or index not in held:
            held[index] = words if h is words or "_label_words" not in vars(h) else h
    for plan, held in sorted(plans.values(), key=lambda x: x[0].serial):
        plan.hand_over(compiler, held)


def _place_words(words: Mobject, at) -> None:
    """The middle of the words' box at `at`; of one line of text the middle of its small letters, so that names with and
    without a descender meet their leaders alike."""
    down = 0.0
    with placing(words):
        if words._line_words() is not None:
            try:
                down = float(words.get_center()[1]) - float(words._words_height(MIDDLE))
            except (NotImplementedError, TypeError, ValueError):
                down = 0.0
            if abs(down) > .35 * float(words.length_over_dim(1)):
                down = 0.0
    words.move_to(as_point((at[0], at[1] + down)))
    words.node.settled = True


def _strengthen(m: Mobject, much) -> None:
    m.node.opacity = much
    m.node.settled = True


def _extent(words: Mobject, dim: int) -> float:
    try:
        with placing(words):
            size = float(words.length_over_dim(dim))
    except (NotImplementedError, TypeError, ValueError):
        size = 0.0
    if not math.isfinite(size) or size <= 0:
        _refuse(f"the name {words!r} cannot be measured: give words with ink that stand as they are")
    return size


def _ink(words: Mobject):
    inked = words.family_members_with_points() if words.node is None or isinstance(words, Owner) else [words]
    for m in inked or [words]:
        try:
            c = m.get_color()
            return c if isinstance(c, (Color, LiveColor)) else ManimColor(c)
        except (AttributeError, NotImplementedError, TypeError, ValueError):
            continue
    return None


def _behind(ink):
    """What stands behind ink of that colour; of one that follows a value, as a theme's that changes, what follows it."""
    if ink is None:
        return _DARK[0]
    r, g, b = ink
    light = .2126 * r + .7152 * g + .0722 * b
    if is_expr(light):
        return interpolate_color(ManimColor(_DARK[1]), ManimColor(_DARK[0]), X.minimum(X.maximum((light - .3) * 10.0, 0.0), 1.0))
    return _DARK[int(light < .35)]


__all__ = ["Label", "Labels"]
