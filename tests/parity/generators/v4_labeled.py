"""Golden: Manim CE 0.20.1's labelled shapes (`manim/mobject/geometry/labeled.py` with
`manim/utils/polylabel.py`, and `LabeledDot` of `manim/mobject/geometry/arc.py`; C3 V4,
done-means 1).

Palladion never typesets in Python: an equation or a text is one node whose ink box a
measure provider gives. So what is compared is the arithmetic around a label, given its
box: here `MathTex` and `Text` are stand-ins, subclasses of Manim's (so Manim's type
checks take them) that skip LaTeX and Pango and are a closed rectangle of the size
`BOXES` gives for their source at font size 48, scaled with the font size, centred at
the origin as Manim centres a typeset string. Manim's `Label` and `LabeledDot` make
their string labels with the stand-in too. The test (`test_labeled.py`) builds real
`palladion.tex.MathTex` and `palladion.text.Text` under a provider of the same boxes,
read from each case's `boxes` (the boxes of the strings its steps name). A label is
recorded by its box and its paint (`v4_record.py`), so the comparison is of the label's
placement and colour and of the shapes and rectangles around it.

A stand-in is its own one glyph, so its own fill is the paint a real one's glyphs get:
the colour given (`MathTex(color=...)`, `Label`'s `label_config`, `LabeledDot`'s
`BLACK`), else the default `VMobject` colour, at opacity 1, as measured on real
`MathTex` and `Text` glyphs of the pinned release. A real one's own fill is not that
paint (`SingleStringMathTex.init_colors` leaves it at opacity 0, and `Text`'s is black),
so the `MathTex` stand-in sets its own fill as `VMobject.init_colors` does.

The sweep is registered here: each constructor parameter at its default and at values
that change the construction (`label_position` 0, 0.5 and 1; each of `label_config`,
`box_config` and `frame_config` changing colour, buff, opacity or stroke width; a
`Text` label as well as a `MathTex` and a string; a label of an unsupported type; a
`LabeledArrow` with tip arguments; a `LabeledPolygram` of several rings with a hole,
open and closed rings, a concave ring, and `precision` changed; a `LabeledDot` with a
string and a given label, `radius` given or not, and `buff`).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_labeled.py
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
import manim.mobject.geometry.labeled as manim_labeled  # noqa: E402
from _v4 import Namespace, built, do, get, new, run_cases  # noqa: E402
from programs import run as run_program  # noqa: E402

# Width and height at font size 48 of each string a case typesets, by kind.
BOXES = {
    "math": {"x": [0.28, 0.21], "x^2": [0.52, 0.47], "a+b": [1.03, 0.43], r"\frac{1}{2}": [0.31, 1.12],
             "A": [0.36, 0.34], "B": [0.33, 0.34], r"\theta": [0.25, 0.36], "1": [0.2, 0.35]},
    "text": {"Hi": [0.62, 0.36], "label": [1.31, 0.45], "y": [0.24, 0.33]},
}

TYPESET: set[tuple[str, str]] = set()  # what the stand-ins were asked for


def _rectangle(mob, width: float, height: float) -> None:
    w, h = width / 2, height / 2
    corners = np.array([[w, h, 0.0], [-w, h, 0.0], [-w, -h, 0.0], [w, -h, 0.0]])
    mob.set_points_as_corners([*corners, corners[0]])


class MathTex(manim.MathTex):
    """Manim's `MathTex` without LaTeX: a rectangle of the source's box."""

    def __init__(self, *tex_strings, arg_separator: str = " ", font_size: float = manim.DEFAULT_FONT_SIZE,
                 color=None, stroke_width: float = 0, **kwargs):
        if color is None:
            color = manim.VMobject().color
        manim.VMobject.__init__(self, color=color, fill_opacity=1.0, stroke_width=stroke_width, **kwargs)
        self.tex_strings = list(tex_strings)
        self.arg_separator = arg_separator
        self.tex_string = arg_separator.join(tex_strings)
        self._font_size = font_size
        TYPESET.add(("math", self.tex_string))
        width, height = BOXES["math"][self.tex_string]
        scale = font_size / manim.DEFAULT_FONT_SIZE
        _rectangle(self, width * scale, height * scale)
        self.initial_height = self.height

    def init_colors(self, propagate_colors: bool = True):
        return manim.VMobject.init_colors(self, propagate_colors)


class Text(manim.Text):
    """Manim's `Text` without Pango: a rectangle of the source's box."""

    def __init__(self, text: str, font_size: float = manim.DEFAULT_FONT_SIZE, color=None, stroke_width: float = 0,
                 **kwargs):
        if color is None:
            color = manim.VMobject().color
        manim.VMobject.__init__(self, color=color, fill_opacity=1.0, stroke_width=stroke_width, **kwargs)
        self.text = self.original_text = text
        self._font_size = font_size
        TYPESET.add(("text", text))
        width, height = BOXES["text"][text]
        scale = font_size / manim.DEFAULT_FONT_SIZE
        _rectangle(self, width * scale, height * scale)
        self.initial_height = self.height


# A string label goes through the stand-in: `Label` reads `MathTex` from its module,
# `LabeledDot` imports it from `manim` when it is built.
manim_labeled.MathTex = MathTex
manim.MathTex = MathTex

RED, GREEN, YELLOW = "#FC6255", "#83C167", "#FFFF00"
A, B = [-1.5, -0.5, 0.0], [2.0, 1.0, 0.0]
LABEL_CONFIG = {"color": RED, "font_size": 30}
BOX_CONFIG = {"color": GREEN, "buff": 0.2, "fill_opacity": 0.5, "stroke_width": 2}
FRAME_CONFIG = {"color": YELLOW, "buff": 0.12, "stroke_width": 3, "stroke_opacity": 0.6}
SQUARE = [[0.0, 0.0, 0.0], [4.0, 0.0, 0.0], [4.0, 3.0, 0.0], [0.0, 3.0, 0.0]]
HOLE = [[1.0, 1.0, 0.0], [1.0, 2.0, 0.0], [2.5, 2.0, 0.0], [2.5, 1.0, 0.0]]
ELL = [[0.0, 0.0, 0.0], [3.0, 0.0, 0.0], [3.0, 1.0, 0.0], [1.0, 1.0, 0.0], [1.0, 3.0, 0.0], [0.0, 3.0, 0.0]]
TRI = [[5.0, 0.0, 0.0], [7.0, 0.0, 0.0], [6.0, 1.5, 0.0], [5.0, 0.0, 0.0]]  # closed: its first point repeated
POLE = ("pole", "radius")

CASES = [
    # Label
    ("Label string", built("Label", "x^2")),
    ("Label MathTex", [new("t", "MathTex", "a+b"), new("m", "Label", "$t")]),
    ("Label MathTex of several strings", [new("t", "MathTex", "a", "+b", arg_separator=""), new("m", "Label", "$t")]),
    ("Label Text", [new("t", "Text", "Hi"), new("m", "Label", "$t")]),
    ("Label Text sized and moved", [new("t", "Text", "label", font_size=20), do("t", "shift", [[1.0, 2.0, 0.0]]),
                                    new("m", "Label", "$t")]),
    ("Label label_config", built("Label", "x", label_config=LABEL_CONFIG)),
    ("Label label_config font size only", built("Label", "x", label_config={"font_size": 72})),
    ("Label box_config", built("Label", "a+b", box_config=BOX_CONFIG)),
    ("Label box_config buff of two", built("Label", "a+b", box_config={"buff": [0.1, 0.3], "color": RED})),
    ("Label frame_config", built("Label", r"\frac{1}{2}", frame_config=FRAME_CONFIG)),
    ("Label frame_config corner radius", built("Label", "x", frame_config={"corner_radius": 0.05, "buff": 0.2})),
    ("Label every config", built("Label", r"\theta", label_config=LABEL_CONFIG, box_config=BOX_CONFIG,
                                 frame_config=FRAME_CONFIG)),
    ("Label group style", built("Label", "x", color=RED, z_index=3, stroke_width=1)),
    ("Label unknown keyword", built("Label", "x", tex_environment="align*")),
    ("Label of a number", built("Label", 7)),
    ("Label of a circle", [new("c", "Circle"), new("m", "Label", "$c")]),
    ("Label moved", [new("m", "Label", "x"), do("m", "move_to", [[1.0, -2.0, 0.0]]),
                     get("m", "get_center"), get("m", "width"), get("m", "height")]),
    # LabeledLine
    ("LabeledLine default", built("LabeledLine", "x", reads=("get_start", "get_end"))),
    ("LabeledLine start 0", built("LabeledLine", "x", label_position=0, start=A, end=B)),
    ("LabeledLine middle", built("LabeledLine", "a+b", label_position=0.5, start=A, end=B)),
    ("LabeledLine end 1", built("LabeledLine", "x", label_position=1, start=A, end=B)),
    ("LabeledLine past its end", built("LabeledLine", "x", label_position=1.4, start=A, end=B)),
    ("LabeledLine positional", built("LabeledLine", "x^2", 0.25, None, None, None, A, B)),
    ("LabeledLine buff", built("LabeledLine", "1", start=A, end=B, buff=0.6)),
    ("LabeledLine path_arc", built("LabeledLine", "1", start=A, end=B, path_arc=1.2)),
    ("LabeledLine styled", built("LabeledLine", "x", start=A, end=B, color=GREEN, stroke_width=8)),
    ("LabeledLine configs", built("LabeledLine", r"\theta", start=A, end=B, label_config=LABEL_CONFIG,
                                  box_config=BOX_CONFIG, frame_config=FRAME_CONFIG)),
    ("LabeledLine Text", [new("t", "Text", "y"), new("m", "LabeledLine", "$t", start=A, end=B, label_position=0.7)]),
    ("LabeledLine between mobjects", [new("c", "Circle", radius=0.5), new("d", "Square", side_length=1.0),
                                      do("d", "shift", [[3.0, 1.0, 0.0]]),
                                      new("m", "LabeledLine", "x", start="$c", end="$d")]),
    ("LabeledLine of a number", built("LabeledLine", 3, start=A, end=B)),
    # LabeledArrow
    ("LabeledArrow default", built("LabeledArrow", "x")),
    ("LabeledArrow start 0", built("LabeledArrow", "x", label_position=0, start=A, end=B)),
    ("LabeledArrow end 1", built("LabeledArrow", "x", label_position=1, start=A, end=B)),
    ("LabeledArrow tip arguments", built("LabeledArrow", "a+b", start=A, end=B, tip_length=0.5,
                                         max_tip_length_to_length_ratio=0.1, stroke_width=3, buff=0.0)),
    ("LabeledArrow tip shape", [new("cls", "ClassRef", "StealthTip"),
                                new("m", "LabeledArrow", "x", start=A, end=B, tip_shape="$cls")]),
    ("LabeledArrow short", built("LabeledArrow", "1", start=[0.0, 0.0, 0.0], end=[0.6, 0.2, 0.0])),
    ("LabeledArrow positional", built("LabeledArrow", "x^2", 0.8, LABEL_CONFIG, None, FRAME_CONFIG, B, A)),
    ("LabeledArrow Text configs", [new("t", "Text", "Hi"),
                                   new("m", "LabeledArrow", "$t", start=B, end=A, box_config=BOX_CONFIG)]),
    # LabeledPolygram
    ("LabeledPolygram square", built("LabeledPolygram", SQUARE, label="A", reads=POLE)),
    ("LabeledPolygram with a hole", built("LabeledPolygram", SQUARE, HOLE, label="B", reads=POLE)),
    ("LabeledPolygram concave", built("LabeledPolygram", ELL, label="x", reads=POLE)),
    ("LabeledPolygram open and closed rings", built("LabeledPolygram", ELL, TRI, label="1", reads=POLE)),
    ("LabeledPolygram closed ring alone", built("LabeledPolygram", TRI, label="1", reads=POLE)),
    ("LabeledPolygram precision coarse", built("LabeledPolygram", SQUARE, HOLE, label="B", precision=0.5,
                                               reads=POLE)),
    ("LabeledPolygram precision fine", built("LabeledPolygram", ELL, label="x", precision=1e-3, reads=POLE)),
    ("LabeledPolygram out of the plane", built("LabeledPolygram",
                                               [[0.0, 0.0, 1.0], [2.0, 0.0, 2.0], [2.0, 1.0, 0.5], [0.0, 1.0, 1.0]],
                                               label="x", reads=POLE)),
    ("LabeledPolygram configs and style", built("LabeledPolygram", SQUARE, label=r"\theta", color=GREEN,
                                                fill_opacity=0.3, label_config=LABEL_CONFIG,
                                                box_config=BOX_CONFIG, frame_config=FRAME_CONFIG)),
    ("LabeledPolygram Text", [new("t", "Text", "label"), new("m", "LabeledPolygram", ELL, label="$t")]),
    ("LabeledPolygram flat", built("LabeledPolygram", [[0.0, 0.0, 0.0], [1.0, 1.0, 0.0], [2.0, 2.0, 0.0]],
                                   label="x")),
    ("LabeledPolygram of a number", built("LabeledPolygram", SQUARE, label=5)),
    # LabeledDot
    ("LabeledDot string", built("LabeledDot", "x", reads=("radius",))),
    ("LabeledDot string, wide", built("LabeledDot", "a+b", point=[1.0, 2.0, 0.0], reads=("radius",))),
    ("LabeledDot radius", built("LabeledDot", "x^2", radius=0.6, reads=("radius",))),
    ("LabeledDot buff", built("LabeledDot", r"\frac{1}{2}", buff=0.3, color=GREEN, reads=("radius",))),
    ("LabeledDot MathTex", [new("t", "MathTex", "A", font_size=72), new("m", "LabeledDot", "$t", fill_opacity=0.5)]),
    ("LabeledDot Text", [new("t", "Text", "Hi"), new("m", "LabeledDot", "$t", buff=0.0, radius=None)]),
    ("LabeledDot Text, radius", [new("t", "Text", "y"), new("m", "LabeledDot", "$t", radius=0.25)]),
]


def main() -> Path:
    ns = Namespace(MathTex=MathTex, Text=Text)
    path = run_cases("v4_labeled", CASES, __file__, ns)
    # Each case carries the boxes of the strings it typesets, which the test's provider
    # gives: found by running it again and noting what the stand-ins were asked for.
    doc = json.loads(path.read_text())
    for case in doc["cases"]:
        TYPESET.clear()
        try:
            run_program(case["steps"], ns, manim.ManimColor, lambda step, v: None)
        except Exception:  # noqa: BLE001, S110 -- the golden records it; the boxes asked for so far count
            pass
        case["boxes"] = {kind: {s: BOXES[kind][s] for s in sorted(src for k, src in TYPESET if k == kind)}
                         for kind in BOXES}
    path.write_text(json.dumps(doc, indent=1, sort_keys=True) + "\n")
    return path


if __name__ == "__main__":
    print(main())
