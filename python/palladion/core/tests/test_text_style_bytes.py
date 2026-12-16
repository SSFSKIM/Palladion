"""A text that sets no line gap writes the wire it wrote before `TextStyle.line_gap` existed
(package.fbs TextStyle, field id 4), byte for byte apart from the number in `schema_version`:
a text of three lines with the default style, and the same text whose style gives a gap of 0
(the face's own gap, as unset).

Recorded with the SDK of 7663cad27 (main before the field), by this file:

    PYTHONPATH=<7663cad27>/python python3 test_text_style_bytes.py

which prints the digest below. A change that alters this scene's bytes on purpose records it
again at its own base.
"""

from __future__ import annotations

import hashlib
import sys

from palladion.core import Scene, Text
from palladion.core.nodes import TextStyle
from palladion.core.tests.test_dash_bytes import versionless
from palladion.mobject import RecordedBoxes, using_measure_provider

SITE = ("text_style_fixture.py", 1)
# sha256 of the wire with the four bytes of schema_version zeroed, at 7663cad27.
WIRE = "532d0b93fc39080d3e7781041b91ef4fe9824891e8d9fbc14da9dbd358285a56"


def wire_of(style: TextStyle) -> bytes:
    """The wire of a scene holding a text of three lines in `style`; every site is given, so
    the bytes do not hold this file's lines."""
    s = Scene(fps=30)
    a = s.beat(1, site=SITE)
    s.timeline = s.seq(a, site=SITE)
    s.add(Text("one\ntwo\nthree", style=style, key="text"))
    todo = [s.root]
    while todo:
        n = todo.pop()
        n.site = SITE
        todo.extend(n.children)
    argv, sys.argv = sys.argv, [""]  # BuildInfo.script names the running script
    try:
        with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
            return s.to_wire()
    finally:
        sys.argv = argv


def test_a_text_without_a_line_gap_writes_the_wire_it_wrote_before_the_field() -> None:
    for style in (TextStyle(), TextStyle(line_gap=0.0), TextStyle(line_gap=-0.0)):
        assert hashlib.sha256(versionless(wire_of(style))).hexdigest() == WIRE, style


if __name__ == "__main__":
    print(hashlib.sha256(versionless(wire_of(TextStyle()))).hexdigest())
