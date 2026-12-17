Computer Modern's outlines (cm-outlines.bin)

The library lays every glyph out with its face's metrics (Palladion Math, Palladion Text)
and, in LaTeX content (Tex and MathTex; Text keeps its face's outlines, as Manim's Pango
does), draws a glyph that LaTeX sets as a Computer Modern character with that character's
own outline. The outline is taken from the Type 1 fonts TeX Live 2026 ships, the BlueSky
Computer Modern of amsfonts with its AMS symbol and Euler fonts. Those are the fonts
Manim's latex and dvisvgm draw with, so a glyph's contours (their order, starts, directions
and points) are the ones Manim reads from its SVG.

Files
  cm_glyphs.py         pairs each glyph the library draws with the character LaTeX sets for
                       the same input: probes typeset by latex (Manim's preamble, dvitype)
                       and by the library, matched by place
  cm-glyphs.tsv        its output: face, glyph id, TFM font, octal position, a probe
  make_cm_outlines.py  writes cm-outlines.bin from cm-glyphs.tsv and the Type 1 fonts
                       (FreeType's unscaled decomposition, which dvisvgm traces), with each
                       character placed in its glyph as LaTeX places it (the script's
                       docstring); --check compares every outline with dvisvgm's
  cm-fonts.tsv         the Type 1 fonts read, with their sha256
  cm-outlines.bin      the table: outlines in font units, the glyphs drawn with them and
                       their offsets, TeX's extensible recipes (read by src/cm.rs)
  OFL-AMSFonts.txt     the fonts' licence, the SIL Open Font License 1.1, and the AMS's
                       copyright and Reserved Font Names

Licence: the table is outline data derived from the AMS's fonts under the SIL Open Font
License 1.1 (OFL-AMSFonts.txt). It is no font, and no Reserved Font Name is used.

Not covered: characters LaTeX takes from other fonts (TS1's text symbols, which TeX Live
draws with cm-super) keep the face's outline; glyphs that differ from LaTeX's in kind or
count are issue #467.

Fit: the layout keeps the face's metrics, so a character that does not fit its glyph keeps
the face's outline (make_cm_outlines.py's docstring). That covers three kinds:
- a character whose ink overhangs the glyph's box by more than 0.05 em, which is some AMS
  symbols, such as \therefore and \diagup, that are wider in TeX than in the face;
- a radical size TeX lacks (the face's 1.4 em sign);
- \mathbb's and \mathcal's slots beyond A-Z, where LaTeX sets unrelated symbols.
They take LaTeX's character once the layout takes its TeX metrics (#467).
