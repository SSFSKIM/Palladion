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

Changes (the only ones; make_palladion_math.py makes them reproducibly). Each
restores a metric of Computer Modern, the fonts classic LaTeX sets mathematics in,
as TeX reads it: a value of its TFM files (read with tftopl) or a parameter of its
METAFONT sources.
  1. Four constants of the OpenType MATH table are set to the classic TeX values
     of cmsy10's font dimensions at 10 pt, display style, so that subscripts and
     superscripts sit where classic LaTeX puts them:
       SubscriptShiftDown          247 -> 150   (TeX sub1)
       SuperscriptShiftUp          363 -> 413   (TeX sup1)
       SuperscriptBaselineDropMax  250 -> 386   (TeX sup_drop)
       SubscriptBaselineDropMin    200 -> 50    (TeX sub_drop)
  2. The script variants of the prime (U+2032) take the widths of the primes of
     cmsy7 and cmsy5, the fonts TeX sets a superscript prime in:
       minute.st   advance 407 -> 329   (cmsy7 '060 CHARWD 0.329366)
       minute.sts  advance 489 -> 441   (cmsy5 '060 CHARWD 0.440976)
     Their outlines are unchanged.
  3. The ring operator (U+2218) and its script variants are cmsy's \circ: a
     circle centred in the character's width, from its depth to its height,
     drawn with the size's rule thickness (cmsy10/7/5 '016, and rule_thickness#
     .4pt, .34pt, .28pt in cmsy10.mf, cmsy7.mf, cmsy5.mf):
       uni2218      advance 412 -> 500, ring 0.300 -> 0.389 em across
       uni2218.st   advance 412 -> 585, ring 0.300 -> 0.431 em across
       uni2218.sts  advance 412 -> 736, ring 0.300 -> 0.486 em across
     The outlines are the font's own ring (U+25E6, which is cmsy10's), each
     contour scaled to these radii.
  4. The vertical size variants of ( ) [ ] { }, the floor and ceiling brackets,
     the angle brackets, | and the double bar (and U+2223, U+2225) are cut to
     the sizes TeX chooses between: the text-size delimiter (1.0 em) and
     cmex10's \big to \Bigg sizes (1.2, 1.8, 2.4, 3.0 em; | and the double
     bar 1.2 em, two repeats of cmex10's rule), each measured at its TFM height
     plus depth. The font's in-between sizes are no longer listed; no glyph or
     assembly changes.
  5. The italic corrections (MATH table, MathItalicsCorrectionInfo) of the
     math-italic letters are cmmi's CHARIC: every letter at a position of
     cmmi10, Latin and Greek, both cases, with \imath and \jmath, takes its
     cmmi10 value, and its script and scriptscript variants (the ssty
     alternates) take cmmi7's and cmmi5's. The integrals (U+222B, U+222E) take
     cmex10's \intop and \ointop values, text and display size ('122 '132,
     '110 '111: 0.194446 and 0.444446). 187 glyphs change, for example
     c 25 -> 0, d 24 -> 0, j 13 -> 57, B 25 -> 50, X 51 -> 78 (1/1000 em);
     glyphs without a correction that cmmi gives one join the coverage.
     Typst adds a glyph's italic correction to its advance and TeX adds CHARIC
     to a character's width, so letters now advance as in classic LaTeX and
     their scripts sit where it puts them.
  6. The font is renamed, as the GUST Font License requests: family
     "Palladion Math", PostScript name "PalladionMath-Regular", file name
     PalladionMath-Regular.otf (name table records 1-6, 16, 17 and the CFF
     names). The copyright notice (name record 0) is unchanged.
Every other glyph, metric and table is untouched.

This file is not the original New Computer Modern Math and must not be
presented as it. Its authors provide no support for this derived version.

The unmodified original is obtainable from CTAN
(https://ctan.org/pkg/newcomputermodern) and from the typst-assets crate
(https://crates.io/crates/typst-assets, version 0.15.1).
