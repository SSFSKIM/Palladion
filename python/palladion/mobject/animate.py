"""`mob.animate`: Manim's builder of a change, as an animation of the timeline (C3 AD5, AD7; owner V3).

`sq.animate.shift(UP).scale(2)` is an `Animation`: `run_time` 1, `rate_func` smooth,
unless `sq.animate(run_time=..., rate_func=..., lag_ratio=...)` gives them, once,
before the first method. It describes a change, not a target copy (AD5): each method
runs when it is written, on a *view* of the handle's family whose reads are the
engine's state when the animation starts (captured reads, AD7: before activation) and
whose edits are recorded, not made. At the compile each node the edits reach gets
progress clips: the composed map `x -> A x + b` of its edits applied to its current
transform, so a chain needs no bookkeeping and two in sequence compose (a scale by 2
then by 3 ends at 6), and each paint setter a tween from the current value.

What Manim interpolates (points along straight lines from start to target) this
equals for moves, scales and stretches. Differences, named:

- A turn turns the object (`AD7`): Manim's `.animate.rotate` carries points along
  chords. The turn is about the composed map's fixed point, so the ends are Manim's.
- Manim builds the target when the line is written; here the reads are the state when
  the animation starts (a `.animate` written before an earlier change of the same
  object starts from that change's end, as a `Succession` of `ApplyMethod` does).
- Reads that need the points themselves (`get_start`, `point_from_proportion`, a
  boundary point) and a read after a turn in the same chain are refused: the engine
  reads boxes, and the box of a turned shape is not the turn of its box. So are edits
  of control points (a warp's, AD8), `z_index`, and a change of a collection's
  members, which is not a value of progress (`Add`, `FadeIn`, `FadeOut`).

A layout container (V8) declares, by `_layout_method(name)`, the methods it turns into
one key pose of its own: the builder keeps those calls, in chain order, and hands
them to the container at the hand-over (`_layout_adopt`), for presence
(`_layout_presence`) and at the compile (`_layout_pose`).

The same views give `mob.live` (reads of the engine's state at each instant, AD6;
edits refused) and `a.always.next_to(b, UP)`, which is `a.next_to(b.live, UP)`.
"""

from __future__ import annotations

import math

import numpy as np

from palladion.theme import constants as C
from palladion.timeline.animation import Animation, Change, _length

from .frame import add, affine_vector
from .style import STROKE_WIDTH_UNIT, _one_value, _paint_color
from .values import Lin, as_point, fold, lin_mid, lin_reduce, point, split_constant

# Manim's methods that change a collection's members or their order.
FAMILY_METHODS = ("add", "insert", "remove", "add_to_back", "sort", "invert", "shuffle", "submobjects")
ANIMATION_ARGS = ("run_time", "rate_func", "lag_ratio", "key")
_TOL = 1e-12


class AnimationBuilder(Animation):
    """`mob.animate`: records Manim's methods as one change of `mob`'s family."""

    def __init__(self, mobject):
        super().__init__(mobject)
        self._views = _Views(captured=True, builder=self)
        self._calls: list[tuple] = []  # every method of the chain, (name, args, kwargs)
        self._layout_calls: list[tuple] = []  # those a layout container makes a key pose of
        self._sealed = False  # animation arguments come once, before the first method
        self._adopted: list | None = None  # the handles the container's adoption brought in

    # -- Manim's builder -----------------------------------------------------------------
    def __call__(self, **kwargs) -> AnimationBuilder:
        if self._sealed:
            raise ValueError("Animation arguments must be passed before accessing methods and can only be passed once")
        self._sealed = True
        for k in kwargs:
            if k not in ANIMATION_ARGS:
                raise TypeError(f".animate({k}=...): `.animate(...)` takes {', '.join(ANIMATION_ARGS)}; {k} belongs to "
                                "another animation (V5's vocabulary)")
        if "run_time" in kwargs:
            self.length = _length(kwargs["run_time"], ".animate.run_time")
        if "rate_func" in kwargs:
            self.rate_func = kwargs["rate_func"]
        if "lag_ratio" in kwargs:
            self.lag_ratio = kwargs["lag_ratio"]
        if "key" in kwargs:
            self.key = kwargs["key"]
        return self

    def __getattr__(self, name: str):
        if name.startswith("_") or "_views" not in self.__dict__:
            raise AttributeError(f"{type(self).__name__!r} object has no attribute {name!r}", name=name, obj=self)
        real = self.mobjects[0]
        layout = getattr(real, "_layout_method", None)
        if layout is not None and layout(name):
            def pose(*args, **kwargs):
                self._layout_calls.append((name, args, kwargs))
                self._calls.append((name, args, kwargs))
                return self

            self._sealed = True
            return pose
        if name in FAMILY_METHODS:
            raise _membership(real, name)
        if "_order" not in self.__dict__:  # the family as Manim's target copy has it, for lag_ratio
            self._order = real.family_members_with_points()
        method = getattr(self._views.view(real), name)  # AttributeError, as Manim's getattr on the target
        if not callable(method):
            raise TypeError(f"`.animate.{name}`: {name} of {type(real).__name__} is not a method")

        def update(*args, **kwargs):
            method(*[self._views.viewed(a) for a in args], **{k: self._views.viewed(v) for k, v in kwargs.items()})
            self._calls.append((name, args, kwargs))
            return self

        self._sealed = True
        return update

    # -- presence and the layout seam (V8) ---------------------------------------------------
    def _presence(self) -> tuple[list, list]:
        real = self.mobjects[0]
        ins, outs = [], []
        for name, args, kwargs in self._layout_calls:
            i, o = real._layout_presence(name, args, kwargs)
            ins.extend(i)
            outs.extend(o)
        return ins, outs

    def introduces_at_end(self):
        return [(h, None) for h in self._presence()[0]]

    def removes(self):
        return self._presence()[1]

    def _handles(self) -> list:
        real = self.mobjects[0]
        named = [a for _, args, kwargs in self._calls for a in (*args, *kwargs.values())]
        from .handle import Mobject

        flat = []
        for a in named:
            flat.extend(a if isinstance(a, (list, tuple)) else [a])
        return [real] + [a for a in flat if isinstance(a, Mobject) and a is not real]

    def _adopt(self) -> None:
        """At the hand-over, before membership settles: a layout container takes the
        members its posed calls name, for the whole scene (V8). Done once it succeeds; a
        hook that fails leaves the container's members as they were, and is asked again
        next time. What it brought in is structure, not presence: those handles are on
        screen from the pose (`_presence`), not from frame 0."""
        if not self._layout_calls or self._adopted is not None:
            return
        from .membership import reachable

        real = self.mobjects[0]
        before, members = reachable([real]), list(real.submobjects)
        try:
            real._layout_adopt(list(self._layout_calls))
        except BaseException:
            real._set_members(members)
            raise
        seen = {id(h) for h in before}
        self._adopted = [h for h in reachable([real]) if id(h) not in seen]

    def _structural(self) -> list:
        """The handles the hand-over attached as structure, not as authored presence."""
        return list(self._adopted or ())

    def _groupable(self) -> bool:
        return not self._layout_calls

    def emit(self, compiler, interval) -> None:
        if self._layout_calls:
            self.mobjects[0]._layout_pose(list(self._layout_calls), interval=interval, rate_func=self.rate_func,
                                          site=self.site)
        super().emit(compiler, interval)

    # -- the changes (AD7) -------------------------------------------------------------------
    def changes(self) -> list[Change]:
        ordered = self.__dict__.get("_order", [])
        count = len(ordered)
        out: list[Change] = []
        for h in self._chain_order():
            v = self._views.views[id(h)]
            index = next((i for i, m in enumerate(ordered) if m is h), 0)
            out.extend(v._changes(self, index, count))
        return out

    def _chain_order(self) -> list:
        """The handles whose views recorded edits, the family's order first."""
        real = self.mobjects[0]
        family = real.get_family()
        seen = {id(h) for h in family}
        views = self._views.views
        rest = [v._real for k, v in views.items() if k not in seen]
        return [h for h in family if id(h) in views] + rest

    def __repr__(self) -> str:
        chain = ".".join(f"{n}(...)" for n, _, _ in self._calls) or "(nothing)"
        return f"<{self.mobjects[0]!r}.animate.{chain}>"


def _membership(real, name: str) -> Exception:
    if name in ("add", "insert", "add_to_back"):
        how = "introduce the new member with `Add(x)` (at once) or `FadeIn(x)`, after adding it to the collection " \
              "before the timeline"
    elif name == "remove":
        how = "take it off screen with `Remove(x)` or `FadeOut(x)`"
    else:
        how = "set the order before the timeline names the collection"
    return TypeError(f"`.animate.{name}(...)` on {real!r} changes its members, which is not a value that moves: {how}"
                     " (a layout container animates its members' slots; a plain collection has none)")


# -- views --------------------------------------------------------------------------------------
class _Views:
    """The views of one `.animate` chain (reads captured when it starts, edits recorded)
    or of `mob.live` (reads of the engine's state at each instant, no edits): one view
    per handle, so a chain's edits accumulate and a family's views are each other's."""

    _CLASSES: dict[tuple, type] = {}

    def __init__(self, *, captured: bool, builder: AnimationBuilder | None = None):
        self.captured, self.builder = captured, builder
        self.views: dict[int, object] = {}
        self.turning: list = []  # the signed angle of a rotate being recorded

    def view(self, handle):
        v = self.views.get(id(handle))
        if v is None:
            v = self._make(handle)
        return v

    def viewed(self, arg):
        """An argument as a method of a view takes it: a handle (or a list of them) as its view."""
        from .handle import Mobject

        if isinstance(arg, Mobject) and not isinstance(arg, _View):
            return self.view(arg)
        if isinstance(arg, (list, tuple)) and any(isinstance(a, Mobject) for a in arg):
            return type(arg)(self.viewed(a) for a in arg)
        return arg

    def _make(self, real):
        key = (type(real), self.builder is None)
        cls = self._CLASSES.get(key)
        if cls is None:
            base = _View if self.builder is not None else _LiveView
            cls = type(f"{type(real).__name__}{base.__name__}", (base, type(real)), {})
            self._CLASSES[key] = cls
        v = object.__new__(cls)
        d = dict(real.__dict__)
        d.pop("_taken_by", None)
        for k in ("_style", "_background"):
            if k in d:
                d[k] = dict(d[k])
        v.__dict__.update(d)
        v.__dict__.update(_vs=self, _real=real, _ops=[], _paint={}, _values={}, _turned=False)
        self.views[id(real)] = v
        v.__dict__["_submobjects"] = [self.view(m) for m in real.submobjects]
        return v


class _View:
    """A handle as it is when the animation starts, whose edits are recorded."""

    # -- what reads see ----------------------------------------------------------------------
    def _carriers(self) -> list:
        return [self._vs.view(m) for m in self._real._carriers()]

    def _carries(self) -> bool:
        return self._real._carries()

    def _has_own_points(self) -> bool:
        return self._real._has_own_points()

    def _geometry_children(self) -> list:
        return [self._vs.view(m) for m in self._real._geometry_children()]

    def get_num_points(self) -> int:
        return self._real.get_num_points()

    def _point_groups(self, anchors: bool) -> list:
        raise NotImplementedError(f"{_caller_name()} under `.animate` reads the points of {self._real!r} as they are "
                                  "when the animation starts: the engine reads their box, not the points; write it "
                                  "as an animation of its own (V5) or read the box (get_center, get_critical_point, "
                                  "width)")

    def _view(self):
        raise NotImplementedError(f"{_caller_name()} under `.animate` reads or edits the control points of "
                                  f"{self._real!r}: a change of the points is a warp (C3 AD8, V5's vocabulary)")

    def _box(self, which: str) -> tuple[list, list]:
        """The box (`"anchor"` or `"points"`) of this carrier's node and descendants as the
        chain has it so far: captured at the start, then the recorded edits."""
        if self._turned:
            return self._turned_box(which)
        node = self._real.node
        c = self._vs.captured
        lo = [Lin.of(node.read_box(which, d, captured=c)) for d in range(3)]
        hi = [Lin.of(node.read_box(which, d + 3, captured=c)) for d in range(3)]
        for op in self._ops:
            if op[0] == "shift":
                v = op[1]
                lo = [_lin_add(lo[d], v[d]) for d in range(3)]
                hi = [_lin_add(hi[d], v[d]) for d in range(3)]
                continue
            L, about = op[1], op[2]
            for d in range(3):
                k = float(L[d, d])
                a, b = _lin_affine(lo[d], k, about[d]), _lin_affine(hi[d], k, about[d])
                lo[d], hi[d] = (a, b) if k >= 0 else (b, a)
        return lo, hi

    def _turned_box(self, which: str) -> tuple[list, list]:
        """The box after a turn in the chain: the box of the turned points, never the turn
        of the box. The points are the path's own, constant in its node's coordinates,
        carried to the scene by the node's world transform captured at the start (any
        clip before may have moved it), then through the chain's edits, and reduced."""
        local = getattr(self._real, "_local_points", None)
        if local is None:
            raise NotImplementedError(
                f"{_caller_name()} after a turn in one `.animate` chain reads the box of {self._real!r} turned, and "
                "its geometry is the build's (not points Python holds): that needs the engine's read of a node's "
                "bounds under an affine map at the capture, which is not in the package yet; write the turn as an "
                "animation of its own before this one (a Succession)")
        node = self._real.node
        c = self._vs.captured
        W = [[node.read_world(4 * col + row, captured=c) for col in range(4)] for row in range(3)]
        pts = []
        for p in np.asarray(local(which == "anchor"), dtype=float):
            x = [add(add(add(W[i][0] * p[0] if p[0] else 0.0, W[i][1] * p[1] if p[1] else 0.0), 0.0), W[i][3])
                 for i in range(3)]  # the path is planar in its node: z is the node's
            for op in self._ops:
                if op[0] == "shift":
                    x = [add(x[d], op[1][d]) for d in range(3)]
                else:
                    x = affine_vector(op[1], x, op[2])
            pts.append(x)
        lo = [lin_reduce([Lin.of(q[d]) for q in pts], True) for d in range(3)]
        hi = [lin_reduce([Lin.of(q[d]) for q in pts], False) for d in range(3)]
        return lo, hi

    def _boxes(self, which: str) -> list:
        return [c._box(which) for c in self._carriers()]

    def get_critical_point(self, direction):
        from .placement import _direction

        direction = _direction(direction)
        boxes = self._boxes("anchor" if self._BOUNDARY_ANCHORS else "points")
        if not boxes:
            return np.zeros(3)
        return point([_extremum(boxes, d, direction[d]).value() for d in range(3)])

    def get_extremum_along_dim(self, points=None, dim: int = 0, key: float = 0):
        if points is not None:
            return super().get_extremum_along_dim(points, dim, key)
        return _extremum(self._boxes("anchor" if self._BOUNDARY_ANCHORS else "points"), dim, key).value()

    def _reduce_across_dimension(self, take_min: bool, dim: int, skip: frozenset = frozenset()):
        values = [(lo if take_min else hi)[dim] for lo, hi in self._boxes("points")]
        # Manim's reduce_across_dimension: a member with no points contributes 0
        values += [Lin(0.0) for m in self._real._geometry_family()
                   if not m._carries() and not m._geometry_children()]
        return lin_reduce(values, take_min) if values else Lin(0.0)

    # -- what edits do -----------------------------------------------------------------------
    def _shift_own(self, v) -> None:
        self._ops.append(("shift", as_point(v, "shift")))

    def _affine_own(self, func, L, about) -> None:
        if L is None:
            raise NotImplementedError(f"{_caller_name()} under `.animate` maps the points of {self._real!r} by a "
                                      "function that is not linear: that is a warp (C3 AD8, V5's vocabulary)")
        turn = self._vs.turning[-1] if self._vs.turning else None
        L = np.asarray(L, dtype=float)
        if turn is None and np.any(np.abs(L - np.diag(np.diag(L))) > _TOL):
            raise NotImplementedError(f"{_caller_name()} under `.animate` is a linear map that is neither a turn nor "
                                      "a scale along the axes (a shear): that is a warp (ApplyMatrix, C3 AD8)")
        self._ops.append(("affine", L, about, turn))
        if turn is not None:
            self._turned = True
        _composed(self)  # refused at the author's line if a node's transform cannot follow

    def _frame_edit(self, L, about, v) -> None:
        if v is not None:
            self._shift_own(v)
        else:
            self._affine_own(None, L, about)

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None):
        from .placement import _direction, _linear_number

        a, axis_ = _linear_number(angle, "rotate"), _direction(axis)
        if abs(axis_[0]) > _TOL or abs(axis_[1]) > _TOL or axis_[2] == 0:
            raise NotImplementedError(f"`.animate.{_caller_name()}` of {self._real!r} about an axis other than OUT turns "
                                      "it out of the plane, which Manim interpolates along chords: write Rotate "
                                      "(V5's vocabulary)")
        self._vs.turning.append(a if axis_[2] > 0 else -a)
        try:
            return super().rotate(angle, axis, about_point=about_point, about_edge=about_edge)
        finally:
            self._vs.turning.pop()

    def _set_members(self, members) -> None:
        raise _membership(self._real, _caller_name())

    def _lower_to_node(self) -> None:
        self._view()

    def _get_paint(self, name: str):
        if name in self._paint:
            v = self._paint[name]
            return v / STROKE_WIDTH_UNIT if name == "stroke_width" and isinstance(v, float) else v
        if not self._paints():
            return self._style[name]
        if name.endswith("color"):
            raise NotImplementedError(f"{_caller_name()} under `.animate` reads the colour {self._real!r} has when "
                                      "the animation starts, which a colour of the SDK cannot hold: set the colour "
                                      "outright")
        v = self._real.node.read(name, 0, captured=self._vs.captured)
        return v * (1 / STROKE_WIDTH_UNIT) if name == "stroke_width" else v

    def _set_paint(self, name: str, value) -> None:
        value = _paint_color(value) if name.endswith("color") else _one_value(value, name)
        if self._paints():
            self._paint[name] = value * STROKE_WIDTH_UNIT if name == "stroke_width" else value
        else:
            self._style[name] = value

    @property
    def z_index(self):
        return self._z_index

    @z_index.setter
    def z_index(self, value) -> None:
        raise NotImplementedError("`.animate.set_z_index(...)`: z_index is not interpolated (Manim sets it at once); "
                                  "set it before the timeline names the object")

    # A tracker's value (tracker.py): read when the animation starts, a target recorded.
    def _get_tracked(self) -> tuple:
        if "value" in self._values:
            return self._values["value"]
        node = self._real.node
        return tuple(node.read("value", i, captured=self._vs.captured) for i in range(2))

    def _set_tracked(self, components: tuple) -> None:
        self._values["value"] = tuple(fold(c) for c in components)

    # -- the clips ----------------------------------------------------------------------------
    def _changes(self, builder: AnimationBuilder, index: int, count: int) -> list[Change]:
        out = []
        node = self._real.node

        def r_of(p):
            return builder.alpha(p, index, count)

        if self._ops:
            out.extend(_placement_changes(self, node, r_of))
        targets = [(name, tuple(float(c) for c in v) if name.endswith("color") else (fold(v),))
                   for name, v in self._paint.items()]
        for prop, target in [*targets, *self._values.items()]:
            numbers = all(isinstance(c, float) for c in target)
            tween = None
            if numbers and (count <= 1 or builder.lag_ratio == 0):
                tween = (_from_current(), target if len(target) > 1 else target[0], builder.rate_func)
            out.append(Change(node, prop, _toward(target, r_of), tween=tween))
        return out


class _LiveView(_View):
    """`mob.live`: the handle read through the engine at each instant (AD6); its reads
    are expressions, never numbers, and it is not edited."""

    def _refuse(self, *_args, **_kwargs):
        raise TypeError(f"{_caller_name()} edits {self._real!r}.live, which is a read of the engine's state: edit "
                        f"{self._real!r} itself (before the timeline), or write its `.animate` form on the timeline")

    _shift_own = _affine_own = _frame_edit = _set_members = _lower_to_node = _set_tracked = _refuse

    def _set_paint(self, name: str, value) -> None:
        self._refuse()

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None):
        self._refuse()

    @property
    def z_index(self):
        return self._z_index

    @z_index.setter
    def z_index(self, value) -> None:
        self._refuse()

    def __repr__(self) -> str:
        return f"{self._real!r}.live"


def _from_current():
    from palladion.core import FROM_CURRENT

    return FROM_CURRENT


def _toward(target: tuple, r_of):
    def value(p, cur):
        r = r_of(p)
        return tuple(add(c, r * add(t, -c)) for c, t in zip(cur, target, strict=True))

    return value


def _composed(v: _View):
    """The composed map of the view's edits, `x -> A x + b`, with the total turn about
    OUT and the first turn's point (None when nothing turns); refused here, at the
    author's line, when a node's transform could not follow it."""
    A = np.identity(3)
    b = [0.0, 0.0, 0.0]
    theta, centre = 0.0, None
    for op in v._ops:
        if op[0] == "shift":
            b = [add(b[i], op[1][i]) for i in range(3)]
            continue
        L, about, turn = op[1], op[2], op[3]
        if turn is not None:
            theta += turn
            if centre is None:
                centre = [fold(c) for c in about]
        A = L @ A
        b = affine_vector(L, b, about)
    k = None
    if centre is not None:  # A's plane part must be k · R(theta), k of either sign
        A2 = A[:2, :2]
        Rt = np.array([[math.cos(theta), -math.sin(theta)], [math.sin(theta), math.cos(theta)]])
        k = math.sqrt(abs(np.linalg.det(A2)))
        if np.max(np.abs(A2 + k * Rt)) < 1e-9 * max(1.0, k):
            k = -k  # a negative scale: the plane turned by a half turn more, kept as the scale's sign
        if not k or np.max(np.abs(A2 - k * Rt)) > 1e-9 * max(1.0, abs(k)) \
                or np.any(np.abs(A[2, :2]) > _TOL) or np.any(np.abs(A[:2, 2]) > _TOL):
            raise NotImplementedError(f"`.animate` on {v._real!r} turns it and stretches it unevenly, which a node's "
                                      "transform cannot hold (a shear): write the stretch as an animation of its "
                                      "own before the turn")
    return A, b, theta, centre, k


def _placement_changes(v: _View, node, r_of) -> list[Change]:
    """The node's translation, angle and scale under the composed map of the view's edits."""
    if node.parent is not None and node.parent.parent is not None:
        raise NotImplementedError(f"`.animate` moves {v._real!r}, whose node is drawn inside another's "
                                  f"({node.parent.type_name}): a move in the scene's coordinates through its owner's "
                                  "transform is not available yet; animate the owner, or move the part before the "
                                  "timeline")
    A, b, theta, centre, k = _composed(v)
    out = []
    if centre is None:  # no turn: Manim's straight lines (a stretch of an unturned node)
        d = np.diag(A).copy()
        out.append(Change(node, "translation", _translation_lines(d, b, r_of)))
        if np.any(np.abs(d - 1) > _TOL):
            stretch = abs(d[0] - d[1]) > _TOL
            if stretch:
                _unturned(node, v)
            out.append(Change(node, "scale", _scale_lines(d, r_of), stretches=stretch))
        return out
    _unturned(node, v, angle_ok=True)
    A2 = A[:2, :2]
    kz = float(A[2, 2])
    M = np.identity(2) - A2
    if abs(np.linalg.det(M)) > 1e-9:  # the map's fixed point: the turn is about it
        Minv = np.linalg.inv(M)
        c = [add(Minv[i, 0] * b[0] if Minv[i, 0] else 0.0, Minv[i, 1] * b[1] if Minv[i, 1] else 0.0)
             for i in range(2)]
        e = [0.0, 0.0]
    else:  # whole turns: about the first turn's point, and what is left a move along a line
        c = centre[:2]
        e = [add(add(add(A2[i, 0] * c[0], A2[i, 1] * c[1]), b[i]), -c[i]) for i in range(2)]
    out.append(Change(node, "translation", _translation_turn(theta, k, kz, c, e, b[2], r_of)))
    out.append(Change(node, "angle", lambda p, cur: (add(cur[0], r_of(p) * theta),)))
    if abs(k - 1) > _TOL or abs(kz - 1) > _TOL:
        out.append(Change(node, "scale", _scale_lines(np.array([k, k, kz]), r_of)))
    return out


def _unturned(node, v: _View, angle_ok: bool = False) -> None:
    """A stretch along the axes is a node's scale only where the node is not turned: its
    base must not be (a turn by a clip is the compile's to refuse)."""
    a = fold(node.base("angle"))
    q = [fold(c) for c in node.base("rotation")]
    turned = not angle_ok and (not isinstance(a, float) or abs(a) > _TOL)
    if turned or any(not isinstance(c, float) or abs(c) > _TOL for c in q[:3]):
        raise NotImplementedError(f"`.animate` stretches {v._real!r}, whose node is turned: in the scene's "
                                  "coordinates that is a shear, which a node's transform cannot hold")


def _translation_lines(d, b, r_of):
    def value(p, cur):
        r = r_of(p)
        out = []
        for i in range(3):
            delta = add((d[i] - 1) * cur[i] if d[i] != 1 else 0.0, b[i])
            out.append(add(cur[i], r * delta) if _nonzero(delta) else cur[i])
        return tuple(out)

    return value


def _scale_lines(d, r_of):
    def value(p, cur):
        r = r_of(p)
        return tuple(cur[i] * add(1.0, r * (d[i] - 1)) if d[i] != 1 else cur[i] for i in range(3))

    return value


def _translation_turn(theta, k, kz, c, e, bz, r_of):
    """About `c` by `r · theta`, scaled by `1 + r (k - 1)`, plus `r · e`; z along a line."""
    from palladion import expr as X

    def value(p, cur):
        r = r_of(p)
        a = r * theta
        cs, sn = X.cos(a), X.sin(a)
        s = add(1.0, r * (k - 1))
        dx, dy = add(cur[0], -c[0]), add(cur[1], -c[1])
        x = add(add(c[0], s * add(cs * dx, -(sn * dy))), r * e[0] if _nonzero(e[0]) else 0.0)
        y = add(add(c[1], s * add(sn * dx, cs * dy)), r * e[1] if _nonzero(e[1]) else 0.0)
        z = add(cur[2], r * add((kz - 1) * cur[2] if kz != 1 else 0.0, bz)) if (kz != 1 or _nonzero(bz)) else cur[2]
        return (x, y, z)

    return value


def _nonzero(v) -> bool:
    v = fold(v)
    return not isinstance(v, (int, float)) or v != 0


def _lin_add(a: Lin, v) -> Lin:
    e, c = split_constant(v)
    if e is None:
        return Lin(a.c + c, a.e)
    return Lin.of(add(a.value(), v))


def _lin_affine(a: Lin, k: float, about) -> Lin:
    """`k (a - about) + about`."""
    e, c = split_constant(about)
    if e is None:
        return Lin(k * (a.c - c) + c, None if a.e is None or k == 0 else (a.e if k == 1 else k * a.e))
    return Lin.of(add(k * add(a.value(), -about) if k != 1 else add(a.value(), -about), about))


def _extremum(boxes, dim: int, key) -> Lin:
    if key < 0:
        return lin_reduce([lo[dim] for lo, _ in boxes], True)
    if key > 0:
        return lin_reduce([hi[dim] for _, hi in boxes], False)
    return lin_mid(lin_reduce([lo[dim] for lo, _ in boxes], True), lin_reduce([hi[dim] for _, hi in boxes], False))


def _caller_name() -> str:
    """The SDK method the author called on the view."""
    from .handle import _authored_method

    return _authored_method()


def live(handle):
    """`handle.live`: its view through the engine (`_LiveView`)."""
    return _Views(captured=False).view(handle)


class Always:
    """`a.always.next_to(b, UP)`, Manim's name for continuous anchoring: the method runs
    once, now, on `a` as a base edit, with each handle among its arguments read live
    (`b.live`), so `a` follows `b` at every instant. `a`'s own reads are its base: it
    keeps the offset from `b` that the method gives its base shape (Manim's updater
    re-reads `a` each frame, which differs only if something else also changes `a`)."""

    def __init__(self, handle):
        self._handle = handle

    def __getattr__(self, name: str):
        if name.startswith("_"):
            raise AttributeError(name)
        method = getattr(self._handle, name)
        views = _Views(captured=False)

        def update(*args, **kwargs):
            method(*[views.viewed(a) for a in args], **{k: views.viewed(v) for k, v in kwargs.items()})
            return self

        return update


__all__ = ["AnimationBuilder", "Always", "FAMILY_METHODS", "live"]
