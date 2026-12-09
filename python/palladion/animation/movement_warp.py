"""Manim's `Homotopy` as a warp (C3 V5, AD8; M4's pilot).

Ported from `manim/animation/movement.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `interpolate_submobject` resets each
drawn member to its starting points and applies `homotopy(x, y, z, alpha)` to them
through `VMobject.apply_function`: anchors through the map, each handle carried with its
anchor (pulled to 0.01 of its distance, mapped, pushed back by 100). Here each drawn
member's node gets one warp clip (the core's `warp`), whose map is that function, traced
once when the animation is written with each member's time bound into it: `(x, y)` is
the point captured at the clip's start in the scene's coordinates (the
geometry as it stands then, so a subject moved or turned earlier on the timeline is
warped from there), and Manim's `alpha` is the member's progress under the rate function
and the lag (`alpha(p, i, n)`), as `get_sub_alpha` gives it. The engine carries handles
as Manim does and holds the map at progress 1 after the clip.

- **A function that cannot be traced** (a branch on a value, a call into a library the
  tracer does not know, `math` on a coordinate) is refused at the author's line with the
  tracer's reason; nothing is sampled. Its form would be a stepped bake of the points,
  which does not exist yet. A homotopy written with numpy's functions on its arguments,
  a branch as `np.where`, traces.
- **A function that moves `z`** is refused: a node's warp maps the two coordinates of its
  plane. Manim passes each point's `z`, which is 0 in the plane, and `z` is traced as 0.
- **`apply_function_kwargs`** are accepted and change nothing, as in the pinned release
  (`VMobject.apply_function` calls `Mobject.apply_function` without them); any other
  key is Manim's `TypeError`.

A `Homotopy` cannot be a member of a lagged group yet (`AnimationGroup`, `LaggedStart`):
the kernel's compile of a group has no warp of its own.
"""

from __future__ import annotations

from palladion import expr as X
from palladion.rate import smooth

from ._base import ManimAnimation

_APPLY_FUNCTION_KWARGS = ("about_point", "about_edge")


def traced(homotopy, what: str):
    """`homotopy` checked to trace into a plane's map: its three outputs at `(x, y, 0, t)`
    as expressions, `z'` the constant 0. Raises with the tracer's reason."""
    if not callable(homotopy):
        raise TypeError(f"{what}: the homotopy is a function (x, y, z, t) -> (x', y', z'), not "
                        f"{type(homotopy).__name__}")
    try:
        out = homotopy(X.param(0), X.param(1), 0.0, X.param(2))
        out = tuple(X.lift(o) for o in out)
    except Exception as e:  # what the tracer met: its own reason, kept as the cause
        raise TypeError(f"{what}: its homotopy cannot be traced into the warp's map, so it is refused rather than "
                        f"sampled: {e}. The form for a function that cannot be traced is a stepped bake of the points, "
                        "which does not exist yet; one written with numpy's functions on its arguments (a branch as "
                        "np.where) traces") from e
    if len(out) != 3:
        raise ValueError(f"{what}: a homotopy gives a point (x', y', z'), got {len(out)} component(s)")
    z = out[2]
    if not (z.op == X.Op.Const and z.value == 0.0):
        raise NotImplementedError(f"{what}: its homotopy moves z (z' = {z!r} at z = 0); a node's warp maps the two "
                                  "coordinates of its plane: keep z")
    return out


class Homotopy(ManimAnimation):
    """Applies `homotopy(x, y, z, t)` to the points `mobject` starts from, `t` going from
    0 to 1 under the rate function. `apply_function_kwargs` are accepted and do nothing,
    as in the pinned release."""

    def __init__(self, homotopy, mobject, run_time=3, apply_function_kwargs: dict | None = None, *,
                 rate_func=smooth, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool = True,
                 introducer: bool = False, key: str | None = None):
        what = type(self).__name__
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self._map = traced(homotopy, what)[:2]  # of x, y, t: params 0, 1, 2
        self.homotopy = homotopy
        self.apply_function_kwargs = dict(apply_function_kwargs) if apply_function_kwargs is not None else {}
        unknown = sorted(set(self.apply_function_kwargs) - set(_APPLY_FUNCTION_KWARGS))
        if unknown:
            raise TypeError(f"{what}: apply_function_kwargs are VMobject.apply_function's keywords "
                            f"({', '.join(_APPLY_FUNCTION_KWARGS)}), not {', '.join(unknown)}")

    def _prepare(self) -> None:
        # Manim's drawn members, in its order: the units a lag staggers.
        self._nodes = [m.node for m in self.mobject.family_members_with_points()]

    def emit(self, compiler, interval) -> None:
        if "_nodes" not in self.__dict__:  # a kernel that does not ask `_prepare` at the hand-over
            self._prepare()
        n = len(self._nodes)
        for i, node in enumerate(self._nodes):
            def fn(p, x, y, i=i):  # the traced map, its time the member's alpha
                return _bind(self._map, {0: x, 1: y, 2: self.alpha(p, i, n)})

            _warp(compiler, node, fn, interval)


def _bind(roots, params: dict) -> tuple:
    """`roots` with domain parameter `i` replaced by `params[i]`, all at once."""
    done: dict[int, X.Expr] = {}
    stack = [(r, False) for r in roots]
    while stack:
        e, ready = stack.pop()
        if id(e) in done:
            continue
        if e.op == X.Op.Param:
            done[id(e)] = X.lift(params[e.index])
        elif not ready:
            stack.append((e, True))
            stack.extend((a, False) for a in e.args if isinstance(a, X.Expr) and id(a) not in done)
        else:
            args = tuple(done[id(a)] if isinstance(a, X.Expr) else a for a in e.args)
            done[id(e)] = e if args == e.args else X.Expr(e.op, e.type, args, e.value, e.index, e.owner)
    return tuple(done[id(r)] for r in roots)


def _warp(compiler, node, fn, interval) -> None:
    """A warp clip of `node` for the animation being compiled, at its author's line, with
    the compile's record of who writes what (V3's compiler has no `warp` of its own yet;
    its `tween` and `spring` keep the same record)."""
    own = getattr(compiler, "warp", None)
    if own is not None:
        own(node, fn, during=interval)
        return
    if not hasattr(node, "warp"):
        raise TypeError(f"{type(compiler.current).__name__}: a {node.type_name} node has no geometry to warp")
    compiler._touch(node)
    compiler._wrote(node, "geometry")
    release = compiler.released(node, "geometry", interval)
    if release is None:  # an interval of no frames
        return
    compiler._exprs(node.warp(fn, during=interval, release=release, site=compiler.current.site))


__all__ = ["Homotopy"]
