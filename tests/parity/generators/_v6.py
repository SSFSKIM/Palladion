"""What V6's goldens of matrices, tables and brace labels share (C3 V6 M3: entry positions,
bracket and line geometry and cell rectangles within 1e-9 given the entries' boxes):
the stand-ins, the recorder and the runner of `v6_matrices.py` and `v6_tables.py`. Runs
under the pinned release's venv, never in a test. Needs LaTeX, dvisvgm and Pango, as the
pinned release uses them, only to measure boxes.

Palladion never typesets in Python, so what is compared is the arithmetic around boxes.
Every typeset thing a case makes is a stand-in here: a subclass of Manim's class (so its
type checks and records take it) that skips LaTeX and Pango and holds, as a member (its
ink is in members, as a real one's glyphs are, so what is added to its back paints under
it), a closed rectangle of the width and height the real Manim object of the same source
has, measured once with the real class and scaled with the font size, centred at the
origin as Manim centres a typeset string. A `MathTex` of several strings is one rectangle
per part, laid left to
right `GAP` apart (scaled with the font size) with their centres on one line, then
centred; each part is a label of its own, as `split()` and indexing give Manim's parts.
A matrix's brackets are such stand-ins of the bracket source Manim writes, so the
golden covers how they are stretched and placed, never the glyph. A number's characters
are stand-ins put in Manim's own cache (`numbers.string_to_mob_map`), so `DecimalNumber`
and `Integer` arrange them with their own code. `Table`'s entries are stand-ins of
`Paragraph` measured as `Text` (the SDK's `Table` sets them as `Text`).

Each case records the boxes it used (`boxes`: kind, strings, separator, each part's
width and height at font size 48; `chars`: a number character's width and height at
font size 48), which the tests (`palladion/tex/tests/golden_boxes.py`) hand the real
classes through a measure provider. A recorded shape (`tests/parity/v6_record.py`:
`v4_record`'s, and what is attached to a typeset label, such as an entry's background
rectangle) is the box and paint of a typeset label and the points of a path: Manim's `Matrix`,
`BraceLabel` and `DecimalNumber` are recorded as the SDK's classes are (a group, a
group and a label), everything else as `v4_record` does.
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
import manim.mobject.matrix as manim_matrix  # noqa: E402
import manim.mobject.text.numbers as manim_numbers  # noqa: E402
from _golden import f64, write  # noqa: E402
from _v4 import Namespace, do, get, let  # noqa: E402,F401 (do, get, let: the generators' steps)
from programs import run as run_program  # noqa: E402
import v4_record  # noqa: E402
import v6_record  # noqa: E402

GAP = 0.1  # between the parts of a several-string stand-in, at font size 48
REAL = {"math": manim.MathTex, "tex": manim.Tex, "text": manim.Text}
SEPARATOR = {"math": " ", "tex": ""}
NUMBER_CHARS = list("0123456789") + ["-", "+", ",", "."]
NUMBER_CLASSES = ("DecimalMatrix", "IntegerMatrix", "DecimalTable", "IntegerTable")

MEASURED: dict[tuple, list] = {}  # (kind, strings, separator) -> each part's [width, height] at 48
USED: set[tuple] = set()  # what the stand-ins of the current case asked for
CHARS: dict[str, list] = {}


def measure(kind: str, strings: tuple, separator: str) -> list:
    key = (kind, strings, separator)
    if key not in MEASURED:
        if kind == "text":
            real = REAL[kind](strings[0])
            MEASURED[key] = [[float(real.width), float(real.height)]]
        else:
            real = REAL[kind](*strings, arg_separator=separator)
            parts = [real] if len(strings) == 1 else list(real)
            MEASURED[key] = [[float(p.width), float(p.height)] for p in parts]
    USED.add(key)
    return MEASURED[key]


def _rectangle(mob, width: float, height: float, center=(0.0, 0.0)) -> None:
    w, h = width / 2, height / 2
    cx, cy = center
    corners = np.array([[cx + w, cy + h, 0.0], [cx - w, cy + h, 0.0], [cx - w, cy - h, 0.0], [cx + w, cy - h, 0.0]])
    mob.set_points_as_corners([*corners, corners[0]])


def _initial_height(height: float, font_size: float) -> float:
    """What `SingleStringMathTex.font_size` reads its size from: a stand-in of `height` at
    `font_size` reads as that font size, so setting one scales it as Manim scales a real one."""
    return height / (font_size * manim.constants.SCALE_FACTOR_PER_FONT_POINT)


class _Part(manim.SingleStringMathTex):
    """A stand-in's ink, or one part of a several-string stand-in: a rectangle and a label,
    whose own fill is
    the paint a real part's glyphs get (as `v4_labeled.py`'s stand-ins), not a real
    `MathTexPart`'s own record (measured: the equation's colour at opacity 0)."""

    def __init__(self, color, width: float, height: float, center) -> None:
        manim.VMobject.__init__(self, color=color, fill_opacity=1.0, stroke_width=0)
        _rectangle(self, width, height, center)

    def init_colors(self, propagate_colors: bool = True):
        return manim.VMobject.init_colors(self, propagate_colors)


class MathTex(manim.MathTex):
    """Manim's `MathTex` without LaTeX: a rectangle per part of the measured boxes."""

    KIND = "math"

    def __init__(self, *tex_strings, arg_separator: str | None = None, font_size: float = manim.DEFAULT_FONT_SIZE,
                 color=None, stroke_width: float = 0, **kwargs):
        if arg_separator is None:
            arg_separator = SEPARATOR[self.KIND]
        if color is None:
            color = manim.VMobject().color
        manim.VMobject.__init__(self, color=color, fill_opacity=1.0, stroke_width=stroke_width, **kwargs)
        strings = tuple(s if isinstance(s, str) else str(s) for s in tex_strings)
        self.tex_strings = list(strings)
        self.arg_separator = arg_separator
        self.tex_string = arg_separator.join(strings)
        self._font_size = font_size
        scale = font_size / manim.DEFAULT_FONT_SIZE
        parts = measure(self.KIND, strings, arg_separator)
        if len(parts) == 1:
            self.add(_Part(color, parts[0][0] * scale, parts[0][1] * scale, (0.0, 0.0)))
        else:
            x = 0.0
            for w, h in parts:
                self.add(_Part(color, w * scale, h * scale, (x + w * scale / 2, 0.0)))
                x += (w + GAP) * scale
            self.center()
        self.initial_height = _initial_height(self.height, font_size)

    def init_colors(self, propagate_colors: bool = True):
        return manim.VMobject.init_colors(self, propagate_colors)


class Tex(MathTex):
    KIND = "tex"


class Text(manim.Text):
    """Manim's `Text` without Pango: a rectangle of the measured box."""

    def __init__(self, text: str, font_size: float = manim.DEFAULT_FONT_SIZE, color=None, stroke_width: float = 0,
                 **kwargs):
        if color is None:
            color = manim.VMobject().color
        manim.VMobject.__init__(self, color=color, fill_opacity=1.0, stroke_width=stroke_width, **kwargs)
        self.text = self.original_text = text
        self._font_size = font_size
        (w, h), = measure("text", (text,), "")
        scale = font_size / manim.DEFAULT_FONT_SIZE
        self.add(_Part(color, w * scale, h * scale, (0.0, 0.0)))
        self.initial_height = self.height


class Paragraph(manim.Paragraph):
    """`Table`'s default entry: a rectangle of the box `Text` of the string has."""

    def __init__(self, text: str, font_size: float = manim.DEFAULT_FONT_SIZE, color=None, **kwargs):
        if color is None:
            color = manim.VMobject().color
        manim.VMobject.__init__(self, color=color, fill_opacity=1.0, stroke_width=0, **kwargs)
        (w, h), = measure("text", (text,), "")
        scale = font_size / manim.DEFAULT_FONT_SIZE
        self.add(_Part(color, w * scale, h * scale, (0.0, 0.0)))


def _defaults(cls, **defaults):
    """`cls` under its own name with keyword defaults replaced: Manim binds a default
    class (`element_to_mobject=MathTex`) when it defines the function."""

    def __init__(self, *args, **kwargs):
        for k, v in defaults.items():
            kwargs.setdefault(k, v)
        cls.__init__(self, *args, **kwargs)

    return type(cls.__name__, (cls,), {"__init__": __init__})


def _number_chars() -> None:
    """Measures each character a number arranges with the real classes, then puts its
    stand-in in Manim's cache, where `DecimalNumber._string_to_mob` copies it from."""
    d = manim.DecimalNumber(0)
    for c in NUMBER_CHARS:
        m = d._string_to_mob(c)
        CHARS[c] = [float(m.width), float(m.height)]
    manim_numbers.string_to_mob_map.clear()
    for c, (w, h) in CHARS.items():
        stand_in = MathTex.__new__(MathTex)
        manim.VMobject.__init__(stand_in, color=manim.VMobject().color, fill_opacity=1.0, stroke_width=0)
        stand_in.add(_Part(stand_in.color, w, h, (0.0, 0.0)))
        stand_in.tex_strings, stand_in.tex_string, stand_in.arg_separator = [c], c, " "
        stand_in._font_size = manim.DEFAULT_FONT_SIZE
        stand_in.initial_height = _initial_height(stand_in.height, manim.DEFAULT_FONT_SIZE)
        manim_numbers.string_to_mob_map[c] = stand_in


Matrix = _defaults(manim.Matrix, element_to_mobject=MathTex)
BraceLabel = _defaults(manim.BraceLabel, label_constructor=MathTex)
BraceText = _defaults(manim.BraceText, label_constructor=Text)
Table = _defaults(manim.Table, element_to_mobject=Paragraph)
MathTable = _defaults(manim.MathTable, element_to_mobject=MathTex)

# Manim's own code reads these where it runs: the brackets and `get_det_text` from the
# matrix module, `Vector.coordinate_label` its `Matrix` from there when called.
manim_matrix.MathTex = MathTex
manim_matrix.Tex = Tex
manim_matrix.Matrix = Matrix
manim.MathTex, manim.Tex, manim.Text = MathTex, Tex, Text

LABELS = (manim.SingleStringMathTex, manim.Text, manim.MarkupText, manim.Paragraph, manim.DecimalNumber)
GROUPS = (manim.VGroup, manim.Group, manim.Matrix, manim.BraceLabel)


def is_group(m) -> bool:
    return isinstance(m, GROUPS) and not isinstance(m, LABELS)


def is_label(m) -> bool:
    return isinstance(m, LABELS)


def attached(label) -> list:
    """What is attached to a typeset label: its members that are not themselves typeset
    (a stand-in's parts are labels)."""
    return v6_record.split(list(label.submobjects), is_label, own_ink=len(label.points) > 0)


def record(mob) -> list:
    return v6_record.record(mob, v4_record, is_group, is_label, attached)


def encode(v):
    if v is None:
        return {"none": True}
    if isinstance(v, manim.ManimColor):
        return {"rgb": f64(v.to_rgb())}
    if isinstance(v, manim.Mobject):
        return {"shape": encode(record(v))}
    if isinstance(v, (bool, np.bool_)):
        return bool(v)
    if isinstance(v, str):
        return v
    if isinstance(v, dict):
        return {k: encode(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)) and (not v or not isinstance(v[0], (int, float, np.number))):
        return {"list": [encode(x) for x in v]}
    return f64(np.asarray(v, dtype=float))


def raises_at(steps: list, ns) -> tuple[int, str] | None:
    for i in range(len(steps)):
        try:
            run_program(steps[:i + 1], ns, manim.ManimColor, lambda step, v: None)
        except Exception as e:  # noqa: BLE001 -- recorded by class
            return i, type(e).__name__
    return None


def bracket_source(delimiter: str, side: str, rows: int) -> str:
    """The source `Matrix._add_brackets` writes for one bracket (Manim 0.20.1's template)."""
    array = r"\begin{array}{c}" + rows * r"\quad \\" + r"\end{array}"
    return (r"\left" + delimiter + array + r"\right.") if side == "left" else (r"\left." + array + r"\right" + delimiter)


BRACKETS = ("[", "]", "(", ")", r"\{", r"\}", "|")  # the delimiters the cases give a matrix


def _box(kind: str, strings: tuple, separator: str) -> dict:
    """A box as the case records it. A bracket is recorded by what makes its source
    (`bracket_source`), not by the source: the test makes the same source from it."""
    parts = MEASURED[(kind, strings, separator)]
    if kind == "math" and len(strings) == 1:
        rows = strings[0].count(r"\quad")
        for delimiter in BRACKETS:
            for side in ("left", "right"):
                if bracket_source(delimiter, side, rows) == strings[0]:
                    return {"kind": "bracket", "delimiter": delimiter, "side": side, "rows": rows, "parts": parts}
    return {"kind": kind, "strings": list(strings), "separator": separator, "parts": parts}


def run_cases(cases: list, ns) -> list:
    out, seen = [], set()
    for case_name, steps in cases:
        assert case_name not in seen, case_name
        seen.add(case_name)
        USED.clear()
        if any(step[0] == "new" and step[2] == "get_det_text" for step in steps):
            # The SDK sets each parenthesis as its own equation (`palladion/tex/matrix.py`).
            measure("math", ("(",), " ")
            measure("math", (")",), " ")
        results: list = []
        try:
            objs = run_program(steps, ns, manim.ManimColor, lambda step, v: results.append(encode(v)))
            case = {"name": case_name, "steps": steps, "results": results,
                    "shapes": {k: encode(record(o)) for k, o in objs.items()
                               if isinstance(o, manim.Mobject)}}
        except Exception as e:  # noqa: BLE001 -- the golden records which, and at which step
            used = set(USED)
            at = raises_at(steps, ns)
            assert at is not None and at[1] == type(e).__name__, (case_name, at, e)
            USED.update(used)
            case = {"name": case_name, "steps": steps, "raises": type(e).__name__, "raises_at": at[0]}
        case["boxes"] = [_box(k, s, sep) for k, s, sep in sorted(USED)]
        if any(step[0] == "new" and step[2] in NUMBER_CLASSES for step in steps):
            case["chars"] = CHARS
        out.append(case)
    return out


# -- writing cases ---------------------------------------------------------------------
RED, GREEN, BLUE, YELLOW = "#FC6255", "#83C167", "#58C4DD", "#FFFF00"
UP, DOWN, LEFT, RIGHT = [0.0, 1.0, 0.0], [0.0, -1.0, 0.0], [-1.0, 0.0, 0.0], [1.0, 0.0, 0.0]
UL, DR, ORIGIN = [-1.0, 1.0, 0.0], [1.0, -1.0, 0.0], [0.0, 0.0, 0.0]


def new(name, cls, *args, **kwargs) -> list:
    """A `new` step that always ends with its keywords, so a tagged last argument stays one."""
    return ["new", name, cls, *args, kwargs]


def rows(*rs) -> dict:
    """A list of rows, each a list (not a point or an array: `programs.py`'s tags)."""
    return {"list": [{"list": list(r)} for r in rs]}


def pos(r: int, c: int) -> dict:
    """A table position: two integers, not a point."""
    return {"list": [r, c]}


def labels(*names) -> dict:
    return {"list": [f"${n}" for n in names]}


def generate(name: str, cases: list, generator: str) -> None:
    """Runs `cases` on the pinned Manim with the stand-ins and writes `goldens/<name>.json`."""
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        manim.config.verbosity = "ERROR"
        _number_chars()
        ns = Namespace(MathTex=MathTex, Tex=Tex, Text=Text, Paragraph=Paragraph, Matrix=Matrix,
                       BraceLabel=BraceLabel, BraceText=BraceText, Table=Table, MathTable=MathTable,
                       get_det_text=manim_matrix.get_det_text)
        out = run_cases(cases, ns)
        raised = [c["name"] for c in out if "raises" in c]
        print(write(name, out, generator), f"{len(out)} cases; raised: {raised}")
