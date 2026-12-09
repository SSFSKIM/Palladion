"""Golden: Manim CE 0.20.1's number lines and axes (`manim/mobject/graphing/number_line.py`,
`coordinate_systems.py` for `Axes` and `PolarPlane`, `scale.py`; C3 V7, M1).

The sweep is registered here. Each constructor parameter of `NumberLine`, `UnitInterval`,
`Axes` and `PolarPlane` at its default and at values that change the construction:

- ranges: the default (from the frame), one holding zero, one not holding zero on
  either side, a negative step direction (a range from high to low), steps that do not
  divide the range (from zero and across it), steps of 0.5, 0.25 and 1.5 (which set the
  numbers' decimal places), large numbers grouped with commas and not;
- scalings: `LogBase` with its own labels, and base 2 with plain numbers;
- length and unit size, tips (default, sized, `StealthTip`), tick size, elongated ticks
  and their multiple, the origin tick excluded, rotation, stroke and colour, no ticks;
- numbers: included, to include, to exclude, `font_size`, `label_direction` (down, up,
  right), `line_to_number_buff`, `decimal_number_config`, a `Text` constructor;
- `Axes`: `tips`, lengths given and not, each of `axis_config`, `x_axis_config` and
  `y_axis_config`, a logarithmic axis, axes moved, turned, scaled and sheared, one axis
  moved alone, an axis no longer than its tip;
- `PolarPlane`: every azimuth unit, `azimuth_step`, `azimuth_offset`, both directions,
  compact and spread fractions, `faded_line_ratio`, `radius_step`, both line styles,
  `radius_config`, label font size and buff, invalid units;

and the methods of the `coords` family on these classes: conversions both ways (one
point, lists of points, the polar ones, `@`), unit sizes and vectors, tick ranges,
ticks, numbers and labels made and added, axis labels (one pushed back onto the screen),
`add_coordinates` with default, listed and labelled values, turns about a number,
`get_vector`, `prepare_for_nonlinear_transform`, `get_radian_label`.

On a logarithmic axis `p2c` and `p2n` are not read here: Palladion's invert `c2p` and
`n2p` (the design session's ruling), where the pinned Manim interpolates between the
scaled ends; `test_fix_wave.py` asserts the inverse.

Labels are typeset by the pinned release (LaTeX, Pango) and compared by their boxes
(`_v7.py`). It writes three goldens, `v7_number_line`, `v7_axes` and `v7_polar_plane`,
each under the size a committed golden keeps to.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v7_coords.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v7 import do, get, let, new, run_cases  # noqa: E402

GREEN, RED = "#83C167", "#FC6255"
UP, RIGHT, LEFT, DOWN = [0.0, 1.0, 0.0], [1.0, 0.0, 0.0], [-1.0, 0.0, 0.0], [0.0, -1.0, 0.0]
LINE_READS = ("get_tick_range", "get_unit_size", "get_unit_vector", "get_start", "get_end", ("n2p", [2.5]),
              ("p2n", [[1.5, 0.3, 0.0]]), ("number_to_point", [[1.0, 2.0, 3.0]]),
              ("point_to_number", [[[0.5, 0.0, 0.0], [-1.0, 0.2, 0.0]]]))


def built(cls, *args, reads=(), x_range=None, y_range=None, **kwargs):
    """A case's steps: the object `m` built, then each read (a name, or a tuple of name,
    args and kwargs). A range is passed as a list (`List`), as a script writes it, so its
    integers stay integers: Manim reads a number's decimal places off the step's string."""
    steps = []
    for key, r in (("x_range", x_range), ("y_range", y_range)):
        if r is not None:
            steps.append(new(key, "List", *r))
            kwargs[key] = "$" + key
    steps.append(new("m", cls, *args, **kwargs))
    return steps + [get("m", *r) if isinstance(r, tuple) else get("m", r) for r in reads]


def labels(name, *pairs):
    """A dict of labels by number (`Dict`), which a program's JSON cannot key by number."""
    return new(name, "Dict", *[list(p) for p in pairs])


AXES_READS = (("c2p", [1.0, 2.0]), ("p2c", [[1.0, 1.0, 0.0]]), "get_origin", "get_x_unit_size", "get_y_unit_size")

NUMBER_LINE = [
    ("NumberLine default", built("NumberLine", reads=LINE_READS)),
    ("NumberLine numbers across zero", built("NumberLine", x_range=[-3, 3, 1], length=6, include_numbers=True,
                                             reads=LINE_READS)),
    ("NumberLine range above zero", built("NumberLine", x_range=[2, 8, 2], include_numbers=True, include_tip=True,
                                          reads=LINE_READS)),
    ("NumberLine range below zero", built("NumberLine", x_range=[-9, -3, 1.5], length=5, include_numbers=True,
                                          reads=("get_tick_range", ("n2p", [-4.0])))),
    ("NumberLine negative step direction", built("NumberLine", x_range=[3, -3, -1], length=6, include_numbers=True,
                                                 reads=LINE_READS)),
    ("NumberLine negative step direction, tip", built("NumberLine", x_range=[2, -2, -1], length=4, include_tip=True,
                                                      reads=("get_tick_range", ("n2p", [1.0])))),
    ("NumberLine step not dividing, across zero", built("NumberLine", x_range=[-1, 2.5, 0.75], length=7,
                                                        include_numbers=True, include_tip=True, reads=LINE_READS)),
    ("NumberLine step not dividing, from zero", built("NumberLine", x_range=[0, 5, 2], include_numbers=True,
                                                      reads=("get_tick_range",))),
    ("NumberLine log scale", [new("s", "LogBase"),
                              *built("NumberLine", x_range=[0, 3, 1], scaling="$s", include_numbers=True),
                              get("m", "get_tick_range"), get("m", "n2p", [100.0]),
                              get("m", "get_unit_size")]),
    ("NumberLine log base 2, plain numbers", [
        new("s", "LogBase", base=2, custom_labels=False),
        *built("NumberLine", x_range=[-1, 4, 1], length=8, scaling="$s", include_numbers=True),
        get("m", "get_tick_range"), get("m", "n2p", [8.0]), get("m", "number_to_point", [[0.5, 1.0, 2.0]])]),
    ("NumberLine unit size", built("NumberLine", x_range=[-4, 4, 1], unit_size=0.5, reads=LINE_READS)),
    ("NumberLine sized tip", built("NumberLine", x_range=[-2, 2, 1], include_tip=True, tip_width=0.2, tip_height=0.5,
                                   reads=("get_end", "get_unit_size", ("n2p", [2.0])))),
    ("NumberLine stealth tip", [new("cls", "ClassRef", "StealthTip"),
                                *built("NumberLine", x_range=[-2, 3, 1], include_tip=True, tip_shape="$cls")]),
    ("NumberLine elongated ticks", built("NumberLine", x_range=[-4, 4, 1], numbers_with_elongated_ticks=[-2, 0, 3],
                                         longer_tick_multiple=3, tick_size=0.15)),
    ("NumberLine origin tick excluded", built("NumberLine", x_range=[-3, 3, 1], exclude_origin_tick=True,
                                              reads=("get_tick_range",))),
    ("NumberLine rotated", built("NumberLine", x_range=[-3, 3, 1], rotation=0.5, include_numbers=True,
                                 include_tip=True, reads=LINE_READS)),
    ("NumberLine styled", built("NumberLine", x_range=[-2, 2, 1], color={"color": GREEN}, stroke_width=4,
                                include_tip=True)),
    ("NumberLine no ticks", built("NumberLine", x_range=[-2, 2, 1], include_ticks=False, include_numbers=True)),
    ("NumberLine number config", built("NumberLine", x_range=[-2, 2, 1], include_numbers=True, label_direction=UP,
                                       line_to_number_buff=0.4, font_size=24,
                                       decimal_number_config={"num_decimal_places": 2, "include_sign": True},
                                       numbers_to_exclude=[1])),
    ("NumberLine numbers to include", built("NumberLine", x_range=[-3, 3, 0.5], numbers_to_include=[-2.5, 0, 1.5])),
    ("NumberLine Text numbers", [new("cls", "ClassRef", "Text"),
                                 *built("NumberLine", x_range=[-2, 2, 1], include_numbers=True,
                                     label_constructor="$cls")]),
    ("NumberLine numbers to the right", built("NumberLine", x_range=[-2, 2, 1], rotation=1.5707963267948966,
                                              label_direction=RIGHT, include_numbers=True)),
    ("NumberLine quarter steps", built("NumberLine", x_range=[0, 1, 0.25], length=8, include_numbers=True)),
    ("NumberLine large numbers", built("NumberLine", x_range=[0, 5000, 1000], length=10, include_numbers=True)),
    ("NumberLine large numbers without commas", built("NumberLine", x_range=[0, 5000, 1000], length=10,
                                                      include_numbers=True,
                                                      decimal_number_config={"group_with_commas": False})),
    ("NumberLine made numbers and ticks", [
        *built("NumberLine", x_range=[-3, 3, 1]),
        get("m", "get_number_mobject", [-2.0], {"direction": UP, "buff": 0.5, "font_size": 30}),
        get("m", "get_number_mobject", [1.5], {"num_decimal_places": 3}),
        get("m", "get_tick", [1.0, 0.3]), get("m", "get_tick", [-2.0]), get("m", "get_tick_marks")]),
    ("NumberLine numbers added later", [
        *built("NumberLine", x_range=[-3, 3, 1]),
        do("m", "add_numbers", [[-1.0, 1.0, 2.0]], {"excluding": [2.0], "font_size": 20})]),
    ("NumberLine labels added", [
        new("t", "MathTex", "a"), *built("NumberLine", x_range=[-3, 3, 1]), labels("d", (1.0, "$t"), (2.5, 2.5)),
        do("m", "add_labels", ["$d"]), get("m", "labels")]),
    ("NumberLine Text labels added", [
        new("cls", "ClassRef", "Text"), *built("NumberLine", x_range=[-3, 3, 1], label_constructor="$cls"),
        labels("d", (-2.0, "left"), (2.0, "right")),
        do("m", "add_labels", ["$d"], {"direction": UP, "font_size": 30})]),
    ("NumberLine turned about numbers", [
        *built("NumberLine", x_range=[-3, 3, 1], include_tip=True), do("m", "rotate_about_zero", [0.3]),
        get("m", "n2p", [1.0]), do("m", "rotate_about_number", [2.0, -0.6]), get("m", "n2p", [1.0]),
        get("m", "p2n", [[0.0, 0.0, 0.0]])]),
    ("NumberLine matmul", built("NumberLine", x_range=[-3, 3, 1], length=4,
                                reads=(("__matmul__", [2.0]), ("__rmatmul__", [[1.0, 0.0, 0.0]])))),
    ("UnitInterval default", built("UnitInterval", reads=LINE_READS)),
    ("UnitInterval numbers", built("UnitInterval", include_numbers=True)),
    ("UnitInterval sized, with tip", built("UnitInterval", unit_size=6, include_tip=True, include_numbers=True,
                                           numbers_with_elongated_ticks=[0.5],
                                           decimal_number_config={"num_decimal_places": 2})),
]

AXES = [
    ("Axes default", built("Axes", reads=AXES_READS)),
    ("Axes ranges without zero", built("Axes", x_range=[2, 10, 2], y_range=[-5, -1, 1], x_length=8, y_length=4,
                                       reads=AXES_READS)),
    ("Axes numbers", built("Axes", x_range=[-1, 5, 1], y_range=[-2, 3, 1], x_length=6, y_length=4,
                           axis_config={"include_numbers": True}, reads=AXES_READS)),
    ("Axes logarithmic", [new("s", "LogBase", custom_labels=True),
                          *built("Axes", x_range=[0, 10, 1], y_range=[-2, 6, 1], tips=False,
                              axis_config={"include_numbers": True}, y_axis_config={"scaling": "$s"}),
                          get("m", "c2p", [5.0, 100.0])]),
    ("Axes logarithmic origin", [new("s", "LogBase"), *built("Axes", x_range=[0, 10, 1], y_range=[-2, 6, 1],
                                                              y_axis_config={"scaling": "$s"}),
                                 get("m", "get_origin")]),
    ("Axes without tips or lengths", built("Axes", x_range=[-3, 3], y_range=[-2, 2], tips=False, x_length=None,
                                           y_length=None, reads=AXES_READS)),
    ("Axes configs", built("Axes", x_range=[-3, 3, 1], y_range=[-2, 2, 1], x_length=6, y_length=4,
                           axis_config={"stroke_width": 3, "tick_size": 0.2},
                           x_axis_config={"font_size": 24, "include_numbers": True, "numbers_to_exclude": [0, 2]},
                           y_axis_config={"label_direction": RIGHT, "include_numbers": True,
                                          "decimal_number_config": {"num_decimal_places": 1}})),
    ("Axes steps not dividing", built("Axes", x_range=[-1.5, 4, 1.25], y_range=[-1, 3.5, 2], x_length=7,
                                      y_length=5, axis_config={"include_numbers": True}, reads=AXES_READS)),
    ("Axes negative step direction", built("Axes", x_range=[4, -4, -2], y_range=[3, -3, -1], x_length=8,
                                           y_length=6, reads=AXES_READS)),
    ("Axes conversions", [
        *built("Axes", x_range=[-1, 5, 1], y_range=[-2, 3, 1], x_length=6, y_length=4),
        get("m", "c2p", [[[0.0, 1.0], [1.0, 1.0], [1.0, 0.0]]]), get("m", "c2p", [[0.0, 1.0, 1.0], [1.0, 1.0, 0.0]]),
        get("m", "c2p", [[1.0, 2.0, 0.0]]), get("m", "p2c", [[[0.0, 0.0, 1.0], [1.0, 0.0, 0.0]]]),
        get("m", "polar_to_point", [2.0, 0.7]), get("m", "point_to_polar", [[1.0, 1.0, 0.0]]),
        get("m", "pr2pt", [1.0, -0.4]), get("m", "pt2pr", [[-1.0, 0.5, 0.0]]),
        get("m", "__matmul__", [[1.0, 2.0, 0.0]]), get("m", "__rmatmul__", [[0.5, 0.5, 0.0]]),
        get("m", "get_axis", [1]), get("m", "get_axes")]),
    ("Axes labels", [
        *built("Axes", x_range=[-1, 5, 1], y_range=[-2, 3, 1], x_length=6, y_length=4),
        get("m", "get_axis_labels"), get("m", "get_x_axis_label", ["t"], {"edge": DOWN, "direction": DOWN, "buff": 0.5}),
        get("m", "get_y_axis_label", [2.5], {"edge": LEFT, "direction": LEFT, "buff": 0.3})]),
    ("Axes labels pushed onto the screen", [
        *built("Axes", x_range=[-7, 7, 1], y_range=[-4, 4, 1], x_length=14, y_length=8),
        get("m", "get_axis_labels", ["x", "f(x)"])]),
    ("Axes coordinates", [*built("Axes", x_range=[-1, 5, 1], y_range=[-2, 3, 1], x_length=6, y_length=4),
                          do("m", "add_coordinates"), get("m", "coordinate_labels")]),
    ("Axes coordinates listed", [*built("Axes", x_range=[-1, 5, 1], y_range=[-2, 3, 1], x_length=6, y_length=4),
                                 do("m", "add_coordinates", [[1.0, 2.0, 4.0], None])]),
    ("Axes coordinates labelled", [new("t", "MathTex", "a"),
                                   *built("Axes", x_range=[-1, 5, 1], y_range=[-2, 3, 1], x_length=6, y_length=4),
                                   labels("d", (1.0, "$t"), (3.0, 3.5)), do("m", "add_coordinates", ["$d"])]),
    ("Axes logarithmic coordinates", [new("s", "LogBase"),
                                      *built("Axes", x_range=[0, 4, 1], y_range=[0, 3, 1], x_length=6, y_length=4,
                                          y_axis_config={"scaling": "$s"}),
                                      do("m", "add_coordinates")]),
    ("Axes sheared", [*built("Axes", x_range=[-2, 2, 1], y_range=[-2, 2, 1], x_length=4, y_length=4, tips=False),
                      do("m", "apply_matrix", [[[1.0, 1.0], [0.0, 1.0]]]), get("m", "p2c", [[1.0, 0.0, 0.0]]),
                      get("m", "c2p", [1.0, 1.0]), get("m", "c2p", [[0.0, 1.0, 2.0], [2.0, 1.0, 0.0]])]),
    ("Axes with one axis moved", [*built("Axes", x_range=[-2, 2, 1], y_range=[-2, 2, 1], x_length=4, y_length=4,
                                         tips=False),
                                  let("y", "m", "get_y_axis"), do("y", "shift", [RIGHT]), get("m", "c2p", [0.0, 0.0]),
                                  get("m", "c2p", [1.0, 1.0]), get("m", "p2c", [[1.0, 1.0, 0.0]])]),
    ("Axes shorter than their tips", built("Axes", x_length=0.35, reads=AXES_READS)),
    ("Axes moved", [*built("Axes", x_range=[-1, 5, 1], y_range=[-2, 3, 1], x_length=6, y_length=4),
                    do("m", "shift", [[1.0, -0.5, 0.0]]), do("m", "rotate", [0.4]), do("m", "scale", [1.5]),
                    get("m", "c2p", [1.0, 2.0]), get("m", "p2c", [[0.5, 0.5, 0.0]]), get("m", "get_origin")]),
]

POLAR = [
    ("PolarPlane default", built("PolarPlane", reads=("get_origin", ("polar_to_point", [2.0, 0.5])))),
    ("PolarPlane pi radians", [new("m", "PolarPlane", size=6, radius_max=3), do("m", "add_coordinates")]),
    ("PolarPlane tau radians", [new("m", "PolarPlane", azimuth_units="TAU radians", azimuth_step=8, size=5,
                                    radius_max=2), do("m", "add_coordinates")]),
    ("PolarPlane degrees", [new("m", "PolarPlane", azimuth_units="degrees", azimuth_offset=0.3,
                                azimuth_direction="CW", size=6, radius_max=3), do("m", "add_coordinates")]),
    ("PolarPlane gradians", [new("m", "PolarPlane", azimuth_units="gradians", azimuth_step=8, size=5),
                             do("m", "add_coordinates")]),
    ("PolarPlane without units", [new("m", "PolarPlane", azimuth_units=None, azimuth_step=4, size=5),
                                  do("m", "add_coordinates")]),
    ("PolarPlane spread fractions", [new("m", "PolarPlane", azimuth_compact_fraction=False, azimuth_step=12, size=6,
                                         radius_max=3), do("m", "add_coordinates")]),
    ("PolarPlane faded lines", built("PolarPlane", faded_line_ratio=2, radius_step=0.5, radius_max=2, size=4,
                                     background_line_style={"stroke_color": {"color": GREEN}})),
    ("PolarPlane faded style", built("PolarPlane", faded_line_ratio=3, azimuth_step=6, radius_max=2,
                                     faded_line_style={"stroke_color": {"color": RED}, "stroke_width": 1.5},
                                     reads=("faded_lines", "background_lines"))),
    ("PolarPlane label sizes", [new("m", "PolarPlane", azimuth_label_font_size=33.6, azimuth_label_buff=0.3,
                                    radius_config={"font_size": 33.6}, size=6, radius_max=3),
                                new("r", "List", 1.0, 2.0), new("a", "List", 0.0, 0.25, 0.5),
                                do("m", "add_coordinates", ["$r", "$a"])]),
    ("PolarPlane methods", [new("m", "PolarPlane", size=6, radius_max=3),
                            get("m", "get_vector", [[1.0, 1.0]]), get("m", "get_radian_label", [0.25]),
                            get("m", "get_radian_label", [0.5], {"font_size": 30}),
                            do("m", "prepare_for_nonlinear_transform", [12])]),
    ("PolarPlane invalid units", built("PolarPlane", azimuth_units="turns")),
    ("PolarPlane invalid direction", built("PolarPlane", azimuth_direction="up")),
]

GOLDENS = {"v7_number_line": NUMBER_LINE, "v7_axes": AXES, "v7_polar_plane": POLAR}

if __name__ == "__main__":
    for name, cases in GOLDENS.items():
        print(run_cases(name, cases, __file__))
