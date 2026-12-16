"""calcab-u5c03-first-derivative-test, S12_Payoff, reduced to its updaters: the curve rebuilt with
`become` from a swept tracker, and verdict glyphs whose opacity branches on the tracker's value
(`1.0 if a < s <= b else 0.0`, the release's scene around source line 1420). The second of the two
distinct scenes head 1 traces whole in held4. It builds by neither path today: `become` waits on
`Baked.redraw_paths`, and a branch on an animated value is refused until the stage's table serves
it."""

from palladion import Axes, Square, ValueTracker
from palladion.timeline import Scene, Sequential, Wait

CLASS = "b-served"
Y_ROWS: list = ["reads: the tracker's value (shown, animated), used in a branch; writes: geometry (redraw_paths), opacity"]
CAUSES: list = ["geometry rebuilt by become (redraw_paths)", "branch on an animated value"]
SOURCE = "calcab-u5c03-first-derivative-test S12_Payoff, translated and reduced"
NAMED_DIFFERENCES: list = []


def g_s(x, s):
    return 0.35 * (x ** 3 + s * x ** 2) + 0.9


def make() -> Scene:
    ax = Axes(x_range=[-3, 3, 1], y_range=[-2, 4, 1], x_length=7, y_length=5)
    s = ValueTracker(0.0)
    curve = ax.plot(lambda x: g_s(x, 0.0), x_range=[-2.2, 1.6])
    curve.node.key = "curve"
    curve.add_updater(lambda m: m.become(ax.plot(lambda x: g_s(x, s.get_value()), x_range=[-2.2, 1.6])))
    sc = Scene(fps=60)
    sc.add(ax, curve)
    for i, (lo, hi) in enumerate(((-9.0, -0.01), (-0.01, 0.01), (0.01, 9.0))):
        g = Square(side_length=0.3).move_to((4.5, 1.0 - 0.6 * i, 0.0))
        g.node.key = f"verdict{i}"
        g.add_updater(lambda m, a=lo, b=hi: m.set_opacity(1.0 if a < s.get_value() <= b else 0.0))
        sc.add(g)
    sc.timeline = Sequential(s.animate(run_time=3.3).set_value(2.6), s.animate(run_time=2.7).set_value(-2.6),
                             s.animate(run_time=2.5).set_value(0.0), Wait(1.0))
    return sc
