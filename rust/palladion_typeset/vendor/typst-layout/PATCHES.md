# Vendored typst-layout

`typst-layout` 0.15.1 from crates.io (typst commit `9dfd3a08`, `.cargo_vcs_info.json`),
under the Apache License 2.0 (`LICENSE`; `NOTICE` is the typst repository's notice file
at that commit, none of whose entries names a file of this crate); `../../Cargo.toml` puts
it in place of the registry crate with `[patch.crates-io]`. The package's `Cargo.toml` is cargo's normalized
one, unchanged. Typst's math layout follows OpenType's MATH model; where classic TeX's
differs and Manim's output shows it (C1 FD13, K3.d), these patches make it TeX's. Each is
marked `Palladion:` in the source.

- **`src/math/scripts.rs`: script placement from each style's symbol font (The TeXbook,
  Appendix G, rule 18).** OpenType's MATH table holds one value per script constant, scaled
  with the font; TeX reads `sup1`/`sup2`/`sup3`, `sub1` and `sub2` from the symbol font of
  the nucleus's style (cmsy10 in display and text, cmsy7 in script, cmsy5 in scriptscript,
  each at its own size) and `sup_drop`/`sub_drop` (rule 18a) from the font of the scripts'
  style. The patch takes all seven from those fonts' `tftopl` values (`CMSY`): a
  superscript rises by `sup1` in display style, `sup3` when cramped and `sup2` otherwise
  (18c); a subscript alone by `sub1` (18b); a subscript beside a superscript by
  `max(v, sub2)` (18d), which the MATH table has no slot for. Palladion Math's
  `SuperscriptShiftUp`, `SubscriptShiftDown` and the two drops are cmsy10's values
  (`../../fonts/README-PalladionMath.txt`) and no longer read here. Then rule 18e replaces
  Typst's gap rule: if the scripts are closer than `SubSuperscriptGapMin` (4 rule
  thicknesses), the subscript alone moves down to close the gap, and if the superscript's
  bottom is then below `SuperscriptBottomMaxWithSubscript` (4/5 of the x-height), both
  move up by the difference. Typst moved the superscript first and split the rest.
- **`src/math/scripts.rs`: the italic correction and `\scriptspace` (rules 17 and 18;
  tex.web §752, §749, §756).** A character nucleus carries its italic correction δ into
  its width only when no subscript follows, and an operator whose scripts are not limits
  drops δ when a subscript is present; the subscript then starts at the character's width
  w and the superscript at w + δ. Typst's glyph advance is w + δ in every case and it
  placed a subscript by the MATH table's cut-in kerns (`MathKernInfo`) less δ, which set
  subscripts up to 0.18 em left of TeX's over the italic alphabet; the patch places the
  subscript at the base's width less δ and the superscript at the base's width, and
  applies no cut-in kerns to post-scripts, TeX having none. With a subscript the box
  counts the nucleus as w, so it ends at the end of the subscript even when that is short
  of w + δ, where Typst's box never ended before the base's full advance. δ itself is cmmi's and cmex10's
  CHARIC in Palladion Math (`../../fonts/README-PalladionMath.txt`). Every script box is
  followed by plain.tex's `\scriptspace`, 0.5 pt whatever the style, where Typst took the
  MATH table's `SpaceAfterScript` scaled with the nucleus.
- **`src/math/fraction.rs`: `\nulldelimiterspace` (rule 15e).** TeX flanks a fraction with
  its delimiters, a null delimiter being `\nulldelimiterspace` wide (plain.tex's 1.2 pt, a
  fixed length whatever the style); Typst padded each side by 0.1 em of the fraction's own
  size. A fraction with a rule now takes 0.12 em of the equation's text size on each side;
  `binom`, whose delimiters are drawn, keeps Typst's padding.
- **`src/math/mod.rs`, `src/math/run.rs`: the math unit in script styles (The TeXbook,
  ch. 18).** TeX's class spacing is in mu, 1/18 of the quad of the symbol font of the
  current size: cmsy7's quad is 1.170641 of its 7 pt and cmsy5's 1.472241 of its 5 pt
  (`tftopl`), so a thin space in a script is 1.37 pt where Typst's, 1/6 em of the script
  size, was 1.17 pt. `mu_scale` scales an item's `lspace` and `rspace` by the style's
  factor; the emitter's explicit math-unit spaces take the same factor
  (`../../src/texspace.rs`).
- **`src/math/fenced.rs`: `\left`/`\middle`/`\right` sizes (rule 19).** The delimiters
  cover at least `max(0.901 * 2δ, 2δ - 5pt)` (`\delimiterfactor`, `\delimitershortfall`,
  the latter a fixed length whatever the style); Typst's `lr` took `size` of 2δ. The
  emitter writes `lr` at its default size for `\left` and for amsmath's fenced
  environments alike, and a fixed `size` (the `\big` family) is unaffected.
- **`src/math/fragment/glyph.rs`: extensible delimiters in TeX's sizes (rule 19 through
  `var_delimiter`, tex.web §713).** A vertical delimiter that TeX builds from one of
  cmex10's extensible recipes is assembled to the first size that recipe makes which covers
  the requirement: its fixed pieces, then whole repeats of its extender (`tex_extensible`,
  with each recipe's heights from `tftopl cmex10.tfm`). Typst stretched the assembly to the
  target exactly. The discrete sizes below the recipe are the font's variant lists, which
  Palladion Math restricts to TeX's chain (`../../fonts/make_palladion_math.py`).

- **`src/math/fragment/glyph.rs`: a delimiter's small character at larger sizes first
  (tex.web §707–708).** In a script TeX tries the small character at the current size and
  then at each larger size up to text size before any large variant, so a parenthesis that
  cmr7's does not cover is cmr10's (1 em) rather than cmex's next size at the script's
  scale. Typst went from the script glyph straight to the variants. The text-size glyph is
  centred on the current style's axis.

- **`src/math/fragment/glyph.rs`, `src/lib.rs`: a glyph assembly is labelled.** When
  `assemble` builds a glyph from its parts, `GlyphFragment::into_frame` places the text item
  that holds the parts in a group labelled `ASSEMBLY_LABEL` (`palladion assembly`, exported
  from `src/lib.rs`; the space keeps it out of a label literal, so markup cannot label another
  group so), at the position the item had, so that the library draws the
  assembly as one mark. Layout and geometry are unchanged.

- **`src/math/fragment/glyph.rs`: the extender count of an assembly.** `assemble` stopped
  adding extender repeats when `target <= full || repeat >= MAX_REPEATS` (upstream
  line 701). Once the growable stretch covers the target, `ratio` is under 1 and `full`
  equals the target in exact arithmetic, but in floating point it can land an ulp short,
  and the loop then added repeats until rounding went its way (38 repeats of a part where
  10 suffice). The loop now also stops when `ratio < 1.0`. The assembly's extent is the
  same; it has fewer, less overlapped parts.

- **`src/math/run.rs`, `src/math/table.rs`: a skip below a row.** A row that holds
  `metadata(("pldn-rowskip", len))` stacks `len` lower than the rows after it: in a
  multiline equation its stacking depth grows by it (`row_skip`, `layout_multiline`), in a
  matrix or `cases` table its row's depth does. The library's emitter writes one for
  amsmath's `\\[len]` where amsmath adds `\noalign{\vskip len}`; Typst has no per-row
  gap. Without such an item layout is unchanged.

- **`src/math/cancel.rs`: a cancel's lines before its body.** `layout_cancel` pushed the
  line (and `xcancel`'s second) after the body's items; cancel.sty's `\cancel`, `\bcancel`
  and `\xcancel` set an `\ooalign` whose rows are the slashes, then the body, so TeX ships
  the lines out first. The lines now go into a frame of their own, prepended to the body's.
  They are drawn over the body, where Palladion's glyph order (`palladion.glyphs.structure`)
  keeps the library's order of items; the place and size of every line are unchanged.

These apply whatever math font is set; Palladion Math is the only one the library links.
