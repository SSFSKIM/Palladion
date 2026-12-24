"""An entrance or an exit of what a value places, turns or sizes: at every frame it is drawn as that animation draws the
object as the value has it at that frame, so it ends where the value has it, with no step."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated

POINT = np.array([-2., 1.5, 0.])
FPS, TIME = 10, .5


def middle(X):
    return (X.min(0) + X.max(0)) / 2


def carried(X0, X):
    """Where the middle that the object has as the film starts is now: the object is an image of what it was."""
    one = np.column_stack([X0[:, :2], np.ones(len(X0))])
    return np.append(np.append(middle(X0)[:2], 1.) @ np.linalg.lstsq(one, X[:, :2], rcond=None)[0], 0.)


def about(X, c, size, angle=0.):
    s, k = np.sin(angle), np.cos(angle)
    return c + size * (X - c) @ np.array([[k, s, 0], [-s, k, 0], [0, 0, 1]])


# The entrance or exit, and what it draws of the points `X` that the object has, whose middle is `m`: `a` is how much of it
# is there. An edge that it grows from is as far from the middle as it was.
WAYS = {
    "GrowFromCenter": (lambda x: P.GrowFromCenter(x), lambda X, a, m: about(X, m, a)),
    "GrowFromPoint": (lambda x: P.GrowFromPoint(x, POINT), lambda X, a, m: about(X, POINT, a)),
    "GrowFromEdge": (lambda x: P.GrowFromEdge(x, P.DOWN), lambda X, a, m: about(X, m - [0, .4 if len(X) == 16 else .5, 0], a)),
    "SpinInFromNothing": (lambda x: P.SpinInFromNothing(x), lambda X, a, m: about(X, m, a, (a - 1) * np.pi / 2)),
    "FadeIn": (lambda x: P.FadeIn(x), lambda X, a, m: X),
    "FadeIn(scale=)": (lambda x: P.FadeIn(x, scale=.5), lambda X, a, m: about(X, m, .5 + a / 2)),
    "FadeIn(shift=)": (lambda x: P.FadeIn(x, shift=P.UP), lambda X, a, m: X - (1 - a) * P.UP),
    "FadeIn(shift=, scale=)": (lambda x: P.FadeIn(x, shift=P.UP, scale=2), lambda X, a, m: about(X, m, 2 - a) - (1 - a) * P.UP),
    "FadeIn(target_position=)": (lambda x: P.FadeIn(x, target_position=POINT), lambda X, a, m: X + (1 - a) * (POINT - m)),
    "FadeOut(scale=)": (lambda x: P.FadeOut(x, scale=.5), lambda X, a, m: about(X, m, .5 + a / 2)),
    "FadeOut(shift=)": (lambda x: P.FadeOut(x, shift=P.UP), lambda X, a, m: X + (1 - a) * P.UP),
}
# What a value does to it. `v` runs from 0 to 1 while the entrance plays, and goes on after it.
DOES = {
    "sizes": lambda x, v: x.scale(1 + v), "turns": lambda x, v: x.rotate(v), "places": lambda x, v: x.shift(v * P.RIGHT),
    "sizes about a point": lambda x, v: x.scale(1 + v, about_point=(0, 0, 0)),
    "turns about a point": lambda x, v: x.rotate(v, about_point=(0, 0, 0)),
    "stretches": lambda x, v: x.stretch(1 + v, 0),
    "all of it": lambda x, v: x.scale(1 + v).rotate(v).shift(v * P.RIGHT),
}
KINDS = {"a square": lambda: P.Rectangle(width=1.2, height=.8).shift((1, .5, 0)),
         "a triangle": lambda: P.Polygon((0, 0, 0), (1.5, 0, 0), (0, 1, 0))}


def film(pld_ir, tmp_path, kind, does, way, name):
    x, v = KINDS[kind](), P.ValueTracker(0.)
    DOES[does](x, v.value)
    x.node.key = "x"
    s = P.Scene(fps=FPS)
    if way is None:
        s.add(x)
        s.play(v.animate.set_value(1.), run_time=TIME, rate_func=P.linear)
    else:
        if name.startswith("FadeOut"):
            s.add(x)
        s.play(WAYS[way][0](x), v.animate.set_value(1.), run_time=TIME, rate_func=P.linear)
    if not name.startswith("FadeOut"):
        s.play(v.animate.set_value(2.), run_time=.2)
    ev = Evaluated(pld_ir, s, tmp_path, "film" if way else "live")
    return [ev.points("x", f) if ev.visible("x", f) else None for f in range(len(ev.frames))]


@pytest.mark.parametrize("does", list(DOES))
@pytest.mark.parametrize("way", list(WAYS))
@pytest.mark.parametrize("kind", list(KINDS))
def test_it_is_drawn_of_the_object_as_the_value_has_it(pld_ir, tmp_path, way, does, kind) -> None:
    live, drawn = film(pld_ir, tmp_path, kind, does, None, way), film(pld_ir, tmp_path, kind, does, way, way)
    n = round(FPS * TIME)
    assert len(live) == len(drawn) and drawn[n - 1] is not None
    for f, (X, D) in enumerate(zip(live, drawn, strict=True)):
        a = min(f / n, 1.)
        a = 1 - a if way.startswith("FadeOut") else a
        if D is not None:
            np.testing.assert_allclose(D, WAYS[way][1](X, a, carried(live[0], X)), atol=1e-6, err_msg=f"frame {f}")
        else:
            assert f == 0 or way.startswith("FadeOut") and f >= n, f


# -- what is more than one path, and what else enters ------------------------------------------------
def ends_where_it_is(pld_ir, tmp_path, make, does, enter) -> None:
    films = []
    for entrance in (False, True):
        x, v = make(), P.ValueTracker(0.)
        does(x, v.value)
        parts = [m for m in x.get_family() if m.node is not None and type(m.node).__name__ in ("Path", "ExprPath")]
        for i, m in enumerate(parts):
            m.node.key = f"m{i}"
        s = P.Scene(fps=FPS)
        if not entrance:
            s.add(x)
        s.play(*([enter(x)] if entrance else []), v.animate.set_value(1.), run_time=TIME, rate_func=P.linear)
        s.play(v.animate.set_value(2.), run_time=.2)
        ev = Evaluated(pld_ir, s, tmp_path, f"film{entrance}")
        films.append([np.concatenate([ev.points(f"m{i}", f) for i in range(len(parts))]) for f in range(len(ev.frames))])
    live, drawn = films
    n = round(FPS * TIME)
    np.testing.assert_allclose(drawn[n:], live[n:], atol=1e-6)
    last = np.abs(drawn[n - 1] - live[n - 1]).max()  # one frame before its end there is a fifth of it to come
    assert last < 1.2 * max(np.abs(drawn[k] - live[k]).max() for k in range(1, n)) and last < 1.2


@pytest.mark.parametrize("enter", [P.GrowFromCenter, lambda x: P.GrowFromPoint(x, POINT), P.SpinInFromNothing,
                                   lambda x: P.FadeIn(x, scale=.5), lambda x: P.FadeIn(x, scale=.5, lag_ratio=.3)],
                         ids=["GrowFromCenter", "GrowFromPoint", "SpinInFromNothing", "FadeIn(scale=)", "FadeIn(scale=, lag_ratio=)"])
@pytest.mark.parametrize("does", [k for k in DOES if k != "stretches"])
@pytest.mark.parametrize("make", [lambda: P.VGroup(P.Square(.5), P.Circle(.2).shift(P.RIGHT)),
                                  lambda: P.VGroup(P.Square(.5), P.VGroup(P.Dot(), P.Square(.3).shift(P.UP)))], ids=["a group", "groups"])
def test_a_group_ends_where_the_value_has_it(pld_ir, tmp_path, make, does, enter) -> None:
    ends_where_it_is(pld_ir, tmp_path, make, DOES[does], enter)


@pytest.mark.parametrize("enter", [P.GrowArrow, lambda x: P.FadeIn(x, shift=P.UP)], ids=["GrowArrow", "FadeIn(shift=)"])
@pytest.mark.parametrize("does", ["places", "turns"])
def test_an_arrow_ends_where_the_value_has_it(pld_ir, tmp_path, does, enter) -> None:
    ends_where_it_is(pld_ir, tmp_path, lambda: P.Arrow((-1, 0, 0), (1, .5, 0)), DOES[does], enter)


def test_the_time_sizes_it_as_it_grows(pld_ir, tmp_path) -> None:
    x = P.Square(1., key="x").scale(1 + P.expr.time())
    s = P.Scene(fps=FPS)
    s.play(P.GrowFromCenter(x), run_time=TIME, rate_func=P.linear)
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose([np.ptp(ev.points("x", f)[:, 0]) for f in range(1, len(ev.frames))],
                               [(1 + f / FPS) * min(f / 5, 1.) for f in range(1, len(ev.frames))], atol=1e-6)
