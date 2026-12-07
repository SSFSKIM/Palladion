Palladion Math
==============

PalladionMath-Regular.otf is a modified copy of NewComputerModernMath-Regular
(New Computer Modern, version 4.0 of the font file, (C) 2019-2026 Antonis
Tsolomitis), the copy bundled by the Rust crate typst-assets 0.15.1
(files/fonts/NewCMMath-Regular.otf, sha256
d66ac1cc91c55c24d3636ae2df1238076debdff51841f9893fc5419cc2df3df7).

Licence. The original is distributed under the GUST Font License
(GUST-FONT-LICENSE.txt), that is the LaTeX Project Public License, version 1.3c
or later (LPPL-1.3c.txt), together with GUST's request that derived fonts and
their files be renamed. This derived work is distributed under the same terms.

Changes (the only ones; make_palladion_math.py makes them reproducibly):
  1. Four constants of the OpenType MATH table are set to the classic TeX values
     of cmsy10's font dimensions at 10 pt, display style, so that subscripts and
     superscripts sit where classic LaTeX puts them:
       SubscriptShiftDown          247 -> 150   (TeX sub1)
       SuperscriptShiftUp          363 -> 413   (TeX sup1)
       SuperscriptBaselineDropMax  250 -> 386   (TeX sup_drop)
       SubscriptBaselineDropMin    200 -> 50    (TeX sub_drop)
  2. The font is renamed, as the GUST Font License requests: family
     "Palladion Math", PostScript name "PalladionMath-Regular", file name
     PalladionMath-Regular.otf (name table records 1-6, 16, 17 and the CFF
     names). The copyright notice (name record 0) is unchanged.
Glyph outlines, metrics and every other table are untouched.

This file is not the original New Computer Modern Math and must not be
presented as it. Its authors provide no support for this derived version.

The unmodified original is obtainable from CTAN
(https://ctan.org/pkg/newcomputermodern) and from the typst-assets crate
(https://crates.io/crates/typst-assets, version 0.15.1).
