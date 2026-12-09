"""Golden: where Manim CE 0.20.1's `DecimalNumber` and `Integer` put each character, and
the glyph boxes it arranges (C3 V6 M2: positions within 1e-9 given the recorded boxes).

    PATH=/Library/TeX/texbin:$PATH ~/.local/share/palladion-spikes/s2/venv/bin/python -I \\
        tests/parity/generators/v6_numbers.py

Needs LaTeX and dvisvgm, as the pinned release uses them. Two kinds of case:

- `glyphs`: for a font size and a unit, the width and height of each character mobject
  Manim arranges (`DecimalNumber._string_to_mob`: the digits, sign, separator, point,
  `\\dots` and the unit), the boxes a test hands the number in place of the
  typesetter's;
- `program`: a program both sides run with `tests/parity/programs.py`; each `get` of
  `submobjects` records each character's (left, bottom, width, height), and each `get`
  of `get_value` the value.

Values and formats are composed here, for the arithmetic under test: ties, Manim's sign
quirk, carries into a new digit, separators, ellipsis, plain and raised units, six edges
to fix, three font sizes, `set_value` after scaling and placement.
"""

from __future__ import annotations

import random
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402
from programs import run as run_program  # noqa: E402

UP, LEFT, RIGHT, ORIGIN, UL, DR = [0, 1, 0], [-1, 0, 0], [1, 0, 0], [0, 0, 0], [-1, 1, 0], [1, -1, 0]
CHARS = list("0123456789") + ["-", "+", ",", "."]

VALUES = [0, 1, 7, 11, 17.5, 1234.5678, -0.004, -0.005, -3.14159, 999999.994, 1000000, 0.35, 41.7, 74.47, -1111.11,
          7777777.77, 0.125, 2.675, 999999.996, 9.995]
FORMATS = [
    {}, {"num_decimal_places": 0}, {"include_sign": True}, {"group_with_commas": False, "num_decimal_places": 3},
    {"show_ellipsis": True},
    {"unit": r"\text{M-Units}", "unit_buff_per_font_unit": 0.003, "show_ellipsis": True, "include_sign": True},
    {"unit": r"^\circ"}, {"font_size": 30, "unit": r"\text{kg}"}, {"edge_to_fix": RIGHT},
    {"edge_to_fix": ORIGIN, "include_sign": True}, {"edge_to_fix": UL, "unit": r"^\circ"},
    {"edge_to_fix": DR, "show_ellipsis": True}, {"digit_buff_per_font_unit": 0.004, "font_size": 72},
]


def character_boxes(font_size: float, unit: str | None) -> tuple[dict, float]:
    """Each character mobject's width and height, as `_string_to_mob` makes it at
    `font_size`; and the largest difference between its anchors' box and its points'
    box, which the arrangement treats as one."""
    d = manim.DecimalNumber(0, font_size=font_size, unit=unit)
    mobs = {c: d._string_to_mob(c) for c in CHARS}
    mobs["dots"] = d._string_to_mob("\\dots", manim.SingleStringMathTex)
    if unit is not None:
        mobs["unit"] = d._string_to_mob(unit, manim.SingleStringMathTex)
    out, worst = {}, 0.0
    for k, m in mobs.items():
        w, h = float(m.width), float(m.height)
        aw = float(m.get_right()[0] - m.get_left()[0])
        ah = float(m.get_top()[1] - m.get_bottom()[1])
        worst = max(worst, abs(aw - w), abs(ah - h))
        out[k] = f64([w, h])
    return out, worst


def record(step, value):
    if step[2] == "submobjects":
        return f64([[float(s.get_left()[0]), float(s.get_bottom()[1]), float(s.width), float(s.height)]
                    for s in value])
    return f64([float(value)])


def program(name: str, cls: str, kw: dict, steps: list) -> dict:
    full = [["new", "d", cls, steps[0], kw], ["get", "d", "submobjects"], *steps[1:]]
    results = []
    run_program(full, manim, manim.ManimColor, lambda step, v: results.append(record(step, v)))
    return {"kind": "program", "name": name, "font_size": kw.get("font_size", 48), "unit": kw.get("unit"),
            "steps": full, "results": results}


def main() -> None:
    rng = random.Random(3)
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        manim.config.verbosity = "ERROR"
        cases = []
        for f, kw in enumerate(FORMATS):
            # Fresh numbers: each value laid out by the constructor.
            steps = [VALUES[0]]
            for v in VALUES[1:]:
                steps += [["new", "d", "DecimalNumber", v, kw], ["get", "d", "submobjects"]]
            cases.append(program(f"format {f} {kw}: fresh values", "DecimalNumber", kw, steps))
            # set_value after scaling and placement keeps the edge's critical point.
            for trial in range(3):
                steps = [rng.choice(VALUES), ["do", "d", "scale", [rng.choice([1.0, 0.5, 1.7])]],
                         ["do", "d", "shift", [[rng.uniform(-3, 3), rng.uniform(-2, 2), 0.0]]]]
                if trial == 1:
                    steps.append(["do", "d", "next_to", [[1.0, 0.5, 0.0], UP]])
                for v in rng.sample(VALUES, 6):
                    steps += [["do", "d", "set_value", [v]], ["get", "d", "submobjects"]]
                if trial == 2:
                    steps += [["do", "d", "increment_value", [2.5]], ["get", "d", "submobjects"],
                              ["get", "d", "get_value"]]
                cases.append(program(f"format {f} {kw}: set_value, trial {trial}", "DecimalNumber", kw, steps))
        steps = [0]
        for v in [2.5, 3.5, -0.4, 41, 1234567, -999.5]:
            steps += [["new", "d", "Integer", v], ["get", "d", "submobjects"], ["get", "d", "get_value"]]
        cases.append(program("Integer", "Integer", {}, steps))
        worst = 0.0
        for f, u in sorted({(c["font_size"], c["unit"]) for c in cases}, key=str):
            boxes, diff = character_boxes(f, u)
            worst = max(worst, diff)
            cases.insert(0, {"kind": "glyphs", "name": f"glyphs at {f}, unit {u}", "font_size": f, "unit": u,
                             "boxes": boxes})
    print(f"largest difference between a glyph's anchor box and its points' box: {worst:.3g}")
    print(write("v6_numbers", cases, __file__))


if __name__ == "__main__":
    main()
