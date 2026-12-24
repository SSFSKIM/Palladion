# ttf-parser, vendored

ttf-parser 0.25.1 from crates.io (MIT OR Apache-2.0; `LICENSE-MIT`, `LICENSE-APACHE`), without its tests,
examples and their dependencies, and with a lint newer than it turned off.

One change, in `src/tables/gpos.rs`: a `PairSet` keeps its table from the beginning. A pair's kerning in a
variable font names a device table by its offset from there, and 0.25.1 (and the main branch on 2026-12-24)
counted it from the first record, so it was not found and the pair had the kerning of the font's default
weight at every weight: "To" in Outfit Bold stood 0.035 em too close. `tests/own_fonts.rs` holds the
positions HarfBuzz gives.
