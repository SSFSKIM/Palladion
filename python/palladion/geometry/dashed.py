"""Dashed paths: `DashedVMobject` (C3 V4; AD4, AD8).

The engine draws the dashes (C3 AD8, `cpp/curve/dash.h`): a dashed shape is one path
node holding the undashed path's control points and Manim's dash parameters, its count,
ratio and equal lengths as the node's `dash` and its offset, in periods, as the node's
animatable `dash_offset`. So the dashes follow the path wherever the timeline moves it,
and with equal lengths they are placed by exact arc length, where Manim estimates the
length of each curve from ten chords: the two agree on a straight curve whose handles
sit at thirds (Manim's lines and polygon sides: nothing), and elsewhere differ by what
ten chords miss: about 1e-4 units on the arcs and circles of the goldens (5e-5 to 8e-5 on
a unit circle cut in 7 or 15 dashes), and as much as about 0.035 units (about 5 px at
1080p) on a still cubic whose speed varies (V5's measured case).

`manim_dash_pieces` is Manim's own placement, ported from `DashedVMobject.__init__` in
`manim/mobject/types/vectorized_mobject.py` of Manim CE 0.20.1 (MIT; licences in this
directory, NOTICE.md): the control points of each dash as Manim makes them. The reads
Manim answers from its dash submobjects (`DashedLine.get_start`, its handles) use it, and
the goldens compare it with Manim's dashes; the drawing is the engine's.

Differences, named: a base edit that is not a similarity (a stretch) of a shape dashed
by equal lengths places equal lengths on the edited path, where Manim stretches the
dashes it placed (by proportion of curves, `equal_lengths=False`, the two agree).
Manim's dashed shape has no points of its own and holds each dash as a submobject;
here the shape holds the undashed path and has no dash submobjects, so reading its
dashes as members (`dashed[0]`, a loop over it, `len()`, `submobjects`) raises
MANIM_IDIOM at the author's line, and placement reads see the path (on a curve the box
of the dashes and of the path can differ by what the voids leave out). The source's
other members (a rectangle's grid lines) are kept whole, once, where each of Manim's
dashes carries a copy of them. The engine measures a path in its plane, so a path whose
z varies is dashed by the length of its projection, where Manim measures it in space;
the reads are Manim's.
"""

from __future__ import annotations

import itertools
import sys

import numpy as np

from palladion.core import Dash
from palladion.expr import _internal, call_site
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VMobject
from palladion.mobject import manim_math as mm
from palladion.mobject import stepping as _stepping
from palladion.mobject.stepping import CALL
from palladion.mobject.frame import linear_of
from palladion.mobject.values import constant, split_constant
from palladion.mobject.vmobject import _identity
from palladion.theme.colors import WHITE

from ._params import classified

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


def _partial(points: np.ndarray, a: float, b: float) -> np.ndarray:
    """Manim's `pointwise_become_partial` on an array of cubic control points."""
    if a <= 0 and b >= 1:
        return points.copy()
    num_curves = len(points) // 4
    if num_curves == 0:
        return np.zeros((0, 3))
    lower_index, lower_residue = mm.integer_interpolate(0, num_curves, a)
    upper_index, upper_residue = mm.integer_interpolate(0, num_curves, b)
    if lower_index == upper_index:
        return mm.partial_bezier_points(points[4 * lower_index:4 * (lower_index + 1)], lower_residue, upper_residue)
    out = np.empty((4 * (upper_index - lower_index + 1), 3))
    out[:4] = mm.partial_bezier_points(points[4 * lower_index:4 * (lower_index + 1)], lower_residue, 1)
    out[4:-4] = points[4 * (lower_index + 1):4 * upper_index]
    out[-4:] = mm.partial_bezier_points(points[4 * upper_index:4 * (upper_index + 1)], 0, upper_residue)
    return out


def _closed(points: np.ndarray) -> bool:
    return bool(np.allclose(points[0], points[-1], atol=VMobject.tolerance_for_point_equality))


def _subcurve(points: np.ndarray, a: float, b: float) -> np.ndarray:
    """Manim's `get_subcurve`: across a closed path's start, the two parts appended."""
    if _closed(points) and a > b:
        return np.concatenate([_partial(points, a, 1), _partial(points, 0, b)])
    return _partial(points, a, b)


def _curve_length_pieces(curve: np.ndarray) -> np.ndarray:
    """Manim's `get_nth_curve_length_pieces`: ten chords of the curve."""
    f = mm.bezier(curve)
    sampled = np.array([f(a) for a in np.linspace(0, 1, 10)])
    return np.linalg.norm(sampled[1:] - sampled[:-1], axis=1)


def manim_dash_spans(points: np.ndarray, num_dashes: int, dashed_ratio: float, dash_offset: float = 0
                     ) -> tuple[list[float], list[float]]:
    """Where Manim's dashes start and end, as proportions of the path."""
    r, n = dashed_ratio, num_dashes
    if n <= 0:
        return [], []
    closed = _closed(points)
    dash_len = r / n
    if closed:
        void_len = (1 - r) / n
    else:
        void_len = 1 - r if n == 1 else (1 - r) / (n - 1)
    period = dash_len + void_len
    phase_shift = (dash_offset % 1) * period
    pattern_len = 1 if closed else 1 + void_len
    dash_starts = [(i * period + phase_shift) % pattern_len for i in range(n)]
    dash_ends = [(i * period + dash_len + phase_shift) % pattern_len for i in range(n)]
    if not closed:
        if dash_ends[-1] > 1 and dash_starts[-1] > 1:
            dash_ends.pop()
            dash_starts.pop()
        elif dash_ends[-1] < dash_len:  # the last dash would wrap past the end
            if dash_starts[-1] < 1:
                dash_starts.append(0)
                dash_ends.append(dash_ends[-1])
                dash_ends[-2] = 1
            else:
                dash_starts[-1] = 0
        elif dash_starts[-1] > 1 - dash_len:
            dash_ends[-1] = 1
    return dash_starts, dash_ends


def manim_dash_proportions(points: np.ndarray, num_dashes: int, dashed_ratio: float, dash_offset: float = 0,
                           equal_lengths: bool = True) -> list[tuple[float, float]]:
    """Where each of Manim's dashes of the path `points` starts and ends, in the path's own
    parameter (Manim's `alpha`, a proportion of its curves): with equal lengths, the spans
    of length mapped through Manim's ten-chord estimate of each curve's length. On a closed
    path a dash with `a > b` runs across the start: `[a, 1]` then `[0, b]`."""
    points = np.asarray(points, dtype=float).reshape(-1, 3)
    if len(points) < 4:
        return []
    dash_starts, dash_ends = manim_dash_spans(points, num_dashes, dashed_ratio, dash_offset)
    if not equal_lengths:
        return [(float(a), float(b)) for a, b in zip(dash_starts, dash_ends, strict=True)]
    norms = np.array(0)
    for k in range(len(points) // 4):
        norms = np.append(norms, _curve_length_pieces(points[4 * k:4 * (k + 1)]))
    length_vals = np.cumsum(norms)
    ref_points = np.linspace(0, 1, length_vals.size)
    curve_length = length_vals[-1]
    return [(float(np.interp(a * curve_length, length_vals, ref_points)),
             float(np.interp(b * curve_length, length_vals, ref_points)))
            for a, b in zip(dash_starts, dash_ends, strict=True)]


def manim_dash_pieces(points: np.ndarray, num_dashes: int, dashed_ratio: float, dash_offset: float = 0,
                      equal_lengths: bool = True) -> list[np.ndarray]:
    """The control points of each of Manim's dashes of the path `points`."""
    points = np.asarray(points, dtype=float).reshape(-1, 3)
    return [_subcurve(points, a, b)
            for a, b in manim_dash_proportions(points, num_dashes, dashed_ratio, dash_offset, equal_lengths)]


MAX_DASHES = 1 << 20  # the engine's limit (curve::manim_dashes); past it no dash is drawn


def _similar(a: np.ndarray, b: np.ndarray) -> bool:
    """Whether the points `b` are, point by point, one similarity of the points `a`
    (`b_i = s Q a_i + t`, `Q` orthogonal, a mirror included, `s >= 0`) to within rounding:
    1e-9 of the shape's size, and the rounding of coordinates as large as `b`'s."""
    if a.shape != b.shape or not (np.isfinite(a).all() and np.isfinite(b).all()):
        return False
    if len(a) == 0:
        return True
    a0, b0 = a - a.mean(axis=0), b - b.mean(axis=0)
    u, sv, vt = np.linalg.svd(a0.T @ b0)
    q = u @ vt
    norm = float((a0 * a0).sum())
    s = float(sv.sum()) / norm if norm > 0 else 0.0
    tol = 1e-9 * float(np.abs(b0).max()) + 64 * np.finfo(float).eps * float(np.abs(b).max())
    return float(np.abs(b0 - s * (a0 @ q)).max()) <= tol


def emitted_ends(verbs, points) -> tuple[tuple, tuple] | None:
    """The first and last points of a path as the engine reads them (`curve::Spline`): the
    first point given, and the end of the last verb, a close ending where its subpath began
    (None for a path with no point). `points` are the node's, x and y interleaved."""
    if len(points) == 0:
        return None
    xy = [(points[2 * i], points[2 * i + 1]) for i in range(len(points) // 2)]
    consumes = {fb.PathVerb.MoveTo: 1, fb.PathVerb.LineTo: 1, fb.PathVerb.QuadTo: 2, fb.PathVerb.CubicTo: 3,
                fb.PathVerb.Close: 0}
    k, last, start, open_ = 0, xy[0], xy[0], False
    for v in verbs:
        n = consumes[int(v)]
        if v == fb.PathVerb.MoveTo:
            start = last = xy[k]
            open_ = True
        elif v == fb.PathVerb.Close:
            if open_:
                last, open_ = start, False
        else:
            if not open_:  # drawing after a close starts a new subpath where the last ended
                open_ = True
            last = xy[k + n - 1]
        k += n
    return xy[0], last


def manim_line_count(first, last, dash_length: float, ratio: float) -> int | None:
    """Manim's DashedLine count as the engine takes it from a dash length
    (`curve::manim_dash_count`): `max(2, ceil((chord / dash_length) * ratio))` in binary64,
    in that order, the chord from the path's first point to its last (`emitted_ends`) in its
    plane. A count that is not a number is 2; one past the engine's limit is None (no dash
    drawn)."""
    dx, dy = float(last[0]) - float(first[0]), float(last[1]) - float(first[1])
    with np.errstate(all="ignore"):
        count = np.ceil((np.sqrt(np.float64(dx * dx + dy * dy)) / np.float64(dash_length)) * np.float64(ratio))
    if count > MAX_DASHES:
        return None
    return 2 if not count >= 2 else int(count)


def _from_sdk() -> bool:
    """Whether the frame that asked (two up: past the property or dunder) is the SDK's."""
    return _internal(sys._getframe(2).f_code.co_filename)


class _Dashed:
    """What a path drawn dashed shares: its dash set on its node, Manim's dashes read, and
    a refusal of the author's reads of its dashes as members, which it does not have."""

    def _refuse_dashes(self, written: str):
        file, line = call_site()
        raise DiagnosticError(
            "MANIM_IDIOM",
            f"`{written}` reads the dashes of a {type(self).__name__} as Manim's submobjects: here the engine "
            "draws them from the path's dash (its count, ratio and equal lengths, `node.dash`, and its offset, "
            "`node.dash_offset`) and they are not objects. Animate the shape itself, or its dash offset; a tip it "
            "carries is its `tip` or `start_tip`", file, line)

    @property
    def submobjects(self) -> list:
        if not _from_sdk():
            self._refuse_dashes("dashed.submobjects")
        return self._submobjects

    @submobjects.setter
    def submobjects(self, value) -> None:
        if not _from_sdk():
            self._refuse_dashes("dashed.submobjects = ...")
        value = list(value)
        self._assert_valid_submobjects(value)
        self._set_members(value)

    def __getitem__(self, value):
        # Refused from the SDK too: an index into the members is the author's
        # (`next_to(..., index_of_submobject_to_align=0)`), and the SDK walks `_submobjects`.
        self._refuse_dashes("dashed[...]")

    def __iter__(self):
        if not _from_sdk():
            self._refuse_dashes("iterating over dashed (a loop, `*dashed`, LaggedStart(*dashed))")
        return super().__iter__()

    def __len__(self) -> int:
        if not _from_sdk():
            self._refuse_dashes("len(dashed)")
        return super().__len__()

    def split(self) -> list:
        if not _from_sdk():
            self._refuse_dashes("dashed.split()")
        return super().split()

    def _set_dash(self, num_dashes: int, dashed_ratio: float, dash_offset: float, equal_lengths: bool) -> None:
        self.node.dash = Dash(count=max(0, int(num_dashes)), ratio=float(dashed_ratio),
                              equal_lengths=bool(equal_lengths))
        self.node.dash_offset = dash_offset
        # Manim cuts its dashes here, once, and every later edit moves the pieces it cut: the
        # curve each dash starts and ends on, which rounding decides where a dash meets a
        # joint, holds from now on (a shift can move 0.25 to 0.2499999999999999, a sliver of
        # the curve before). The placement it cut by is kept (one copy of the points, no
        # dash read here) for the reads that need that split (`manim_dash_cut`).
        self._dash_made = None
        try:
            made = self._dash_placement()
        except (DiagnosticError, TypeError, ValueError):  # points or an offset that vary: no one cut
            return
        if made is not None:
            pts = np.array(made[0], dtype=float).reshape(-1, 3)
            pts.setflags(write=False)
            self._dash_made = (pts, *made[1:])

    def manim_dash_cut(self) -> list[tuple[float, float]] | None:
        """Each dash's `(a, b)` in the path's parameter as Manim cut it when the shape was
        made: the split among the path's curves that its dashes keep through the edits that
        move the cut pieces. It is given only while the dash (count, ratio, offset, equal
        lengths) is the one it was made with and the path's points are, point by point, one
        similarity of those it was made with (a shift, a turn, a uniform scale, a mirror, to
        within rounding); otherwise, after an edit that re-places the dashes (a stretch,
        points set anew, a reversal, another dash or offset), where no cut was taken or none
        is defined (a count past the engine's limit, a dash period of zero), None."""
        made = getattr(self, "_dash_made", None)
        if made is None:
            return None
        try:
            now = self._dash_placement()
        except (DiagnosticError, TypeError, ValueError):
            return None
        if now is None:
            return None
        pts0, count, ratio, offset, equal = made
        pts1 = np.asarray(now[0], dtype=float).reshape(-1, 3)
        # Exact comparisons of numbers (a NaN offset or ratio equals nothing, so it gives None).
        if (now[1] != count or not float(now[2]) == float(ratio) or not float(now[3]) == float(offset)
                or bool(now[4]) is not bool(equal) or count > MAX_DASHES or not _similar(pts0, pts1)):
            return None
        try:
            with np.errstate(all="raise"):
                return manim_dash_proportions(pts0, count, ratio, offset, equal)
        except (ZeroDivisionError, FloatingPointError, ValueError):
            return None

    def _dash_placement(self):
        """The path's own points (numbers), the count, the ratio, the offset and equal
        lengths the engine places the dashes by; None with no dash (or none drawn)."""
        node = self.node
        dash = node.dash
        if dash is None:
            return None
        if dash.pattern:
            raise ValueError(f"this {type(self).__name__}'s node.dash is a pattern of on and off lengths "
                             f"({dash.pattern}), which Manim's dash reads do not describe: they read a count "
                             "and ratio")
        # in a baked call, the frame's offset (`Node.current`); else the property as it reads
        in_call = _IN_CALL and CALL.get() is not None
        offset = constant(node.current("dash_offset") if in_call else node.dash_offset, "a dash read")
        pts = self._pts
        try:  # the path where it stands, if that is one answer
            if len(pts) and pts.dtype == object:
                pts = np.array(pts, dtype=float)
            ends = emitted_ends(node.verbs, node.points) if dash.dash_length > 0 else None
            if ends is not None:
                ends = tuple((float(x), float(y)) for x, y in ends)
        except DiagnosticError as e:
            raise DiagnosticError(
                e.code, f"a dash read of a {type(self).__name__} whose points vary: the engine places its dashes "
                "on the path at each instant (and, given a dash length, counts them from its chord then), so "
                "where they are has no one answer when the scene is written. Animate the shape itself, or its "
                "dash offset; its dashes follow it", e.file, e.line) from None
        count = dash.count
        if dash.dash_length > 0:  # Manim's DashedLine: counted from the chord (the engine's rule)
            if ends is None:
                return None
            count = manim_line_count(*ends, dash.dash_length, dash.ratio)
            if count is None:
                return None
        return pts, count, dash.ratio, offset, dash.equal_lengths

    def get_dash_proportions(self) -> list[tuple[float, float]]:
        """Each dash's start and end `(a, b)` in the path's own parameter (Manim's `alpha`, a
        proportion of its curves), by the arithmetic `get_dash_pieces` places them with; on a
        closed path a dash with `a > b` runs across the start, `[a, 1]` then `[0, b]`."""
        placement = self._dash_placement()
        return [] if placement is None else manim_dash_proportions(*placement)

    def _manim_dash_pieces(self) -> list[np.ndarray]:
        """Manim's dashes placed as the engine places them: on the path's own points, then
        through the node's constant transform (not the translation an expression gives); in a
        baked call, in the coordinates `Call.points` gives."""
        placement = self._dash_placement()
        if placement is None:
            return []
        node = self.node
        pieces = manim_dash_pieces(*placement)
        if _IN_CALL and (call := CALL.get()) is not None:  # in a baked call, as the call has the path
            return [call.rows(self, p)[0] for p in pieces]
        T = node.translation
        c = np.array([split_constant(v)[1] for v in T])
        L = None if _identity(node) else linear_of(node).T
        return [(p if L is None else p @ L) + c for p in pieces]

    def get_dash_pieces(self) -> list[np.ndarray]:
        """The control points of each dash Manim would hold, in scene coordinates (a
        `Vector` per point where a translation is an expression)."""
        return [self._world(piece) for piece in self._manim_dash_pieces()]


def _dashed_source(vmobject):
    """The path `DashedVMobject` dashes: `vmobject` itself, or for a plot (`ParametricFunction`,
    `FunctionGraph`, `ax.plot(...)`, whose node is the engine's curve) a path of the control
    points Manim's plot holds (`plot.points`, where it stands), which Manim's `DashedVMobject`
    cuts (`get_subcurve` of them, `vectorized_mobject.py` of 0.20.1). A plot whose function or
    range reads a value that varies has no such points: refused by name."""
    if isinstance(vmobject, VMobject) or not hasattr(vmobject, "_construction_points"):
        return vmobject
    if vmobject._varies():
        file, line = call_site()
        raise DashedSourceRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"DashedVMobject({vmobject!r}): Manim cuts its dashes once, from the plot's control points as they are "
            "when the dashes are made, and this plot's function or range reads a value that varies, so it has no "
            "points to cut until the frame is drawn. Dash a plot whose function reads numbers: "
            "`DashedVMobject(ax.plot(lambda x: f(x, v)))`, with `v` the number the value holds where the dashes are "
            "made (a tracker's `tracker.base` before the timeline)", file, line)
    path = VMobject()
    path._set_points(np.array(vmobject.points, dtype=float))
    path.match_style(vmobject, family=False)
    return path


class DashedSourceRefused(DiagnosticError, TypeError):
    """A plot dashed whose points vary (MANIM_FORM_UNSUPPORTED); a TypeError too, as the
    plot's own read of them is."""


class DashedVMobject(_Dashed, VMobject):
    """`vmobject`'s path drawn in `num_dashes` dashes, `dashed_ratio` of it dashed. Its
    tips are kept whole as `tip` and `start_tip`, and its other members whole (none with
    no dashes); each is keyed as its source is under the source's key, else by its role."""

    @classified(
        expression=("dash_offset",),
        structural={
            "num_dashes": "how many dashes it has",
            "dashed_ratio": "the dash pattern the engine draws",
            "equal_lengths": "how the dashes are placed along the path",
        },
        targets=("vmobject",),
        inert=("color",),
    )
    def __init__(self, vmobject, num_dashes: int = 15, dashed_ratio: float = 0.5, dash_offset: float = 0,
                 color=WHITE, equal_lengths: bool = True, **kwargs) -> None:
        self.dashed_ratio = dashed_ratio
        self.num_dashes = num_dashes
        source = _dashed_source(vmobject)  # a plot: a path of its control points
        self._piece_slices = getattr(vmobject, "_piece_slices", ())
        super().__init__(color=color, **kwargs)
        base = source.copy()  # unkeyed, its members too
        sources = dict(zip((id(m) for m in base._submobjects), source._submobjects, strict=True))
        tips: list = []
        if hasattr(base, "pop_tips"):
            roles = {id(getattr(base, r)): r for r in ("tip", "start_tip") if getattr(base, f"has_{r}")()}
            tips = [(roles[id(t)], t) for t in base.pop_tips()._submobjects]
        if self.expression_points:  # the source's own path, which knows where its subpaths close
            self._T = base._T
            self.append_vectorized_mobject(base)
        else:
            self._set_points(base._points)
            self._T = base._T
        self._set_dash(num_dashes, dashed_ratio, dash_offset, equal_lengths)
        self.match_style(vmobject, family=False)
        if "z_index" not in kwargs:  # Manim draws its dashes, copies of the source, at the source's
            self.z_index = vmobject.z_index
        # The source's other members are drawn whole with the dashes (in Manim each dash
        # carries a copy: none when there are no dashes), then its tips, in Manim's order.
        others = list(base._submobjects) if self.node.dash.count > 0 else []
        kept = [(f"member{i}", m) for i, m in enumerate(others)] + [(role, tip) for role, tip in tips]
        self._key_members(vmobject, [(role, sources[id(m)], m) for role, m in kept])
        for role, member in kept:
            if role in ("tip", "start_tip"):  # the others' roles are `member<i>`
                setattr(self, role, member)
            self.add(member)

    def _plot_breaks(self, spans):
        # Manim infers connectivity from proximity. A plot also has
        # explicit pen lifts, even for coincident controls. Preserve them
        # in both the engine path and placement while editing these curves.
        pieces = self._piece_slices
        if len(pieces) < 2 or pieces[-1].stop != len(self._pts):
            return spans
        bounds = sorted({p.start for p in pieces} | {i for i, _ in spans} | {len(self._pts)})
        return list(zip(bounds, bounds[1:]))

    def _structure(self, points):
        return self._plot_breaks(super()._structure(points))

    def _subpath_spans(self):
        return self._plot_breaks(super()._subpath_spans())

    def _reverse_points(self) -> None:
        if len(self._piece_slices) > 1 and self._piece_slices[-1].stop == len(self._pts):
            from palladion.mobject.handle import _guard_edit

            _guard_edit(self)
            n = len(self._pts)
            self._piece_slices = tuple(slice(n - p.stop, n - p.start) for p in reversed(self._piece_slices))
        super()._reverse_points()

    def reverse_direction(self):
        self._reverse_points()
        return self

    def _key_members(self, vmobject, kept) -> None:
        """Keys the kept members' nodes as their sources are under the source's key
        (`d.tip`, `d.grid_x1`), then the rest by role (a copy is unkeyed, and a keyed shape
        keys every node it draws), a role already taken getting the first free `<role>2`,
        `<role>3`, ..."""
        if self.key is None:
            return
        prefix = None if vmobject.key is None else f"{vmobject.key}."
        held, rest = set(), []
        for role, source, member in kept:
            for k, (s, m) in enumerate(zip(source.get_family(), member.get_family(), strict=True)):
                if m.node is None:
                    continue
                if m.key is not None:
                    held.add(m.key)
                elif prefix is not None and s.key is not None and s.key.startswith(prefix):
                    m.node.key = self.child_key(s.key[len(prefix):])
                    held.add(m.key)
                else:
                    rest.append((role if k == 0 else f"{role}.{k}", m))
        for role, m in rest:
            key = next(k for k in (self.child_key(role if i == 1 else f"{role}{i}") for i in itertools.count(1))
                       if k not in held)
            m.node.key = key
            held.add(key)

__all__ = ["DashedVMobject"]
