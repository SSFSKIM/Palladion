# Vendored taffy

`taffy` 0.16.1 from crates.io (git `d0ab9cf7`, `.cargo_vcs_info.json`), under the MIT licence
(`LICENSE`); `../../Cargo.toml` puts it in place of the registry crate with
`[patch.crates-io]`. The package's `Cargo.toml` and `README.md` are crates.io's, unchanged;
its examples are not vendored (the manifest's `[[example]]` entries are never built as a
dependency). 0.16.1 is the newest release, and upstream's `main` still has the first two
changed lines (as of `6d53ad8f`, 2026-12-08).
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

- **`src/compute/flexbox.rs`, `compute_preliminary`: a single-line column whose width was
  not known found its stretched items' base sizes before it settled that width.** When no
  width is handed down (a column sized by its content, clamped by `max-width`; a grid item
  that is not stretched; an absolute box), taffy measured each stretched item's flex base
  size with its width set to the container's available width (`determine_flex_base_size`),
  took the container's width from the items' hypothetical widths afterwards, and stretched
  the items to it without finding their main size again. An item whose height depends on its
  width (a text) then got a height from one width and a final width that differs, and the
  column's height followed the first. CSS lays a box out at a width already settled (an auto
  width is its fit-content or stretch-fit width, css-sizing-3 §3), so a stretched item's
  cross size is definite before its base size is found (css-flexbox-1 §9.8, rule 1; §9.9.2
  gives a single-line column's intrinsic widths as its items' largest contributions). Now,
  after `determine_available_space`, such a container (`is_column && !is_wrap`, no known
  width) finds its width first, in the new `determine_column_cross_size`: each item's outer
  width contribution, measured as `determine_hypothetical_cross_size` measures it at the
  available width but with only the main size the item's style states, clamped by its min
  and max main size and floored at its padding and border (its flexed size is not yet
  known); the largest, clamped by the container's min and max width as
  `determine_container_cross_size` clamps. The largest of the items' fit-content widths is
  the container's fit-content width. The layout then runs again with that width as a known,
  definite width, as if the parent had handed it down; a request for the width alone returns
  it, as `compute_flexbox_layout` already does for a known width. Everything the width bears
  on follows the stated-width path: stretched items' base sizes, the available width of
  items that are not stretched, and percentages of the width in items' sizes, padding and
  margins. An item whose width follows from its flexed height (an aspect ratio, a wrapping
  column inside) contributes the width it has before it is flexed, and can then overflow the
  column. Example: a column with `max-width: 9em` holding one stretched text that breaks
  into three lines at 9 em: CSS gives the column 9 em and the text box its three lines'
  height; taffy gave the box its one unwrapped line's height and set the text at 9 em inside
  it. Likewise a column in a 2-em grid track that does not stretch it (`justify-items:
  start`): it is as wide as its widest word, and its text is now broken at that width, not
  at 2 em. Except for the two corrections that follow, a row, a column with a known width,
  and a wrapping column (whose stretch after the base sizes is CSS's own rule) are laid out
  as before. Two neighbouring defects that the settled width exposes are corrected with it,
  in every flex container (the floor in every column). `determine_flex_base_size` and
  `determine_container_main_size` measured an item whose cross size is a sizing keyword
  (`min-content`, `max-content`, `fit-content`) as a stretched item, at the container's
  cross size, while its final cross size follows the keyword; they now measure it under the
  keyword's constraint, as `determine_hypothetical_cross_size` does, clamped by its min and
  max cross size as its final cross size is, and do not stretch it. And in a column (whose
  cross axis is the width, which the measurements pass as the basis of percentage padding) a
  stretched item's border box, in those two measurements and in `determine_used_cross_size`,
  is floored at its padding and border, as CSS floors the content box at zero, so a
  percentage padding resolved against the settled width no longer leaves a negative content
  box. Examples: a text with `width: max-content` in a `max-width: 9em` column had its
  height measured at 9 em and was set on one line; a column 10 em wide by its `min-width`
  handed its stretched text with `padding: 0 60%` a 10-em box holding 12 em of padding. A
  row's stretched item is not floored: its measurement has no width to resolve a percentage
  padding against, so a floor there would measure the item at a height whose padding it does
  not subtract.

- **`src/compute/flexbox.rs`, `collect_flex_lines`, `collect_balanced_flex_lines` and
  `determine_container_main_size`: a multi-line column under a min-content height broke a
  line before every item.** This is Chromium compatibility, not a reading of the
  specification. css-flexbox-1 §9.9.1 gives a multi-line container's min-content main size
  as the largest of its items' min-content contributions, clamped by their min and max
  sizes. taffy approximated that by collecting a line before every item, which is a line
  break no rule of §9.3 asks for, and its unclamped flex bases. Chromium lays an unbounded
  wrapping column out on the lines it has under an indefinite height, whatever intrinsic
  height it is measured under. taffy hands a min-content height to a column
  wherever it measures one intrinsically: a grid's auto track, an item's automatic minimum
  height (css-flexbox-1 §4.5), a block's width probe, and `height: min-content`. The column
  then came out as wide as one line per item and as tall as one item, while its own layout
  had one line. Three changes, each only for a column with no definite height measured under
  a min-content height:
  1. A column with no stated height and no max-height collects its lines as under an
     indefinite height, as it already did under a definite available one: one line, or with
     `flex-wrap: balance` the balanced lines its `flex-line-count` asks for (two lines for a
     count of 2, as in Chromium).
  2. A column whose style states a height (`stated_main_size`, a new field of
     `AlgoConstants`, clamped by its min and max height) wraps against that height. A
     content-size measurement, such as a parent's automatic-minimum probe, leaves the stated
     height out of the known dimensions, so without this the column looked unbounded; the
     height is used to collect lines only and is not returned as the measurement.
  3. The container's main size is its longest line of the items' outer hypothetical main
     sizes (their flex bases clamped by their min and max heights, with margins), where
     taffy summed the flex bases; a row keeps taffy's sum.

  Examples, each as Chromium lays it out: a grid with one auto track holding a column that
  holds a wrapping column of two 3 × 4 items is 3 wide, not 6; a wrapping column with
  `flex-basis: 0; flex-grow: 1` in a 6-em column, holding three 3 × 4 items, keeps its one
  line 12 tall (its automatic minimum height) and overflows, where taffy gave it 6 and three
  lines; a grid item with `width: max-content; height: min-content` holding a column that
  holds that wrapping column is 3 × 8, not 6 × 4; a wrapping column with `height: 6em` in a
  3 × 3 column shrinks to 4 with two lines; a wrapping column grown from basis 0 holding two
  items with `flex-basis: 8em; max-height: 4em` is 8 tall, not 16.

  Known differences from Chromium that this change introduced. Each is in a shape only the C
  interface can state (the daemon's layout stage writes no `aspect-ratio`, keyword basis or
  `flex-wrap: balance`), and each is logged on the repository's tech-debt issue:
  - A wrapping item with `width: 8em; aspect-ratio: 1` and two 5-em-tall children, in a
    2-em-tall column, shrinks to 5 em, where Chromium keeps it 8. Its measurement returns
    the longest line, so the transferred size acts as a cap rather than a floor
    (css-flexbox-1 §4.5).
  - A wrapping item with `height: 6em; flex-basis: min-content` and two 4-em-tall children,
    in an auto-height column, is measured at 4 em as in Chromium, but is laid out on one
    line, so its children shrink to 2 em each and stack.
  - With the `flexbox_balance` feature, a two-line balanced column whose middle item has a
    negative margin is measured shorter than in Chromium (5 em against 6). The feature is
    not enabled in this build.

- **`src/compute/block.rs`, `determine_content_based_container_width`: a block with no width
  measured its children's widths under a min-content height.** A block's height in flow is
  indefinite, which taffy writes `MaxContent` and which `compute_block_layout` passes when
  it lays the children out; the width probe passed `MinContent`, so a child whose width
  depends on its available height was measured otherwise than it is laid out, and the
  block's width disagreed with its own layout. The probe now passes `MaxContent`. Its first
  case, a wrapping column that broke a line per item under the probe, is also covered by the
  line rule above; over generated trees it still changes one in 140,000 beyond that rule (a
  row whose text item was set narrower under the min-content height). Example: a block with
  no width holding a single-line column that holds an auto-height wrapping column of two 3 ×
  4 items: CSS gives all three 3 wide; taffy with the column patch gave 6.
- **`src/compute/flexbox.rs`, `determine_container_main_size`, `intrinsic_main_size`,
  `compute_preliminary` and `collect_flex_lines`: a row with no width that nothing stretches
  took its items' flex bases as its width.** Such a row (an item of a column aligned other
  than `stretch`, a grid item justified other than `stretch`, an absolute box) is laid out
  under a definite available width, and its width is fit-content (css-sizing-3 §2.1): its
  max-content width if that fits the available width, else its min-content width floored by
  the available width. taffy summed its items' flex bases (floored by their min widths), and
  with several lines took the larger of that and the inner available width. Five changes:
  1. The row measures both widths with taffy's own intrinsic algorithm (css-flexbox-1
     §9.9.1, factored out as `intrinsic_main_size`): each item's max-content contribution,
     then its flex base size plus its own flex fraction times its flex factor, without
     §9.9.1.1's shared line fraction (as Chromium does), all items on one line. The
     contributions are clamped as Chromium clamps them, which is Chromium compatibility
     rather than a reading of the specification (§9.9.3 defines a contribution by the item's
     min and max sizes, and §9.9.1.3 applies the flex-base clamps to a wrapping container's
     min-content size too, where Chromium does not). When an item's used flex basis is a
     stated length and the item cannot flex toward its contribution, Chromium substitutes its
     hypothetical main size: an item that cannot grow contributes at most its base, one that
     cannot shrink at least its base, each clamped by its min and max widths with the
     automatic minimum (`flex-basis: content`, a percentage of the row's indefinite width, or
     a base transferred through an aspect ratio, does not clamp). And Chromium takes a
     wrapping row's min-content width as its largest item's contribution unclamped by its
     base, and its max-content width is at least that. The next entry says where else these
     clamps apply.
  2. A wrapping row whose width was just determined (this way, or under a max-content or
     min-content constraint) collected its lines against the available width, with its items
     measured before it had a width. It is now laid out again at that width, as if its parent
     had handed it down (as a single-line column already is, above), so its lines are
     collected against its own inner width (css-flexbox-1 §9.3), its items' percentages
     resolve against it, and the height it reports is the one its parent's layout of it
     produces. The restart is skipped when it would change nothing: no item's style resolves
     a percentage, a calc or a sizing keyword (`stretch`, `fit-content`, the content
     keywords) against the row's width, and its lines collected at that width break as the
     lines it has.
  3. A row exactly as wide as one of its lines keeps it on one line. Its width was computed
     as the line plus its content-box inset; laid out at that border-box width, taffy took the
     inner width as the width minus the inset, which rounding can leave short of the line (a
     line of 0.1 and 0.2 behind 1 em of padding wrapped). `collect_flex_lines` now compares a
     row's line plus its inset with its known border-box width, the same sum, and a wrapping
     row's intrinsic sizes add up a line item by item as `collect_flex_lines` does.
  4. `collect_flex_lines` clamped a row's definite inner width by its min width, a border-box
     size, when it had a max width; a definite main size is already clamped, and is not again.
  5. Columns are unchanged: a column's automatic height is its max-content height.

  Examples, each as Chromium lays it out, in a column with `align-items: center`: in a 3-em
  column, a row holding an empty item with `flex-basis: 4em` is 0 wide, not 4; a row holding
  a fixed 0.5-em item, a basis-0 grower 1.5 em wide and a basis-4 item 1 em wide has
  contributions 0.5, 1.5 and 1, so it is 3 wide, not 4.5, and its items then flex to 0.5, 0
  and 2.5; a row holding a `width: 3em; flex-basis: 1em` item and a 0.5-em item is 1.5 wide.
  In a 6-em column, a wrapping row of two empty basis-4 items is 0 wide, not 6 (two lines
  either way); a wrapping row with `min-width: 4em; max-width: 8em; padding: 0 1em` puts two
  1.5-em-basis items on two lines, where taffy kept one line of 1-em items.
- **`src/compute/flexbox.rs`, `intrinsic_main_size`: a row's max-content width clamped an item's
  contribution by the larger of its flex base size and its width.** taffy took the larger of
  the flex base size and the item's preferred width as the clamp for a row's item, which its
  comment says matched Chrome and Firefox as of 9 March 2023 (the gentest
  `padding_border_overrides_size_flex_basis_0`), and it clamped a measured or preferred
  contribution by the item's min and max sizes only, so the base clamped it only when the
  clamps crossed. Current Chromium clamps as the entry above describes. That rule, which the
  fit-content width took first, now applies to every row's max-content width and to a
  single-line row's min-content width, so a row's `width: max-content` is its fit-content
  width whenever that max-content width fits; it is Chromium compatibility, as above. A
  wrapping row's max-content width puts all its items on one line, as Chromium measures it,
  then takes its max width: taffy measured the lines it had collected against that max width.
  Its floor is its largest item's unclamped min-content contribution alone; taffy floored it
  by each item's clamped contribution. A wrapping row's own min-content width (taffy's
  `MinContent` arm for a wrapping container, as for `width: min-content`) is unchanged: its
  longest collected line, each item's flex basis floored by its minimum width, plus margins and
  floored by padding and border, where Chromium takes its largest min-content contribution.
  That arm is not the unclamped min-content floor above, which bounds the max-content and
  fit-content widths only. Columns are unchanged.

  Known differences from Chromium that this change introduced. Each is in a shape only the C
  interface can state: the daemon's layout stage writes no `aspect-ratio`, `min-*`/`max-*`,
  inset or keyword width. Each is logged on the repository's tech-debt issue:
  - An item whose width comes through its aspect ratio from a height that `max-height` clamps
    contributes the width of the unclamped height (`height: 2em; max-height: 1em;
    aspect-ratio: 2; flex-basis: content` makes a max-content row 4 wide, not 2).
  - Substituting the hypothetical main size applies the cross-axis limits transferred through
    the ratio as width limits (`width: 4em; max-height: .5em; aspect-ratio: 2; flex-basis:
    1.5em; min-width: 0` gives a max-content row 1, not 1.5).
  - The stretched aspect-ratio contribution ignores a row height that insets resolve (an
    absolute row with `top` and `bottom`), and transfers a stretched height not yet floored by
    the item's padding and border.
  - A column item whose cross size its aspect ratio filled in from its main size is taken as
    having a definite cross size for its automatic minimum (`width: min-content; height: 1em;
    aspect-ratio: .5; flex-basis: .5em` in a 0.25-em column ends 1 high, not 0.5). Rows,
  each `display: flex; width: max-content`, as
  Chromium lays them out, against this taffy before the change: A, one item with
  `flex-basis: 1em; width: 1.5em` is 1 wide, not 1.5; B, one empty item with `flex-basis:
  1em; flex-grow: 1; flex-shrink: 0` is 1 wide, not 0; C, a 0.5-em item, that 1/1.5 item and
  a 3-em item with 0.5-em gaps is 5.5 wide, not 6; D, the same row wrapping, the 1/1.5 item
  alone is 1.5 wide (the floor) with the item at 1, and beside a 3-em item 4 wide, not 4.5.
- **`src/compute/flexbox.rs`, `determine_flex_base_size`: an item's automatic minimum size left
  out its aspect ratio.** taffy measured an item's min-content size with the item's known cross
  size, which a box's content ignores, so an empty item with `height: 1em; aspect-ratio: 2` had
  an automatic minimum width of 0 and shrank, or kept a smaller flex basis, below 2. Chromium
  takes the larger of the content's min-content size and the size the aspect ratio transfers
  from a definite cross size, so the item is at least 2 wide; the automatic minimum now does the
  same, in both axes. The cross size is a stated one or a stretch in a definite line, not one
  the ratio itself transferred from the main size, and the minimum bounds the item's
  hypothetical and final main sizes only: an intrinsic contribution keeps the content's minimum,
  as Chromium's does. In `intrinsic_main_size`, a row's item stretched to the height the row's
  style states, which its aspect ratio turns into a width, contributes that width floored by its
  min-content width, under either constraint, as Chromium measures it; taffy measured its
  content's max-content width (which the base's clamp capped while it took such an item's flex
  basis as definite). Examples, as Chromium lays them out: in a 1-em row, that item beside an
  unshrinkable 1-em item is 2 wide, not 0; with `flex-basis: 1em` in a `width: max-content` row,
  the item and the row are 2 wide, not 1.
