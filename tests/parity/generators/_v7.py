"""V7's golden runner (C3 V7; contract Z5): runs each case's program on the pinned Manim
and records what `tests/parity/v7_record.py` defines, with the boxes of the typeset
labels it made. Runs under the pinned release's venv, never in a test.

A case is `(name, steps)`. Its golden holds the steps, `results` (each `get` step's
value, in order), `shapes` (the record of every named mobject at the end) and `boxes`,
or `raises` and `raises_at` when the program fails (as `_v4.py`).

**Labels are measured, not drawn.** Manim typesets each label here with LaTeX (or
Pango for `Text`), a number one string per character in a row (`DecimalNumber`).
Palladion's label is one typeset node of the whole string, whose box the measure
provider gives. So `boxes` holds, for every label the case made, its box as placement
reads it, in em of the Palladion node's size, keyed by a digest of its kind (`math` or
`text`) and of the string the Palladion node holds (for a number, Manim's formatted
string with its ellipsis and unit; `box_key`); and, for a negative number, the box of
its minus sign alone, under the key of `-`, since Manim aligns such a number by that
sign's width. A digest, not the string: the golden holds no typeset string at all. The test answers
the provider from these boxes, so what is compared is the arithmetic that places a
label from its box.
"""

from __future__ import annotations

import hashlib
import logging
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402
from programs import run as run_program  # noqa: E402
from v7_record import FUNCTIONS, family, label_box, record  # noqa: E402

SCRATCH = Path.home() / ".local" / "share" / "palladion-c3" / "v7" / "manim-media"
manim.config.media_dir = str(SCRATCH)
manim.config.verbosity = "ERROR"
logging.getLogger("manim").setLevel(logging.ERROR)

LABELS: tuple = (manim.DecimalNumber, manim.SingleStringMathTex, manim.Text)
EM_PER_FONT_SIZE = {"math": 72 / (96 * 72.27), "text": 1 / 72}


def is_group(m) -> bool:
    return isinstance(m, (manim.VGroup, manim.Group)) and not isinstance(m, LABELS + (manim.NumberLine,))


def is_label(m) -> bool:
    return isinstance(m, LABELS)


def paint(m):
    """What a label's glyphs are drawn in: its first glyph's fill."""
    glyph = m.family_members_with_points()[0]
    return glyph.get_fill_color(), glyph.get_fill_opacity()


def List(*items) -> list:  # noqa: N802 -- a program names it as a class
    """A list as a script writes it: the interpreter would read three numbers as a point."""
    return list(items)


def Dict(*pairs) -> dict:  # noqa: N802
    """A dict keyed by number, which a program's JSON cannot write."""
    return {k: v for k, v in pairs}


class Namespace:
    """Manim's classes, `ClassRef(name)`, `List`, `Dict` and `Fn(name)`, a function of
    `v7_record.FUNCTIONS` (also in the test's namespace)."""

    def __getattr__(self, name):
        if name == "ClassRef":
            return lambda n: getattr(self, n)
        if name in ("List", "Dict"):
            return globals()[name]
        if name == "Fn":
            return lambda n: FUNCTIONS[n]
        return getattr(manim, name)


def _source(m) -> tuple[str, str]:
    """The kind and the string of the Palladion node standing for label `m`."""
    if isinstance(m, manim.DecimalNumber):
        s = m._get_num_string(m.number)
        if m.show_ellipsis:
            s += "\\dots"
        if m.unit is not None:
            s += m.unit
        return ("text" if issubclass(m.mob_class, manim.Text) else "math"), s
    if isinstance(m, manim.Text):
        return "text", m.original_text
    return "math", m.tex_string


def _font_size(m) -> float:
    return float(m.font_size)


def box_key(kind: str, source: str) -> str:
    """The key of a label's box: a digest of its kind and string (the test computes the
    same from a measure request), so a golden holds no typeset string."""
    return hashlib.sha256(f"{kind}\0{source}".encode()).hexdigest()[:24]


class Boxes:
    """The boxes of the labels a case made, in em, by `box_key`."""

    def __init__(self):
        self.boxes: dict = {}

    def put(self, kind: str, source: str, width: float, height: float, font_size: float) -> None:
        em = EM_PER_FONT_SIZE[kind] * font_size
        box = [width / em, height / em]
        old = self.boxes.setdefault(box_key(kind, source), box)
        assert np.allclose(old, box, rtol=0, atol=1e-9), (kind, source, old, box)

    def take(self, mob) -> None:
        for m in family(mob, is_label):
            if not is_label(m):
                continue
            kind, source = _source(m)
            _, width, height = label_box(m)
            self.put(kind, source, width, height, _font_size(m))
            if isinstance(m, manim.DecimalNumber) and source.startswith("-"):
                minus = m[0]
                self.put(kind, "-", float(minus.width), float(minus.height), _font_size(m))


def encode(v, boxes: Boxes):
    if v is None:
        return {"none": True}
    if isinstance(v, manim.ManimColor):
        return {"rgb": f64(v.to_rgb())}
    if isinstance(v, manim.Mobject):
        boxes.take(v)
        return {"shape": encode(record(v, is_group, is_label, paint), boxes)}
    if isinstance(v, (bool, np.bool_)):
        return bool(v)
    if isinstance(v, str):
        return v
    if isinstance(v, dict):
        return {k: encode(x, boxes) for k, x in v.items()}
    if isinstance(v, (list, tuple)) and (not v or not isinstance(v[0], (int, float, np.number))):
        return {"list": [encode(x, boxes) for x in v]}
    return f64(np.asarray(v, dtype=float))


def raises_at(steps: list, ns) -> tuple[int, str] | None:
    for i in range(len(steps)):
        try:
            run_program(steps[:i + 1], ns, manim.ManimColor, lambda step, v: None)
        except Exception as e:  # noqa: BLE001 -- recorded by class
            return i, type(e).__name__
    return None


def run_cases(name: str, cases: list, generator: str) -> Path:
    ns = Namespace()
    out = []
    seen: set[str] = set()
    for case_name, steps in cases:
        assert case_name not in seen, case_name
        seen.add(case_name)
        boxes = Boxes()
        results: list = []
        try:
            objs = run_program(steps, ns, manim.ManimColor, lambda step, v: results.append(encode(v, boxes)))
        except Exception as e:  # noqa: BLE001 -- the golden records which, and at which step
            at = raises_at(steps, ns)
            assert at is not None and at[1] == type(e).__name__, (case_name, at, e)
            out.append({"name": case_name, "steps": steps, "raises": type(e).__name__, "raises_at": at[0]})
            continue
        shapes = {k: encode(o, boxes)["shape"] for k, o in objs.items() if isinstance(o, manim.Mobject)}
        out.append({"name": case_name, "steps": steps, "results": results, "shapes": shapes,
                    "boxes": boxes.boxes})
    return write(name, out, generator)


# Steps of a program (`programs.py`).
def new(name, cls, *args, **kwargs):
    return ["new", name, cls, *args, kwargs] if kwargs else ["new", name, cls, *args]


def let(new_name, name, method, args=None, kwargs=None):
    return ["let", new_name, name, method, args or [], kwargs or {}]


def get(name, method, args=None, kwargs=None):
    return ["get", name, method, args or [], kwargs or {}]


def do(name, method, args=None, kwargs=None):
    return ["do", name, method, args or [], kwargs or {}]


def built(cls, *args, reads=(), **kwargs):
    """A case's steps: the object `m` built, then each read (a name, or a tuple of
    name, args and kwargs)."""
    return [new("m", cls, *args, **kwargs), *(get("m", *r) if isinstance(r, tuple) else get("m", r) for r in reads)]
