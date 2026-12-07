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

These apply whatever math font is set; Palladion Math is the only one the library links.
