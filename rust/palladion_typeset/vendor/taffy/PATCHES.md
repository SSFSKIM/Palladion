# Vendored taffy

`taffy` 0.16.1 from crates.io (git `d0ab9cf7`, `.cargo_vcs_info.json`), under the MIT licence
(`LICENSE`); `../../Cargo.toml` puts it in place of the registry crate with
`[patch.crates-io]`. The package's `Cargo.toml` and `README.md` are crates.io's, unchanged;
its examples are not vendored (the manifest's `[[example]]` entries are never built as a
dependency). 0.16.1 is the newest release and upstream's `main` still has the lines below.
Each change is marked `Palladion:` in the source.

- **`src/compute/flexbox.rs`, `resolve_flexible_lengths`: a line's gaps were subtracted
  twice when its flex factors sum below 1.** Step 4b of CSS's algorithm (css-flexbox-1,
  9.7) multiplies the line's initial free space by the sum of the unfrozen items' flex
  factors when that sum is under 1. `initial_free_space` is the container's inner main size
  less a `used_space` that already counts `total_main_axis_gap`, but the two lines

      (initial_free_space * sum_flex_grow - total_main_axis_gap)
      (initial_free_space * sum_flex_shrink - total_main_axis_gap)

  subtracted the gaps again. Both now read `initial_free_space * sum_flex_grow` (and
  `_shrink`). Example: a row 10 wide holding two items 2 wide with a gap of 2, the first
  growing by 0.5: CSS gives it 4; taffy gave it 2. A line whose factors sum to 1 or more, or
  whose gap is 0, is laid out as before.

  `distribute_remaining_free_space` (the same file, the justify-content step) counts the
  gaps once in its `used_space` and lets `compute_alignment_offset` add each gap to the
  offset, as CSS does; it is unchanged.
