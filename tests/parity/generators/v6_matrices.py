"""Golden: Manim CE 0.20.1's matrices (`manim/mobject/matrix.py`: the four matrices and
`get_det_text`), `Vector.coordinate_label`, `BraceLabel` and `BraceText`, given the boxes of
their entries and brackets (C3 V6 M3). The stand-ins and the runner are `_v6.py`'s.

    PATH=/Library/TeX/texbin:$PATH ~/.local/share/palladion-spikes/s2/venv/bin/python -I \\
        tests/parity/generators/v6_matrices.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v6 import BLUE, GREEN, LEFT, ORIGIN, RED, RIGHT, UL, UP, do, generate, get, let, new, rows  # noqa: E402

INTS = rows(["1", "2"], ["3", "4"])
TALL = rows([r"\frac{1}{2}", "x"], ["y^2", r"\sqrt{3}"], ["-1", "0"])
WIDE = rows(["a", "b", "c"])
ACCESSORS = ("get_rows", "get_columns", "get_entries", "get_brackets")
WHOLE = ("get_center", "width", "height")


def matrix(cls, data, *, reads=ACCESSORS, **kwargs) -> list:
    return [new("m", cls, data, **kwargs), *(get("m", r) for r in reads)]


MATRIX_CASES = [
    ("Matrix of integers", matrix("Matrix", INTS)),
    ("Matrix tall entries", matrix("Matrix", TALL, reads=(*ACCESSORS, *WHOLE))),
    ("Matrix one row", matrix("Matrix", WIDE)),
    ("Matrix one column, many rows", matrix("Matrix", rows(["1"], ["2"], ["3"], ["4"], ["5"]),
                                            reads=("get_brackets", *WHOLE))),
    ("Matrix buffs", matrix("Matrix", TALL, v_buff=1.2, h_buff=0.9, bracket_h_buff=0.3, bracket_v_buff=0.05)),
    ("Matrix aligned up-left", matrix("Matrix", TALL, element_alignment_corner=UL)),
    ("Matrix aligned at centres", matrix("Matrix", TALL, element_alignment_corner=ORIGIN)),
    ("Matrix parentheses", matrix("Matrix", TALL, left_bracket="(", right_bracket=")")),
    ("Matrix braces", matrix("Matrix", INTS, left_bracket=r"\{", right_bracket=r"\}")),
    ("Matrix bars", matrix("Matrix", INTS, left_bracket="|", right_bracket="|")),
    ("Matrix unstretched brackets", matrix("Matrix", TALL, stretch_brackets=False)),
    ("Matrix bracket config", matrix("Matrix", INTS, bracket_config={"color": RED, "font_size": 30})),
    ("Matrix entry config", matrix("Matrix", INTS, element_to_mobject_config={"font_size": 30, "color": GREEN})),
    ("Matrix element_to_mobject Tex", [new("cls", "ClassRef", "Tex"),
                                       new("m", "Matrix", rows(["ab", "c"], ["d", "efg"]), element_to_mobject="$cls"),
                                       get("m", "get_entries")]),
    ("Matrix column colours", [new("m", "Matrix", TALL), do("m", "set_column_colors", [{"color": RED},
                                                                                      {"color": GREEN}]),
                               get("m", "get_columns")]),
    ("Matrix row colours", [new("m", "Matrix", TALL), do("m", "set_row_colors", [{"color": RED}, {"color": BLUE}]),
                            get("m", "get_rows")]),
    ("Matrix of numbers", matrix("Matrix", rows([1, 2.5], [-3, 4]))),
    ("Matrix of a flat list", matrix("Matrix", {"list": ["1", "2"]})),
    ("Matrix moved and scaled", [new("m", "Matrix", INTS), do("m", "scale", [0.5]), do("m", "shift", [[1.0, 2.0, 0.0]]),
                                 get("m", "get_entries"), get("m", "get_brackets"), *(get("m", r) for r in WHOLE)]),
    ("Matrix background rectangle", matrix("Matrix", INTS, include_background_rectangle=True)),
    ("Matrix entry backgrounds", matrix("Matrix", INTS, add_background_rectangles_to_entries=True)),
    ("Matrix add_background_to_entries", [new("m", "Matrix", INTS), do("m", "add_background_to_entries"),
                                          get("m", "get_entries")]),
    ("DecimalMatrix", matrix("DecimalMatrix", rows([1.5, -2.25], [3.14159, 0]))),
    ("DecimalMatrix places", matrix("DecimalMatrix", rows([1.5, 22.25], [-0.004, 1000]),
                                    element_to_mobject_config={"num_decimal_places": 2})),
    ("IntegerMatrix", matrix("IntegerMatrix", rows([1, -20], [300, 4], [5, 66]))),
    ("MobjectMatrix", [new("a", "Circle", radius=0.3), new("b", "Square", side_length=0.5),
                       new("c", "Triangle"), new("d", "Dot"),
                       new("m", "MobjectMatrix", {"list": [{"list": ["$a", "$b"]}, {"list": ["$c", "$d"]}]}),
                       get("m", "get_columns"), get("m", "get_brackets")]),
    # get_det_text
    ("get_det_text", [new("m", "Matrix", INTS), new("t", "get_det_text", "$m")]),
    ("get_det_text with a determinant", [new("m", "Matrix", TALL), new("t", "get_det_text", "$m", determinant=-2)]),
    ("get_det_text scale factor", [new("m", "Matrix", WIDE),
                                   new("t", "get_det_text", "$m", determinant="ad-bc", initial_scale_factor=1.5)]),
    ("get_det_text background", [new("m", "Matrix", INTS), new("t", "get_det_text", "$m", background_rect=True)]),
    # Vector.coordinate_label
    ("coordinate_label", [new("v", "Vector", [2.0, 1.0, 0.0]), let("l", "v", "coordinate_label")]),
    ("coordinate_label pointing left", [new("v", "Vector", [-1.6, 2.4, 0.0]), let("l", "v", "coordinate_label")]),
    ("coordinate_label decimals, coloured", [new("v", "Vector", [1.25, -0.5, 0.0]),
                                             let("l", "v", "coordinate_label", [], {"integer_labels": False,
                                                                                    "color": {"color": RED}})]),
    ("coordinate_label three rows", [new("v", "Vector", [1.0, 2.0, 0.0]),
                                     let("l", "v", "coordinate_label", [], {"n_dim": 3, "v_buff": 0.6})]),
    # BraceLabel and BraceText
    ("BraceLabel", [new("s", "Square"), new("b", "BraceLabel", "$s", "x"), get("b", "brace"), get("b", "label")]),
    ("BraceLabel up, buffed, small", [new("s", "Rectangle", width=3.0, height=1.0),
                                      new("b", "BraceLabel", "$s", r"\frac{a}{b}", brace_direction=UP, buff=0.5,
                                          font_size=30)]),
    ("BraceLabel right", [new("s", "Circle", radius=0.8), new("b", "BraceLabel", "$s", "r", brace_direction=RIGHT)]),
    ("BraceLabel turned", [new("s", "Square"), new("b", "BraceLabel", "$s", "y", brace_direction=[1.0, -1.0, 0.0])]),
    ("BraceLabel of strings", [new("s", "Square", side_length=2.0),
                               new("b", "BraceLabel", "$s", {"list": ["a", "+b"]}, color=RED)]),
    ("BraceLabel of a number", [new("s", "Square"), new("b", "BraceLabel", "$s", 3)]),
    ("BraceLabel Tex", [new("cls", "ClassRef", "Tex"), new("s", "Square"),
                        new("b", "BraceLabel", "$s", "abc", label_constructor="$cls")]),
    ("BraceLabel brace config", [new("s", "Square"),
                                 new("b", "BraceLabel", "$s", "x", brace_config={"sharpness": 1, "color": GREEN})]),
    ("BraceLabel of a group", [new("s", "Square"), new("c", "Circle"), do("c", "shift", [[3.0, 0.0, 0.0]]),
                               new("g", "VGroup", "$s", "$c"), new("b", "BraceLabel", "$g", "w")]),
    ("BraceLabel shift_brace", [new("s", "Square"), new("c", "Circle", radius=2.0), new("b", "BraceLabel", "$s", "x"),
                                do("b", "shift_brace", ["$c"]), get("b", "brace"), get("b", "label")]),
    ("BraceLabel shift_brace to a list", [new("s", "Square"), new("c", "Circle"), do("c", "shift", [[0.0, -3.0, 0.0]]),
                                          new("b", "BraceLabel", "$s", "x", brace_direction=LEFT),
                                          do("b", "shift_brace", [{"list": ["$s", "$c"]}], {"buff": 0.4}),
                                          get("b", "brace"), get("b", "label")]),
    ("BraceLabel change_label", [new("s", "Square"), new("b", "BraceLabel", "$s", "x", font_size=30),
                                 do("b", "change_label", ["y", "z"]), get("b", "label")]),
    ("BraceLabel change_brace_label", [new("s", "Square"), new("c", "Rectangle", width=4.0, height=0.5),
                                       new("b", "BraceLabel", "$s", "x", brace_direction=UP),
                                       do("b", "change_brace_label", ["$c", "q"]), get("b", "brace"),
                                       get("b", "label")]),
    ("BraceText", [new("s", "Square"), new("b", "BraceText", "$s", "side"), get("b", "label")]),
    ("BraceText up", [new("s", "Rectangle", width=2.5, height=1.0),
                      new("b", "BraceText", "$s", "width", brace_direction=UP, font_size=36)]),
    # Transformed as an owner would transform them: `test_matrix.py` runs the same under an InWorld.
    ("Matrix scaled and lifted", [new("m", "Matrix", TALL), do("m", "scale", [2]),
                                  do("m", "shift", [[0.5, -0.25, 2.0]]), *(get("m", r) for r in ACCESSORS)]),
    ("BraceLabel scaled and lifted, change_label", [new("s", "Square"), new("b", "BraceLabel", "$s", "x"),
                                                    do("b", "scale", [2]), do("b", "shift", [[0.5, -0.25, 2.0]]),
                                                    do("b", "change_label", ["y"]), get("b", "label")]),
    ("BraceLabel scaled and lifted, shift_brace", [new("s", "Square"), new("c", "Circle", radius=2.0),
                                                   new("b", "BraceLabel", "$s", "x"), do("b", "scale", [2]),
                                                   do("b", "shift", [[0.5, -0.25, 2.0]]), do("b", "shift_brace", ["$c"]),
                                                   get("b", "brace"), get("b", "label")]),
]


if __name__ == "__main__":
    generate("v6_matrices", MATRIX_CASES, __file__)
