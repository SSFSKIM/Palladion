# Vendored typst-layout

`typst-layout` 0.15.1 from crates.io (typst commit `9dfd3a08`, `.cargo_vcs_info.json`),
under the Apache License 2.0 (`LICENSE`); `../../Cargo.toml` puts it in place of the
registry crate with `[patch.crates-io]`. The package's `Cargo.toml` is cargo's normalized
one, unchanged. Typst's math layout follows OpenType's MATH model; where classic TeX's
differs and Manim's output shows it (C1 FD13, K3.d), these patches make it TeX's. Each is
marked `Palladion:` in the source.

- **`src/math/scripts.rs`: a subscript beside a superscript (The TeXbook, Appendix G,
  rules 18d and 18e).** With a superscript on the same side, the subscript's shift is
  `max(v, sub2)`, `v` being the drop below a non-character nucleus (rule 18a) and `sub2`
  cmsy10's `\fontdimen17` (0.247217 em, read with `tftopl`), which OpenType's MATH table
  has no slot for; the font's `SubscriptShiftDown` is TeX's `sub1` (0.15 em,
  `../../fonts/README-PalladionMath.txt`) and still serves a subscript alone, with the
  bound from the subscript's height (rule 18b). Then rule 18e replaces Typst's gap rule: if
  the scripts are closer than `SubSuperscriptGapMin` (4 rule thicknesses), the subscript
  alone moves down to close the gap, and if the superscript's bottom is then below
  `SuperscriptBottomMaxWithSubscript` (4/5 of the x-height), both move up by the
  difference. Typst moved the superscript first and split the rest.
- **`src/math/fragment/glyph.rs`: extensible delimiters in TeX's sizes (rule 19 through
  `var_delimiter`, tex.web §713).** A vertical delimiter that TeX builds from one of
  cmex10's extensible recipes is assembled to the first size that recipe makes which covers
  the requirement: its fixed pieces, then whole repeats of its extender (`tex_extensible`,
  with each recipe's heights from `tftopl cmex10.tfm`). Typst stretched the assembly to the
  target exactly. The discrete sizes below the recipe are the font's variant lists, which
  Palladion Math restricts to TeX's chain (`../../fonts/make_palladion_math.py`).

These apply whatever math font is set; Palladion Math is the only one the library links.
