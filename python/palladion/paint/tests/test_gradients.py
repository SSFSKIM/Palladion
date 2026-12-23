"""Gradients: what each way of writing one says, and the nodes a shape gets for it."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.paint import node as on
from palladion.paint.gradients import LinearGradient, RadialGradient, Stop, _encoded, _mixing


def painted_at(g, p: float) -> list[float]:
    """The colour and opacity a gradient gives at `p`, worked out as the renderer does: premultiplied, in its mix."""
    stops = g.stops
    k = max(i for i, s in enumerate(stops) if s.at <= p) if p >= stops[0].at else 0
    a, b = stops[k], stops[min(k + 1, len(stops) - 1)]
    w = 0.0 if b.at == a.at else min(max((p - a.at) / (b.at - a.at), 0.0), 1.0)
    o = a.opacity + w * (b.opacity - a.opacity)
    if o == 0:
        return [0.0] * 4
    x, y = np.array(_mixing(a.color, g.mix)), np.array(_mixing(b.color, g.mix))
    mixed = (a.opacity * (1 - w) * x + b.opacity * w * y) / o
    return [*(min(max(v, 0.0), 1.0) for v in _encoded(list(mixed), g.mix)), o]


@pytest.mark.parametrize("mix", ["oklab", "srgb", "linear"])
def test_more_colours_paint_the_same(mix) -> None:
    g = LinearGradient({0: "#1b1546", .3: ("#d8467e", .5), 1: ("#ffb45e", 0)}, mix=mix)
    for count in (3, 4, 7, 10):
        more = LinearGradient("#000000", mix=mix)
        more.stops = g.with_count(count)
        assert len(more.stops) == count and set(g.stops) <= set(more.stops)
        for p in np.linspace(0, 1, 23):
            a, b = painted_at(g, p), painted_at(more, p)
            assert np.allclose(a if a[3] > 1e-9 else a[3:], b if a[3] > 1e-9 else b[3:], atol=2e-3), (count, p)


def test_the_ways_to_write_one() -> None:
    a, b, c = P.color("#1b1546"), P.color("#d8467e"), P.color("#ffb45e")
    assert LinearGradient(a, b, c).stops == (Stop(0, a), Stop(.5, b), Stop(1, c))
    assert LinearGradient({0: a, .7: (b, .4)}).stops == (Stop(0, a), Stop(.7, b, .4))
    assert LinearGradient((1.0, 0.0, 0.0), "RED").stops[0].color == P.color("#ff0000")
    assert LinearGradient(a, b) == LinearGradient(a, b) != LinearGradient(a, b, direction=P.RIGHT)
    for wrong, says in ((lambda: LinearGradient([a, b]), "one after another"), (lambda: LinearGradient(), "a colour at least"),
                        (lambda: LinearGradient({.7: a, .2: b}), "rise"), (lambda: LinearGradient(a, (b, 2)), "from 0 to 1"),
                        (lambda: LinearGradient(a, b, direction=P.ORIGIN), "direction"), (lambda: RadialGradient(a, radius=0), "radius"),
                        (lambda: LinearGradient(a, b, start=P.UP), "together"), (lambda: LinearGradient(a, b, mix="hsv"), "mix")):
        with pytest.raises((ValueError, TypeError), match=says):
            wrong()


def test_a_shape_holds_its_gradient_in_its_own_box() -> None:
    box = P.Rectangle(width=4, height=2)
    on.lay(box, "fill", LinearGradient("#ff0000", "#0000ff", direction=P.UR))
    use = box.node.fill_paint
    assert use.unit == "box" and use.place is None and use.node.parent is box.node
    assert use.node.start[:2] == (0.0, 0.0) and use.node.end[:2] == (1.0, 1.0)
    on.lay(box, "fill", RadialGradient("#ff0000", "#0000ff", focus=.4 * P.UL))
    use = box.node.fill_paint
    assert [type(c) for c in box.node.children] == [N.RadialGradient]
    assert use.node.end[:] == (.5, .5, .5) and np.allclose(use.node.start[:], (.3, .7, 0))


def test_shapes_share_a_gradient_across_a_group() -> None:
    hills = P.VGroup(P.Square(2).shift(3 * P.LEFT), P.Square(2).shift(3 * P.RIGHT))
    for hill in hills:
        on.lay(hill, "fill", LinearGradient("#ff0000", "#0000ff", direction=P.RIGHT, across=hills))
    a, b = (h.node.fill_paint for h in hills)
    assert a.unit == "user" and a.place == b.place == (4.0, 0.0, 0.0, 1.0, 0.0, 0.0)
    line = P.Square(2).shift(P.UP)
    on.lay(line, "stroke", LinearGradient("#ff0000", "#0000ff", start=P.LEFT, end=P.RIGHT))
    assert line.node.stroke_paint.place is None and line.node.stroke_paint.node.start[:] == (-1.0, 0.0, 0.0)


def test_a_colour_turns_into_a_gradient_and_one_into_another() -> None:
    sky, day, dusk = P.Square(), LinearGradient("#3d8bd4", "#bfe3f5"), LinearGradient("#1b1546", "#d8467e", "#ffb45e")
    on.settle(sky, "fill", P.WHITE, day)
    stops = sky.node.fill_paint.node.stop_list().children
    assert [s.fill_color[:] for s in stops] == [(1.0, 1.0, 1.0)] * 2
    on.lay(sky, "fill", day)
    on.settle(sky, "fill", day, dusk)
    stops = sky.node.fill_paint.node.stop_list().children
    assert [s.offset for s in stops] == [0.0, .5, 1.0] and stops[2].fill_color[:] == tuple(P.color("#bfe3f5"))
    to = {(n, prop): v for n, prop, v in on.targets(sky, "fill", dusk)}
    assert to[stops[1], "fill_color"] == tuple(P.color("#d8467e")) and to[stops[1], "offset"] == (.5,)
    assert {v for (n, prop), v in ((k, v) for k, v in [((n, p), v) for n, p, v in on.targets(sky, "fill", P.RED)]) if prop == "opacity"} == {(1.0,)}
    with pytest.raises(NotImplementedError, match="linear and the other radial"):
        on.settle(sky, "fill", day, RadialGradient("#ffffff", "#000000"))
    with pytest.raises(NotImplementedError, match="different places"):
        on.settle(sky, "fill", day, LinearGradient("#ffffff", "#000000", start=P.UP, end=P.DOWN))
