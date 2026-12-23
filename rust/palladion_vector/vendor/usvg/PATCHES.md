# usvg 0.51.0, vendored

From crates.io (https://github.com/linebender/resvg, Apache-2.0 or MIT, licences beside this file). Left out: the
binary and its entries in `Cargo.toml`. The published source is one commit and the patch the next ones, so
`git log -- rust/palladion_vector/vendor/usvg` shows it alone; an upgrade replays it.

`usvg` turns a file into a tree with everything resolved, which is what a renderer wants. An editable import
wants what the author wrote: which element a node came from, and one definition for all its users.

## 1. Definitions as written (`src/parser/defs.rs`, new)

`Tree::definitions()` holds each gradient, pattern, clip, mask and filter once, read before the bounding box is
multiplied in, stops are merged or moved, or a gradient of one stop becomes its color. `Fill` and `Stroke`
say which one they use, with what opacity, place and box (`server()`); `ClipPath`, `Mask` and `Filter` by
`definition()`. The tree itself is as before. A definition with a length that is a share of the viewport is held
once for each viewport it is used in, since it isn't the same length there.

## 2. Elements

`Group`, `Path` and `Text` carry the index of their XML element, copies made by `use` included. A named
`switch` or inner `svg` stays a group, and a path with markers and its markers are one group, so that a name
in the source is one node.

## 3. Notes instead of a log

What the parser logged as a warning, and elements it dropped in silence, are in `Tree::notes()` with their
element. What is left of the log concerns files outside the document, which the import never reads, and
fonts, which it reports itself. For the same account an embedded SVG picture keeps its text
(`Tree::source()`), and `passes_conditions` says what the parser does with `systemLanguage`, `requiredFeatures` and
`requiredExtensions`.

## 4. Bounds

Definitions that each use the next one twice double the work at every step. Conversion stops at a depth of
1,024 through definitions and at a million elements converted (the largest of 880 illustrations takes 12,636),
and the file is refused. The walks that list a tree's definitions enter a shared one once. `tspan`s nest to
a limit, an svgz unpacks to 256 MB at most, and a path with a number above 1e12 isn't drawn, since arcs and
lengths are worked out to a fixed error (and text on a path under a scale above 1e6 as at 1e6). A box that times a fraction leaves the range of numbers is no panic.

## 5. The same bits on every host

Rotations, skews, arcs and the angle of text along a path use `libm`, not the platform's `sin`, `cos`, `tan`,
`atan2` and `pow`, whose last bits differ between macOS and Linux. So `transform` attributes are read by
`parse_transform` (`src/tree/geom.rs`) in place of `svgtypes::Transform`, and path data by `src/parser/path_data.rs`
(new) in place of `svgtypes::SimplifyingPathParser`, whose arcs are `kurbo`'s. Its test compares the two on random
data; cargo runs it only with the crate as a workspace of its own.

## 6. An id on two elements means the first

`use` took the first and `url()` the last. Browsers take the first for both.

## 7. Another font for what a font lacks, and for no more (`shape_text`)

One character a font lacks had the whole text set in the next font where that one has all of it: bold sans with a
"≤" came out in the monospace the sign is taken from. Now each stretch the font lacks is shaped by itself in the next
font, as browsers do. A character that shaping puts together from parts counts as lacking where another font has it
whole ("≠", for an equals sign with a loose stroke), and a character no font has doesn't stop the search for the
others. The stretch keeps the direction and the neighbours it has in the whole text, so a bracket in Hebrew turns
round and an Arabic letter joins.

Spans of a text in different fonts are put together by the same pieces (`overwrite`). It went by the length of a
letter in bytes where it needed its number of glyphs, which lost the letters after "ị" typed as "i" and a mark, or
stopped the program. A text is shaped once for all spans that differ in paint alone.

## 8. What the file hides, when asked (`Options::keep_hidden`)

An element with `display: none` was dropped. With the option it is converted as any other and stands in a group that says
so (`Group::is_hidden`), which no bounding box around it counts, and a pattern of nothing else is none, as before. `Tree::concealed` names the elements that set
`visibility` to hide themselves; what inherits it was marked already. The option is off by default, for embedded pictures always, and the tree is
then as before.

## Checked

resvg's own suite, drawn from the patched tree on palladion-cpu, 2026-12-23: 1,819 of 1,829 tests pass. Of the other
10, 8 turn text or markers and differ by at most 7 pixels each, from part 5: with tiny-skia's rotation all
passed. Two are part 7's: in one a Devanagari word gets the joined form its font has, which resvg left apart, and in
one the spaces of an Arabic text stay in the text's own font. The import's own check: the document written back as SVG and drawn by the unpatched resvg
equals the original in 878 of 880 illustrations (the other two repeat ids, part 6) and in 1,814 of the suite's
1,817 readable files (the other three have an edge on a pixel boundary, and are equal at another size).
Not reported upstream.
