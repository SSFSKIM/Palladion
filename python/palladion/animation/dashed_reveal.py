"""`Create` of a dashed shape, dash after dash (C3 V5; AD8).

Manim's `DashedVMobject` (and `DashedLine`) has no points of its own: its dashes are its
members, so `Create` draws them one after another under its lag, the shape's own slot not
counted. With `n` dashes and lag ratio 1, dash `i` is drawn over `[i/n, (i+1)/n]` of the
linear progress, the rate function applied to its own sub-progress (Manim's
`get_sub_alpha`): pinned 0.20.1, `Create(DashedVMobject(Circle(), num_dashes=8))` gives
sub-progresses `[1, 1, rate(0.4), 0, ...]` at 0.3.

Here a dashed shape is one path node whose dash pattern the engine lays along the whole
path before its trim cuts it (`cpp/eval` path_ops), so the dashes Manim has drawn are
whatever the trim leaves of the pattern. Under `Create`'s map the drawn dashes are always
a run from the first: those before the dash being drawn whole, those after it not begun.
So one trim end does it, a function of progress:

- inside dash `j` at sub-progress `s` it is where Manim's `pointwise_become_partial(dash,
  0, s)` ends, in the path's own parameter: the dash's curves are pieces of the path's
  (`get_subcurve`), so the end is the piece `s` lands on, at its residue, mapped back
  (exact on any curve);
- with dash `j` whole it is the middle of the void after it (the path's end after the
  last dash), so no rounding of where the engine ends a dash clips it, and a finished
  `Create` leaves the range exactly [0, 1]; before dash `j` begins, the middle of the
  void before it.

The spans are Manim's as it cut them when the shape was made (`manim_dash_cut`, else
`get_dash_proportions` of the points as they are: by proportion of curves, or with equal
lengths mapped through its ten-chord length estimate); a dash end that meets a joint is
on the side Manim's cut put it, whatever an edit since rounds it to. The trim is by
proportion of curves in both cases. With equal lengths the engine lays its dashes by exact arc length
where Manim's estimate can miss (V4's named difference: nothing on a line or a circle,
0.035 units on one cubic whose speed varies): the moving end is still Manim's, and only
where a dash begins and ends differs, by that.

**A group at a lag below 1** (`Create(VGroup(a, b), lag_ratio=0)`). Manim counts every dash of
every shape in the one lag, so below 1 all of them grow at once, and no dash waits for the one before
it. Here such a group's lag is over its shapes, each dashed one a single member that draws its own dashes
one after another in its turn (`_InTurn`), as a `Create` of it alone does: a named difference. One
dashed shape by itself has no other member to lag, and is refused.

A form whose drawn dashes are not such a run is refused by name (`plan` and
`_ByDash.check`).

A shape whose dashes have no one place (a line between moving points, a plot of a live
value, a pattern of lengths: `stand`) has no Manim dashes to be drawn by: `Create` moves the
end of its visible range along the whole path, over the dashes and the voids, as it draws an
undashed one. The engine lays the dashes on the whole path before it cuts, so they stay in
their places while the line grows.
"""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import manim_math as mm

_SAMPLES = 1024  # a rate function is asked at this many points of each range it must keep (composition's rule)
# A rate function's ends within roundoff of 0 and 1 (`ease_in_sine(1)` is 0.9999999999999999):
# the dash it leaves part drawn by that much is a sliver no frame shows.
_ROUNDOFF = 1e-12


def _floor(x):
    return X.floor(x) if isinstance(x, X.Expr) else float(math.floor(x))


def _where(cond, then, otherwise):
    if isinstance(cond, (bool, np.bool_)):
        return then if cond else otherwise
    return X.where(cond, then, otherwise)


def _clip(x, lo, hi):
    if isinstance(x, X.Expr):
        return X.minimum(X.maximum(x, lo), hi)
    return min(max(x, lo), hi)


class DashRevealRefused(DiagnosticError, NotImplementedError):
    """A reveal of a dashed shape that `Create`'s map cannot show as Manim draws it
    (MANIM_FORM_UNSUPPORTED), at the animation's line."""


def _refuse(message: str, site=None):
    from palladion.expr import call_site

    file, line = site if site is not None and site[1] > 0 else call_site()
    return DashRevealRefused("MANIM_FORM_UNSUPPORTED", message, file, line)


def is_dashed(m) -> bool:
    """Whether a drawn member is a path drawn dashed (its node carries a `Dash`)."""
    node = m.node
    return node is not None and getattr(node, "dash", None) is not None


class _Dash:
    """One of Manim's dashes as `pointwise_become_partial` cuts it from the path's `C`
    curves (`_partial` of `get_subcurve`): curves `li .. ui`, the first from residue
    `lr`, the last to `ur`."""

    def __init__(self, a: float, b: float, curves: int):
        if a <= 0 and b >= 1:  # Manim's whole path
            self.li, self.lr, self.ui, self.ur = 0, 0.0, curves - 1, 1.0
        else:
            (self.li, self.lr), (self.ui, self.ur) = (mm.integer_interpolate(0, curves, a),
                                                      mm.integer_interpolate(0, curves, b))
        self.m = self.ui - self.li + 1  # its curves
        self.curves = curves

    def end(self, s):
        """Where Manim's partial of this dash to `s` in (0, 1) ends, as a proportion of
        the path's curves: `integer_interpolate(0, m, s)` gives the dash's curve and its
        residue, that curve is the path's `li + ci` from `lo` to `hi`."""
        m, lr, ur = self.m, float(self.lr), float(self.ur)
        if m == 1:
            return (self.li + (lr + s * (ur - lr))) / self.curves
        x = m * s
        ci = _floor(x)
        cr = x - ci
        lo = _where(ci < 0.5, lr, 0.0)
        hi = _where(ci > m - 1.5, ur, 1.0)
        return (self.li + ci + (lo + cr * (hi - lo))) / self.curves


class _ByDash:
    """The progress function of a dashed member under `Create` (`_Prepared`'s pairs): at
    the emitting animation's linear progress `p`, the trim end that shows Manim's dashes
    `first .. first + n - 1` of its `total` drawn members (the module's docstring).

    Kept at the hand-over as data (spans and places), read with the progress of the
    animation that writes: a wrapper's stand-in plays it at the wrapper's rate."""

    def __init__(self, member, spans: list, first: int, total: int, offset: float, equal_lengths: bool,
                 what: str):
        self.member, self.node = member, member.node
        self.first, self.total, self.what = first, total, what
        self.offset, self.equal_lengths = offset, equal_lengths
        curves = len(member._pts) // 4
        self.dashes = [_Dash(a, b, curves) for a, b in spans]
        n = len(spans)
        # Whole: the middle of the void after the dash, the path's end after the last.
        self.whole = [(spans[j][1] + spans[j + 1][0]) / 2 for j in range(n - 1)] + [1.0]
        # Not begun: the middle of the void before it.
        self.unbegun = [spans[0][0] / 2] + self.whole[:-1]
        self._passed: set = set()  # the forms (rate function, lag, reversal) `check` has passed

    def _leaf(self, j: int, s):
        d = self.dashes[j]
        # Whole or not begun within roundoff, as `check` admits a rate function's ends: a
        # finished Create leaves the range [0, 1] under `ease_in_sine` (whose 1 is
        # 0.9999999999999999) too.
        return _where(s >= 1 - _ROUNDOFF, self.whole[j],
                      _where(s <= _ROUNDOFF, self.unbegun[j], d.end(_clip(s, 0.0, 1.0))))

    def __call__(self, anim, p):
        n = len(self.dashes)
        if n == 1:  # one dash: its own progress, whatever the lag and the rate's direction
            return self._leaf(0, anim.alpha(p, self.first, self.total))
        self.check(anim)
        lag, k = anim.lag_ratio, self.first
        full = (self.total - 1) * lag + 1
        u = p * full
        j = _clip(_floor((u - k * lag) / lag), 0.0, float(n - 1))
        s = anim.rate_func(u - (k + j) * lag)  # Manim's `p * full - index * lag`, index = k + j
        if not isinstance(j, X.Expr):
            return self._leaf(int(j), s)

        def pick(lo: int, hi: int):  # a balanced choice of the dash j names
            if lo == hi:
                return self._leaf(lo, s)
            mid = (lo + hi) // 2
            return X.where(j < mid + 0.5, pick(lo, mid), pick(mid + 1, hi))

        return pick(0, n - 1)

    def check(self, anim) -> None:
        """Refuses, for a shape of more than one dash, a form under which the dashes drawn
        at some instant are not a run from the first: Manim draws each dash from its start,
        so the trim can show them only while at most one is part drawn, every one before
        it whole and every one after it not begun."""
        form = (anim.rate_func, anim.lag_ratio, anim.reverse_rate_function)
        if form in self._passed:
            return
        n, what, shape = len(self.dashes), self.what, self._shape()
        if anim.reverse_rate_function:
            raise _refuse(
                f"{what} of {shape} with its rate function reversed (Uncreate's default): Manim undraws each of "
                f"its {n} dashes back to its own start, the first dash first, so a part of one dash shows beside "
                "every later dash whole, which the dashed path's one visible range cannot hold. FadeOut the "
                "shape, or Uncreate it undashed (a shape of one dash builds): `FadeOut(mob)` in its place", anim.site)
        lag = anim.lag_ratio
        if self.total > 1 and lag < 1:
            raise _refuse(
                f"{what} of {shape} with a lag ratio of {lag:g}: Manim draws its {n} dashes one after another by "
                "the lag, and below 1 a dash begins before the one before it is whole, which the dashed path's one "
                "visible range cannot hold. (In a group, a lag ratio below 1 is over its shapes, and draws each dashed one "
                "dash after dash in its turn.) Give it a lag ratio of 1 or more (Create's default is 1): "
                f"`{what}(mob, lag_ratio=1)`", anim.site)
        reach = (self.total - 1) * lag
        rate = anim.rate_func
        before = [float(rate(-reach * i / _SAMPLES)) for i in range(1, _SAMPLES + 1)]
        after = [float(rate(lag + (reach + 1 - lag) * i / _SAMPLES)) for i in range(_SAMPLES + 1)]
        if any(v > _ROUNDOFF for v in before) or any(v < 1 - _ROUNDOFF for v in after):
            name = getattr(rate, "__name__", repr(rate))
            raise _refuse(
                f"{what} of {shape} under the rate function {name}, which is not 0 or less before a dash's turn "
                "and 1 or more after it: Manim leaves a dash part drawn (or undraws it) while another is drawn, "
                "which the dashed path's one visible range cannot hold. Use a rate function that starts at 0 "
                "and ends at 1 and stays there (smooth, linear, ...): "
                f"`{what}(mob, rate_func=smooth)`", anim.site)
        self._passed.add(form)

    def _shape(self) -> str:
        return f"{type(self.member).__name__} {self.node.key or ''}".rstrip()


class _InTurn(_ByDash):
    """A dashed shape as member `i` of `n` of a group whose lag is below 1: over its turn it draws
    its dashes one after another, as `Create` of it alone does."""

    def __init__(self, member, spans: list, i: int, n: int, offset: float, equal_lengths: bool, what: str):
        super().__init__(member, spans, 0, len(spans), offset, equal_lengths, what)
        self.turn = i, n

    def __call__(self, anim, p):
        i, n = self.turn
        lag = anim.lag_ratio
        return super().__call__(_Alone(anim), _clip(p * ((n - 1) * lag + 1) - i * lag, 0.0, 1.0))


class _Alone:
    """The animation as it would draw one shape by itself: its rate function, at a lag of 1."""

    lag_ratio = 1.0

    def __init__(self, anim):
        self.rate_func, self.reverse_rate_function, self.site = anim.rate_func, anim.reverse_rate_function, anim.site
        self.alpha = anim.alpha  # of one dash: no lag enters it


def stand(member) -> bool:
    """Whether a dashed member's dashes have one place when the scene is written: Manim's, on
    points and at an offset that are numbers."""
    from palladion.geometry.dashed import MAX_DASHES, _Dashed
    from palladion.mobject.values import constant

    dash = member.node.dash
    if not isinstance(member, _Dashed) or dash.pattern:
        return False
    if dash.dash_length == 0 and dash.count > MAX_DASHES:  # `plan` refuses it
        return True
    try:
        member.get_dash_proportions()  # refuses points or an offset that vary
        constant(member.node.dash_offset, "the dash offset of a dashed shape Create draws")
    except DiagnosticError:
        return False
    return True


def plan(member, what: str, site=None):
    """Manim's dashes of a dashed drawn member whose dashes `stand`, `(spans, offset,
    equal_lengths)`, each span `(a, b)` in the path's parameter; refused by name where
    `Create`'s map cannot show them (the module's docstring)."""
    from palladion.geometry.dashed import MAX_DASHES
    from palladion.mobject.values import constant

    node, shape = member.node, f"{type(member).__name__} {member.node.key or ''}".rstrip()
    dash = node.dash
    if dash.dash_length == 0 and dash.count > MAX_DASHES:
        raise _refuse(
            f"{what} of {shape}, of {dash.count} dashes: past 2^20 the engine draws none of them (Manim draws "
            "each, one after another). Give it fewer dashes: `DashedVMobject(path, num_dashes=n)` with n at most "
            "2^20", site)
    tips = {id(getattr(member, r, None)) for r in ("tip", "start_tip")}
    others = [m for m in member._submobjects if id(m) not in tips]
    if others:
        raise _refuse(
            f"{what} of {shape}, which keeps members of its source other than its tips: Manim's dashes each carry "
            "a copy of them, drawn between the dashes, where here they are kept once. Create the dashed path and "
            "those members apart: `Create(VGroup(DashedVMobject(path), *members))` in its place, `path` the shape "
            "without those members", site)
    # Manim's cut, taken when the shape was made: the curve each dash starts and ends on
    # holds through every edit since, where the points now can round a dash end that
    # meets a joint to the other side of it (V4's `manim_dash_cut`).
    spans = member.manim_dash_cut()
    if spans is None:
        spans = member.get_dash_proportions()
    offset = constant(node.dash_offset, "the dash offset of a dashed shape Create draws")
    for j, (a, b) in enumerate(spans):
        if a > b:
            raise _refuse(
                f"{what} of {shape}: its dash {j} runs across the closed path's start ({a:.6g} to {b:.6g}), and a "
                "trim never wraps past the start. Give it a dash offset that leaves no dash across the start "
                "(0 does): `DashedVMobject(path, dash_offset=0)`", site)
        if j + 1 < len(spans) and spans[j + 1][0] < b:
            raise _refuse(
                f"{what} of {shape}: Manim's dash {j + 1} lies before dash {j} on the path (an offset that carries "
                "a dash past the open path's end makes it again at the start), so it draws them out of order "
                "along the path, which one visible range cannot hold. Give it a dash offset of 0: "
                "`DashedVMobject(path, dash_offset=0)`", site)
    if len(spans) > 1 and node.cap == fb.LineCap.Round:
        # Cairo draws a round cap on a curve of no length as a dot, and a square cap as
        # nothing (pinned Manim: a square-capped three-dash line draws no pixel at progress 0).
        raise _refuse(
            f"{what} of {shape}, whose stroke has round caps: Manim holds each dash not yet begun as a curve of "
            "no length, which Cairo's round cap draws as a dot at its start, and here a dash past the trim draws "
            "nothing. Give it butt or square caps to Create it dash after dash: `set_theme(Theme(line_cap=\"butt\"))` "
            "before the shape is made (butt is Manim's and the default theme's cap)", site)
    return spans, offset, dash.equal_lengths


__all__ = ["is_dashed", "plan"]
