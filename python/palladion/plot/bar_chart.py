"""`BarChart`: Manim CE's name for axes with bars on them, made from the values alone. The
arguments and the look (colours, width, fill and stroke of the bars) are Manim CE 0.20.1's; the
axes, their labels and the bars are the SDK's own (`bar_range`, `data_range`, `Axes.plot_bars`)."""

from __future__ import annotations

from collections.abc import Mapping

from palladion.mobject.handle import is_view
from palladion.tex.matrix import KeyedGroup
from palladion.theme.constants import MED_SMALL_BUFF
from palladion.theme.default import current_theme

from ._ranges import data_range
from ._values import varies
from .axes import Axes
from .bars import Bars, _few, _refuse_twice, bar_range

_COLORS = ("#003f5c", "#58508d", "#bc5090", "#ff6361", "#ffa600")


class BarChart(KeyedGroup):
    """Axes with a bar for each value: Manim's `BarChart`, a group of `chart.ax` (`Axes`) and
    `chart.bars` (`Axes.plot_bars`).

        chart = P.BarChart({"walk": 12, "bus": 7, "car": 3}, y_range=(0, 15), within=page.area("plot"))
        labels = chart.get_bar_labels()
        scene.add(chart, labels)
        more = chart.plot_bars({"walk": 14, "bus": 9, "car": 2})
        scene.play(P.ReplacementTransform(chart.bars, more),
                   P.ReplacementTransform(labels, more.get_bar_labels(font_size=24)))

    `values` is a list, with the names of the bars in `bar_names`, or a dict by name. The other
    keywords are Manim's (`y_range`, `x_length`, `bar_colors`, `bar_width`, ...) and those of
    `Axes`. A bar is `chart.bars["bus"]` or `chart.bars[1]`, and the methods and parts of the axes
    are the chart's too: `chart.c2p(1, 7)`, `chart.y_axis`.

    To change the values on screen, make the new bars and transform the old ones into them, as
    above. A bar stands over its name, whatever the order of the dict; a name left out has no bar
    (fade its label out). A name that comes in later needs its place from the start: 0 in the
    first values.

    Values given as expressions of trackers move the bars by themselves. The axis stays, so give it
    the least and the greatest value they reach, `y_range=(0, 15)`."""

    ONE_OBJECT = True

    def __init__(self, values, bar_names=None, y_range=None, x_length: float | None = None,
                 y_length: float | None = None, bar_colors=_COLORS, bar_width: float = .6,
                 bar_fill_opacity: float = .7, bar_stroke_width: float = 3, *, within=None, tips: bool = False,
                 numbers=None, key: str | None = None, **kwargs):
        if bar_names is not None and isinstance(values, Mapping):
            raise TypeError("BarChart: a dict of values has the names already: leave out bar_names=")
        super().__init__(key=key)
        self._bar_names = tuple(values) if isinstance(values, Mapping) else None if bar_names is None else tuple(bar_names)
        _refuse_twice(self._bar_names or (), "BarChart")
        self._look = dict(color=list(bar_colors) if isinstance(bar_colors, tuple) else bar_colors, width=bar_width,
                          fill_opacity=bar_fill_opacity, stroke_width=bar_stroke_width)
        values = self._by_name(values)
        if y_range is None:
            moving = next((k for k, v in values.items() if varies(v)), None)
            if moving is not None:
                raise ValueError(f"BarChart: the value of the bar {moving!r} moves, and the axis stays: say how far the "
                                 "values reach, y_range=(0, 15) or y_range=P.data_range([least, greatest], zero=True)")
            y_range = data_range(values, zero=True)
        if within is None:  # Manim's lengths
            theme = current_theme()
            x_length = min(len(values), 2 * theme.frame_x_radius - 2) if x_length is None else x_length
            y_length = 2 * theme.frame_y_radius - 4 if y_length is None else y_length
        lengths = {k: v for k, v in (("x_length", x_length), ("y_length", y_length)) if v is not None}
        self.ax = Axes(bar_range(values), y_range, within=within, tips=tips, key=self.child_key("ax"), **lengths, **kwargs,
                       numbers=(self._bar_names is not None, True) if numbers is None else numbers)
        self.bars = self.plot_bars(values, key=self.child_key("bars"))
        self.add(self.ax, self.bars)

    def __getattr__(self, name: str):  # what the group has not, the axes may
        ax = self.__dict__.get("ax")
        if ax is None or name.startswith("_") or not hasattr(ax, name):
            raise AttributeError(f"{type(self).__name__!r} object has no attribute {name!r}", name=name, obj=self)
        return getattr(ax, name)

    def _by_name(self, values):
        """`values` by the names of this chart's bars, or in order where they have none."""
        if isinstance(values, Mapping):
            for k in values:
                if isinstance(k, str) and self._bar_names is not None and k not in self._bar_names:
                    raise ValueError(f"BarChart: this chart has no place for the bar {k!r}: its bars are "
                                     f"{_few(self._bar_names)}. Keep those names, or make the chart with every name it "
                                     "will show, 0 where there is no value yet")
            return values
        values = list(values)
        names = range(len(values)) if self._bar_names is None else self._bar_names
        if len(names) != len(values):
            raise ValueError(f"BarChart: {len(values)} values for {len(names)} names: one for each bar")
        return dict(zip(names, values))

    def plot_bars(self, values, at=None, **style) -> Bars:
        """More bars on the chart, in its look: other values for `ReplacementTransform`."""
        return self.ax.plot_bars(self._by_name(values) if at is None and not callable(values) else values, at,
                                 **{**self._look, **style})

    def get_bar_labels(self, color=None, font_size: float = 24, buff: float = MED_SMALL_BUFF, label_constructor=None):
        """The value of each bar over its end (`Bars.get_bar_labels`)."""
        write = None if label_constructor is None else lambda v: label_constructor(f"{v:g}", font_size=font_size)
        return self.bars.get_bar_labels(color=color, font_size=font_size, buff=buff, write=write)

    def change_bar_values(self, values, update_colors: bool = True) -> None:
        """Puts bars of other values in place of the chart's, before it is shown. On screen,
        `ReplacementTransform(chart.bars, chart.plot_bars(values))` changes them."""
        if is_view(self):
            raise NotImplementedError("chart.animate.change_bar_values(values): make the new bars and transform the old "
                                      "ones into them: scene.play(P.ReplacementTransform(chart.bars, "
                                      "chart.plot_bars(values)))")
        colors = {} if update_colors else {"color": {k: self.bars[k].get_color() for k in self.bars.keys}}
        bars = self.plot_bars(values, key=self.child_key("bars"), **colors)
        self.remove(self.bars)
        self.bars = bars
        self.add(bars)


__all__ = ["BarChart"]
