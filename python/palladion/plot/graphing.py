"""What a coordinate system does with graphs: plots, points on them, lines to them, labels,
areas, Riemann rectangles and slopes (C3 V7, M2). A mixin of `CoordinateSystem`.

Ported from `manim/mobject/graphing/coordinate_systems.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md), operation for operation, and
`binary_search` from `manim/utils/simple_functions.py`.

**Values** (C3 AD3). `input_to_graph_point(x, graph)` of a traced graph is the graph's
function at `x`, so an `x` that reads a tracker gives a point that follows it.

**Constant regions are clipped as the curve is.** An area or a Riemann rectangle is a
closed path; where the graph runs past the box the engine clips a plot to (2^8 frames about the
frame's centre, `functions.py`), the region's polygon is clipped to that box at build
(Sutherland–Hodgman), so its edges keep their slopes. The box is taken about the scene's
origin when the region is made: a region moved afterwards by more than about a thousand
units is not cut again.

**A region whose bounds or graph read a value that varies** is a `MovingRegion`
(`regions.py`): one closed polygon whose vertices are expressions, evaluated by the engine
at each frame, not clipped, placed at its box at the base values. Three differences from
Manim, named:

- *The edge of a traced plot is a second approximation.* A sampled plot instead
  keeps its actual straight segments, cutting the boundary segments at the bounds.
  A single polygon cannot fill across a declared gap. For a trace the area's edge is the
  graph's function at n + 1 fixed fractions of the moving interval, x_i = a + (i/n)(b - a),
  joined by straight lines, while the graph is drawn from the engine's own sampling: the
  two agree within the chord error, not exactly. (Manim's area takes the graph's own
  points.)
- *The vertex count is fixed at build,* where Manim's polygon grows with its interval:
  n = ceil(w / step), w the widest interval the region can take (b - a for bounds that
  are numbers, else the graph's range, else the x axis's) and step the graph's sample
  step, so a narrower interval is denser than Manim's. A count that would pass 4096 is
  built at 4096, and its edge is then coarser than Manim's.
- *A pole inside the interval* leaves its vertex out (the engine's rule for expression
  paths): the fill closes across the pole's two neighbours and the outline is drawn open
  there, where Manim's polygon runs out along the pole and back. Against the constant,
  polygon-clipped form the difference is in the stroke only, in the pole's columns, and
  the fill is equal (`cpp/eval/tests/plot_region_render_test.cpp`).

A bounded area's interval is the bounds within the bounded graph's range, as Manim's; one
Manim refuses at the base values is refused, and one that moves apart later draws nothing
there (every vertex one point); one whose ends Python cannot evaluate (a read of geometry)
is left to that test alone. An edge is the graph as drawn, as the constant area reads it: where the graph has moved relative to its axes since it was plotted, the
function's points at the two ends and, between, the drawn curve over each x of the
interval on the axes, in the order of the graph's parameter (a reflected graph's runs
back), a sample beyond the graph's range no point of the edge; a graph turned or sheared
relative to its axes is refused (its drawn x depends on its y). A rectangle's sign is its plotted point's
coordinate against the base, as Manim's.

Riemann rectangles keep their count. With a fixed step the abscissas are
fixed; with an explicit count they follow the interval endpoints. Each is a rectangle
in the axes' basis, not its scene-aligned bounding box, coloured by the sign of its
height as Manim colours it
(a fill colour that is an expression).

**An area's colours.** Manim's default `get_area` colours (BLUE, GREEN), and any list of
colours, are a gradient across the one shape, which the package does not paint yet: the
area is drawn in one colour, the middle of that gradient by Manim's interpolation. The
difference closes with the gradient paint.
"""

from __future__ import annotations

import math
import weakref
from dataclasses import replace
from functools import cached_property, reduce
from itertools import pairwise

import numpy as np

from palladion import expr as X
from palladion.core import SampledCurve
from palladion.geometry.line import DashedLine
from palladion.mobject import VGroup, VMobject
from palladion.mobject import manim_math as mm
from palladion.mobject.frame import add, mul
from palladion.mobject.in_frame import keeps_with_it
from palladion.mobject.values import fold, pack, split_constant
from palladion.theme.colors import BLACK, BLUE, GREEN, PURE_YELLOW, WHITE, Color
from palladion.theme.constants import DOWN, MED_SMALL_BUFF, PI, RIGHT, UP
from palladion.theme.default import current_theme

from . import _area_edge, tangents
from ._values import constant, contains_expr, varies
from .functions import FunctionGraph, ImplicitFunction, ParametricFunction, _GraphFormula, _PathCapture, _point
from .regions import MovingRegion, at_base
from .scale import LinearBase
from .tangents import GraphLine
from ._strip_sample import OutsideSamples, chord, path_samples, reads_samples, sampler, spans

_BOX_FRAMES = 2 ** 7  # half the clip box, in frames: the engine's curve clip (cpp/eval curve_clip.h)


def binary_search(function, target: float, lower_bound: float, upper_bound: float, tolerance: float = 1e-4):
    """Manim's: the input in the bounds at which `function` meets `target` within
    `tolerance`, or None."""
    lh = lower_bound
    rh = upper_bound
    mh = np.mean(np.array([lh, rh]))
    while abs(rh - lh) > tolerance:
        mh = np.mean(np.array([lh, rh]))
        lx, mx, rx = (function(h) for h in (lh, mh, rh))
        if lx == target:
            return lh
        if rx == target:
            return rh
        if lx <= target <= rx:
            if mx > target:
                rh = mh
            else:
                lh = mh
        elif lx > target > rx:
            lh, rh = rh, lh
        else:
            return None
    return mh


def invert_color(color) -> Color:
    """Manim's `ManimColor.invert` of an opaque colour: one less each component."""
    return Color(tuple(1.0 - float(c) for c in np.asarray(color, dtype=float)[:3]))


def clip_to_box(polygon) -> list:
    """A closed polygon of scene points clipped to the engine's clip box (2^8 frames about
    the frame's centre), Sutherland–Hodgman against its four edges: the edges keep their
    slopes, the cut points lie on the box."""
    theme = current_theme()
    hx, hy = _BOX_FRAMES * theme.frame_width, _BOX_FRAMES * theme.frame_height
    pts = [np.array(p, dtype=float) for p in polygon]
    for axis, sign, edge in ((0, -1, -hx), (0, 1, hx), (1, -1, -hy), (1, 1, hy)):
        inside = (lambda q: q[axis] >= edge) if sign < 0 else (lambda q: q[axis] <= edge)
        out = []
        for k, cur in enumerate(pts):
            prev = pts[k - 1]
            if inside(cur) != inside(prev):
                s = (edge - prev[axis]) / (cur[axis] - prev[axis])
                cut = prev + s * (cur - prev)
                cut[axis] = edge
                out.append(cut)
            if inside(cur):
                out.append(cur)
        pts = out
        if not pts:
            break
    return pts


def _strip_rectangle(corners):
    """Clip the box, not each point: an entirely off-screen strip is empty."""
    from palladion.geometry import Rectangle

    lo, hi = np.min(corners, axis=0), np.max(corners, axis=0)
    theme = current_theme()
    hx, hy = _BOX_FRAMES * theme.frame_width, _BOX_FRAMES * theme.frame_height
    if Rectangle._defaults_changed() or not (-hx <= lo[0] and hi[0] <= hx and -hy <= lo[1] and hi[1] <= hy):
        # The ordinary constructor honours set_default on the shape or
        # any superclass. Keep ordinary placement for poles and clips too.
        from palladion.mobject import VectorizedPoint

        box = clip_to_box([lo, (hi[0], lo[1], lo[2]), hi, (lo[0], hi[1], lo[2])])
        # A zero class default cannot be stretched to a nonzero extent.
        target = VGroup(*map(VectorizedPoint, box or [np.zeros(3)]))
        return Rectangle(width=4., height=2.).replace(target, stretch=True)
    return Rectangle._from_bounds(lo, hi)


def _filled(region, color, opacity):
    """An area, which is its fill even where it starts at opacity 0."""
    return region.set_fill(opacity=1.).set_opacity(opacity).set_color(color)


def _colour_sequence(color) -> bool:
    """Whether `color` is a sequence of colours, not one colour (a Color, a name, or an
    RGB(A) triple of numbers)."""
    if isinstance(color, (Color, str)) or not isinstance(color, (list, tuple, np.ndarray)):
        return False
    return not all(isinstance(c, (int, float, np.number)) for c in color)


def _midpoint_colour(colours) -> Color:
    """The middle of Manim's gradient through `colours` (color_gradient, interpolate_color)."""
    rgbs = [np.asarray(Color(c), dtype=float)[:3] for c in colours]
    if len(rgbs) == 1:
        return Color(tuple(rgbs[0]))
    a = 0.5 * (len(rgbs) - 1)
    i = min(int(a), len(rgbs) - 2)
    return Color(tuple(mm.interpolate_color(rgbs[i], rgbs[i + 1], a - i)))


_REGION_VERTICES_MAX = 4096  # a moving area's edge vertices at most (module docstring)


def _annotation_color(graph):
    """A style default is copied at construction, even for a live attachment."""
    return getattr(graph, "_real", graph).get_color()


def _moving(*graphs) -> bool:
    """Whether a graph among `graphs` reads a value that varies."""
    return any(isinstance(g, ParametricFunction) and g._varies() for g in graphs)


def _traced(f, x, what: str):
    """`f(x)` for an `x` that may be an expression. A number `x` at which `f` divides by
    zero (a fixed sample on a pole) is traced as a constant expression, as the plot traces
    its function, so the pole reaches the engine as a vertex that is not finite. Refused,
    naming why, where `f` needs a number at a moving input."""
    try:
        return f(x)
    except (ZeroDivisionError, OverflowError, FloatingPointError):
        if contains_expr(x):
            raise
        return f(X.lift(x))
    except Exception as e:  # noqa: BLE001 -- the function's own failure on an expression
        if not contains_expr(x):
            raise
        raise TypeError(f"{what}: a bound or a graph varies, so the graph's function is traced at moving inputs, and "
                        f"it needs a number ({type(e).__name__}: {e}): write it with numpy's functions so it "
                        "traces") from e


def _xyz(p) -> list:
    """A point's three components, a missing z 0 (a two-coordinate curve's)."""
    c = list(np.asarray(p, dtype=object).reshape(-1)[:3])
    return c + [0.0] * (3 - len(c))


def _split_diff(a, b):
    """`a - b` as a number where the two differ by one (they share an expression), else None."""
    (ea, ca), (eb, cb) = split_constant(a), split_constant(b)
    return ca - cb if ea is eb else None


def _placed_points(graph, points) -> np.ndarray:
    """Points of `graph`'s function (where the curve is when made, as its control points
    are) through its placement since, its node's transform and its owners', to the scene:
    where its drawn points are, as the constant area's edge reads them."""
    from palladion.mobject.frame import frame_of
    from palladion.mobject.membership import to_scene
    from palladion.mobject.placement import _stack

    if isinstance(points, np.ndarray) and points.ndim == 2 and points.shape[1] == 2:
        rows = np.column_stack((points, np.zeros(len(points))))
    else:
        rows = np.empty((len(points), 3), dtype=object)
        for i, p in enumerate(points):
            rows[i] = _xyz(p)
    return _stack(to_scene(graph, frame_of(graph).map_groups([(rows, (None, None, None))])))


def _diff(a, b):
    """`a - b`, a number where the two share an expression (`_split_diff`)."""
    d = _split_diff(a, b)
    return d if d is not None else fold(a - b)


def _number_or_expr(v):
    """A number (numpy's included) as a float, an expression as itself: numpy's numbers
    compare with an expression elementwise, as arrays."""
    return v if isinstance(v, X.Expr) else float(v)


def _ordered(a, b, take_min: bool):
    """min or max of two values that may be expressions."""
    if not (isinstance(a, X.Expr) or isinstance(b, X.Expr)):
        return min(a, b) if take_min else max(a, b)
    return (X.minimum if take_min else X.maximum)(a, b)



def _plain(y) -> bool:
    """Whether `y` converts as one float64 does in `coords_to_point`'s array of numbers: a
    float, or an integer that a float holds exactly."""
    t = type(y)
    return t is float or t is np.float64 or ((t is int or t is np.int64) and -2**53 <= y <= 2**53)


def _has_cuts(graph):
    """Cuts restrict the input parameter even on a path with no Cartesian ordinate."""
    return getattr(graph, "_has_cuts", False)


def _sampled_plot(graph):
    """A graph or path with a known input per knot, not a bare scene polyline."""
    return (isinstance(getattr(graph, "node", None), SampledCurve)
            and (hasattr(graph, "_path_data") or reads_samples(graph)))


def _restricted(graph):
    return _has_cuts(graph) or _sampled_plot(graph)


def _spans(graph):
    """Retained input intervals in drawing order (data x for y = f(x)), lower end first."""
    return [(min(a, b), max(a, b)) for a, b in _plotted_pieces(graph)]


def _on_trace(graph, read):
    """Keep analytic reads on the captured support. Ordinary traces extrapolate."""
    if not _has_cuts(graph):
        return read
    held = _spans(graph)

    def checked(x):
        x = _fixed(x)
        inside = _on_pieces(held, x)
        if isinstance(inside, X.Expr):
            return X.where(inside, read(x), math.nan)
        if not inside:
            raise OutsideSamples(f"input {x} is outside the plot's pieces {held}: "
                                 "choose an input inside one piece")
        return read(x)

    return checked


class _PlotReader:
    """One operation's view of the data and its coordinate frame. A plain
    query maps data through the original axes at this script line. A live
    attachment takes that same frame at plot time through the curve node's
    world matrix, like CurveAnchor (including the morph safety check)."""

    def __init__(self, graph, axes=None):
        self.view = getattr(graph, "_vs", None) or getattr(axes, "_vs", None)
        # Only a placed geometry read needs _plot_pose. A dataset can still
        # be known when the script cannot prove the last play's placement.
        self.graph = graph._plot_data() if isinstance(graph, ParametricFunction) and self.view is None else graph
        self.formula = self.at_cut(getattr(graph, "_formula", None))
        self.path = hasattr(graph, "_path_data")
        plotted = getattr(graph, "_plotted_on", None)
        self.axes, self.probe = plotted if plotted is not None else (None, None)
        if self.view is not None and self.view.captured and self.probe is not None:
            coords, points = self.probe
            self.probe = coords, tuple(tuple(self.at_cut(v) for v in p) for p in points)

    def at_cut(self, value):
        """Capture graph-owned leaves, not the caller's independent input x."""
        if self.view is None or not self.view.captured or not isinstance(value, X.Expr):
            return value

        def capture(e):
            if e.op == X.Op.Read:
                return X.read(replace(e.owner, captured=True))
            if e.op == X.Op.Time:
                raise NotImplementedError("at_start(plot): absolute time cannot be captured by a property read; "
                                          "drive the plot with a tracker and capture that instead")
            return None

        return X.replace_leaves((value,), capture)[0]

    def data(self, value):
        """Keep a scalar's source dependency even when no placed point is needed.
        The homogeneous weight of an affine world matrix is exactly one; unlike
        a numeric 1 it identifies the source for the timeline's morph check."""
        if self.view is None:
            return value
        return value * self.graph.node.read_world(15, captured=self.view.captured)

    @cached_property
    def ordinate(self):
        graph, formula = self.graph, self.formula
        if formula is not None:
            fixed = not (formula.has_time or formula.has_loop)

            def height(x):
                if fixed and _plain(x):
                    with np.errstate(all="ignore"):  # as `fold`'s evaluation, without building the substitute
                        return float(_AtNumber(x).value(formula, None))
                value, = X.substitute((formula,), {0: x})
                return fold(value)
            return _on_trace(graph, height)

        if reads_samples(graph):  # a sampled plot, or a sampled FunctionGraph's own (x, f(x))
            return sampler(graph)

        return None

    @cached_property
    def components(self):
        graph = self.graph
        if not self.path:
            raise NotImplementedError("no unambiguous input for this curve; use axes.plot_parametric_curve "
                                      "and supply its parameter")
        if isinstance(graph.node, SampledCurve):
            return path_samples(graph)
        return tuple(_on_trace(graph, lambda t, e=self.at_cut(e): _at(e, t)) for e in graph._path_data)

    def require_cartesian(self, what):
        """Strips and two-edge fills share x. A path is usable only when
        its parameter is already x, including between sampled knots."""
        if not self.path:
            return
        g = self.graph
        if not g._polar:
            if not isinstance(g.node, SampledCurve):
                x = g._path_data[0]
                if x.op == X.Op.Param and x.index == 0:
                    return
            else:
                s, t = self.axes.x_axis.scaling, g.scaling
                # A chord is linear in each axis's unscaled units.
                if s is t or (type(s) is type(t) is LinearBase):
                    inputs = np.concatenate([t.function(np.linspace(a, b, span.stop - span.start))
                                             for a, b, span in g._sample_runs()])
                    if np.array_equal(inputs, g._path_data[:, 0]):
                        return
        raise NotImplementedError(f"{what}: a path's parameter is not a shared Cartesian x; "
                                  "use axes.plot with y as a function of x")

    def scalar(self, what):
        """Manim's scalar input function: height, or an uncut polar radius."""
        if self.ordinate is not None:
            return self.ordinate
        if self.path and self.graph._polar and not _has_cuts(self.graph):
            return self.components[-1]
        raise NotImplementedError(f"{what}: no Cartesian ordinate for this parameterized curve; "
                                  "use axes.plot to give y as a function of x with its discontinuities")

    def coords(self, x):
        def values(read):
            return _values_at(lambda t: self.data(read(t)), x)

        if self.ordinate is not None:
            return values(self.ordinate)
        if self.path and self.graph._polar:
            return values(self.components[-1])
        return pack([values(c) for c in self.components])

    def xy(self, x):
        if self.ordinate is not None:
            return x, self.ordinate(x)
        if self.path and self.graph._polar and not isinstance(self.graph.node, SampledCurve):
            r = self.components[0](x)
            return r * np.cos(x), r * np.sin(x)
        return tuple(c(x) for c in self.components[:2])

    def map(self, x, y):
        if self.view is None:
            return self.axes.c2p(x, y) if self.axes is not None else _point(x, y)
        if self.axes is not None:
            if self.probe is None:
                raise NotImplementedError("live plot: no frame at the axes' range ends; "
                                          "plot on axes with finite ends")
            _, (p, q, r) = self.probe
            # The probe's basis spans the axes' ranges *before* scaling.
            def fraction(axis, value):
                a, b = axis.x_range[:2]
                return (axis.scaling.inverse_function(value) - a) / (b - a)

            u, v = fraction(self.axes.x_axis, x), fraction(self.axes.y_axis, y)
            x, y = (p[i] + u * _diff(q[i], p[i]) + v * _diff(r[i], p[i]) for i in (0, 1))
        return self.world(x, y)

    def world(self, x, y, *, direction=False):
        node = self.graph.node

        def w(i):
            return node.read_world(i, captured=self.view.captured)

        return _point(*(w(i)*x + w(4+i)*y + (0. if direction else w(12+i)) for i in (0, 1)))

    def baseline(self, x):
        if self.axes is None:
            return self.map(x, 0.)
        y = self.axes.y_axis
        return self.map(x, self.axes._origin_shift([y.x_min, y.x_max]))

    def projected(self, t):
        """The foot of an endpoint belongs at its actual x, not its parameter."""
        return self.baseline(self.xy(t)[0] if self.path else t)

    def point(self, x):
        if isinstance(x, np.ndarray) and x.ndim:
            if self.ordinate is not None and self.view is None and self.axes is not None:
                return self.axes.c2p(x, self.coords(x))
            return pack(np.asarray([self.point(t) for t in x.flat]).T.reshape(3, *x.shape))
        return self.map(*self.xy(x))


class _AtNumber(X._Eval):
    """A traced formula at a number: its parameter bound in place, the value
    `fold(substitute(...))` gives, an order of magnitude sooner (a read per trapezoid
    point of an antiderivative's every sample)."""

    def __init__(self, x) -> None:
        super().__init__()
        self.x = np.float64(x)

    def value(self, e, frame):
        if e.op == X.Op.Param and e.index == 0:
            return self.x
        if isinstance(self.x, np.ndarray) and e.op in _SCALAR and e.has_param:
            if id(e) not in self.memo:
                args = np.broadcast_arrays(*(self.value(child, frame) for child in e.args))
                elements = map(X._EVAL[e.op], *(arg.flat for arg in args))
                self.memo[id(e)] = np.fromiter(elements, dtype=float, count=args[0].size).reshape(args[0].shape)
            return self.memo[id(e)]
        return super().value(e, frame)


_SCALAR = {X.Op.Sin, X.Op.Cos, X.Op.Tan, X.Op.Exp, X.Op.Log, X.Op.Pow, X.Op.Asin, X.Op.Acos, X.Op.Atan,
           X.Op.Atan2, X.Op.Sinh, X.Op.Cosh, X.Op.Tanh}


def _reads_x_in_loop(e):
    """A loop index cannot be substituted for x under a second binder."""
    stack, seen = [e], set()
    while stack:
        e = stack.pop()
        if id(e) in seen or not e.has_param:
            continue
        seen.add(id(e))
        if e.op == X.Op.Loop and any(u.has_param for u in e.args[len(e.args) // 2:]):
            return True
        stack.extend(e.args)
    return False


def _batchable(formula):
    """Batch IEEE arithmetic; apply the scalar evaluator per libm element.
    Vector approximations may differ by ulps and on exceptional inputs."""
    if formula is None:
        return False
    op = X.Op
    allowed = {op.Add, op.Sub, op.Mul, op.Div, op.Neg, op.Sqrt, op.Abs, op.Floor, op.Ceil, op.Param, op.Const}
    stack, seen = [formula], set()
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        if e.op not in allowed and e.op not in _SCALAR:
            return False
        seen.add(id(e))
        stack.extend(e.args)
    return True


def _values_at(read, x):
    if isinstance(x, np.ndarray) and x.ndim:
        return np.asarray([read(v) for v in x.flat]).reshape(x.shape)
    return read(x)


def _edge_piece(graph, a, b):
    """A single closed fill needs one continuous piece for its entire edge."""
    pieces = _spans(graph)
    if len(pieces) == 1:
        return 0, pieces[0]
    if varies((a, b)):
        raise ValueError("get_area: a moving edge cannot cross a discontinuity; "
                         "plot each continuous piece separately")
    for i, (lo, hi) in enumerate(pieces):
        if lo <= min(a, b) and max(a, b) <= hi:
            return i, (lo, hi)
    raise ValueError("get_area: interval crosses a gap; fill each piece separately")


def _area_reader(graph, axes):
    reader = _PlotReader(graph, axes)
    if reader.path or reader.ordinate is not None:
        return reader.point
    return graph.function


def _strip_reader(axes, graph):
    reader = _PlotReader(graph, axes)
    if reader.ordinate is not None:
        return lambda t: reader.data(reader.ordinate(t))
    if reader.path:
        reader.require_cartesian("get_riemann_rectangles")
        return lambda t: reader.data(reader.xy(t)[1])

    def from_point(x):
        tip = _traced(lambda t: axes.input_to_graph_point(t, graph), x, "get_riemann_rectangles")
        return axes.p2c(tip)[1]

    return from_point


def _formula_slope(formula):
    """dy/dx of a traced plot's captured formula, in its parameter; NaN where the formula
    is not finite (differentiation can drop a domain restriction: log(x) -> 1/x)."""
    from ._derivative import derivative

    slope, = derivative((formula,))
    return X.where(abs(formula) < float("inf"), slope, float("nan"))


def _at(expr, x):
    value, = X.substitute((expr,), {0: x})
    return fold(value)


def _tangent(reader, dx):
    """`x -> (run, rise)`, `graph`'s direction at data x, read from what it captured.
    Without `dx` the tangent itself: a traced plot's formula differentiated, a sampled
    plot's drawn chord (`chord`), neither a step that rounds away at any scale of x. With
    `dx`, Manim's secant to x + dx, which on a restricted plot stays inside the piece that
    holds x (`_secant`). A curve with neither (no Cartesian ordinate, or a formula that
    does not differentiate) takes Manim's secant of 1e-8, unless its cuts
    are in a parameter other than Cartesian x."""
    graph = reader.graph
    sampled = reads_samples(graph)
    if dx is None:
        formula = reader.formula
        if formula is not None:
            try:
                slope = _formula_slope(formula)
            except NotImplementedError:
                pass
            else:
                rise = _on_trace(graph, lambda x: _at(slope, x))
                return lambda x: (1.0, rise(x))
        elif sampled:
            return chord(graph)
        dx = 1e-8
    read = reader.scalar("slope")
    held = _spans(graph) if _restricted(graph) else None
    return lambda x: _secant(read, x, dx, held)


def _line_reader(graph, axes, what) -> _PlotReader:
    reader = _PlotReader(graph, axes)
    if reader.ordinate is None and not reader.path:
        raise NotImplementedError(f"{what} takes a graph the axes plotted from a function, ax.plot(f) or "
                                  f"ax.plot_parametric_curve(f), not {graph!r}. For any other path, TangentLine(path, alpha) "
                                  "is the tangent at a share of its length")
    return reader


def _slopes(reader):
    return None if reader.path else _tangent(reader, None)


def _fits(held, a, b):
    if held is None:
        return True
    lo, hi = _ordered(a, b, True), _ordered(a, b, False)
    return reduce(lambda p, q: p | q, [(lo >= s) & (hi <= e) for s, e in held])


def _secant(read, x, dx, held=None):
    """A secant from x to x + dx, or from x - dx if necessary to stay in one
    piece. Refused (NaN where x varies) if neither interval fits."""
    if held is not None:
        x, dx = _fixed(x), _fixed(dx)
    forward, backward = _fits(held, x, x + dx), _fits(held, x - dx, x)
    if not (isinstance(forward, X.Expr) or isinstance(backward, X.Expr)):
        if forward:
            return x + dx - x, read(x + dx) - read(x)
        if backward:
            return x - (x - dx), read(x) - read(x - dx)
        raise OutsideSamples(f"no secant of width {dx} at x={x} lies inside one piece of the plot (its "
                             f"pieces, in data x, are {held}): give a smaller dx, or omit it")
    y = read(x)
    return (X.where(forward, x + dx - x, x - (x - dx)),
            X.where(forward, read(x + dx) - y, X.where(backward, y - read(x - dx), math.nan)))


def _rise_over_run(vector):
    run, rise = vector
    if isinstance(run, X.Expr) or isinstance(rise, X.Expr):
        return rise / run
    with np.errstate(divide="ignore", invalid="ignore"):
        return float(np.float64(rise) / np.float64(run))


def _derived_pieces(held, scaling, x_range, what):
    """The parameter pieces, on an x axis of `scaling`, of a restricted plot's derivative:
    the plot's pieces (`held`, data x), clipped to `x_range` (parameters) where given. Each
    end is a parameter whose x lies inside its piece: the round trip through a scaling need
    not land on it (log10(1000.) is 2.9999999999999996)."""
    def inside(u, v, up, other):
        # Seek the exact end in either direction (the inverse can round
        # inward too). Otherwise keep the closest parameter on the piece.
        inward = math.inf if u < other else -math.inf
        best = None
        for _ in range(8):
            w = float(scaling.function(u))
            if w == v:
                return u
            if (w > v) == up:
                best = u
                u = math.nextafter(u, -inward)
            elif best is not None:
                return best
            else:
                u = math.nextafter(u, inward)
        if best is not None:
            return best
        raise ValueError(f"{what}: x={v} has no parameter inside this piece; change the x scaling")

    if x_range is not None:
        ends = (float(constant(v)) for v in x_range[:2])
        (a, ua), (b, ub) = sorted((float(scaling.function(u)), u) for u in ends)
    pieces = []
    for lo, hi in held:
        # Clip in data x, then order the parameters (the scale can fall).
        # An isolated endpoint has no drawable width.
        if x_range is not None and (b <= lo or a >= hi):
            continue
        clip_lo = x_range is not None and a >= lo
        clip_hi = x_range is not None and b <= hi
        u1 = ua if clip_lo else float(scaling.inverse_function(lo))
        u2 = ub if clip_hi else float(scaling.inverse_function(hi))
        if u1 == u2:
            continue
        left = u1 if clip_lo else inside(u1, lo, True, u2)
        right = u2 if clip_hi else inside(u2, hi, False, u1)
        start, end = (left, right) if u1 < u2 else (right, left)
        if start < end:
            pieces.append((start, end))
    if not pieces:
        raise ValueError(f"{what}: x_range={x_range} holds no interval of the plot's pieces "
                         f"(in data x, {held}); choose a range overlapping one piece")
    return sorted(pieces)


def _strip_samples(edges, sample, factor, graph, bounded):
    supports = [_spans(g) for g in (graph, bounded) if _has_cuts(g)]
    for x, end in pairwise(edges):
        if sample == "left":
            at = x
        elif sample == "right":
            at = end
        elif sample == "center":
            at = x + .5 * (end - x)
        else:
            raise ValueError("Invalid input sample type")
        edge = end if factor == 1 else x + factor * (end - x)
        # A fixed cell must fit as a whole. For moving cells and paint
        # overlap, clip both edges to the piece containing the sample.
        # No piece there: an empty cell, never a baseline across a gap.
        left = x
        for pieces in supports:
            if not varies((x, end)):
                if not _fits(pieces, x, end):
                    raise OutsideSamples("get_riemann_rectangles: a strip crosses a gap; "
                                         "partition each continuous piece separately")
            lo, hi = math.nan, math.nan
            for a, b in pieces:
                inside = (at >= a) & (at <= b)
                if isinstance(inside, X.Expr):
                    lo, hi = X.where(inside, a, lo), X.where(inside, b, hi)
                elif inside:
                    lo, hi = a, b
                    break
            left, edge = (_ordered(lo, _ordered(t, hi, True), False) for t in (left, edge))
        yield left, edge, at


def _fixed(v):
    """A range end as a float where it is constant, else its expression."""
    return _number_or_expr(v if varies(v) else constant(v))


def _plotted_ends(graph):
    """A graph's first and last x, in plotted coordinates: its parameter's ends through its
    scaling (a log axis's 0..2 is 1..100)."""
    scaling = getattr(graph, "scaling", None)
    identity = scaling is None or (type(scaling) is LinearBase and scaling.scale_factor == 1)
    return tuple(_fixed(t if identity else scaling.function(_fixed(t))) for t in (graph.t_min, graph.t_max))


def _apart(a, b):
    """Whether two ends differ, as a condition where either is an expression."""
    if isinstance(a, X.Expr) or isinstance(b, X.Expr):
        return X.logical_not(X.eq(a, b))
    return a != b


def _common(main, other):
    """The part of `main`'s span (two ends, in the order it runs) inside `other`'s (either
    order): its ends in `main`'s order, and whether it has width. One that is empty or a single
    point collapses onto one point rather than reversing."""
    (a, b), (c, d) = main, other
    lo = _ordered(_ordered(a, b, True), _ordered(c, d, True), False)
    hi = _ordered(_ordered(a, b, False), _ordered(c, d, False), True)
    active = lo < hi
    hi = _ordered(lo, hi, False)
    ascending = a <= b
    if isinstance(ascending, X.Expr):
        return X.where(ascending, lo, hi), X.where(ascending, hi, lo), active
    return (lo, hi, active) if ascending else (hi, lo, active)


def _partition(graph, bounded, x_range, dx, count):
    """The strips' shared edges, and whether they have width: `(edges, active)`, `active` True
    or False where that is fixed, else a condition. Never infer a moving number of paths.

    Without `x_range` the interval is the graph's plotted span, or the part of it the bounded
    graph's covers, run in the graph's direction; empty or one point, it is inactive."""
    if count is not None and dx is not None:
        raise ValueError("get_riemann_rectangles: choose dx or count, not both")
    if x_range is not None:
        a, b = (_fixed(v) for v in list(x_range)[:2])
        active = _apart(a, b)
    elif bounded is None:
        a, b = _plotted_ends(graph)
        active = _apart(a, b)
    else:
        a, b, active = _common(_plotted_ends(graph), _plotted_ends(bounded))
    for end in (a, b):
        if not isinstance(end, X.Expr) and not math.isfinite(end):
            raise ValueError("get_riemann_rectangles: expected finite range ends")
    if varies((a, b)) and count is None:
        raise TypeError("get_riemann_rectangles: dx needs a fixed range. To follow moving bounds, "
                        "pass count=... instead of dx")
    if count is not None:
        if isinstance(count, (bool, np.bool_)) or not isinstance(count, (int, np.integer)) or count <= 0:
            raise ValueError("get_riemann_rectangles: count must be a fixed positive integer")
        count = int(count)
        span = b - a
        fixed = not isinstance(span, X.Expr)
        if fixed and not math.isfinite(span):
            raise ValueError("get_riemann_rectangles: expected a finite range")
        edges = [a]
        for i in range(1, count):
            edge = a + span * (i / count)
            if fixed and active and (edge == edges[-1] or edge == b):
                raise ValueError("get_riemann_rectangles: count exceeds the precision of the interval")
            edges.append(edge)
        edges.append(b)
        return edges, active
    if varies(dx):
        raise TypeError("get_riemann_rectangles: the count of rectangles is fixed when the scene is built, so it "
                        "needs a fixed step: give dx a number, not a value that varies")
    step = .1 if dx is None else constant(dx)
    if not math.isfinite(step) or step == 0:
        raise ValueError("get_riemann_rectangles: dx must be finite and nonzero")
    steps = (b - a) / step
    if not active or steps <= 0:
        return [a], False
    # a, b and step are each rounded, so the quotient is known only to about `slack` (its
    # first-order rounding bound). A last strip narrower than that is rounding, not a strip
    # (1.2 to 1.3 by .1, 2 by 2/49). A slack of a whole step cannot place the edges at all.
    slack = steps * np.finfo(float).eps * ((abs(a) + abs(b)) / abs(b - a) + 3)
    if slack >= 1:
        raise ValueError(f"get_riemann_rectangles: dx={step} is below the precision of a range from {a} to {b}: "
                         "its edges would repeat or skip. Use a larger dx, or count=...")
    n = max(1, math.ceil(steps - slack))
    return [a, *(a + i * step for i in range(1, n)), b], True


@keeps_with_it
class GraphMethods:
    """`CoordinateSystem`'s graphing (Manim's), on a system with `c2p`, `p2c` and axes."""

    num_sampled_graph_points_per_tick = 10

    # -- lines to a point --------------------------------------------------------------------
    def get_line_from_axis_to_point(self, index: int, point, line_func=None, line_config=None, color=None,
                                    stroke_width: float = 2):
        """A line from the projection of `point` on axis `index` to the point (Manim's
        default is a `DashedLine`)."""
        foot = self.get_axis(index).get_projection(point)
        return self._drew(self._projection_line(foot, point, line_func, line_config, color, stroke_width))

    @staticmethod
    def _projection_line(foot, point, line_func=None, line_config=None, color=None, stroke_width=2):
        if line_func is None:
            line_func = DashedLine
        line_config = dict(line_config) if line_config is not None else {}
        if color is None:
            color = current_theme().color
        line_config["color"] = color
        line_config["stroke_width"] = stroke_width
        return line_func(foot, point, **line_config)

    def get_vertical_line(self, point, **kwargs):
        return self.get_line_from_axis_to_point(0, point, **kwargs)

    def get_horizontal_line(self, point, **kwargs):
        return self.get_line_from_axis_to_point(1, point, **kwargs)

    def get_lines_to_point(self, point, **kwargs) -> VGroup:
        return VGroup(self.get_horizontal_line(point, **kwargs), self.get_vertical_line(point, **kwargs))

    # -- graphing ----------------------------------------------------------------------------
    def _drew(self, mob):
        """Notes a thing drawn on these axes and returns it: the name of a point keeps off them all
        (`CurveLabels`). A copy of the axes has none: what is drawn on it are copies too."""
        ax = self.__dict__.get("_real", self)  # `ax.live`
        ax.__dict__.setdefault("_on_axes", []).append((weakref.ref(ax), weakref.ref(mob)))
        return mob

    def _drawn(self) -> list:
        """What was drawn on these axes so far and still exists, in the order it was made."""
        return [m for at, ref in self.__dict__.get("_on_axes", ()) if at() is self and (m := ref()) is not None]

    def _plot(self, function, x_range=None, use_vectorized: bool = False, colorscale=None, colorscale_axis: int = 1,
              samples: int | None = None, key: str | None = None, **kwargs) -> ParametricFunction:
        if getattr(self, "_live_ranges", False):
            if samples is not None or kwargs.get("discontinuities") is not None or colorscale:
                raise ValueError("Axes.plot with LiveRange traces a continuous function. Omit samples=, "
                                 "discontinuities= and colorscale=; plot continuous pieces separately")
            return self._drew(self._window_plot(function, x_range, key, **kwargs))
        t_range = list(np.array(self.x_range, dtype=float))
        if x_range is not None:
            t_range[: len(x_range)] = list(x_range)  # an end may be an expression: the plot's reveal
        if x_range is None or len(x_range) < 3:
            # The third term of an axis's range is its tick step; for a function, a sample step.
            t_range[2] /= self.num_sampled_graph_points_per_tick
        if colorscale:
            raise NotImplementedError("a colorscale strokes one curve with a gradient, which the package does not "
                                      "draw yet: plot the pieces in their colours")
        formula = _GraphFormula(function)
        graph = ParametricFunction(lambda t: self.coords_to_point(t, formula(t)), t_range=t_range,
                                   scaling=self.x_axis.scaling, use_vectorized=use_vectorized, samples=samples,
                                   key=key, _held=self._held_samples(function), **kwargs)
        graph.underlying_function = function
        graph._formula = formula.expression if hasattr(graph.node, "components") else None
        graph._plotted_on = (self, self._probe())  # where the axes were (a moving area's edge, `_drawn_map`)
        return self._drew(graph)

    def _window_plot(self, function, x_range, key, **kwargs):
        a, b = self.x_range[:2]
        lo, hi = self.y_range[:2]
        step = ()
        if x_range is not None:
            a, b, _ = _common(x_range[:2], (a, b))
            step = x_range[2:3]
        formula = _GraphFormula(function)
        _traced(formula, X.param(), "Axes.plot with LiveRange")

        def point(x):
            # Nonfinite runs lift the pen. Clamping y instead would draw a
            # horizontal stroke along the frame for the whole missing run.
            y = formula(x)
            return self.c2p(x, X.where((y >= lo) & (y <= hi), y, math.nan))

        graph = ParametricFunction(point, t_range=(a, b, *step), key=key, **kwargs)
        graph.underlying_function = function
        graph._formula = formula.expression
        graph._windowed = True
        graph._window = self._window_corners(), x_range
        graph._plotted_on = (self, self._probe())
        return graph

    def _window_corners(self) -> list:
        """The ends of the two axes as they stand: they do not follow the window."""
        x, y = self.get_x_axis(), self.get_y_axis()
        return [x.get_start(), x.get_end(), y.get_start(), y.get_end()]

    def _window_area(self, graph, x_range, color, opacity, **kwargs):
        then, domain = graph._window
        for at, drawn in zip(self._window_corners(), _placed_points(graph._plot_pose(), then)):
            if any((off := constant(_diff(drawn[i], at[i]))) is None or abs(off) > 1e-9 for i in range(2)):
                raise NotImplementedError("get_area with LiveRange: the graph was moved off its axes since it was plotted. "
                                          "Move them as one, VGroup(ax, graph), or put the change in the function you plot")
        a, b = graph.t_min, graph.t_max
        if x_range is not None:
            a, b, _ = _common(x_range, (a, b))
        lo, hi = self.y_range[:2]
        n = 128
        if domain is not None and len(domain) > 2:  # its step, over the most of it the window ever shows
            view = self.get_x_axis()._range_view
            widest = max(d - c for c, d in ([self.x_range[:2]] if view is None else view.stops))
            for c, d in (domain[:2], (a, b) if x_range is None else x_range[:2]):
                if (width := constant(_diff(d, c))) is not None:
                    widest = min(widest, abs(width))
            n = max(1, min(_REGION_VERTICES_MAX, math.ceil(widest / abs(constant(graph.t_step)) - 1e-9)))

        def point(x, y):
            return self.c2p(x, X.minimum(hi, X.maximum(lo, y)))

        # Trace the clipped edge once; the samples share the transform and
        # the plot's original formula even if the Python closure has changed.
        u = X.param()
        x = a + u * (b - a)
        y, = X.substitute((graph._formula,), {0: x})
        edge = tuple(map(X.lift, point(x, y)[:2]))
        feet = point(a, 0.), point(b, 0.)

        def whole(edges) -> list:
            points = [feet[0], *edges[0], feet[1]]
            if domain is None and x_range is None:
                return points
            return [[X.where(X.eq(a, b), math.nan, v) for v in p[:2]] for p in points]  # out of the window: no outline either

        points = whole([[X.substitute(edge, {0: X.const(i / n)}) for i in range(n + 1)]])
        if _colour_sequence(color):
            color = _midpoint_colour(color)
        region = _filled(MovingRegion(points, **kwargs), color, opacity)
        leaf = _area_edge.input_leaf()
        region._edges = _area_edge.Edges(0., 1., [_area_edge.Side(leaf, X.substitute(edge, {0: leaf}), self._area_room())], whole, n,
                                         site=X.call_site())
        return region

    def _held_samples(self, function):
        """For the samples a plot takes while it is made: `ts -> points`, each row
        `coords_to_point(t, function(t))` bit for bit, the axes read once for the plot (where
        they are when it is made, as every sample reads them) and the rows converted as one
        array, `function` still called once a parameter, in order. Where a value is not a
        plain number (an expression, an array) the samples are converted one at a time, as
        the plot's function converts them. None where the axes cannot be read once
        (`Axes._held_map`)."""
        held = getattr(self, "_held_map", None)
        points = held() if held is not None else None
        if points is None:
            return None

        def samples(ts):
            ys = [function(t) for t in ts]
            if all(_plain(y) for y in ys):
                return points(ts, ys)
            traced = [isinstance(y, X.Expr) and y.type == X.Type.F64 for y in ys]
            if type(self.y_axis.scaling) is LinearBase and all(t or _plain(y) for t, y in zip(traced, ys)) and \
                    (values := X._numbers(ys)) is not None:  # constant expressions among them
                return points(ts, values, np.array(traced))
            out = [self.coords_to_point(t, y) for t, y in zip(ts, ys, strict=True)]
            return [p if contains_expr(p) else np.asarray(p) for p in out]  # as ParametricFunction's function

        return samples

    def _probe(self):
        """Three points of the axes as they are now, at coordinates the axes define (each
        axis's range start and end, through its scaling, so a log axis's are defined): how
        they have moved since is how the points `c2p` gives have (`_drawn_map`). `(coords,
        points)`; a point may hold an expression (axes a value moves). None where a point
        has no value there."""
        sx, sy = self.get_x_axis().scaling.function, self.get_y_axis().scaling.function
        (x0, x1), (y0, y1) = self.x_range[:2], self.y_range[:2]
        coords = ((sx(x0), sy(y0)), (sx(x1), sy(y0)), (sx(x0), sy(y1)))
        pts = []
        for c in coords:
            try:
                q = np.asarray(self.c2p(*c), dtype=object).reshape(-1)
            except Exception:  # noqa: BLE001 -- a scaling with no point there
                return None
            if any(not np.isfinite(split_constant(v)[1]) for v in q):
                return None
            pts.append(q)
        return coords, tuple(pts)

    def plot_implicit_curve(self, func, min_depth: int = 5, max_quads: int = 1500, **kwargs) -> ImplicitFunction:
        x_scale = self.get_x_axis().scaling
        y_scale = self.get_y_axis().scaling
        graph = ImplicitFunction(func=(lambda x, y: func(x_scale.function(x), y_scale.function(y))),
                                 x_range=self.x_range[:2], y_range=self.y_range[:2], min_depth=min_depth,
                                 max_quads=max_quads, **kwargs)
        (graph.stretch(self.get_x_unit_size(), 0, about_point=np.zeros(3))
         .stretch(self.get_y_unit_size(), 1, about_point=np.zeros(3))
         .shift(self.get_origin()))
        return self._drew(graph)

    def plot_field(self, field, **colours):
        """The numbers of a `P.Field` in colours where the axes have their places, as far as the axes go: `axes.plot_field(heat, palette="magma")`.
        It takes what `P.FieldPaint` takes, or one that is made, which it then follows. As a plot it is no part of the axes: add it before them, so
        that they stand on it."""
        from palladion.geometry import Rectangle
        from palladion.shader import FieldPaint

        paint = field if isinstance(field, FieldPaint) else FieldPaint(field, **colours)
        if colours and paint is field:
            raise TypeError(f"plot_field({next(iter(colours))}=...): the paint that was given says that itself")
        if any(type(a.scaling) is not LinearBase for a in (self.get_x_axis(), self.get_y_axis())):
            raise ValueError("plot_field: a field's places are even, and an axis here isn't: give the axes even scales, or read the field on their own grid, "
                             "`P.Field(field(*np.meshgrid(xs, ys)), ...)`")
        part = paint.reaches()  # along an axis that the field hasn't, all of these axes
        (a, b), (c, d) = (tuple(map(float, r[:2])) if own is None else own for own, r in zip(part, (self.x_range, self.y_range)))
        x0, x1, y0, y1 = max(a, self.x_range[0]), min(b, self.x_range[1]), max(c, self.y_range[0]), min(d, self.y_range[1])
        if x0 >= x1 or y0 >= y1:
            raise ValueError(f"plot_field: the field lies from {a:g} to {b:g} along x and from {c:g} to {d:g} along y, and the axes show none of that")
        low, high, right = (self.c2p(*p) for p in ((x0, y0), (x1, y1), (x1, y0)))
        if contains_expr(low) or contains_expr(high):
            raise ValueError("plot_field: these axes stand where a value says; make the plot before they do, and move both as a group")
        low, high, right = (np.asarray(p, float) for p in (low, high, right))
        if abs(right[1] - low[1]) > 1e-6 or abs(right[0] - high[0]) > 1e-6 or right[0] <= low[0] or high[1] <= right[1]:
            raise ValueError("plot_field: these axes are turned; make the plot before they are, and turn both as a group")
        crop = {n: ends for n, own, ends in zip("xy", part, ((x0, x1), (y0, y1))) if own is not None and ends != own}
        if crop:  # the paint that was given may lie on other shapes
            paint = paint.with_view(paint.file, paint.node.type_of, crop) if paint is field else paint.set(**crop)
        box = Rectangle(width=high[0] - low[0], height=high[1] - low[1], fill_color=paint, fill_opacity=1, stroke_width=0)
        return self._drew(box.move_to((low + high) / 2))

    def plot_parametric_curve(self, function, use_vectorized: bool = False, **kwargs) -> ParametricFunction:
        graph = ParametricFunction(_PathCapture(self, function, False), use_vectorized=use_vectorized, **kwargs)
        graph.underlying_function = function
        graph._plotted_on = (self, self._probe())
        return self._drew(graph)

    def plot_polar_graph(self, r_func, theta_range=None, **kwargs) -> ParametricFunction:
        theta_range = theta_range if theta_range is not None else [0, 2 * PI]
        graph = ParametricFunction(_PathCapture(self, r_func, True), t_range=theta_range, **kwargs)
        graph._plotted_on = (self, self._probe())
        graph.underlying_function = r_func
        return self._drew(graph)

    # -- points on a graph -------------------------------------------------------------------
    def input_to_graph_point(self, x, graph):
        """Evaluate the captured formula or sampled chord on the plot's axes.
        A transform of the graph alone does not change its input function.
        On a parametric or polar plot x is the parameter. Sampled plots
        and cut traces have no value outside their pieces."""
        reader = _PlotReader(graph, self)
        if reader.ordinate is not None or reader.path or _has_cuts(graph):
            return reader.point(x)
        alpha = binary_search(function=lambda a: self.point_to_coords(graph.point_from_proportion(a))[0], target=x,
                              lower_bound=0, upper_bound=1)
        if alpha is not None:
            return graph.point_from_proportion(alpha)
        raise ValueError(f"x={x} not located in the range of the graph ([{self.p2c(graph.get_start())[0]}, "
                         f"{self.p2c(graph.get_end())[0]}])")

    def input_to_graph_coords(self, x, graph) -> tuple:
        return x, _PlotReader(graph, self).coords(x)

    def i2gc(self, x, graph) -> tuple:
        return self.input_to_graph_coords(x, graph)

    def i2gp(self, x, graph):
        return self.input_to_graph_point(x, graph)

    def get_graph_label(self, graph, label="f(x)", x_val=None, direction=RIGHT, buff: float = MED_SMALL_BUFF,
                        color=None, dot: bool = False, dot_config: dict | None = None):
        """Manim's label. Without `x_val` it stands at the first of 100 inputs, right to
        left over the plot, whose point is below the top of the frame (`_label_point`).
        An `x_val` outside a sampled plot's or cut trace's pieces is refused."""
        from palladion.geometry import Dot

        from .axes import _shift_onto_screen

        if dot_config is None:
            dot_config = {}
        if color is None:
            color = _annotation_color(graph)
        label_object = self.x_axis._create_label_tex(label).set_color(color)
        if x_val is None:
            point = _label_point(self, graph)
        else:
            point = self.input_to_graph_point(x_val, graph)
        label_object.next_to(point, direction, buff=buff)
        _shift_onto_screen(label_object)
        if dot:
            dot = Dot(point=point, **dot_config)
            label_object.add(dot)
            label_object.dot = dot
        return label_object

    # -- calculus ----------------------------------------------------------------------------
    def get_riemann_rectangles(self, graph, x_range=None, dx: float | None = None, input_sample_type: str = "left",
                               stroke_width: float = 1, stroke_color=BLACK, fill_opacity: float = 1,
                               color=(BLUE, GREEN), show_signed_area: bool = True, bounded_graph=None,
                               blend: bool = False, width_scale_factor: float | None = None, *,
                               count: int | None = None) -> VGroup:
        """Partition x_range into count equal strips, or use a fixed step dx (default .1).

        With count the endpoints can move. Both graphs are sampled at the same
        left, center or right abscissa. The dx form shortens the last strip as
        necessary; it keeps the historical 1.001 paint overlap. The count form
        defaults to exact widths. A paint overlap never changes the sample.
        Fixed cells cannot cross gaps; moving paint is clipped to the piece
        holding the sample, on each of the two graphs.
        """
        if getattr(self, "_live_ranges", False):
            raise ValueError("Riemann rectangles need fixed axes, not a LiveRange. Use get_area(graph) for a moving fill")
        edges, active = _partition(graph, bounded_graph, x_range, dx, count)
        reader = _PlotReader(graph, self)
        moving = (reader.view is not None or hasattr(bounded_graph, "_vs") or isinstance(active, X.Expr)
                  or varies((edges[0], edges[-1])) or _moving(graph, bounded_graph))
        if width_scale_factor is None:
            width_scale_factor = 1.001 if count is None else 1.
        rectangles = []
        color = [Color(c) for c in color] if isinstance(color, (list, tuple)) and not isinstance(color, Color) \
            else [Color(color)]
        colors = mm.color_gradient(color, len(edges) - 1)
        samples = _strip_samples(edges, input_sample_type, width_scale_factor, graph, bounded_graph)
        geometry = self._strip_geometry(samples, reader, bounded_graph, moving, active)
        # Only axis-aligned strips are their scene-space bounding box.
        # Test the basis once, not the cells: even if a sample is zero
        # or its height varies the direction of its sides is unchanged.
        def aligned(axis, i):
            p, q = axis.get_start(), axis.get_end()
            d = constant(_diff(q[i], p[i]))
            # The y axis itself is a floating-point quarter turn.
            return d is not None and abs(d) <= 1e-12 * abs(_diff(q[1-i], p[1-i]))

        tilted = reader.view is not None or not (aligned(self.x_axis, 1) and aligned(self.y_axis, 0))
        for (corners, y_point, y_graph), color in zip(geometry, colors, strict=True):
            if tilted:
                start, end, top = corners
                far = [t + (e - s) for t, e, s in zip(top, end, start, strict=True)]
                corners = [far, top, start, end]
            if moving:
                rectangles.append(self._moving_rectangle(corners, y_point, y_graph, color, show_signed_area,
                                                         blend, stroke_color, stroke_width, fill_opacity))
                continue
            if tilted:
                from palladion.geometry import Rectangle

                points = clip_to_box(corners) or [np.zeros(3)]
                rect = Rectangle().set_points_as_corners([*points, points[0]])
            else:
                rect = _strip_rectangle(corners)
            rectangles.append(rect)
            # A rectangle below the axis is drawn in the inverted colour.
            if show_signed_area and y_graph < y_point:
                color = invert_color(color)
            if blend:
                stroke_color = color
            rect.set_style(fill_color=Color(color), fill_opacity=fill_opacity, stroke_color=stroke_color,
                           stroke_width=stroke_width)
        return VGroup(*rectangles)

    def _strip_geometry(self, samples, reader, bounded, moving, active):
        graph = reader.graph
        # A held map is valid across a closed formula, never across arbitrary
        # author callbacks (which can move the axes between samples).
        if active is False:
            for _ in samples:
                yield np.zeros((3, 3)), 0., 0.
            return
        origin = self._origin_shift([self.y_axis.x_min, self.y_axis.x_max])
        above = reader.ordinate or _strip_reader(self, graph)
        below = _strip_reader(self, bounded) if bounded is not None else None
        formula = getattr(graph, "_formula", None) is not None
        if not moving and formula and (bounded is None or getattr(bounded, "_formula", None) is not None):
            held = getattr(self, "_held_map", None)
            points = held() if held is not None else None
            if points is not None:
                xs, ys, heights = [], [], []
                for x, edge, at in samples:
                    base = origin if below is None else below(at)
                    top = above(at)
                    xs.extend((x, edge, x))
                    ys.extend((base, base, top))
                    heights.append((base, top))
                if heights:
                    for corners, (base, top) in zip(points(xs, ys).reshape(-1, 3, 3), heights, strict=True):
                        yield corners, base, top
                return

        def safe_input(g, at):
            # No common x when the overlap disappears. Keep each formula
            # in its own domain even though the result will not be drawn.
            if active is True:
                return at
            start = _plotted_ends(g)[0] if hasattr(g, "t_min") else at
            return X.where(active, at, start)

        point = reader.map if reader.view is not None else self.c2p
        for x, edge, at in samples:
            base = origin if below is None else below(safe_input(bounded, at))
            top = above(safe_input(graph, at))
            # The sample determines height, never the painted width.
            corners = [point(x, base), point(edge, base), point(x, top)]
            if active is not True:
                corners = [tuple(X.where(active, c, 0.) for c in p) for p in corners]
            yield corners, base, top

    @staticmethod
    def _moving_rectangle(corners, y_point, y_graph, color, show_signed_area, blend,
                          stroke_color, stroke_width, fill_opacity) -> MovingRegion:
        """Rectangle's vertex order (UR, UL, DL, DR). Colour by sign at each instant."""
        if len(corners) == 3:
            lo = [reduce(lambda u, v: _ordered(u, v, True), [c[d] for c in corners]) for d in (0, 1)]
            hi = [reduce(lambda u, v: _ordered(u, v, False), [c[d] for c in corners]) for d in (0, 1)]
            corners = [(hi[0], hi[1]), (lo[0], hi[1]), (lo[0], lo[1]), (hi[0], lo[1])]
        rect = MovingRegion(corners, type_name="Rectangle")
        color, by_sign = Color(color), None
        if show_signed_area:
            below = _number_or_expr(y_graph) < _number_or_expr(y_point)
            if isinstance(below, X.Expr):  # the colour by the height's sign: an expression per sRGB component
                by_sign = tuple(X.where(below, float(i), float(c))
                                for i, c in zip(invert_color(color), color[:3], strict=True))
            elif below:
                color = invert_color(color)
        if blend:
            stroke_color = color
        rect.set_style(fill_color=color, fill_opacity=fill_opacity, stroke_color=stroke_color,
                       stroke_width=stroke_width)
        if by_sign is not None:
            rect.node.fill_color = by_sign
            if blend:
                rect.node.stroke_color = by_sign
        return rect

    def get_area(self, graph, x_range=None, color=(BLUE, GREEN), opacity: float = 0.3, bounded_graph=None,
                 **kwargs):
        """Manim's: the region under `graph` over `x_range`, or between it and
        `bounded_graph`, clipped to the box; where a bound or a graph varies, a
        `MovingRegion` (module docstring). A list of colours is drawn as the middle of its
        gradient."""
        from palladion.geometry import Polygon

        if getattr(self, "_live_ranges", False):
            if bounded_graph is not None or not getattr(graph, "_windowed", False) or graph._plotted_on[0] is not self:
                raise ValueError("LiveRange: get_area fills under one curve from these axes. Give a single ax.plot(...)")
            return self._window_area(graph, x_range, color, opacity, **kwargs)
        if x_range is None:
            a, b = _plotted_ends(graph)
        else:
            a, b = x_range
        if _restricted(graph):
            # Clamp before ordering. An end fixed at the support boundary
            # then stays a number, even if the other one moves past it.
            lo, hi = sorted(_plotted_ends(graph))
            a, b = (_ordered(lo, _ordered(end, hi, True), False) for end in (a, b))
            if constant(b) == lo or constant(a) == hi:
                a, b = b, a
            elif constant(a) != lo and constant(b) != hi:
                a, b = _ordered(a, b, True), _ordered(a, b, False)
        elif bounded_graph is not None or not varies((a, b)):
            # Clipping and interior tests use increasing data x on either
            # edge, even if its plot runs backwards or the scaling falls.
            a, b = _ordered(a, b, True), _ordered(a, b, False)
        reader = _PlotReader(graph, self)
        if (reader.view is not None or hasattr(bounded_graph, "_vs") or varies((a, b))
                or _moving(graph, bounded_graph)):
            return self._moving_area(graph, a, b, color, opacity, bounded_graph, **kwargs)
        a, b = constant(a), constant(b)
        sharp: list = []  # the graphs whose edge took other points than Manim's

        def edge(g):
            made = manims(g)
            side = None if _sampled_plot(g) else self._area_side(g, a, b, "get_area")
            closer = None if side is None else _area_edge.refined(side, a, b, self._spread_of(g), made)
            if closer is None:
                return made
            sharp.append(g)
            return [made[0], *closer, made[-1]]

        def manims(g):
            if _sampled_plot(g):
                return self._sampled_edge(g, a, b)
            if hasattr(g, "_path_data"):
                xs = self._trace_inputs(g, None, a, b)
                return self._drawn_edge(g, a, b, xs, "get_area")
            point = _area_reader(g, self)
            drawn = g.points  # read once: each read places the curve afresh
            if _has_cuts(g):
                index, _ = _edge_piece(g, a, b)
                drawn = drawn[g._piece_slices[index]]
            descending = self._descending(g)
            unmoved = (descending or isinstance(g, FunctionGraph)) and self._fixed_unmoved(g)
            xs = drawn[:, 0] if unmoved and isinstance(g, FunctionGraph) else self._drawn_xs(drawn)
            inside = [p for x, p in zip(xs, drawn, strict=True) if a <= x <= b]
            if descending and unmoved:
                inside.reverse()
            return [point(a), *inside, point(b)]

        if bounded_graph is None:
            baseline = self._area_baseline(reader)
            points = [baseline(a), *edge(graph), baseline(b)]
        else:
            lo, hi = sorted(_plotted_ends(bounded_graph))
            if lo > b or hi < a:
                raise ValueError(f"Ranges not matching: [{a}, {b}] and [{lo}, {hi}]")
            a, b = max(a, lo), min(b, hi)
            self._bounded_paths(graph, bounded_graph, a, b)
            points = edge(graph) + edge(bounded_graph)[::-1]
        points = clip_to_box(points)
        if _colour_sequence(color):
            color = _midpoint_colour(color)
        # A region the box leaves nothing of is a path with no points, styled as asked.
        region = Polygon(*points, **kwargs) if points else VMobject(**kwargs)
        if sharp:
            region.node.miter_limit = min(region.node.miter_limit, _area_edge.MITER)
        return _filled(region, color, opacity)

    def _bounded_paths(self, graph, bounded, a, b):
        """Check only the shared interval, after clipping on both the fixed and moving paths."""
        for g in (graph, bounded):
            if hasattr(g, "_path_data"):
                if _has_cuts(g):
                    _edge_piece(g, a, b)
                _PlotReader(g, self).require_cartesian("get_area with bounded_graph")

    def _fixed_unmoved(self, graph):
        # A fixed edge can still select the placed points themselves when
        # its motion relative to the axes has no invertible input map.
        try:
            return self._drawn_map(graph, "get_area") is None
        except NotImplementedError:
            return False

    def _area_baseline(self, reader):
        # A standalone FunctionGraph lives in scene units. The caller's
        # axes do not rescale either its knots or its return along y = 0.
        if (reader.path or reader.view is not None
                or (isinstance(reader.graph, FunctionGraph) and self._fixed_unmoved(reader.graph))):
            return reader.projected
        if getattr(self, "_cross", (None, None))[1] is not None:  # the x axis can lie elsewhere than at 0
            y = self.y_axis
            return lambda x: self.c2p(x, self._origin_shift([y.x_min, y.x_max]))
        return self.c2p

    def _moving_area(self, graph, a, b, color, opacity, bounded_graph, **kwargs) -> MovingRegion:
        """One closed polygon: fixed fractions for a trace and clipped knots for
        sampled data, returning along the axis or the lower graph. No frame clip."""
        what = "get_area"
        for g in (graph, bounded_graph):
            if g is not None and not isinstance(g, ParametricFunction):
                raise TypeError(f"{what}: a bound or a graph varies, so the region is traced from the graphs' "
                                f"functions, and {type(g).__name__} has none: give a plotted graph")
        empty = None
        if bounded_graph is not None:  # Manim's interval: the bounds within the bounded graph's range
            u, v = _plotted_ends(bounded_graph)
            lo, hi = _ordered(u, v, True), _ordered(u, v, False)
            try:  # Manim's refusals, where the interval's base values are knowable at build
                at = {k: float(at_base([v], what)[0]) for k, v in (("a", a), ("b", b), ("lo", lo), ("hi", hi))}
            except NotImplementedError:  # an end that reads geometry: the engine's test below
                at = None
            if at is not None and at["lo"] > at["b"]:
                raise ValueError(f"Ranges not matching: {at['lo']} < {at['b']}")
            if at is not None and at["hi"] < at["a"]:
                raise ValueError(f"Ranges not matching: {at['hi']} > {at['a']}")
            a, b = _ordered(a, lo, False), _ordered(b, hi, True)
            if isinstance(a, X.Expr) or isinstance(b, X.Expr):
                # An interval that moves apart later draws nothing there: the upper end held at
                # the lower, and the bounded edge on the graph's, so every vertex is one point.
                empty = _number_or_expr(b) < _number_or_expr(a)
                b = _ordered(b, a, False)
            self._bounded_paths(graph, bounded_graph, a, b)
        xs = None
        if not _sampled_plot(graph) or (bounded_graph is not None and not _sampled_plot(bounded_graph)):
            xs = self._trace_inputs(graph, bounded_graph, a, b)
        if bounded_graph is None:
            baseline = self._area_baseline(_PlotReader(graph, self))
            feet = baseline(a), baseline(b)

        def whole(edges) -> list:
            if bounded_graph is None:
                return [feet[0], *edges[0], feet[1]]
            points = [*edges[0], *edges[1][::-1]]
            if empty is None:
                return points
            # Apart: every vertex the first one, so nothing is drawn.
            return [[X.where(empty, points[0][c], p[c]) for c in range(2)] for p in points]

        graphs = [graph] if bounded_graph is None else [graph, bounded_graph]
        points = whole([self._drawn_edge(g, a, b, xs, what) for g in graphs])
        if _colour_sequence(color):
            color = _midpoint_colour(color)
        region = _filled(MovingRegion(points, **kwargs), color, opacity)
        if not any(map(_sampled_plot, graphs)):  # samples are the curve as they are
            sides = [self._area_side(g, a, b, what) for g in graphs]
            if None not in sides:
                region._edges = _area_edge.Edges(a, b, sides, whole, len(xs) - 1, self._trace_scaling(graph), _plotted_ends(graph),
                                                 X.call_site())
        return region

    def _area_side(self, graph, a, b, what: str):
        """The edge a graph gives an area as a formula of the input (`_area_edge.Side`), None where it has none
        or was moved off the axes: then it is made of Manim's points."""
        leaf, reader = _area_edge.input_leaf(), _PlotReader(graph, self)
        try:
            if reader.view is None and self._drawn_map(graph, what) is not None:
                return None
            (x, y, _), = self._drawn_edge(graph, a, b, [leaf], what)
        except (NotImplementedError, TypeError, ValueError):
            return None
        if reader.view is None:
            return _area_edge.Side(leaf, (X.lift(x), X.lift(y)), self._area_room())
        return _area_edge.Side(leaf, (X.lift(x), X.lift(y)), self._area_room(reader.probe), graph.node)

    def _area_room(self, probe=None) -> tuple:
        """The rectangle these axes take (or took, as `probe` has it), and a little about it; all there is
        where they follow a value."""
        try:
            _, corners = probe or self._probe()
            at = np.array([[constant(v) for v in p[:2]] for p in corners], dtype=float)
        except (TypeError, NotImplementedError):
            at = np.full((3, 2), math.nan)
        if not np.isfinite(at).all():
            return -math.inf, -math.inf, math.inf, math.inf
        at = np.vstack([at, at[1] + at[2] - at[0]])
        return (*(at.min(axis=0) - _area_edge.MARGIN), *(at.max(axis=0) + _area_edge.MARGIN))

    def _spread_of(self, graph):
        """The input a share of the way between two, spread as a graph is sampled."""
        return _area_edge.spread(self._trace_scaling(graph))

    def _trace_inputs(self, graph, bounded_graph, a, b):
        """Fixed fractions in the traced parameter, retaining both exact endpoints."""
        n = self._region_count(graph, bounded_graph, a, b)
        scaling = self._trace_scaling(graph)
        if scaling is None:
            return [a, *(a + (i / n) * (b - a) for i in range(1, n)), b]
        ta, tb = scaling.inverse_function(a), scaling.inverse_function(b)
        return [a, *(scaling.function(ta + (i / n) * (tb - ta)) for i in range(1, n)), b]

    def _sampled_edge(self, graph, a, b):
        """Retain every interior knot, even where a moving cut crosses a kink.
        Outside knots collapse onto the cut ends; only the ends interpolate.
        Two endpoints alone cannot identify a fill across disjoint pieces."""
        moving = varies((a, b))
        index, _ = _edge_piece(graph, a, b)
        t1, t2, span = graph._sample_runs()[index]
        reader = _PlotReader(graph, self)
        rows = graph.node.values[span]
        if reader.view is not None:
            placed = [reader.world(*row) for row in rows]
        else:
            placed = _placed_points(graph._plot_pose(), rows)
        first, last = reader.point(a), reader.point(b)
        # Knots are selected where they are drawn on these axes, as traced edges' points.
        # Unmoved relative to the axes, they run in the data's order, as the ends do,
        # whichever way the graph was plotted; moved, in the order drawn (Manim's points,
        # a reflected graph's included). Fixed ends read a moved graph's placed knots, as
        # the traced edge does, and only moving ends need the map `_drawn_map` refuses.
        if reader.view is not None:
            unmoved = True
        elif moving:
            unmoved = self._drawn_map(graph, "get_area") is None
        else:
            unmoved = self._fixed_unmoved(graph)
        if not unmoved and reader.path:
            raise NotImplementedError("get_area: a parameterized path moved relative to its axes; "
                                      "move them together or fill the live plot")
        if unmoved and reader.axes is None:
            # A standalone FunctionGraph already stores data x. Its world
            # x may move, but the input selecting a knot must not.
            xs = rows[:, 0]
        elif unmoved and reader.axes is not None:
            xs = [float(graph.scaling.function(t)) for t in np.linspace(t1, t2, len(placed))]
        else:
            xs = self._drawn_xs(placed)
        if unmoved and self._descending(graph):
            xs, placed = xs[::-1], placed[::-1]
        inside = []
        for x, p in zip(xs, placed, strict=True):
            before, after = x <= a, x >= b
            if (not isinstance(before, X.Expr) and before) or (not isinstance(after, X.Expr) and after):
                continue
            if isinstance(after, X.Expr):
                p = [X.where(after, last[i], p[i]) for i in range(2)]
            if isinstance(before, X.Expr):
                p = [X.where(before, first[i], p[i]) for i in range(2)]
            inside.append(p)
        return [first, *inside, last]

    def _drawn_xs(self, points) -> list:
        """The axes' x of each drawn point: one conversion for an array of numbers on
        axes placed by numbers, else point by point (an expression where one moves)."""
        rows = np.asarray(points)
        if rows.dtype != object and rows.ndim == 2 and len(rows):
            xs = np.asarray(self.p2c(rows))
            if xs.dtype != object and xs.shape == (len(rows), len(self.get_axes())):
                return list(xs[:, 0])
        return [_number_or_expr(self.p2c(p)[0]) for p in points]

    @staticmethod
    def _trace_scaling(graph):
        """The scaling from a moving area's traced parameter to x, where it is not linear
        (a log axis's plot), else None: its samples are spread evenly in the parameter."""
        scaling = getattr(graph, "scaling", None)
        return None if scaling is None or isinstance(scaling, LinearBase) else scaling

    @staticmethod
    def _descending(graph) -> bool:
        """Whether a graph of y = f(x) (plotted, or a `FunctionGraph`) runs to lower x."""
        if getattr(graph, "_plotted_on", None) is None and not isinstance(graph, FunctionGraph):
            return False
        u, v = _plotted_ends(graph)
        return not (isinstance(u, X.Expr) or isinstance(v, X.Expr)) and u > v

    def _drawn_edge(self, graph, a, b, xs, what: str) -> list:
        """The graph as drawn over the interval, at the inputs `xs` (fixed fractions of
        [a, b]), in the scene. On the axes it was plotted on, unmoved relative to them, its
        captured points on the axes as they are now. Moved
        relative to its axes since (`_drawn_map`), as the constant area reads it (Manim's
        `get_area`): the function's points at `a` and `b`, and between them the drawn curve
        over each x of the interval on the axes in the order of its parameter, as Manim
        takes the graph's points; a sample whose parameter is outside the graph's range,
        where nothing is drawn, is not a point of the edge (it sits on the end it is
        beyond, so it adds nothing)."""
        if _sampled_plot(graph):
            return self._sampled_edge(graph, a, b)
        piece = _edge_piece(graph, a, b)[1] if _has_cuts(graph) else None
        point = _area_reader(graph, self)
        drawn = None if _PlotReader(graph, self).view is not None else self._drawn_map(graph, what)
        if drawn is None:
            return [_xyz(_traced(point, x, what)) for x in xs]
        if hasattr(graph, "_path_data"):
            raise NotImplementedError("get_area: a parameterized path moved relative to its axes; "
                                      "move them together or fill the live plot")
        M, c, x0, slope = drawn
        start, end = _xyz(_traced(point, a, what)), _xyz(_traced(point, b, what))
        ts = [(x - x0) / slope for x in xs]
        if slope < 0:  # the drawn x falls as the parameter rises: the parameter's order, as Manim's points
            ts = ts[::-1]
        u, v = _plotted_ends(graph)
        lo, hi = piece or (_ordered(u, v, True), _ordered(u, v, False))
        rows = np.empty((len(ts), 3), dtype=object)
        for i, t in enumerate(ts):
            rows[i] = _xyz(_traced(point, _ordered(_ordered(t, lo, False), hi, True), what))
        from palladion.mobject.frame import map_rows

        inside = []
        for t, q in zip(ts, map_rows(rows, M, c), strict=True):
            below, above = _number_or_expr(t) < _number_or_expr(lo), _number_or_expr(hi) < _number_or_expr(t)
            if isinstance(below, X.Expr) or isinstance(above, X.Expr):
                inside.append([X.where(below, start[i], X.where(above, end[i], q[i])) for i in range(3)])
            else:
                inside.append(start if below else end if above else list(q))
        return [start, *inside, end]

    def _drawn_map(self, graph, what: str):
        """How the graph has moved relative to these axes since it was plotted: None where it
        has not (its function's points are where it is drawn); else `(M, c, x0, slope)`,
        drawn = M p + c for a point p of its function as the axes are now, and the drawn
        curve's x on the axes at input t is x0 + slope t. A move by a value that varies,
        shared by the axes and the graph, cancels. Refused where the drawn x depends on the
        curve's y (a graph turned or sheared relative to its axes), where the x axis is not
        linear, or where the graph was not plotted on these axes and has moved."""
        plotted = getattr(graph, "_plotted_on", None)
        ours = plotted is not None and plotted[0] is self
        then = plotted[1] if ours else None
        now = self._probe() if ours else None
        if ours and (then is None or now is None):
            raise NotImplementedError(f"{what}: a bound or a graph varies, and the axes have no point at their "
                                      "ranges' ends to measure how the graph moved relative to them")
        if ours:
            coords, then, now = then[0], then[1], now[1]
        else:
            coords = None
            then = now = (np.zeros(3), np.array([1.0, 0.0, 0.0]), np.array([0.0, 1.0, 0.0]))
        drawn = _placed_points(graph._plot_pose(), list(then))  # where those points of the graph are drawn
        # The map R with R(now_j) = drawn_j: R = D E^-1 on the differences, then the offset;
        # a shared expression cancels in each difference (equal expressions are one object).
        E = [[_diff(now[j][i], now[0][i]) for j in (1, 2)] for i in (0, 1)]
        if any(constant(v) is None for row in E for v in row):
            raise NotImplementedError(f"{what}: a bound or a graph varies, and the axes are scaled or turned by a "
                                      "value that varies: a moving region needs axes sized by numbers")
        Einv = np.linalg.inv(np.array([[constant(v) for v in row] for row in E]))
        D = [[_diff(drawn[j][i], drawn[0][i]) for j in (1, 2)] for i in (0, 1)]
        L = [[fold(D[i][0] * Einv[0][k] + D[i][1] * Einv[1][k]) for k in (0, 1)] for i in (0, 1)]
        c = [_diff(drawn[0][i], add(mul(L[i][0], now[0][0]), mul(L[i][1], now[0][1]))) for i in (0, 1)]
        numbers = [constant(v) for v in (*L[0], *L[1], *c)]
        if all(v is not None for v in numbers) and np.allclose(numbers, [1, 0, 0, 1, 0, 0], rtol=0, atol=1e-9):
            return None
        if not ours:
            raise NotImplementedError(f"{what}: a bound varies and the graph has moved since it was made, and it was "
                                      "not plotted on these axes, so where its input lies on them is not known: plot "
                                      "it with these axes' plot")
        if not isinstance(self.get_x_axis().scaling, LinearBase):
            raise NotImplementedError(f"{what}: a bound or a graph varies, and the graph has moved relative to a "
                                      "nonlinear x axis, where its drawn x is not a line in its input: give the "
                                      "region numbers")
        # The drawn curve's x on the axes: affine in the input t and in y (linear x axis).
        h = [self.p2c(drawn[j])[0] for j in range(3)]
        slope = _diff(h[1], h[0]) / (coords[1][0] - coords[0][0])
        by_y = _diff(h[2], h[0]) / (coords[2][1] - coords[0][1])
        if constant(by_y) is None or abs(constant(by_y)) > 1e-9 or constant(slope) is None or constant(slope) == 0:
            raise NotImplementedError(f"{what}: a bound or a graph varies, and the graph is turned or sheared "
                                      "relative to its axes since it was plotted, so its drawn x depends on its y: "
                                      "turn the axes with it (a Group of both), or give the region numbers")
        slope = constant(slope)
        M = np.array([[L[0][0], L[0][1], 0.0], [L[1][0], L[1][1], 0.0], [0.0, 0.0, 1.0]], dtype=object)
        return M, [c[0], c[1], 0.0], fold(h[0] - slope * coords[0][0]), slope

    def _region_count(self, graph, bounded_graph, a, b) -> int:
        """A moving area's edge intervals: Manim's density, one per sample step of the graph,
        over the widest interval the region can take (module docstring), at most 4096: the
        interval itself where its ends are numbers, else the range it lies in (the bounded
        graph's within the graph's, the graph's, the x axis's)."""
        step = abs(constant(graph.t_step))
        # The step is in the parameter's units even for a linear
        # scaling. The bounds, in contrast, are data x.
        scaling = getattr(graph, "scaling", None)
        ranges = [(a, b) if scaling is None else tuple(scaling.inverse_function(v) for v in (a, b))]
        if bounded_graph is not None:
            def span(g):
                return _ordered(g.t_min, g.t_max, True), _ordered(g.t_min, g.t_max, False)

            (lo, hi), (u, v) = span(graph), span(bounded_graph)
            ranges.append((_ordered(lo, u, False), _ordered(hi, v, True)))
        ranges += [(graph.t_min, graph.t_max), tuple(self.x_range[:2])]
        for lo, hi in ranges:
            lo, hi = constant(lo), constant(hi)
            if lo is not None and hi is not None and np.isfinite(hi - lo):
                return max(1, min(_REGION_VERTICES_MAX, int(np.ceil(abs(hi - lo) / step))))
        raise AssertionError("the x axis's range is numbers")

    def angle_of_tangent(self, x, graph, dx: float | None = None):
        """The angle of `graph`'s tangent at x (each of an array's), in its data
        coordinates (`_tangent`): the derivative of a traced plot's formula, the chord a
        sampled plot draws there. A given `dx` is Manim's secant to x + dx, kept inside
        one piece for sampled plots and cut traces, which have no tangent outside their pieces."""
        from palladion.geometry._space import angle_of_vector

        reader = _PlotReader(graph, self)
        tangent = _tangent(reader, dx)
        return _values_at(lambda v: reader.data(angle_of_vector(np.array(tangent(v)))), x)

    def slope_of_tangent(self, x, graph, dx: float | None = None):
        """dy/dx of the direction `angle_of_tangent` takes, as its rise over its run (Manim
        takes the tangent of the angle, which loses the slope's digits where it is steep)."""
        reader = _PlotReader(graph, self)
        tangent = _tangent(reader, dx)
        return _values_at(lambda v: reader.data(_rise_over_run(tangent(v))), x)

    def get_tangent_line(self, x, graph, length=None, *, x_range=None, **style) -> GraphLine:
        """The tangent of `graph` at `x`, which may move: with `x.value` it slides along the curve.

            tangent = ax.get_tangent_line(x.value, curve, length=3, color=P.YELLOW)
            slope = P.DecimalNumber(tangent.slope, value_range=(-3, 3))

        `length` is how long it is on screen, and stays while it slides and as the axes zoom (two
        fifths of the x axis, where it is not given). `x_range=(low, high)` says where it starts and
        ends in x instead, `(x.value - 1, x.value + 1)` or the whole of the axis. It is the tangent of
        the curve as drawn, on axes of any units and scales, and stands upright where the curve does.
        Its middle is `ax.i2gp(x, graph)`. On a parametric or polar plot `x` is the parameter. On a
        `LiveRange` it is cut where the axes end, as the curve is.

        `tangent.slope` is dy/dx in the axes' units, a number to show or to compute with."""
        reader = _line_reader(graph, self, "get_tangent_line")
        return self._drew(tangents.tangent(self, reader, x, _slopes(reader), length, x_range, style))

    def get_secant_line(self, x1, x2, graph, length=None, *, x_range=None, **style) -> GraphLine:
        """The line through the points of `graph` at `x1` and `x2`, which may move. Where they meet it
        is the tangent there, so a secant can close in on one:

            secant = ax.get_secant_line(1, 1 + h.value, curve, length=4)
            scene.play(h.animate.set_value(0))

        `length` and `x_range` are as in `get_tangent_line`; a `length` shorter than from point to
        point reaches from one to the other. `secant.slope` is the slope between them."""
        reader = _line_reader(graph, self, "get_secant_line")
        return self._drew(tangents.secant(self, reader, x1, x2, _slopes(reader), length, x_range, style))

    def plot_derivative_graph(self, graph, color=GREEN, **kwargs) -> ParametricFunction:
        """Plot dy/dx from the original graph's trace, independently of the axes.

        The derivative inherits declared cuts and has a gap wherever the
        traced value is nonfinite. A cut trace needs a fixed parameter range.
        A numbers-only function has no trace. Its derivative is sampled from the
        chords the plot draws, over the pieces it sampled (within `x_range` where
        given, split again at `discontinuities` where given); it cannot supply a live
        graph without an explicit formula.
        """
        reader = _PlotReader(graph)
        formula = reader.formula
        if formula is not None:
            slope = _formula_slope(formula)

            def deriv(x):
                return _values_at(lambda v: reader.data(_at(slope, v)), x)
        else:
            tangent = _tangent(reader, None)

            def deriv(x):
                if reader.view is None and contains_expr(x):
                    raise TypeError("a sampled graph needs a numeric domain; plot its derivative explicitly")
                return _values_at(lambda v: reader.data(_rise_over_run(tangent(v))), x)

        x_range = kwargs.get("x_range")
        if _restricted(graph):
            if varies(x_range):
                raise ValueError("plot_derivative_graph: to keep the source pieces, give a fixed x_range "
                                 "or omit it and reveal the derivative instead")
            held = spans(graph) if reads_samples(graph) else _spans(graph)
            pieces = _derived_pieces(held, self.x_axis.scaling, x_range, "plot_derivative_graph")
            ends = (pieces[0][0], pieces[-1][1])
            if x_range is not None and constant(x_range[0]) > constant(x_range[1]):
                ends = ends[::-1]
            kwargs["x_range"] = (*ends, *([] if x_range is None else list(x_range)[2:]))
            kwargs["_pieces"] = pieces
        return self.plot(deriv, color=color, **kwargs)

    def plot_antiderivative_graph(self, graph, y_intercept: float = 0, samples: int = 50,
                                  use_vectorized: bool = False, **kwargs) -> ParametricFunction:
        """Manim's: the trapezoid sum of `samples` values of the graph's function from 0 to
        x, plus `y_intercept`. Where anything it reads varies (the graph, `y_intercept`, or
        the range's end), the same sum traced (one loop), so the curve follows it: then each
        frame on which it moves pays a sampling of about ten times a plain graph's (some 70
        to 110 ms against 8 to 10 for k x^2 with its 50 terms, process start included).
        Fewer terms (`samples=`) cost less; where nothing it reads varies it is Manim's
        numbers, sampled once at build.

        The function summed is the graph as captured (`_PlotReader`): its traced formula, or
        the chords of its samples, never its Python function called again (a name it reads
        rebound since would give another curve than the one drawn). A sampled plot or
        cut trace defaults to the piece containing zero, and has no value where [0, x]
        leaves that piece: refused at build, not a number where traced. A graph with
        neither needs a scalar input function: an uncut polar plot
        supplies its radius, a parameterized pair is ambiguous.

        A traced formula whose own loop reads x (a summation of x, an antiderivative's
        antiderivative) takes no loop index there (`substitute`): where it varies its trapezoid
        is written out, `samples` reads of the formula each with its loop kept, so the
        expression grows with `samples` (a third antiderivative's with its square)."""
        from palladion.expr import summation

        if not isinstance(samples, (int, np.integer)) or samples < 2:
            raise ValueError("plot_antiderivative_graph: samples must be an integer of at least 2")
        samples = int(samples)

        reader = _PlotReader(graph)
        traced = (reader.view is not None or _moving(graph) or varies(y_intercept) or varies(kwargs.get("x_range")))
        f, formula = reader.scalar("plot_antiderivative_graph"), reader.formula
        batch = not traced and _batchable(formula)
        unrolled = traced and formula is not None and _reads_x_in_loop(formula)
        limits = None
        if _restricted(graph):
            # Both ends of every trapezoid can lie on the graph and still
            # bridge a gap. The entire integral must stay in the piece at 0.
            limits = next(((lo, hi) for lo, hi in _spans(graph) if lo <= 0 <= hi), None)
            if limits is None:
                raise OutsideSamples("plot_antiderivative_graph: plot a piece covering the integration origin 0")
            if kwargs.get("x_range") is None:
                # Parameters whose x lies inside the piece: the round trip through a
                # scaling need not land on its ends. An explicit range is held as given.
                (u1, u2), = _derived_pieces([limits], self.x_axis.scaling, None, "plot_antiderivative_graph")
                kwargs["x_range"] = (u1, u2)
        grid = 1 << 18  # batch budget in grid points; a single wider row stays whole
        if not traced:
            y_intercept = constant(y_intercept)
            # Batches of rows (`integral`), never all of a placement grid times `samples`.
            if batch or limits is not None:
                use_vectorized = True

        def integral(x):
            x_vals = np.linspace(0, x, samples, axis=-1)
            if batch:
                with np.errstate(all="ignore"):
                    ys = _AtNumber(x_vals).value(formula, None)
                y_vals = np.broadcast_to(ys, x_vals.shape)
            elif limits is not None and formula is None:
                y_vals = f(x_vals)
            else:
                y_vals = _values_at(f, x_vals)
            return np.trapezoid(y_vals, x_vals) + y_intercept

        def antideriv(x):
            if traced:
                h = x / (samples - 1)  # numpy.linspace's step, its last value x itself

                if unrolled:
                    ys = [f(i * h) for i in range(samples - 1)]
                    ys.append(f(x if limits is not None else (samples - 1) * h))
                    total = 0.0
                    for k in range(samples - 1):  # summation's order: ((0 + t0) + t1) + ...
                        total = total + h * (ys[k] + ys[k + 1]) / 2
                    total = total + y_intercept
                else:
                    def term(k):
                        right = (k + 1) * h
                        if limits is not None:
                            right = X.where(X.eq(k, samples - 2), x, right)
                        return h * (f(k * h) + f(right)) / 2

                    total = summation(samples - 1, term) + y_intercept
                total = reader.data(total)
                if limits is not None:
                    return X.where((x >= limits[0]) & (x <= limits[1]), total, math.nan)
                return total
            if contains_expr(x):
                raise TypeError("a constant graph's antiderivative is sampled at build")
            if limits is not None and (np.any(x < limits[0]) or np.any(x > limits[1])):
                raise OutsideSamples(f"plot_antiderivative_graph: the sum from 0 must stay inside the "
                                     f"piece {limits}; give an x_range inside that interval")
            if not (isinstance(x, np.ndarray) and x.ndim) or x.size == 0:
                return integral(x)
            rows, flat = max(1, grid // samples), x.reshape(-1)
            return np.concatenate([integral(flat[i:i + rows]) for i in range(0, flat.size, rows)]).reshape(x.shape)

        return self.plot(antideriv, use_vectorized=use_vectorized, **kwargs)

    def get_secant_slope_group(self, x, graph, dx=None, dx_line_color=PURE_YELLOW, dy_line_color=None,
                               dx_label=None, dy_label=None, include_secant_line: bool = True,
                               secant_line_color=GREEN, secant_line_length: float = 10) -> VGroup:
        from palladion.geometry import Line

        group = VGroup()
        if dx is None or constant(dx) == 0:
            dx = float(self.x_range[1] - self.x_range[0]) / 10
        if _restricted(graph):
            # Unlike the slope query, these labelled endpoints are explicit:
            # reversing the interval to avoid a gap would change the diagram.
            x, dx = _fixed(x), _fixed(dx)
            fits = _fits(_spans(graph), x, x + dx)
            if isinstance(fits, X.Expr):
                x = X.where(fits, x, math.nan)
            elif not fits:
                raise OutsideSamples("get_secant_slope_group: choose x and dx so x and x + dx "
                                     "lie in one piece of the plot")
        dy_line_color = dy_line_color or _annotation_color(graph)
        reader = _PlotReader(graph, self)
        if reader.path or reader.ordinate is not None:
            u, v = reader.xy(x)
            r, s = reader.xy(x + dx)
            p1, p2 = reader.map(u, v), reader.map(r, s)
            interim_point = reader.map(r, v)
        else:
            p1 = self.input_to_graph_point(x, graph)
            p2 = self.input_to_graph_point(x + dx, graph)
            interim_point = self.c2p(self.p2c(p2)[0], self.p2c(p1)[1])
        group.dx_line = Line(p1, interim_point, color=dx_line_color)
        group.df_line = Line(interim_point, p2, color=dy_line_color)
        group.add(group.dx_line, group.df_line)
        labels = VGroup()
        if dx_label is not None:
            group.dx_label = self.x_axis._create_label_tex(dx_label)
            labels.add(group.dx_label)
            group.add(group.dx_label)
        if dy_label is not None:
            group.df_label = self.x_axis._create_label_tex(dy_label)
            labels.add(group.df_label)
            group.add(group.df_label)
        if len(labels) > 0:
            # Fit static labels to leg lengths. Keep moving labels upright
            # and at the authored size instead of breathing with the slope.
            run, rise = group.dx_line.get_length(), group.df_line.get_length()
            if not varies((run, rise)):
                if 0 < 0.8 * run < labels.width:
                    labels.width = 0.8 * run
                if 0 < 0.8 * rise < labels._picture_height():
                    labels.rescale_to_fit(0.8 * rise, 1)
            divisor = X.where(run > 0, run, 1.) if isinstance(run, X.Expr) else run or 1.
            u, v, _ = group.dx_line.get_vector() / divisor

            def attach(label, line, x, y, buff):
                # Project the upright label's box onto the outward normal.
                offset = (abs(x)*label.width + abs(y)*label._picture_height()) / 2 + buff
                label.move_to(line.get_center() + _point(x*offset, y*offset))
                label.set_color(line.get_color())

            if dx_label is not None:
                attach(group.dx_label, group.dx_line, v, -u, group.dx_label._picture_height() / 2)
            if dy_label is not None:
                attach(group.df_label, group.df_line, u, v, group.df_label.width / 2)
        if include_secant_line:
            group.secant_line = Line(p1, p2, color=secant_line_color)
            group.secant_line.scale(secant_line_length / group.secant_line.get_length())
            group.add(group.secant_line)
        return group

    def get_vertical_lines_to_graph(self, graph, x_range=None, num_lines: int = 20, **kwargs) -> VGroup:
        """Manim's `num_lines` lines at evenly spaced inputs. Without `x_range` a plot's
        lines spread evenly over the length of its drawn pieces, `num_lines` of them
        whatever its gaps (one piece: Manim's linspace over it); ends that move give
        lines at fixed fractions between them. An explicit `x_range` is Manim's
        linspace, and an input outside a sampled plot's or cut trace's pieces is refused."""
        reader = _PlotReader(graph, self)
        plotted = reader.ordinate is not None or reader.path
        if x_range is None and (plotted or _has_cuts(graph)):
            xs = _spread(_plotted_pieces(graph), num_lines)
        else:
            if x_range is None:
                x_range = self.x_range
            xs = _fractions(_fixed(x_range[0]), _fixed(x_range[1]), num_lines)

        def line(x):
            if plotted and reader.view is not None and reader.axes is not None:
                u, v = reader.xy(x)
                return self._projection_line(reader.baseline(u), reader.map(u, v), **kwargs)
            return self.get_vertical_line(reader.point(x) if plotted else self.i2gp(x, graph), **kwargs)

        return VGroup(*(line(x) for x in xs))

    def get_T_label(self, x_val, graph, label=None, label_color=None, triangle_size: float = MED_SMALL_BUFF,
                    triangle_color=WHITE, line_func=None, line_color=PURE_YELLOW) -> VGroup:
        from palladion.geometry import Line, RegularPolygon

        T_label_group = VGroup()
        triangle = RegularPolygon(n=3, start_angle=np.pi / 2, stroke_width=0).set_fill(color=triangle_color,
                                                                                        opacity=1)
        triangle.height = triangle_size
        reader = _PlotReader(graph, self)
        if reader.axes is not None:
            u, v = reader.xy(x_val)
            foot, tip = reader.baseline(u), reader.map(u, v)
        else:
            tip = self.i2gp(x_val, graph)
            foot = self.x_axis.get_projection(tip)
        triangle.move_to(foot, UP)
        if label is not None:
            t_label = self.x_axis._create_label_tex(label, color=label_color)
            t_label.next_to(triangle, DOWN)
            T_label_group.add(t_label)
        v_line = self._projection_line(foot, tip, color=line_color, line_func=Line if line_func is None else line_func)
        T_label_group.add(triangle, v_line)
        return T_label_group


_LABEL_CANDIDATES = 100  # Manim's get_graph_label search


def _plotted_pieces(graph) -> list:
    """A plot's drawn pieces in plotted x, each `(start, end)` in the graph's direction:
    its range less each discontinuity's gap, as sampled (`_boundary_times`), through its
    scaling as `_plotted_ends`."""
    scaling = getattr(graph, "scaling", None)
    identity = scaling is None or (type(scaling) is LinearBase and scaling.scale_factor == 1)
    ends = [_fixed(t if identity else scaling.function(_fixed(t))) for t in graph._boundary_times()]
    return list(zip(ends[0::2], ends[1::2], strict=True))


def _on_pieces(pieces, x):
    """Whether input `x` is drawn: a bool, or a condition where `x` is an expression."""
    if not isinstance(x, X.Expr):
        return any(lo <= x <= hi for lo, hi in pieces)
    return reduce(X.logical_or, [(x >= lo) & (x <= hi) for lo, hi in pieces])


def _fractions(a, b, n) -> list:
    """`np.linspace(a, b, n)` where both ends are numbers; else the inputs at the same
    fixed fractions of the moving interval, its ends exactly `a` and `b`."""
    if not varies((a, b)):
        return list(np.linspace(a, b, n))
    fs = np.linspace(0., 1., n)
    return [a if i == 0 else b if i == len(fs) - 1 else a + (b - a) * float(f) for i, f in enumerate(fs)]


def _spread(pieces, n) -> list:
    """`n` inputs evenly spaced along the drawn pieces laid end to end (a gap takes none),
    in the graph's direction. Pieces that are more than one are fixed (a moving range
    takes no discontinuities)."""
    if len(pieces) == 1:
        return _fractions(*pieces[0], n)
    widths = [abs(b - a) for a, b in pieces]
    xs = []
    for s in np.linspace(0., sum(widths), n):
        for k, ((a, b), w) in enumerate(zip(pieces, widths, strict=True)):
            if s <= w or k == len(pieces) - 1:
                break
            s -= w
        xs.append(b if s >= w else a + math.copysign(s, b - a))
    return xs


def _label_point(axes, graph):
    """Manim's default label point: the first of 100 inputs, from the plot's right end to
    its left, whose point is below the top of the frame, else the last tried. A plot is
    searched over its own span (not an extrapolation to the axes' edge) and a gap's
    inputs are skipped. Where the ends or the heights vary the choice is made at each
    frame by one loop over the same candidates (inputs at fixed fractions of the moving
    span), unless the input itself is bound in another loop (a numerical integral)."""
    reader = _PlotReader(graph, axes)
    radius = current_theme().frame_y_radius
    if reader.ordinate is None and not reader.path:
        pieces, (a, b) = None, axes.x_range[:2]

        def at(x):
            return _traced(lambda v: axes.input_to_graph_point(v, graph), x, "get_graph_label")
    else:
        a, b = _plotted_ends(graph)
        pieces = _spans(graph) if len(graph._boundary_times()) > 2 else None
        at = reader.point

    hi, lo = _ordered(a, b, False), _ordered(a, b, True)
    if not varies((hi, lo)):
        point = None
        for x in np.linspace(hi, lo, _LABEL_CANDIDATES):
            if pieces is not None and not _on_pieces(pieces, x):
                continue
            point = at(x)
            if isinstance(point[1], X.Expr):
                break  # the heights vary: chosen at each frame, below
            if point[1] < radius:
                return point
        else:
            return point

    last = _LABEL_CANDIDATES - 1

    # A trapezoid sum (or another formula with a loop over x) binds
    # its own index. Keep that loop intact; write out just the search.
    if any(_reads_x_in_loop(c) for c in getattr(graph.node, "components", ())):
        chosen = lo
        for k in reversed(range(last)):
            x = hi + (lo - hi) * (k / last)
            if pieces is None or _on_pieces(pieces, x):
                chosen = X.where(at(x)[1] < radius, x, chosen)
        return at(chosen)

    def candidate(k, chosen, found):
        x = hi + (lo - hi) * (k / last)
        below = at(x)[1] < radius
        if pieces is not None:
            below = X.logical_and(below, _on_pieces(pieces, x))
        return X.where(found, chosen, x), X.logical_or(found, below)

    # The last candidate wins if none earlier did. Use the exact end:
    # hi + (lo - hi) can round beyond the retained piece.
    chosen, found = X.loop(last, (X.lift(hi), False), candidate)
    return at(X.where(found, chosen, lo))


def plot_line_graph(axes, x_values, y_values, z_values=None, line_color=PURE_YELLOW, add_vertex_dots: bool = True,
                    vertex_dot_radius: float | None = None, vertex_dot_style: dict | None = None, **kwargs):
    """`Axes.plot_line_graph` (Manim's): the points joined by straight lines, as a `VDict`
    with `"line_graph"` and, unless told not to, `"vertex_dots"`."""
    from palladion.geometry import Dot
    from palladion.mobject import VDict
    from palladion.theme.constants import DEFAULT_DOT_RADIUS

    x_values, y_values = map(np.array, (x_values, y_values))
    if z_values is None:
        z_values = np.zeros(x_values.shape)
    line_graph = VDict()
    graph = VMobject(color=line_color, **kwargs)
    vertices = [axes.coords_to_point(x, y, z) for x, y, z in zip(x_values, y_values, z_values, strict=True)]
    graph.set_points_as_corners(vertices)
    line_graph["line_graph"] = graph
    if add_vertex_dots:
        vertex_dot_style = vertex_dot_style or {}
        radius = DEFAULT_DOT_RADIUS if vertex_dot_radius is None else vertex_dot_radius
        vertex_dots = VGroup(*(Dot(point=vertex, radius=radius, **vertex_dot_style) for vertex in vertices))
        line_graph["vertex_dots"] = vertex_dots
    return line_graph


__all__: list[str] = []
