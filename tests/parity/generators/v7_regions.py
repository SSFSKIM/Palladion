"""Goldens for C3 V7's regions and implicit curves (M2) on the pinned Manim CE 0.20.1:
`get_area` (one colour: a gradient across one shape is not drawn by the package, which
draws its middle), between two graphs, and under 1/x on [0.001, 2];
`get_riemann_rectangles` sampled at the left, the right and the centre, below the axis,
between two graphs, blended; `ImplicitFunction` (a circle, a cubic curve) and
`plot_implicit_curve`. The graphs they are built on, and the helpers, are
`v7_curves.py`'s. One golden, `v7_regions`.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v7_regions.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v7 import let, new, run_cases  # noqa: E402
from v7_curves import BLUE, GREEN, RED, axes, fn  # noqa: E402

REGIONS = [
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
    print(run_cases("v7_regions", REGIONS, __file__))
