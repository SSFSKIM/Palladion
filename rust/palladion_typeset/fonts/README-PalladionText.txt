Palladion Text
==============

PalladionText-Regular.otf, PalladionText-Bold.otf, PalladionText-Italic.otf and
PalladionText-BoldItalic.otf are modified copies of Latin Modern Roman 10
(LMRoman10-Regular, -Bold, -Italic, -BoldItalic, version 2.004, (C) 2003, 2009
B. Jackowski and J. M. Nowacki, on behalf of TeX users groups), from GUST's
release archive lm2.004otf.zip (sha256
5b0236051d3728be6616f1b274e3b910473875b5a3ef9382f0ef00384ddb161b), whose files
lmroman10-regular.otf, -bold.otf, -italic.otf and -bolditalic.otf
make_palladion_text.py reads (their own hashes are in the script).

Licence. The originals are distributed under the GUST Font License
(GUST-FONT-LICENSE.txt), that is the LaTeX Project Public License, version 1.3c
or later (LPPL-1.3c.txt), together with GUST's request that derived fonts and
their files be renamed. This derived work is distributed under the same terms.

Changes (the only ones; make_palladion_text.py makes them reproducibly):
  1. Kerning. Each face's GPOS kern lookup is replaced by one pair-adjustment
     lookup holding exactly the kerns of the Computer Modern font LaTeX sets
     that style in: cmr10 (Regular, 179 pairs), cmbx10 (Bold, 179), cmti10
     (Italic, 178), cmbxti10 (Bold Italic, 178), read from TeX Live 2026's TFM
     files with tftopl, OT1 positions mapped to Unicode, values in thousandths
     of an em. A pair whose first instruction in the TFM program is a ligature
     is not kerned, as in TeX; the two kerns of the stroke of Polish l, which
     has no glyph of its own, are left out. Latin Modern's own kerns, which
     include pairs Computer Modern does not kern (e-V, A-v, ...), are removed.
     PalladionText-kerns.tsv lists every pair written.
  2. The fonts are renamed, as the GUST Font License requests: family
     "Palladion Text", PostScript names PalladionText-Regular, -Bold, -Italic,
     -BoldItalic, file names PalladionText-*.otf (name table records 1-6,
     16-18, on both platforms, and the CFF names). The copyright notice (name
     record 0) is unchanged; no other record names Latin Modern.
  3. The middle dot (U+00B7, periodcentered) advances 278 thousandths of an
     em in every face, cmr10's period, where Latin Modern gives it a figure's
     width (778 to 894); its outline moves left by a whole number of units so
     that its ink is centred in the new advance, and its charstring is written
     again without hints. The bullet (U+2022) is unchanged.
Every other glyph outline, metric and table is untouched.

The kerns are read from Computer Modern's TFM files, which Knuth distributes
under his terms (CTAN's "knuth" licence): they may be freely used and copied
for any purpose, and a changed file must take a new name. The TFM files are
neither changed nor included here; only their kern values are.

These files are not Latin Modern and must not be presented as it. Its authors
provide no support for this derived version.

The unmodified originals are obtainable from GUST
(https://www.gust.org.pl/projects/e-foundry/latin-modern) and from CTAN
(https://ctan.org/pkg/lm).
