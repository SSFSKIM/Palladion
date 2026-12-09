"""Golden: Manim CE 0.20.1's function graphs and what axes do with them
(`manim/mobject/graphing/functions.py`; `coordinate_systems.py`'s graphing; C3 V7, M2).

The sweep is registered here:

- `FunctionGraph` at its defaults and with a range, a colour and a stroke width;
  `ParametricFunction` closed and open, unsmoothed, with discontinuities (pieces), and
  with a sample step of its own;
- `Axes.plot` at the axes' range and step, a range of two terms and of three, through a
  pole with its discontinuities declared, on axes moved and scaled after they were made;
  `plot_parametric_curve`, `plot_polar_graph`, `plot_derivative_graph` and
  `plot_antiderivative_graph` (read at registered inputs);
- points on a graph: `input_to_graph_point`, `i2gp`, `i2gc`, `angle_of_tangent`,
  `slope_of_tangent`; lines to it (`get_vertical_line`, `get_horizontal_line`,
  `get_lines_to_point`, `get_vertical_lines_to_graph`, with `Line`), `get_T_label`,
  `get_secant_slope_group`, `get_graph_label` (searched for and placed);
- `get_area` (one colour: a gradient across one shape is not drawn by the package yet),
  between two graphs, and under 1/x on [0.001, 2]; `get_riemann_rectangles` sampled at
  the left, the right and the centre, below the axis, between two graphs, blended;
- `ImplicitFunction` (a circle, a cubic curve) and `plot_implicit_curve`.

A graph is compared by its record (`v7_record.py`): Manim's control points, which
Palladion computes for reads while the engine draws the curve. Functions are named
(`v7_record.FUNCTIONS`) so both sides run the same arithmetic. One golden, `v7_curves`.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v7_curves.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v7 import do, get, let, new, run_cases  # noqa: E402

GREEN, RED, BLUE = "#83C167", "#FC6255", "#58C4DD"
TAU = 6.283185307179586


def fn(name, var="f"):
    return new(var, "Fn", name)


def axes(x_range=(-4, 4, 1), y_range=(-3, 3, 1), **kwargs):
    """Axes smaller than the default, so each case's record of them stays small (`plot
    default` and `plot through a pole` keep Manim's default axes). Ranges are passed as
    lists (`List`), as a script writes them: three numbers would be read as a point."""
    return [new("xr_ax", "List", *x_range), new("yr_ax", "List", *y_range),
            new("ax", "Axes", x_range="$xr_ax", y_range="$yr_ax", **({"x_length": 8, "y_length": 5} | kwargs))]


def default_axes():
    return [new("ax", "Axes")]


GRAPH_READS = (("get_point_from_function", [1.5]), "get_start", "get_end", "get_center", "width", "height", "t_min",
               "t_max")

CURVES = [
    ("FunctionGraph default", [fn("quarter_square"), new("r", "List", -1.5, 1.5), new("m", "FunctionGraph", "$f",
                                                                                     x_range="$r"), *(get("m", *r) if isinstance(
        r, tuple) else get("m", r) for r in GRAPH_READS)]),
    ("FunctionGraph range and style", [fn("cubic"), new("r", "List", -2, 3, 0.05), new("m", "FunctionGraph", "$f",
                                                                                 x_range="$r", color={"color": RED},
                                                                                 stroke_width=2),
                                       get("m", "get_color"), get("m", "get_end")]),
    ("ParametricFunction closed", [fn("lissajous"), new("r", "List", 0, TAU, 0.05),
                                   new("m", "ParametricFunction", "$f", t_range="$r"), get("m", "get_center"),
                                   get("m", "get_point_from_function", [0.7])]),
    ("ParametricFunction unsmoothed, own step", [fn("spiral"), new("r", "List", 0, 12, 0.25),
                                                 new("m", "ParametricFunction", "$f", t_range="$r",
                                                     use_smoothing=False), get("m", "t_max")]),
    ("ParametricFunction pieces", [fn("coords_circle"), new("r", "List", 0, TAU, 0.05), new("d", "List", 1.0, 4.0),
                                   new("m", "ParametricFunction", "$f", t_range="$r", discontinuities="$d", dt=0.05),
                                   get("m", "get_end")]),
    ("plot default", [*default_axes(), fn("sin"), let("m", "ax", "plot", ["$f"]), get("m", "t_min"), get("m", "t_max"),
                      get("ax", "i2gp", [1.25, "$m"]), get("ax", "i2gc", [1.25, "$m"]),
                      get("ax", "input_to_graph_point", [-2.0, "$m"]), get("ax", "angle_of_tangent", [0.5, "$m"]),
                      get("ax", "slope_of_tangent", [0.5, "$m"])]),
    ("plot two-term range", [*axes((-1, 5, 1), (-2, 3, 1), x_length=6, y_length=4), fn("cubic"),
                             new("r", "List", 0, 4), let("m", "ax", "plot", ["$f", "$r"], {"color": {"color": GREEN}})]),
    ("plot three-term range", [*axes(), fn("quarter_square"), new("r", "List", -3, 3, 0.5),
                               let("m", "ax", "plot", ["$f", "$r"])]),
    ("plot through a pole", [*default_axes(), fn("tan"), new("r", "List", -3, 3), new("d", "List", -1.5707963267948966,
                                                                            1.5707963267948966),
                             let("m", "ax", "plot", ["$f", "$r"], {"discontinuities": "$d", "dt": 0.1}),
                             get("ax", "i2gp", [0.5, "$m"])]),
    ("plot on moved axes", [*axes(x_length=7, y_length=5), do("ax", "shift", [[1.0, -0.5, 0.0]]),
                            do("ax", "scale", [0.8]), fn("line"), let("m", "ax", "plot", ["$f"]),
                            get("ax", "i2gp", [2.0, "$m"])]),
    ("plot_parametric_curve", [*axes(), fn("coords_circle"), new("r", "List", 0, TAU, 0.1),
                               let("m", "ax", "plot_parametric_curve", ["$f"], {"t_range": "$r"}),
                               get("ax", "i2gp", [1.0, "$m"])]),
    ("plot_polar_graph", [*axes(), fn("rose"), new("r", "List", 0, TAU, 0.1),
                          let("m", "ax", "plot_polar_graph", ["$f", "$r"]), get("m", "get_point_from_function", [1.0])]),
    ("plot_derivative_graph", [*axes(), fn("cubic"), let("g", "ax", "plot", ["$f"]),
                               let("m", "ax", "plot_derivative_graph", ["$g"]),
                               get("m", "get_point_from_function", [1.0]),
                               get("m", "get_point_from_function", [-2.5])]),
    ("plot_antiderivative_graph", [*axes(), fn("line"), let("g", "ax", "plot", ["$f"]),
                                   let("m", "ax", "plot_antiderivative_graph", ["$g"], {"y_intercept": 1.0}),
                                   get("m", "get_point_from_function", [2.0]),
                                   get("m", "get_point_from_function", [-3.0])]),
    ("lines to a graph", [*axes(), fn("sin"), let("g", "ax", "plot", ["$f"]), new("L", "ClassRef", "Line"),
                          let("p", "ax", "i2gp", [1.0, "$g"]),
                          let("v", "ax", "get_vertical_line", ["$p"], {"line_func": "$L"}),
                          let("h", "ax", "get_horizontal_line", ["$p"], {"line_func": "$L", "color": {"color": RED}}),
                          let("both", "ax", "get_lines_to_point", ["$p"], {"line_func": "$L", "stroke_width": 3}),
                          let("many", "ax", "get_vertical_lines_to_graph", ["$g"],
                              {"line_func": "$L", "num_lines": 5})]),
    ("T label", [*axes(), fn("quarter_square"), let("g", "ax", "plot", ["$f"]),
                 let("m", "ax", "get_T_label", [2.0, "$g"], {"label": "x"})]),
    ("secant slope group", [*axes(), fn("cubic"), let("g", "ax", "plot", ["$f"]),
                            let("m", "ax", "get_secant_slope_group", [1.0, "$g"], {"dx": 1.5})]),
    ("graph label searched", [*axes(), fn("quarter_square"), let("g", "ax", "plot", ["$f"]),
                              let("m", "ax", "get_graph_label", ["$g"], {"label": "f"})]),
    # A label given a dot is not read here: Manim reads a MathTex's font size off its
    # height, which the dot changes, so its box would be measured at the wrong em
    # (`_v7.py`); `test_curves.py` checks the dot.
    ("graph label placed", [*axes(), fn("sin"), let("g", "ax", "plot", ["$f"]),
                            let("m", "ax", "get_graph_label", ["$g"],
                                {"label": "g", "x_val": 2.0, "direction": [0.0, 1.0, 0.0]})]),
    ("area", [*axes(), fn("sin"), let("g", "ax", "plot", ["$f"]), new("r", "List", 0, 3),
              let("m", "ax", "get_area", ["$g", "$r"], {"color": {"color": BLUE}})]),
    ("area between graphs", [*axes(), fn("sin"), fn("line", "f2"), let("g", "ax", "plot", ["$f"]),
                             let("g2", "ax", "plot", ["$f2"]), new("r", "List", -1, 1),
                             let("m", "ax", "get_area", ["$g", "$r"], {"bounded_graph": "$g2", "opacity": 0.5,
                                                                       "color": {"color": GREEN}})]),
    ("area under 1/x", [*axes(), fn("recip"), new("pr", "List", 0.001, 7), let("g", "ax", "plot", ["$f", "$pr"]),
                        new("r", "List", 0.001, 2),
                        let("m", "ax", "get_area", ["$g", "$r"], {"color": {"color": BLUE}})]),
    ("Riemann rectangles", [*axes(), fn("quarter_square"), let("g", "ax", "plot", ["$f"]), new("r", "List", 0, 3),
                            let("m", "ax", "get_riemann_rectangles", ["$g", "$r"], {"dx": 0.5})]),
    ("Riemann rectangles, right and centre", [*axes(), fn("cubic"), let("g", "ax", "plot", ["$f"]),
                                              new("r", "List", -3, 3),
                                              let("m", "ax", "get_riemann_rectangles", ["$g", "$r"],
                                                  {"dx": 0.75, "input_sample_type": "right"}),
                                              let("c", "ax", "get_riemann_rectangles", ["$g", "$r"],
                                                  {"dx": 1.0, "input_sample_type": "center", "blend": True,
                                                   "show_signed_area": False})]),
    ("Riemann rectangles between graphs", [*axes(), fn("sin"), fn("line", "f2"), let("g", "ax", "plot", ["$f"]),
                                           let("g2", "ax", "plot", ["$f2"]), new("r", "List", -2, 2),
                                           let("m", "ax", "get_riemann_rectangles", ["$g", "$r"],
                                               {"dx": 0.5, "bounded_graph": "$g2", "color": {"color": RED}})]),
    ("Riemann rectangles, invalid sample type", [*axes(), fn("sin"), let("g", "ax", "plot", ["$f"]),
                                                 let("m", "ax", "get_riemann_rectangles", ["$g"],
                                                     {"input_sample_type": "middle"})]),
    ("ImplicitFunction circle", [fn("circle"), new("m", "ImplicitFunction", "$f", max_quads=500)]),
    ("ImplicitFunction cubic curve", [fn("cubic_curve"), new("xr", "List", -4, 4), new("yr", "List", -3, 3),
                                      new("m", "ImplicitFunction", "$f", x_range="$xr", y_range="$yr", min_depth=4,
                                          max_quads=300, color={"color": RED})]),
    ("plot_implicit_curve", [*axes((-3, 3, 1), (-3, 3, 1), x_length=6, y_length=6), fn("hyperbola"),
                             let("m", "ax", "plot_implicit_curve", ["$f"], {"max_quads": 400})]),
]

if __name__ == "__main__":
    print(run_cases("v7_curves", CURVES, __file__))
