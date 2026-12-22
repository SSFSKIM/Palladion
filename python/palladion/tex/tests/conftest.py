"""Providers for the tex tests.

`fake`: a structure composed here for a source (one item per character or command,
laid out left to right; a script's items raised and smaller), so the mechanism is
tested on structures whose every value is known. `tool`: the typesetting library's own
tool (`pld-measure`: PALLADION_TYPESET_TOOL, else this checkout's release
build); tests that need it skip without it, unless PALLADION_REQUIRE_TYPESET_TOOL=1
(C3's `c3-tex` job). `pld_ir` likewise, with PALLADION_REQUIRE_PLD_IR."""

from __future__ import annotations

import json
import os
import re
import subprocess
from pathlib import Path

import pytest

from palladion.mobject import using_measure_provider
from palladion.tex.structure import (Item, RecordedStructure, Structure, SyntaxNode, TypesetToolProvider, request_key,
                                     typeset_tool)

ROOT = Path(__file__).resolve().parents[4]
_TOKEN = re.compile(rb"\\[A-Za-z]+|\\.|[^\s{}^_&]")


def fake_structure(source: str) -> Structure:
    """Items for `source`: each command or character outside braces and script marks,
    0.5 em apart (`\\text` and `\\\\` draw none); after `^` or `_` an item is a script (0.7
    scale, raised or lowered).
    The tree is the root and one Char node per item."""
    src = source.encode()
    syntax = [SyntaxNode(None, 0, len(src), "ScopeRoot")]
    items, x, script = [], 0.0, 0.0
    for m in _TOKEN.finditer(src):
        if m[0] in (rb"\text", rb"\\"):  # a text run's wrapper and a line break draw nothing
            continue
        prev = src[m.start() - 1:m.start()]
        script = 0.4 if prev == b"^" else -0.25 if prev == b"_" else 0.0
        s = 0.7 if script else 1.0
        node = len(syntax)
        syntax.append(SyntaxNode(0, m.start(), m.end(), "Char"))
        items.append(Item(source=(m.start(), m.end()), node=node, ink=(x + 0.05, script - 0.01, x + 0.05 + 0.4 * s,
                                                                      script + 0.6 * s),
                          origin=(x, script), glyph=1000 + node, font="Fake"))
        x += 0.5 * s
    return Structure(tuple(items), tuple(syntax))


def fake_paragraph(source: str) -> Structure:
    """`fake_structure` of a Tex paragraph: the same items on one line (`$`, `\\(`, `\\)`
    and `\\\\` draw none), under a `TexParagraph` root."""
    st = fake_structure(source)
    src = source.encode()
    keep = [it for it in st.items if src[it.source[0]:it.source[1]] not in (b"$", rb"\(", rb"\)")]
    x, items = 0.0, []
    for it in keep:
        dx = x - it.origin[0]
        items.append(Item(source=it.source, node=it.node, ink=(it.ink[0] + dx, it.ink[1], it.ink[2] + dx, it.ink[3]),
                          origin=(x, it.origin[1]), glyph=it.glyph, font=it.font, line=0))
        x += it.ink[2] - it.ink[0] + 0.1
    syntax = (SyntaxNode(None, 0, len(src), "TexParagraph"),) + st.syntax[1:]
    return Structure(tuple(items), syntax)


class FakeStructures(RecordedStructure):
    """A recorded structure for every source asked, composed by `fake_structure` unless
    recorded; `asked` lists the sources whose structure was asked (an ink box is not)."""

    def __init__(self, structures=None):
        super().__init__(structures or {})
        self.asked: list[str] = []

    def _get(self, request) -> Structure:
        key = request_key(request)
        if key not in self.structures:
            self.structures[key] = (fake_paragraph if request.kind == "tex" else fake_structure)(request.source)
        return super().structure(request)

    def of(self, source: str) -> Structure:
        return fake_structure(source)

    def structure(self, request):
        self.asked.append(request.source)
        return self._get(request)

    def ink_box(self, request):
        return self._get(request).ink


# Structures the daemon's `measure` answered (`from_measure`), shape signatures included,
# recorded so tests can pair shapes without a daemon: one letter on the baseline and in
# both script positions (`x`, `x^2`, `x_x`) and a rule (`\frac{a}{b}`).
# test_measured_structure.py checks the file against the daemon of the checkout; to
# record it again, write `measured_record(client)` to MEASURED as JSON with indent=1.
MEASURED = Path(__file__).with_name("measured_structures.json")
MEASURED_SOURCES = ("x", "x^2", "x_x", r"\frac{a}{b}")


def measured_record(client) -> dict:
    """The recording of MEASURED_SOURCES through `client` (a connected `palladion.client.Client`)."""
    from palladion.runner.measure import DaemonMeasure
    from palladion.mobject.typeset import TypesetRequest

    provider, out = DaemonMeasure(lambda: client), {}
    for source in MEASURED_SOURCES:
        st = provider.structure(TypesetRequest("math", source))
        out[source] = {"syntax": [[n.parent, n.start, n.end, n.kind] for n in st.syntax],
                       "items": [{"source": it.source, "node": it.node, "origin": it.origin, "ink": it.ink,
                                  "rule": it.rule, "shape": it.shape.hex(), "rectangle": it.rectangle}
                                 for it in st.items]}
    return json.loads(json.dumps(out))  # as the file reads back: lists for tuples


def _measured(rec: dict) -> Structure:
    tup = lambda v: None if v is None else tuple(v)  # noqa: E731
    return Structure(tuple(Item(source=tup(it["source"]), node=it["node"], ink=tup(it["ink"]),
                                origin=tuple(it["origin"]), rule=it["rule"], shape=bytes.fromhex(it["shape"]),
                                rectangle=it["rectangle"])
                           for it in rec["items"]),
                     tuple(SyntaxNode(*n) for n in rec["syntax"]))


def measured_structures() -> RecordedStructure:
    """A provider answering MEASURED_SOURCES with the daemon's recorded structures, shapes
    included (`with using_measure_provider(measured_structures()): ...`)."""
    return RecordedStructure({s: _measured(r) for s, r in json.loads(MEASURED.read_text()).items()})


@pytest.fixture
def fake():
    """The fake provider, set; `fake.of(source)` is the structure it gives."""
    with using_measure_provider(FakeStructures()) as p:
        yield p


@pytest.fixture
def fakes():
    """A factory of fake providers, not set."""
    return FakeStructures


@pytest.fixture
def tool():
    exe = typeset_tool()
    if exe is None:
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL") == "1":
            pytest.fail("PALLADION_REQUIRE_TYPESET_TOOL=1 and no pld-measure: build it or set "
                        "PALLADION_TYPESET_TOOL")
        pytest.skip("no pld-measure (build the release preset, or set PALLADION_TYPESET_TOOL)")
    with using_measure_provider(TypesetToolProvider(exe)) as p:
        yield p


class PldIr:
    def __init__(self, exe: str, tmp: Path):
        self.exe, self.tmp = exe, tmp

    def build(self, scene, name: str = "scene") -> subprocess.CompletedProcess:
        wire = self.tmp / f"{name}.wire"
        wire.write_bytes(scene.to_wire())
        return subprocess.run([self.exe, "build", str(wire), "-o", str(self.tmp / f"{name}.pldn")],
                              capture_output=True, text=True)


@pytest.fixture
def pld_ir(tmp_path: Path) -> PldIr:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return PldIr(exe, tmp_path)
