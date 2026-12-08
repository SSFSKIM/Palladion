"""Golden: the em of Manim CE 0.20.1's `MathTex` and `Text` at a font size (C3 AD4, V3's M2).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/typeset_em.py

Needs LaTeX and dvisvgm (for `MathTex`) and the Menlo face (for `Text`), as the pinned
release uses them. Cases:

- `MathTex(r"\\rule{1em}{1em}", font_size=f)`: a rule one em on a side, so its height
  is the em in units. dvisvgm prints coordinates to a few decimals, so the measured
  em carries a relative error near 1.5e-6.
- `Text("M" * 11, font="Menlo", font_size=f)` less `Text("M")`, over ten: one advance
  of a monospaced face, in units; `advance_em` is that advance in em, read from the
  face's own tables (`hmtx` over `unitsPerEm`), so the em is `advance / advance_em`.
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from fontTools.ttLib import TTCollection  # noqa: E402

import manim  # noqa: E402
from _golden import write  # noqa: E402

SIZES = [12, 24, 36, 48, 72, 96, 144, 200]
MENLO = "/System/Library/Fonts/Menlo.ttc"


def menlo_advance_em() -> float:
    for font in TTCollection(MENLO).fonts:
        if font["name"].getDebugName(1) == "Menlo" and font["name"].getDebugName(2) == "Regular":
            return font["hmtx"]["M"][0] / font["head"].unitsPerEm
    sys.exit("no Menlo Regular in " + MENLO)


def main() -> None:
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        cases = []
        for f in SIZES:
            m = manim.MathTex(r"\rule{1em}{1em}", font_size=f)
            cases.append({"class": "MathTex", "font_size": f, "em": float(m.height)})
        adv_em = menlo_advance_em()
        for f in SIZES:
            a = manim.Text("M" * 11, font="Menlo", font_size=f)
            b = manim.Text("M", font="Menlo", font_size=f)
            cases.append({"class": "Text", "font_size": f, "advance": float((a.width - b.width) / 10),
                          "advance_em": adv_em})
    print(write("typeset_em", cases, __file__))


if __name__ == "__main__":
    main()
