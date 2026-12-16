"""calcab-u5c03-first-derivative-test, S01_Hook, reduced to its updater: a plotted curve whose
updater rebuilds it with `become` from a tracker a play sweeps (the release's scene, source line
87). One of the two distinct scenes head 1 traces whole in held4 (each also in a patch copy). It
builds by neither path today: `become` is refused until the floor's `Baked.redraw_paths`."""

from palladion import Axes, ValueTracker
from palladion.timeline import Scene, Sequential, Wait

CLASS = "b-served"
Y_ROWS: list = ["reads: the tracker's value (shown, animated); writes: the curve's geometry (redraw_paths)"]
CAUSES: list = ["geometry rebuilt by become (redraw_paths)"]
SOURCE = "calcab-u5c03-first-derivative-test S01_Hook, translated and reduced"
NAMED_DIFFERENCES: list = []


def g_s(x, s):
    return 0.35 * (x ** 3 + s * x ** 2) + 0.9


def make() -> Scene:
    ax = Axes(x_range=[-3, 3, 1], y_range=[-2, 4, 1], x_length=7, y_length=5)
    s = ValueTracker(2.6)
    curve = ax.plot(lambda x: g_s(x, 2.6), x_range=[-2.2, 1.6])
    curve.node.key = "curve"
    curve.add_updater(lambda m: m.become(ax.plot(lambda x: g_s(x, s.get_value()), x_range=[-2.2, 1.6])))
    sc = Scene(fps=60)
    sc.add(ax, curve)
    sc.timeline = Sequential(s.animate(run_time=5.3).set_value(1.9), s.animate(run_time=3.7).set_value(1.45),
                             Wait(1.0))
    return sc
