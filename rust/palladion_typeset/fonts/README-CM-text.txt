Computer Modern's text fonts (cm-tfm.bin, cm-text-outlines.bin)

A Tex paragraph (Y6's PLD_TS_TEX) sets its text as LaTeX does, from the TFM files of the
Computer Modern fonts LaTeX's OT1 encoding loads at the 10pt class's sizes (ot1cmr.fd,
ot1cmtt.fd): cmr5-10, 12, 17; cmbx5-10, 12; cmti7-10, 12; cmbxti10; cmsl8-10, 12;
cmbxsl10; cmcsc10; cmtt8-10, 12. The library reads their widths, heights, depths, italic
corrections, ligature and kern programs and parameters, scaled as TeX scales them
(src/tfm.rs), and draws each character with its own Type 1 outline.

The bundle also holds, without outlines (their characters are drawn from cm-outlines.bin),
the TFM files of the math fonts the math layout reads metrics from: cmss10 and cmmib10,
cmmib7 and cmmib5, whose kerns and italic corrections TeX's rule 14 reads between adjacent
characters of one font (src/cm.rs, `tex_pair`); and cmmi, cmsy and cmbsy at 5, 7 and 10 pt,
cmex7, cmex10 and msbm at 5, 7 and 10 pt, for the kern with a font's skew character by
which TeX skews an accent and an accent font's x-height (src/cm.rs, `tex_char`).

Files
  make_cm_text.py        writes both files from TeX Live 2026 (kpsewhich); --check runs
                         latex and dvisvgm with Manim's options over every character and
                         compares dvisvgm's path with the table's, point for point (all
                         3,968 agree)
  cm-tfm.bin             the TFM files, each byte for byte as TeX Live ships it, in one
                         bundle (src/tfm.rs reads it)
  cm-text-outlines.bin   every character of those fonts as FreeType decomposes its Type 1
                         outline unscaled (1000 units to the design size), the path
                         dvisvgm writes
  cm-text-fonts.tsv      the fonts, with the sha256 of each TFM and Type 1 file read

Licences
  cm-tfm.bin is Donald Knuth's Computer Modern metrics, unmodified, under his terms
  (LICENSE-Knuth-CM.txt).
  cm-text-outlines.bin is outline data derived from the AMS's Type 1 Computer Modern
  (BlueSky), under the SIL Open Font License 1.1 (OFL-AMSFonts.txt), as cm-outlines.bin.
