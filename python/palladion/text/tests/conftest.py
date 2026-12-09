"""Providers for the text tests. `letters`: structures composed here (one item per
letter, a ligature one item over its characters, no item for a space), so the mechanism
is tested on values known exactly. `tool`: the typesetting library's own tool
(`pld-typeset-corpus`: PALLADION_TYPESET_TOOL, else this checkout's release build);
tests that need it skip without it, unless PALLADION_REQUIRE_TYPESET_TOOL=1.
`pld_ir` likewise, with PALLADION_REQUIRE_PLD_IR."""

from __future__ import annotations

import os
import subprocess
from pathlib import Path

import pytest

from palladion.glyphs.structure import Item, RecordedStructure, Structure, TypesetToolProvider, typeset_tool
from palladion.mobject import using_measure_provider

ROOT = Path(__file__).resolve().parents[4]
LIGATURES = ("ffi", "ffl", "ff", "fi", "fl")


def letters(text: str) -> Structure:
    """Items for `text`: each letter (a ligature one item) 0.5 em wide at its advance,
    its ink inset 0.05 em; whitespace advances and makes none."""
    items, x, i = [], 0.0, 0
    while i < len(text):
        lig = next((l for l in LIGATURES if text.startswith(l, i)), None)
        n = len(lig) if lig else 1
        if not text[i].isspace():
            a, b = len(text[:i].encode()), len(text[:i + n].encode())
            items.append(Item(source=(a, b), node=None, ink=(x + 0.05, -0.01, x + 0.45 * n, 0.5), origin=(x, 0.0),
                              glyph=100 + i, font="Composed"))
        x += 0.5 * n
        i += n
    return Structure(tuple(items))


class Letters(RecordedStructure):
    """A composed structure for every text asked (`letters`) unless one is recorded
    under ("text", source); `asked` lists the texts whose structure was asked."""

    def __init__(self, structures=None):
        super().__init__(structures or {})
        self.asked: list[str] = []

    def _get(self, request) -> Structure:
        key = ("text", request.source)
        if request.kind == "text" and key not in self.structures:
            self.structures[key] = letters(request.source)
        return super().structure(request)

    def structure(self, request):
        self.asked.append(request.source)
        return self._get(request)

    def ink_box(self, request):
        return self._get(request).ink


@pytest.fixture
def composed():
    with using_measure_provider(Letters()) as p:
        yield p


@pytest.fixture
def tool():
    exe = typeset_tool()
    if exe is None:
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL") == "1":
            pytest.fail("PALLADION_REQUIRE_TYPESET_TOOL=1 and no pld-typeset-corpus: build it or set "
                        "PALLADION_TYPESET_TOOL")
        pytest.skip("no pld-typeset-corpus (build the release preset, or set PALLADION_TYPESET_TOOL)")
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
