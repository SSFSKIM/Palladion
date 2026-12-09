"""Running the goldens of matrices, tables and brace labels on Palladion's classes (C3 V6 M3;
`tests/parity/goldens/v6_matrices.json` and `v6_tables.json`, made by the generators
of the same names with `tests/parity/generators/_v6.py`). Loaded by file from the tests
of `tex/` and `table/`.

Each case's program (`tests/parity/programs.py`) runs here as the generator ran it on the
pinned Manim, under a provider of the boxes the generator's stand-ins had (`GoldenBoxes`),
and every read and every named shape (`tests/parity/v6_record.py`: `v4_record`'s record
and what is attached to a typeset label) equals Manim's within
1e-9. A case where Manim raised runs cleanly up to the step that raised, and that step
raises the same exception class.

The provider answers what the stand-ins were: an equation of one string is one item of
its measured box (a matrix's bracket is recorded by what makes its source); of several strings, one item per part, laid left to right `GAP` apart
with their centres on one line (the generator's layout); a text, its measured box; a
number's source (one brace group per character), each character Manim's box, as M2's
number goldens give them. A text's structure, once its letters are declared (a
background behind them), is one item of its measured box.
"""

from __future__ import annotations

import base64
import importlib.util
import json
from pathlib import Path

import numpy as np

import palladion.geometry as G
import palladion.mobject as M
import palladion.table as TB
import palladion.tex as TX
from palladion.mobject import Group, Mobject, Typeset
from palladion.mobject.typeset import MeasureProvider
from palladion.tex.mathtex import EM_PER_FONT_SIZE as MATH_EM
from palladion.glyphs.parts import GlyphSelection, TypesetGlyph
from palladion.tex.source import Source
from palladion.tex.structure import Item, Structure, SyntaxNode
from palladion.text import Text
from palladion.text.text import EM_PER_FONT_SIZE as TEXT_EM
from palladion.theme.colors import Color

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
TOL = 1e-9
GAP = 0.1  # the generator's, between parts at font size 48
UNIT = 48  # the font size the boxes are measured at


def _load(name: str):
    spec = importlib.util.spec_from_file_location(f"parity_{name}", PARITY / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


PROGRAMS = _load("programs")
RECORD = _load("v4_record")
RECORD6 = _load("v6_record")


def golden(name: str) -> list:
    return json.loads((PARITY / "goldens" / f"{name}.json").read_text())["cases"]


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def _groups(source: str) -> list[tuple[int, int]] | None:
    """The byte spans of the contents of `source`'s top-level brace groups, None when
    something stands outside them."""
    out, depth, start = [], 0, 0
    for i, b in enumerate(source.encode()):
        if b == ord("{"):
            depth += 1
            if depth == 1:
                start = i + 1
        elif b == ord("}"):
            depth -= 1
            if depth == 0:
                out.append((start, i))
        elif depth == 0 and b != ord(" "):
            return None
    return out


def bracket_source(delimiter: str, side: str, rows: int) -> str:
    """The source of a matrix's bracket, as the generator records it (`_v6.py`)."""
    array = r"\begin{array}{c}" + rows * r"\quad \\" + r"\end{array}"
    return (r"\left" + delimiter + array + r"\right.") if side == "left" else (r"\left." + array + r"\right" + delimiter)


class GoldenBoxes(MeasureProvider):
    """The boxes a case's stand-ins had, as a measure and structure provider."""

    def __init__(self, case: dict):
        self.math: dict[str, Structure] = {}
        self.text: dict[str, tuple] = {}
        unit = UNIT * MATH_EM
        for b in case["boxes"]:
            if b["kind"] == "bracket":
                b = {"kind": "math", "strings": [bracket_source(b["delimiter"], b["side"], b["rows"])],
                     "separator": " ", "parts": b["parts"]}
            if b["kind"] == "text":
                (w, h), = b["parts"]
                u = UNIT * TEXT_EM
                self.text[b["strings"][0]] = (-w / 2 / u, -h / 2 / u, w / 2 / u, h / 2 / u)
                continue
            src = Source(b["strings"], b["separator"], text_mode=b["kind"] == "tex")
            items, syntax, x = [], [SyntaxNode(None, 0, len(src.source.encode()), "ScopeRoot")], 0.0
            for (w, h), span in zip(b["parts"], src.part_spans, strict=True):
                w, h = w / unit, h / unit
                syntax.append(SyntaxNode(0, span.start, span.end, "Group"))
                items.append(Item(source=(span.start, span.end), node=len(syntax) - 1,
                                  ink=(x, -h / 2, x + w, h / 2), origin=(x, 0.0)))
                x += w + GAP / MATH_EM / UNIT
            self.math[src.source] = Structure(tuple(items), tuple(syntax))
        self.chars = {c: np.asarray(wh) / unit for c, wh in case.get("chars", {}).items()}

    def structure(self, request) -> Structure:
        if request.kind == "text":
            ink = self.ink_box(request)
            return Structure((Item(source=(0, len(request.source.encode())), node=None, ink=ink,
                                   origin=(ink[0], 0.0)),))
        if request.source in self.math:
            return self.math[request.source]
        spans = _groups(request.source)
        if not spans or not self.chars:
            raise KeyError(f"no recorded box for {request.source!r}")
        src = request.source.encode()
        items, syntax, x = [], [SyntaxNode(None, 0, len(src), "ScopeRoot")], 0.3
        for n, (a, b) in enumerate(spans):
            w, h = self.chars[src[a:b].decode()]
            y = 0.07 * (n % 3) - 0.2  # anywhere: the number places each character itself
            syntax.append(SyntaxNode(0, a, b, "Group"))
            items.append(Item(source=(a, b), node=len(syntax) - 1, ink=(x, y, x + w, y + h), origin=(x - 0.02, y + 0.1)))
            x += w + 0.31
        return Structure(tuple(items), tuple(syntax))

    def ink_box(self, request):
        if request.kind == "text":
            try:
                return self.text[request.source]
            except KeyError:
                raise KeyError(f"no recorded box for text {request.source!r}") from None
        return self.structure(request).ink


class Namespace:
    """Palladion's classes under Manim's names, and `ClassRef(name)`."""

    def __getattr__(self, name):
        if name == "ClassRef":
            return lambda n: getattr(self, n)
        if name == "Text":
            return Text
        for module in (TB, TX, G, M):
            if hasattr(module, name):
                return getattr(module, name)
        raise AttributeError(name)


def is_label(m) -> bool:
    return isinstance(m, (Typeset, GlyphSelection))


def is_group(m) -> bool:
    return isinstance(m, Group) and not is_label(m)


def _own(m) -> bool:
    return is_label(m) or isinstance(m, TypesetGlyph)


def attached(label) -> list:
    """What is attached to a typeset label: its members other than its own glyphs and
    parts. An equation with nothing added is not asked for its members (which would
    declare its glyphs). The ink is the label's own node when it has own points (read
    after its members, whose reading declares an equation's glyphs as the engine draws
    them once something is added)."""
    if hasattr(label, "_foreign") and not label._foreign():
        return []
    members = list(label.submobjects)
    return RECORD6.split(members, _own, label._has_own_points())


def record(mob) -> list:
    return RECORD6.record(mob, RECORD, is_group, is_label, attached)


class Snapshot:
    """A mobject's record, taken when it was read."""

    def __init__(self, mob) -> None:
        self.record = record(mob)


def snapshot(v):
    if isinstance(v, Mobject):
        return Snapshot(v)
    if isinstance(v, np.ndarray):
        return v.copy()
    if isinstance(v, dict):
        return {k: snapshot(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)) and not isinstance(v, Color):
        return [snapshot(x) for x in v]
    return v


def check(expected, got, where: str) -> None:
    if isinstance(got, Snapshot):
        got = got.record
        assert "shape" in expected, f"{where}: Manim gave {expected}, here a mobject"
        expected = expected["shape"]
    if expected == {"none": True}:
        assert got is None, where
    elif isinstance(expected, bool):
        assert bool(got) == expected, where
    elif isinstance(expected, str):
        assert got == expected, f"{where}: {got!r}, Manim's {expected!r}"
    elif "rgb" in expected:
        assert isinstance(got, Color), f"{where}: {got!r} is not a colour"
        np.testing.assert_allclose(np.array(got, dtype=float), decode(expected["rgb"]), rtol=0, atol=TOL,
                                   err_msg=where)
    elif "list" in expected:
        got = list(got)
        assert len(got) == len(expected["list"]), f"{where}: {len(got)} members, Manim's {len(expected['list'])}"
        for i, (e, g) in enumerate(zip(expected["list"], got, strict=True)):
            check(e, g, f"{where}[{i}]")
    elif "f64le" in expected:
        e = decode(expected)
        g = np.asarray(got, dtype=float)
        assert g.shape == e.shape or g.size == e.size == 1, f"{where}: shape {g.shape}, Manim's {e.shape}"
        np.testing.assert_allclose(g.reshape(e.shape), e, rtol=0, atol=TOL, err_msg=where)
    elif "shape" in expected:
        raise AssertionError(f"{where}: Manim gave a mobject, here {got!r}")
    else:
        assert sorted(expected) == sorted(got), f"{where}: keys {sorted(got)}, Manim's {sorted(expected)}"
        for k in expected:
            check(expected[k], got[k], f"{where}.{k}")


def run_case(case: dict) -> None:
    from palladion.mobject import using_measure_provider

    ns = Namespace()
    with using_measure_provider(GoldenBoxes(case)):
        if "raises" in case:
            at = case["raises_at"]
            PROGRAMS.run(case["steps"][:at], ns, Color, lambda step, v: None)
            try:
                PROGRAMS.run(case["steps"][:at + 1], ns, Color, lambda step, v: None)
            except Exception as e:  # noqa: BLE001 -- compared by class name below
                assert type(e).__name__ == case["raises"], \
                    f"step {at} raised {type(e).__name__}: {e}; Manim raised {case['raises']}"
                return
            raise AssertionError(f"Manim raised {case['raises']} at step {at}; this ran")
        steps = []
        objs = PROGRAMS.run(case["steps"], ns, Color, lambda step, v: steps.append((step, snapshot(v))))
        assert len(steps) == len(case["results"])
        for (step, got), expected in zip(steps, case["results"], strict=True):
            check(expected, got, f"{step[1]}.{step[2]}{step[3] if len(step) > 3 else ''}")
        shapes = {k: o for k, o in objs.items() if isinstance(o, Mobject)}
        assert sorted(shapes) == sorted(case["shapes"]), f"shapes {sorted(shapes)}, Manim's {sorted(case['shapes'])}"
        for name, o in shapes.items():
            check(case["shapes"][name], record(o), name)
