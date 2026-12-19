"""The translation guide (`compat/TRANSLATING.md`) names only forms that build: every Python
block in it runs as written, and the forms its prose names build here."""

from __future__ import annotations

import os
import re
import textwrap
import warnings
from pathlib import Path

import pytest

from palladion.mobject import plain_reads

GUIDE = Path(__file__).resolve().parents[1] / "TRANSLATING.md"
_BLOCK = re.compile(r"^( *)```python\n(.*?)^\1```$", re.M | re.S)


def _blocks() -> list[tuple[int, str]]:
    text = GUIDE.read_text()
    return [(text.count("\n", 0, m.start()) + 2, textwrap.dedent(m.group(2))) for m in _BLOCK.finditer(text)]


@pytest.fixture(autouse=True)
def _script_state_let_go():
    yield
    plain_reads.HOOK[0] = None


def test_the_guide_has_its_blocks():
    assert len(_blocks()) >= 6


@pytest.mark.parametrize("line,code", _blocks(), ids=[f"line{n}" for n, _ in _blocks()])
def test_each_block_of_the_guide_builds_as_written(line, code):
    if code.startswith("# requires: pld-measure"):
        from palladion.tex import typeset_tool

        if typeset_tool() is None:
            if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL") == "1":
                pytest.fail("no pld-measure, which PALLADION_REQUIRE_TYPESET_TOOL=1 requires")
            pytest.skip("no pld-measure")
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")  # what a block warns is the guide's to say, not this test's
        exec(compile(code, f"<TRANSLATING.md:{line}>", "exec"), {"__name__": "__translating__"})


def test_the_cue_form_the_guide_names_builds(tmp_path):
    """`FadeIn(x).at(n.cue("word"))`, in a scene that plays (the exact clock, unwarned)."""
    from palladion import FadeIn, Square
    from palladion.timeline.tests.test_timeline import narrated

    s, n, _ = narrated(tmp_path)
    s.play(n)
    s.play(FadeIn(Square()).at(n.cue("curve")))
    s.to_wire()
    assert s.frame_clock == "exact"
