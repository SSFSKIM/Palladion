# Vendored taffy

`taffy` 0.16.1 from crates.io (git `d0ab9cf7`, `.cargo_vcs_info.json`), under the MIT licence
(`LICENSE`); `../../Cargo.toml` puts it in place of the registry crate with
`[patch.crates-io]`. The package's `Cargo.toml` and `README.md` are crates.io's, unchanged;
its examples are not vendored (the manifest's `[[example]]` entries are never built as a
dependency). 0.16.1 is the newest release, and upstream's `main` still has both changed lines (as of
`6d53ad8f`, 2026-12-08).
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
  growing by 0.5: CSS gives it 4; taffy gave it 2. Shrinking, two 6-wide items in that row,
  the first shrinking by 0.5 and the second not: CSS gives the first 4; taffy gave it 2. A
  line whose factors sum to 1 or more, or whose gap is 0, is laid out as before. Upstream:
  https://github.com/DioxusLabs/taffy/issues/1460.

  `distribute_remaining_free_space` (the same file, the justify-content step) counts the
  gaps once in its `used_space` and lets `compute_alignment_offset` add each gap to the
  offset, as CSS does; it is unchanged.

- **`src/compute/flexbox.rs`, `compute_flexbox_layout`: a size handed down by the parent
  was not floored at the container's padding and border.** The line

      known_dimensions.or(min_max_definite_size.or(clamped_style_size).maybe_max(padding_border_sum))

  floors only the size the container's own style gives; a size its parent hands down (a
  stretched cross size, a resolved flex size) passed through, so a flex container stretched
  to less than its padding got a border box smaller than its padding. CSS floors the content
  box at zero, so the border box is at least the padding and border, and taffy's block
  (`compute_block_layout`) and grid (`compute_grid_layout`) code already floors the
  parent's size. It now reads
  `known_dimensions.or(min_max_definite_size.or(clamped_style_size)).maybe_max(padding_border_sum)`.
  Example: a flex row 1 tall with padding 0.5 (content box 0) stretches its item, a column
  flex with padding 0.1, to 0: CSS gives the item 0.2; taffy gave it 0, with or without
  children.
  Upstream: https://github.com/DioxusLabs/taffy/issues/1461.
