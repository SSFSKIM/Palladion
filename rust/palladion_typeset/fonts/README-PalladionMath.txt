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

Changes (the only ones; make_palladion_math.py makes them reproducibly). Each of
1-7, 11 and 12 restores a metric of Computer Modern, the fonts classic LaTeX sets mathematics
in, as TeX reads it: a value of its TFM files (read with tftopl) or a parameter of
its METAFONT sources.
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
  6. The characters classic LaTeX sets from cmr, cmmi and cmsy (digits,
     upright Greek and Latin, punctuation, relations, binary operators,
     arrows, delimiters, calligraphic letters, the radical, \# \$ \% \&
     and @: every position a math code of fontmath.ltx or plain.tex
     reaches) take, at each style size, the width and italic correction
     of the TFM TeX loads there: cmr10/cmmi10/cmsy10 for text and display,
     cmr7/cmmi7/cmsy7 for scripts, cmr5/cmmi5/cmsy5 for second-level
     scripts. The 7 and 5 pt fonts are wider in proportion than the 10 pt
     ones, while New Computer Modern scales its 10 pt glyph where it has no
     script variant and gives some variants the 10 pt advance.
       - 120 advances corrected (55 of script variants, 43 of second-level
         variants, 22 at 10 pt), each outline centred in its new advance;
       - 188 script variants added, two for each of 94 characters that had
         none: the 10 pt outline at script scale, centred in the TFM's
         advance (the metric is exact, the outline is not the 7 or 5 pt
         design), entered in the ssty alternates with the stretch
         constructions and top accent attachment of the base glyph. The 94:
         approxequal arrowboth arrowdblboth arrowdbldown arrowdblleft
         arrowdblright arrowdblup arrowdown arrowleft arrowright arrowup
         arrowupdn backslash bar braceleft braceright bracketleft
         bracketright bullet club dblverticalbar element emptyset equal
         equivalence existential greater greaterequal greatermuch
         heartsuitwhite intersection less lessequal lessmuch logicaland
         logicalnot logicalor musicflatsign musicsharpsign parenleft
         parenright periodcentered propersubset propersuperset radical
         reflexsubset reflexsuperset similar similar_equal spade suchthat
         uni2196 uni2197 uni2198 uni2199 uni21BC uni21BD uni21C0 uni21C1
         uni21D5 uni2240 uni224D uni227A uni227B uni228E uni2291 uni2292
         uni2293 uni2294 uni22A2 uni22A3 uni22A4 uni22A5 uni2308 uni2309
         uni230A uni230B uni2322 uni2323 uni25B3 uni25B9 uni25BD uni25C3
         uni25C7 uni25EF uni266E uni27E8 uni27E9 uni2A3F uni2AAF uni2AB0
         union universal weierstrass;
       - italic corrections set to CHARIC where they differed (the digit 7
         and most upright letters carried one that cmr does not have).
     Seven characters are another design than Computer Modern's
     (\emptyset, \Re, \Im, \bigtriangleup, \bigtriangledown, \amalg,
     \diamondsuit: their ink at 10 pt is 11-71% wider or narrower than
     cmsy's); they take the metrics all the same, the outline centred, so
     their neighbours sit where TeX puts them while the ink does not match.
     PalladionMath-metrics.tsv lists every glyph changed here, with its TFM
     position, old and new advance and italic correction (the italic
     letters of change 5 among them). PalladionMath-slots.tsv lists every
     other position of cmr, cmmi and cmsy with the reason it is not
     corrected (a text character, a math accent, a position whose math
     code points elsewhere, one of changes 2 and 3, or residue).
  7. The large operators of text size (\sum \prod \coprod \int \oint
     \bigcup \bigcap \biguplus \bigsqcup \bigwedge \bigvee \bigodot
     \bigoplus \bigotimes) take, in scripts, the width and italic
     correction of cmex7, which amsmath loads below 8 pt (scaled to 5 pt
     one level down) and which is wider in proportion than cmex10 (\sum
     1.2004 em of its size against 1.0556). 28 script variants are added,
     the 10 pt outline at script scale centred in cmex7's advance (CHARWD
     plus CHARIC: Typst takes an extended shape's advance to include its
     italic correction); PalladionMath-metrics.tsv lists them (family
     cmex). The metric is exact, the outline is not cmex7's design.
  8. The contours of five glyph-assembly parts are reversed: divides.ex,
     parallel.ex, parallel.tp, uni2980.ex and uni2980.tp (extenders and tops
     of the stretched |, \mid, \|, \parallel and the triple bar U+2980) wound
     the other way from the font's other 332 parts. Each glyph fills the
     same region as before; an assembly drawn as one path, its parts
     overlapping where they join, now fills the union of its parts under the
     non-zero rule instead of leaving the overlaps empty.
  9. 39 glyphs are added for commands that classic LaTeX sets as characters
     of their own where New Computer Modern has none of that design or
     metric, so that the library no longer draws them with another
     command's glyph. Each has the TeX character's width (CHARWD) as its
     advance and the ink box of its Type 1 outline (TeX Live 2026's
     msam10, msbm10, cmex10 and cmsy10, cmsy7, cmsy5, read with
     fontTools), drawn with the New Computer Modern glyph of the nearest
     design mapped onto that box:
       - 18 symbols, at private-use code points U+EB00-U+EB11: \nleqq
         \ngeqq \nleqslant \ngeqslant \nsubseteqq \nsupseteqq (msbm10's
         slashed negations, drawn from uni2266_slash and its kin),
         \varsubsetneq \varsupsetneq \varsubsetneqq \varsupsetneqq
         (uni228A.alt ...), \preccurlyeq \succcurlyeq (uni227C uni227D),
         \smallsmile (uni2323), \varpropto (proportional), \thicksim
         (similar), \thickapprox (approxequal), \varnothing (emptyset.alt)
         and \hslash (uni210F);
       - the negation slash of \not (cmsy10 '066, no width: TeX sets it
         before the relation it negates, its ink over that relation), at
         U+EB14 (negationslash, drawn from uni0338), with cmsy7's and
         cmsy5's at script sizes as its ssty alternates (negationslash.st
         and negationslash.sts, each the 7 pt or 5 pt character's box in
         its own em, since Typst draws a script glyph scaled down); its box
         spans the ink across but the TFM height and depth up and down
         (CHARHT 0.694445-0.694446, CHARDP 0.194443-0.194446), which TeX places by
         and which the ink overshoots by 0.02 em;
       - the sizes of / and \backslash that TeX chooses between (cmex10's
         \big to \Bigg: 1.2, 1.8, 2.4 and 3.0 em), each centred on the
         axis as TeX centres it; with the text-size glyph they replace the
         two delimiters' variant lists, as change 4 cuts the others';
       - the wide hats and tildes: cmex10's three of each, and the two of
         msbm10 that amsfonts.sty's \widehat and \widetilde take over a
         base wider than 2 em, the narrowest at U+EB12 and U+EB13 with the
         others as its size variants. TeX takes the widest of a chain that
         is no wider than the base and Typst the first variant whose
         measurement reaches its target, so each is measured at the last
         1/1000 em below the next one's TFM width (a width a sliver over a
         whole unit, as 1.000003 em, counting as that unit, as two digits of
         0.500002 em reach it in TeX), cmex10's widest at 2 em, and the last
         at its own.
     The accents' attachments are the centre of their width.
 10. The font is renamed, as the GUST Font License requests: family
     "Palladion Math", PostScript name "PalladionMath-Regular", file name
     PalladionMath-Regular.otf (name table records 1-6, 16, 17 and the CFF
     names; none of them names the original or its source, which the
     generator checks). The copyright notice (name record 0) and the
     trademark notice (record 7) are unchanged.
 11. The italic corrections of the math alphabets' glyphs are their TFM's
     CHARIC, as change 5 does for the math italic: \mathbf's letters,
     digits and capital Greek (cmbx10, cmbx7, cmbx5), \boldsymbol's bold
     math italic (cmmib10, cmmib7, cmmib5), \mathsf's (cmss10; Typst sets
     its letters at the sans-serif italic code points), \mathtt's (cmtt10)
     and \mathfrak's (eufm10, eufm7), at each size the font has a variant
     for. 324 glyphs change, for example bold a 22 -> 0, bold v 0 -> 16,
     sans B 57 -> 0 (1/1000 em); PalladionMath-metrics.tsv lists them.
     Their advances already are CHARWD, except \mathsf's capital Greek
     (sans bold glyphs, 7-12% wider than cmss10's), which keep theirs.
 12. The AMS symbols (\angle, \therefore, \nmid and every other symbol
     amsfonts.sty and amssymb.sty declare) take, as change 6 does for cmr,
     cmmi and cmsy, the width and italic correction of the TFM TeX loads at
     each style size: msam10/msbm10 for text and display, msam7/msbm7 for
     scripts, msam5/msbm5 for second-level scripts (\angle 778 -> 722 at
     10 pt, \therefore 516 -> 667, \nmid 388 -> 278; 1/1000 em).
       - 164 advances corrected (140 at 10 pt, 24 of existing script
         variants), each outline centred in its new advance, and one
         italic correction (\yen);
       - 394 script variants added, two for each of 197 characters that had
         none, made as change 6 makes them, after change 9's glyphs, so
         that every earlier glyph keeps its id.
     \yen, \checkmark, \circledR and \maltese, which amsfonts.sty sets in
     an \mbox at text size in every style, take their 10 pt metrics only.
     PalladionMath-metrics.tsv lists every change (families msam and msbm);
     PalladionMath-slots.tsv gives the reason for each position of msam10
     and msbm10 left as it is (among them \mathbb's letters, whose 7 and
     5 pt widths are msbm10's scaled, as the face's glyphs already are).
Every other glyph, metric and table is untouched.

This file is not the original New Computer Modern Math and must not be
presented as it. Its authors provide no support for this derived version.

The unmodified original is obtainable from CTAN
(https://ctan.org/pkg/newcomputermodern) and from the typst-assets crate
(https://crates.io/crates/typst-assets, version 0.15.1).
