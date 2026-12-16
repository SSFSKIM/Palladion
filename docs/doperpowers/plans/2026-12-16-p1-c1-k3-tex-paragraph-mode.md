# K3 2b: `Tex` set in LaTeX's paragraph mode (design note, not built)

Status: design for review. Nothing here is built. It follows 2a (branch `c1/k3-paragraph`),
which put TeX's paragraph builder in the library for `\parbox` and `minipage` and made the
SDK keep a brace group opened in text whole. Binding parts are marked **binding**; the
rest is advisory and gives way to evidence.

## Why

The SDK sends a `Tex` to the library as mathematics: each run of text becomes a
`\text{…}` and the author's `$…$` become bare mathematics around it
(`python/palladion/tex/source.py`). LaTeX sets the same string as a paragraph of text with
mathematics in it, in Manim's `center` environment, in lines 345pt wide. Four observed
defects come from that difference and from nothing else:

- a lone relation or operator between text runs takes TeX's thick or medium spaces on
  both sides, because it sits in one math list with the runs (`Tex("2. exchange rows
  $\Rightarrow$ sign flips")`: about 12px on each side in KMT and determinants S02; LaTeX
  puts none);
- a math list starting with a relation gets a space before it (KMT S02 (b));
- mathematics in a `Tex` is display style (`$\frac12$` is set as `\dfrac12`), where LaTeX's
  inline mathematics is text style;
- a long `Tex` never wraps; LaTeX breaks it at 345pt and centres each line, and stacks
  lines at `\baselineskip` (KMT S02 (c): two-line spacing about 30% too large came from
  `\\` rows set as an `align*`-like stack).

Measured before 2b (this branch's library and SDK, 300 owner `Tex` strings drawn with seed 7
from the reference set, against real LaTeX under the pinned Manim's template):

| | value |
|---|---|
| strings that typeset | 268 of 300 (the rest: `\ce` and other unknown commands) |
| one-line strings: our width minus LaTeX's | median −0.001pt, p95 +5.54pt, max +25.5pt |
| one-line strings: relative width | median 0.0%, p95 +5.9%, max +13.2% |
| strings LaTeX wraps to two lines | 8 of 268; we set every one on one line |
| height, depth (ours minus LaTeX's) | median −0.11pt, −0.83pt (ink against TFM boxes) |

The p95 and the maximum are the lone-relation spaces (2 × 2.78pt for one `$=$`). The
space-factor defects in the same sweep (the space after "2." and after a colon, 5–6px
narrow) are fixed in 2a for every text run, `Tex` and `MathTex` alike, and are not part
of 2b.

## What changes

### The IR: `Equation`, schema 33 (**binding**: a schema change takes a version)

`Equation` (`cpp/ir/schema/package.fbs`) gains two fields:

- `mode: EquationMode` — `Math` (0: a `MathTex` body, display style, `align*` rows: what
  every equation is today) or `Text` (1: a `Tex`, a LaTeX paragraph);
- `environment: string` — the class's environment as Manim writes it (`center`, `""` for
  `tex_environment=None`, `minipage}{14.5cm`, `flushleft`, `align*`).

A `Text` equation's `source` is the author's string as Manim compiles it (the parts joined,
no `\text{}` rewriting). Schema version 32 → 33 in `cpp/ir/schema/version.toml`, with its
fingerprint; a package of 32 is rebuilt, never read as 33.

### The request: `PLD_TS_TEX`, ABI 6 → 7 (**binding**: old and new refuse each other loudly)

A new request kind `PLD_TS_TEX` (4) carries a text-mode LaTeX body; `PldTsRequest` gains
`environment: PldTsStr` and `seams: (const uint32_t*, size_t)` (the part boundaries, byte
offsets in `source`), appended at its end. `PLD_TS_ABI_VERSION` becomes 7. The daemon
already compares the header's version with the linked library's at start; an ABI-6
library answers kind 4 with `PLD_TS_ERR_INVALID` naming the kind, and an ABI-7 library
accepts every ABI-6 request unchanged. `PLD_TS_MATH` is untouched: `MathTex` keeps its
path, its `align*` and its bytes.

### Mode selection by environment (**binding**: each class keeps its environment)

| class | environment | the library sets it as |
|---|---|---|
| `MathTex`, `SingleStringMathTex` | `align*` (default), any math environment | `PLD_TS_MATH`, as today |
| `Tex`, `BulletedList`, `Title` | `center` (default) | a paragraph at `\hsize` 345pt, `\leftskip` and `\rightskip` 0pt plus 1fil, `\parfillskip` 0pt (LaTeX's `center`) |
| `Tex` | `None` | a paragraph at 345pt as `standalone`'s `preview` sets one (indent and skips measured, not assumed) |
| `Tex` | `minipage}{w`, `flushleft`, `flushright` | that environment's paragraph |
| `Tex` | any other | refused by name until measured |

The paragraph is 2a's builder (`src/paragraph.rs`) at the top level: pieces are the runs of
text between breakable spaces and each `$…$` (text style, its own math list, so a lone
relation gets no space, as in TeX's `mlist_to_hlist` with no neighbours); `\\` and blank
lines break as LaTeX's `center` makes them (`\@centercr`). The box returned is the
paragraph's: width the longest line's natural width as dvisvgm crops it (the preview box),
first baseline the reference line.

### Part spans and glyph keys stay the author's bytes (**binding**)

With the source the author's own string, `Source.to_source` is the identity for a `Tex`:
part spans, `select_tex`, `tex_to_color_map` and `substrings_to_isolate` keys address author
bytes directly, and a glyph's key (its source range, ordinal) is the same range Manim's
string holds. Determinism per string is the library's: the same bytes, environment and
seams give the same items in the same order on both hosts. A part seam inside a word ends
its ligature and kerning, as Manim's `\special` group marker does in TeX (the reason the
request carries `seams`).

### Cache keys (**binding**: versioned)

The typeset cache key (`cpp/daemon/core/src/measure.cpp`, `TypesetCache::key`) takes a
new domain string for kind 4 (`palladion.typeset-cache/tex/1`) and hashes `environment`
and `seams` after `source`; kinds 1–3 keep their keys. The engine build id is already in
every key, and the schema version in every package hash.

### Text metrics (advisory, measured first)

2a sets text pieces at the rendering font's widths (Latin Modern, 1/1000 em) and inks.
Two of the owner's 53 paragraph boxes break differently from LaTeX because a line's
badness is 1 here and 0 there (a few hundredths of a point over a line), and a glyph's ink
overshoot (the apex of an A, 0.22pt) bounds a line where cmr's TFM height does. With 2b
every `Tex` goes through the builder, so the piece widths and heights should be cmr's TFM
metrics (`cmr10`, `cmbx10`, `cmti10`, `cmbxti10`; ligatures and kerns from their tables),
measured against the same fixture before they are adopted; mathematics keeps Typst's.

## Proving the gap closes (**binding**: the measure, not its thresholds)

1. LaTeX's boxes: a fixed sample of the owner's `Tex` strings (the 300 above, the seed and
   list committed beside `corpus/paragraph_lines.jsonl`) set by real LaTeX under the
   pinned template, read from `\showbox` (2a's `corpus/paragraph_lines.py` generalized):
   box size, lines, words per line, baselines.
2. dvisvgm's SVGs: for the same strings where the reference set holds Manim's SVG, each
   glyph's position from the SVG against ours, scaled by Manim's own factor.
3. The before/after table above, recomputed: wrap points equal but named exceptions,
   baseline gaps within 0.3pt (fraction lines as in 2a's test), width p95 within 0.1pt,
   the lone-relation and display-style rows gone.
4. The same run on mac and linux gives identical items (the library's determinism test,
   `pld-typeset-corpus canon`, over the sample).

## Goldens and tests expected to move

Every pinned value of a `Tex` (never of a `MathTex`):

- `python/palladion/tex/tests/test_tex_classes.py` — the `node.source == r"\text{…}"`
  assertions (sources become the author's string), the `BulletedList` and `Title` boxes;
- `python/palladion/tex/tests/test_library.py` — `Tex(r"$\pi", "x$")`, `Tex(r"$\pi$", "$x$")`
  part sources;
- `python/palladion/tex/tests/test_parts.py`, `test_animated.py` — `Tex` part spans;
- `python/palladion/tex/tests/test_text_groups.py` — 2a's sources (`\text{\parbox{…}}`
  becomes the author's string) and its byte-identity fixture, which 2b retires;
- `python/palladion/geometry/tests/test_brace.py` (`Tex("two", " words")`),
  `python/palladion/timeline/tests/test_owner_handover.py` ("a Tex part");
- `tests/parity/camera/s14/scene.py` and `tests/parity/generators/_v6.py`: their `Tex`
  frames, side by side with Manim's;
- the library's own: `tests/typeset.rs` and `tests/text_commands.rs` are math requests and
  do not move.

## An opt-in old path for one release?

No: there is no trade-off to keep. The old path's only advantage is speed at typesetting:
2a's paragraph box takes 8.5ms where the same text as `\text` runs takes 6.3ms (median of
35, an unseen string each, on a loaded MacBook), one extra Typst compile to measure the
pieces. That cost is paid once per distinct string at build and then cached by key; it
never reaches the frame loop. Every visible difference of the old path from LaTeX is a
defect listed under Why, and none is a look anyone chose. If the compile ever matters, a
paragraph whose natural width fits its line can skip the measuring compile (one line,
nothing to break) and keep the new semantics.

## Not in 2b

From the owner's sweep, with their causes measured on this branch:

- Matrix brackets sit about 0.75px farther out and about 5% heavier: the box sizes match
  LaTeX's exactly (2×2 `bmatrix` 31.05 × (14.5 + 9.5)pt in both); the glyphs differ. Our
  math font's 2.4em bracket (`bracketleft.v6`) has 5.8% more ink than cmex10's
  `bracketleftbigg` and starts 0.017em further left; the 3.0em sizes differ likewise. A
  font change (cmex10's delimiter variants and pieces in `PalladionMath`), with the
  contour-order item below.
- `\downarrow` 1–4% lighter: not the outline. Our `\downarrow` has 0.47% more outline area
  than cmsy10's Type 1 glyph (and `\uparrow` 0.45%, `[` 0.12%, `x` equal), so the lighter
  ink is the rasterizer's coverage, the renderer's to measure.
- Glyph contour order (Write's stroke order) against dvisvgm's Type 1 paths: ours. The
  library emits the outlines; Manim draws cmr, cmmi, cmsy, cmex from the AMS (BlueSky)
  Type 1 fonts, and we draw Latin Modern and New Computer Modern Math, whose contours
  start and run differently. Drawing CM's own Type 1 outlines (OFL) for the glyphs
  Manim's fonts hold is a font change of moderate size (an outline source per glyph, its
  metrics unchanged); independent of 2b, and the same change as the brackets above and
  any default-font decision. A `Text` through Pango and Cairo takes its contours as the
  font file stores them, so it agrees with Manim wherever both read the same file.
