"""Golden: Manim CE 0.20.1's tables (`manim/mobject/table.py`: the five tables, their lines,
cells, highlighted cells and accessors), given the boxes of their entries (C3 V6 M3). The
stand-ins and the runner are `_v6.py`'s.

    PATH=/Library/TeX/texbin:$PATH ~/.local/share/palladion-spikes/s2/venv/bin/python -I \\
        tests/parity/generators/v6_tables.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v6 import BLUE, GREEN, LEFT, RED, do, generate, get, labels, new, pos, rows  # noqa: E402

TEXT = rows(["one", "two"], ["three", "four"])
TABLE_READS = ("get_horizontal_lines", "get_vertical_lines", "get_rows", "get_columns")


def table(cls, data, *, reads=TABLE_READS, pre=(), **kwargs) -> list:
    return [*pre, new("t", cls, data, **kwargs), *(get("t", r) if isinstance(r, str) else get("t", *r) for r in reads)]



LABELS_LEFT = (new("r0", "Text", "R1"), new("r1", "Text", "R2"))
LABELS_TOP = (new("c0", "Text", "C1"), new("c1", "Text", "C2"))
TOP_LEFT = (new("tl", "Text", "x"),)
CELLS = (("get_cell", [pos(1, 1)]), ("get_cell", [pos(2, 2)]))

TABLE_CASES = [
    ("Table", table("Table", TEXT, reads=(*TABLE_READS, "get_entries", *CELLS))),
    ("Table outer lines", table("Table", TEXT, include_outer_lines=True)),
    ("Table buffs", table("Table", rows(["a", "bb", "ccc"], ["dddd", "e", "f"]), v_buff=0.4, h_buff=2.0,
                          include_outer_lines=True, reads=(*TABLE_READS, ("get_cell", [pos(2, 3)])))),
    ("Table line config", table("Table", TEXT, line_config={"stroke_width": 2, "color": RED})),
    ("Table grid config", table("Table", rows(["a", "bbbbb"], ["cccc", "d"], ["e", "f"]),
                                arrange_in_grid_config={"cell_alignment": LEFT})),
    ("Table column alignments", table("Table", rows(["a", "bbbbb", "c"], ["cccc", "d", "eeee"]),
                                      arrange_in_grid_config={"col_alignments": "lcr"})),
    ("Table entry config", table("Table", TEXT, element_to_mobject_config={"font_size": 30, "color": GREEN})),
    ("Table row and column labels",
     table("Table", TEXT, pre=(*LABELS_LEFT, *LABELS_TOP), row_labels=labels("r0", "r1"), col_labels=labels("c0", "c1"),
           reads=(*TABLE_READS, "get_labels", "get_row_labels", "get_col_labels", "get_entries",
                  "get_entries_without_labels", ("get_entries", [pos(2, 2)]), ("get_entries", [pos(1, 1)]),
                  ("get_entries", [pos(3, 1)]), ("get_entries_without_labels", [pos(2, 1)]), *CELLS))),
    ("Table labels and top-left entry",
     table("Table", TEXT, pre=(*LABELS_LEFT, *LABELS_TOP, *TOP_LEFT), row_labels=labels("r0", "r1"),
           col_labels=labels("c0", "c1"), top_left_entry="$tl", include_outer_lines=True,
           reads=(*TABLE_READS, "get_labels", ("get_entries", [pos(1, 1)]), ("get_entries", [pos(2, 3)]), *CELLS))),
    ("Table column labels only", table("Table", TEXT, pre=LABELS_TOP, col_labels=labels("c0", "c1"),
                                       reads=(*TABLE_READS, "get_labels", ("get_entries", [pos(2, 1)])))),
    ("Table row labels only", table("Table", TEXT, pre=LABELS_LEFT, row_labels=labels("r0", "r1"),
                                    reads=(*TABLE_READS, "get_labels", ("get_entries", [pos(1, 2)])))),
    ("Table highlighted cell", table("Table", TEXT, reads=(("get_highlighted_cell", [pos(1, 2)]),
                                                           ("get_highlighted_cell", [pos(2, 1)],
                                                            {"color": {"color": GREEN}, "fill_opacity": 0.5})))),
    ("Table add_highlighted_cell", [new("t", "Table", TEXT), do("t", "add_highlighted_cell", [pos(2, 2)],
                                                                {"color": {"color": GREEN}}),
                                    get("t", "get_entries", [pos(2, 2)])]),
    ("Table cell with style", table("Table", TEXT, reads=(("get_cell", [pos(2, 1)], {"color": RED, "stroke_width": 6}),))),
    ("Table scaled, then a cell", [new("t", "Table", TEXT, include_outer_lines=True), do("t", "scale", [0.5]),
                                   do("t", "shift", [[1.0, -1.0, 0.0]]), get("t", "get_cell", [pos(1, 2)]),
                                   get("t", "h_buff"), get("t", "v_buff")]),
    ("Table colours", [new("t", "Table", rows(["a", "b", "c"], ["d", "e", "f"])),
                       do("t", "set_column_colors", [{"color": RED}, {"color": GREEN}]),
                       do("t", "set_row_colors", [{"color": BLUE}]), get("t", "get_entries")]),
    ("Table ragged rows", table("Table", rows(["a", "b"], ["c"]))),
    ("MathTable", table("MathTable", rows([r"\frac{1}{2}", "x^2"], ["y", r"\sqrt{z}"]), include_outer_lines=True)),
    ("MathTable of numbers", table("MathTable", rows([1, 2], [3, -4]))),
    ("IntegerTable", table("IntegerTable", rows([1, -20, 3], [400, 5, 66]),
                           pre=(new("c0", "MathTex", "a"), new("c1", "MathTex", "b"), new("c2", "MathTex", "c")),
                           col_labels=labels("c0", "c1", "c2"))),
    ("DecimalTable", table("DecimalTable", rows([1.25, -2.0], [3.14159, 1000.5]))),
    ("DecimalTable places", table("DecimalTable", rows([1.255, 2], [-0.5, 7]),
                                  element_to_mobject_config={"num_decimal_places": 2})),
    # DecimalNumber's own include_background_rectangle: the rectangle made after the arrangement
    ("DecimalTable number backgrounds", table("DecimalTable", rows([1.25, -20.5], [300.0, 4.0]),
                                              element_to_mobject_config={"num_decimal_places": 1,
                                                                         "include_background_rectangle": True})),
    ("MobjectTable", table("MobjectTable", {"list": [{"list": ["$a", "$b"]}, {"list": ["$c", "$d"]}]},
                           pre=(new("a", "Circle", radius=0.3), new("b", "Square", side_length=0.5),
                                new("c", "Triangle"), new("d", "Dot")))),
    ("Table background", table("Table", TEXT, include_background_rectangle=True)),
    ("Table entry backgrounds", table("Table", TEXT, add_background_rectangles_to_entries=True)),
    # A table transformed as an owner would transform it (`Table.scale` scales the buffs; the
    # cells are built at z = 0): `test_table.py` runs the same under an InWorld.
    ("Table scaled and lifted",
     [new("a", "Square", side_length=1.0), new("b", "Square", side_length=0.5), new("c", "Square", side_length=0.7),
      new("d", "Square", side_length=1.2),
      new("t", "MobjectTable", {"list": [{"list": ["$a", "$b"]}, {"list": ["$c", "$d"]}]}, include_outer_lines=True),
      do("t", "scale", [2]), do("t", "shift", [[0.5, -0.25, 2.0]]),
      get("t", "h_buff"), get("t", "v_buff"), get("t", "get_cell", [pos(1, 1)]), get("t", "get_cell", [pos(2, 2)]),
      get("t", "get_highlighted_cell", [pos(1, 1)]), get("t", "get_horizontal_lines"),
      get("t", "get_vertical_lines"), do("t", "add_highlighted_cell", [pos(1, 1)])]),
]


if __name__ == "__main__":
    generate("v6_tables", TABLE_CASES, __file__)
