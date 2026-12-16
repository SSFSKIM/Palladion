# K3 2b: `Tex` set in LaTeX's paragraph mode (design note)

Status: built on the 2b branch (2026-12-17); its evidence is the ledger
`docs/doperpowers/ledgers/2026-12-17-p1-c1-k3-2b-evidence/`, and "As built", at the end,
records where the build departs from this note. The third read (2026-12-16) was the last
design read: its four findings are folded in below as binding rules, each with a named
acceptance test (Acceptance tests, at the end), which the 2b pull request's high review
checks by name. It follows 2a (#453), which
put TeX's paragraph builder in the library for `\parbox` and `minipage` and made the SDK
keep a brace group opened in text whole. **Binding** marks what a build must hold; the
rest is advisory and gives way to evidence. The second draft answered the first read's
findings and recorded the owner-place ruling that 2b measures text with cmr's TFM
metrics. The third draft answered the second read: it stated the root invariant (One
resolution) and derived from it the dot's ownership, constructor painting and the
evidence, bound the outer box, and mapped the wire kind.

Order of work (coordinator, 2026-12-16):
- first, Tex glyphs drawn from Computer Modern's own Type 1 outlines, the dvisvgm set
  (#472), then the glyphs that differ from LaTeX's (#467);
- then 2b;
- then hyphenation with TeX's own patterns (hyph-en-us).

Each is its own PR. The outlines come first because C3's V12 traced the whole
glyph-morph difference against the owner's S08 to our outlines (0 differing pixels
with dvisvgm's against 4,474 with ours at 1080p).

## Why

The SDK sends a `Tex` to the library as mathematics. Each run of text becomes `\text{…}`,
and the author's `$…$` becomes bare mathematics around it (`python/palladion/tex/source.py`).
LaTeX sets the same string as a paragraph of text with mathematics in it, in Manim's
`center` environment, in lines 345pt wide.

These observed defects come from that difference alone:
- A lone relation between text runs takes TeX's spaces on both sides: `Tex("2. exchange rows
  $\Rightarrow$ sign flips")` gets about 12px each side where LaTeX puts none.
- A math list starting with a relation gets a space before it.
- Mathematics in a `Tex` is set in display style.
- A long `Tex` never wraps.

Measured before 2b, on this branch's library and SDK: 300 owner `Tex` strings (seed 7)
against real LaTeX under the pinned template.

| | value |
|---|---|
| strings that typeset | 268 of 300 (the rest: `\ce` and other unknown commands) |
| one-line strings, our width minus LaTeX's | median −0.001pt, p95 +5.54pt, max +25.5pt |
| strings LaTeX wraps to two lines | 8 of 268; we set each on one line |
| height, depth (ours minus LaTeX's) | median −0.11pt, −0.83pt (ink against TFM boxes) |

The p95 and the maximum are the lone-relation spaces. The space-factor defects in the
same sweep are fixed in 2a for every text run.

The approach stands: the paragraph builder of 2a for the whole `Tex`, with real LaTeX
as the oracle.

## One request, everywhere (**binding**)

A `Tex` paragraph is one semantic request, written `P` below:

> `P = (kind = TexParagraph, source, environment, markers)`

- `source` is the author's string as Manim compiles it, with the parts joined by the
  separator and no rewriting.
- `environment` is the class's environment as Manim writes it (`center`, `""` for
  `tex_environment=None`, `minipage}{14.5cm`, …).
- `markers` is the sorted list of byte offsets in `source` where Manim puts a group
  marker (a `\special`). That means after each part's separator, and before and after
  each resolved isolated substring, the `tex_to_color_map` keys included, all from one resolution (One resolution, below).

The same `P` is carried, unchanged, by every path that measures or builds the
equation. Measuring as math and building as text is impossible by construction.

| path | today | 2b |
|---|---|---|
| SDK request | `TypesetRequest(kind, source, engine, …)` (`mobject/typeset.py`) | kind `"tex"`, plus `environment` and `markers` |
| layout request | `_node_request` (`layout/measure.py`) | the same three fields, read from the node |
| measure wire | `MeasureItem` (`cpp/daemon/ipc/schema/measure.fbs`) | `MeasureKind.TexParagraph = 3`, appended fields `environment: string`, `markers: [uint]`; the daemon maps wire kinds to library kinds by an explicit table (below) |
| IR | `Equation { source, style, engine }` | `mode: EquationMode` (`Math`, `TexParagraph`), `environment: string`, `markers: [uint]` |
| build | `job_of` reads source and style (`cpp/daemon/jobs/src/build.cpp`) | reads all of `P` from the `Equation`; `request_of` makes the kind-4 request |
| library | `PLD_TS_MATH` | `PLD_TS_TEX` (4), fields below |

- **Why the IR must hold the markers.** Without them the package loses an input:
  `Tex("fi")` and `Tex("f", "i")` have the same source, but Manim's marker between f and
  i stops the ligature, so they set different glyphs.
- **The wire and the handshake.** Both bindings of `measure.fbs` (C++ and Python) are
  regenerated. The handshake identity is the SHA-256 of `daemon.fbs` then `measure.fbs`
  (`client/protocol.py`'s `protocol_id`), so changing the wire changes it. An old daemon
  then refuses the client at `Hello`, before any measurement, and an old client refuses
  a new daemon the same way.
- **Wire kind to library kind.** The wire's `TexParagraph` is 3 and the library's
  `PLD_TS_TEX` is 4 (3 is `PLD_TS_LAYOUT`). So `measure_input`
  (`cpp/daemon/core/src/measure.cpp`) maps each wire kind to its library kind by an
  explicit table (Math → `PLD_TS_MATH`, Text → `PLD_TS_TEXT`, TexParagraph →
  `PLD_TS_TEX`), and refuses an unknown wire kind by name. This replaces today's raw cast,
  `static_cast<std::uint32_t>(item.kind())`, which would send a paragraph to the library as
  a layout tree.
- **External TeX** (`engine="tex"`) stays refused at build, as today.

## One resolution (**binding**: the root invariant)

> Marker resolution happens once, in the SDK, and everything downstream comes from that
> one resolved structure: the markers sent to Rust, constructor painting, glyph ownership
> and keys, and the oracle's groups.

The resolution, `R`, is what the constructor computes today: the part strings and their
separator, the `{{ }}` splits, and `Source.isolated` over `substrings_to_isolate` and the
colour-map keys, with Manim's first-match rule (the earliest match, and at one place the
longest: `_locate_first_match`). Its output is each part's span and each isolated group's
string and span, in Manim's order. From it:

- **Markers.** `P.markers` is the sorted set of `R`'s group boundaries. No other layer
  computes a marker: not the daemon, not the library, not the oracle's scripts.
- **Constructor painting** paints `R`'s groups (Markers, below).
- **Glyph ownership and keys.** A glyph's key is its item's source range and ordinal, as
  today. The markers keep every shaped cluster whole, and every item belongs to exactly
  one part, by the part rule below. No glyph is shared, and none is cut.
- **The oracle's groups.** For every case of the frozen set, `R`'s group boundaries equal
  those of the file Manim compiled (its `\special` ids, in order). This is checked first.
  A case that fails it is a fault of the resolution, and its layout is not compared.

Whatever crosses a process (the wire, the IR, the cache keys) carries `R`'s markers and
never re-derives them from the source string.

### The part rule (**binding**)

Not every item lies inside one part. In `Tex(r"$\frac{a", r"}{b}$")` the fraction bar's
range is the whole `\frac{a}{b}` command (the library pins a synthesized mark to its
command: `tests/typeset.rs`, `synthesized_marks_point_at_their_own_source`), which spans
both parts. Today's `_assign_parts` (`mathtex.py`) goes by the range's start and gives a
range-less item to its predecessor. That puts the bar in part 0, where Manim has it in
part 1. Each item goes to exactly one part, by one rule:
- An item whose range lies inside one part's span belongs to that part.
- An item whose range spans a part boundary, or that has no range, belongs to the part
  whose group is open when TeX ships it. `R`'s markers are placed in the structure's
  shipping order (`Structure.order`). A marker sits in the innermost syntax node that holds
  its offset: just after that node's last item ending at or before the marker, or, if
  there is none, just before its first item starting at or after it. The item takes the
  group the last marker before it opened.
  - `\frac{a|}{b}`: the marker ships inside the numerator, after `a` and before the bar,
    so the bar goes with part 1.
  - `\sqrt{|a}`: the marker ships inside the radicand, after the sign and the vinculum, so
    they go with part 0.

**Checked item by item against Manim (binding).** Manim's groups follow pure DVI order.
`_join_tex_strings_with_unique_deliminters` wraps each part in raw `\special`s, and
dvisvgm opens and closes each group as it meets it. So in Manim every glyph lands in the
group open when TeX ships it, whether or not its range spans a boundary. The first clause
agrees with that only where TeX ships a part's items in source order.
`Tex(r"$\sum\limits_{i}^{", r"n}$")` breaks it: TeX ships the superscript first, so
group 1 is open when ∑ and i ship. The frozen set's oracle check therefore compares each
item's part with Manim's group for that glyph, not only the group boundaries.
- If no case disagrees, the rule stays as written.
- If any case disagrees, the uniform rule replaces it: every item takes the group open
  when it ships. The first clause is kept only where something the uniform rule breaks is
  named and shown on a case, such as key stability.

Outcome (2026-12-17): 0 disagreeing cases of the 334 frozen cases compared item by item
(375 cases: 3 refused at construction, 32 that do not typeset, 6 whose layouts do not pair,
each a failure of the four-class report). The uniform rule is kept: the first clause gives
the same parts in every frozen case that typesets, and the acceptance test's
`\sum\limits_{i}^{|n}`, against Manim's own groups, is where it disagrees and the uniform
rule does not. No case shows anything the uniform rule breaks.

Only shaped clusters are indivisible: a ligature (one glyph over several characters), and
for markers a kerned pair. A math item whose range crosses a span is neither cut nor
refused. The part rule decides its part. The containment rule (below) decides whether a
selection holds it, and the two stay separate. So a valid numerator isolate is not
refused, and no item is left without a part.

## The library's entry point (**binding**)

Appending fields to `PldTsRequest` changes its size. That changes the stride of the
array `pld_typeset` reads: `ffi.rs` forms a slice of its own request type before
reading any kind. A caller compiled against the old types, linked with a library of the new, would
read the wrong request or past the array's end. Today the only version check is a link
test (`tests/link_test.cpp`).

So 2b changes the entry point as well as the struct:

- `pld_typeset` is replaced by
  `pld_typeset_checked(uint32_t abi, size_t request_size, const PldTsRequest*, size_t count,
  PldTsResults**)`; the header's `static inline pld_typeset_batch(requests, count, out)`
  passes its own `PLD_TS_ABI_VERSION` and `sizeof(PldTsRequest)`, so every caller is
  checked without spelling either.
- The library returns `PLD_TS_ERR_VERSION` before it reads any request when `abi` is not
  its `ABI_VERSION` or `request_size` is not its `sizeof(PldTsRequest)`. The call has no
  arena to carry a message, so the caller names the expected and the linked versions (its
  `PLD_TS_ABI_VERSION` and `pld_typeset_abi_version()`); the daemon's measure path does.
- The old symbol is removed, so a stale caller fails at link time.
- The daemon and `pld-measure` each check `pld_typeset_abi_version()` against their
  header at start. Each refuses to start on a mismatch, naming both versions.
- The ABI version is one constant, `PLD_TS_ABI_VERSION` in the header, mirrored by
  `ABI_VERSION` in `ffi.rs` (the link test holds them equal); no name, test or document
  spells its value. It takes the next unused number at landing, and of two branches that
  both change the ABI, the one landing second re-takes it.
- `PLD_TS_TEX` adds `environment: PldTsStr` and `markers: (const uint32_t*, size_t)`.

The promise is about semantics, not old bytes. After recompilation, kinds 1–3 give the
same results for the same requests. Compatibility with binaries of an earlier version is not promised.

## Markers: tokenization, shaping, selection (**binding**)

A Manim marker is a `\special` whatsit, and the library treats an offset in `markers`
the same way in all three places it matters:

- **Tokenization.** A marker ends a token: a control word ends there. Joining
  `test_library.py`'s split control word gives `$\pi$` then `x`, not `$\pix$`.
- **Shaping.** No ligature or kern crosses a marker (the main loop of TeX's §1034 ends at
  a whatsit). Each piece is shaped in runs split at its markers.
- **Selection.** The isolated substrings and colour-map keys of `mathtex.py` create no
  parts, but they do create markers. They are resolved once, in `R`, before the request
  is made, so their spans are marker-bounded and hold whole glyphs:
  `Tex("office", tex_to_color_map={"ff": RED})` sets ff and i apart, as Manim's marker
  does, and the key selects exactly the ff.

**Constructor painting is `R`.**
- `tex_to_color_map` paints exactly the groups `R` gives each key: the arguments,
  `{{ }}` groups and isolated substrings equal to it (`_manim_groups`). It never takes
  `_by_tex`'s fallback to the key's occurrences. A span from `R` is marker-bounded, so the
  painting cannot cut a ligature.
- **A losing key paints nothing, as in Manim 0.20.1.** A losing key is one that `R`
  gives no group, because every occurrence fell inside or behind another key's earlier or
  longer match. In `Tex("office", tex_to_color_map={"ff": RED, "f": BLUE})`, f loses to
  ff. Manim's `set_color_by_tex_to_color_map` colours only the ids it matched, so a losing
  key colours nothing there either.

`select_tex` stays separate. It is a query: it adds no markers and never mutates. Its
containment rule selects the items whose ranges lie inside the span. A math item whose
range crosses the span's edge (a fraction bar, for a numerator) is simply not selected. A
span that cuts a shaped cluster is refused by name, rather than returning a partial
selection. An isolated substring's group follows the same containment rule.

**Paints are atomic.** Every paint (`set_color_by_tex`, `set_opacity_by_tex`, the
colour map) resolves and validates its whole selection before it writes anything, so a
refused paint leaves the original paint intact. Today `set_opacity_by_tex` writes the
family's `remaining_opacity` before it resolves the selection (`mathtex.py`). So
`Tex("office").set_opacity_by_tex("ff", remaining_opacity=0.1)` would refuse (ff cuts
the ffi ligature) with the label already dimmed. 2b moves the resolution first.

A later `set_color_by_tex` or `set_opacity_by_tex` keeps today's documented fallback to
occurrences (the divergence note in `mathtex.py`), and goes through `select_tex` to get
it. In a paragraph, an occurrence that cuts a ligature is therefore refused, naming the
key and the remedy: isolate the key at construction. Part keys and their spans are
unchanged.

## Glyph keys, order and matching (**binding**)

The source is the author's string, so `Source.to_source` is the identity for a `Tex`. A
glyph's key (its source range and ordinal) is the range Manim's string holds.

Stable keys do not give reading order or matching:
- **Order.** The SDK's indexing and Write order pieces by `_tex_order`
  (`glyphs/structure.py`), which stacks pieces into columns when it has no row
  structure. A soft wrap has no newline in the source, so two aligned lines can
  interleave.
- **Matching.** `match_tex` refuses an equation without a tree (`tex/matching.py`). Its
  text recognition looks for the `\text` wrappers that 2b removes.

The library therefore returns three things for kind 4:

1. **A source-addressed tree of mixed text and mathematics.**
   - The paragraph's root.
   - Text runs and words, each a node over its source bytes, of kinds `TextRun` and `Word`.
   - Each inline formula, a `Formula` node whose subtree is the math tree kinds 1–3 report today.
   - Commands, as today.
2. **An explicit display order.**
   - Items come line-major: each line left to right, then the next. This holds across
     automatic and forced breaks.
   - Inside a formula, TeX's order holds.
   - Each item carries its line index. The SDK uses this order for indexing and Write
     instead of `_tex_order`'s columns.
   - Key ordinals count in emission order.
3. **Text-aware matching.** `_text_nodes` recognizes text by the new node kinds as well
   as by the text commands. Term matching treats a word as a term.

**Verified through the new matcher and the marker producer**, on built structures. A
recorded stand-in skips the path under test, so it does not count. Checking the static
ink is not enough.
1. **Reflow.** One mixed paragraph is set at two widths, so that its line breaks move.
   Indexing (`t[0][k]`), Write's order and `TransformMatchingTex` between the two settings
   pair the same characters.
2. **Edit and reorder.** Take a mixed paragraph and its edited, reordered successor:
   `Tex("the ", "$x$", " and the ", "$y$")` into `Tex("then ", "$y$", " and ", "the $x$")`.
   Their part keys are unequal, and letters repeat (two "the", a "then", repeated t and
   h). The test asserts the exact endpoints that the tree stages and the atom fallback
   (`_atoms`, `tex/matching.py`) give:
   - the first `the` pairs with the target's `the`;
   - the residual t, h and e go to `then`;
   - only `n` fades in, for a character tree.
   Whole unmatched words are not expected to fade.
3. **A marked same-source pair, per provider.** The pair is `Tex("fi")` and
   `Tex("f", "i")`, plus the colour-key case `Tex("office", tex_to_color_map={"ff": RED})`.
   - The tool (`TypesetToolProvider`) and the daemon (`DaemonMeasure`) are alternative
     providers (`glyphs/structure.py`), and the build typesets afresh (`build.cpp`), so a
     correct build can hide a wrong warm answer.
   - The test therefore compares each against the marked oracle: each provider's returned
     structure, the daemon's plain measurements, and the build's glyphs (their count, the
     ligature or its absence, their positions).
   - It runs both cold-then-warm orders, alternating which of the pair comes first. A
     cache key that dropped the markers would then answer one with the other's glyphs.

## BulletedList (**binding**)

`BulletedList` keeps its pinned defaults: `tex_environment=None` (`test_tex_classes.py`)
and `\\` after each item.

Its bullets leave the paragraph source. Today each part gets the math-only prefix
`{\cdot}`, found by a span outside the author's bytes. A glyph is owned by the typeset
node whose items hold its key (`build.cpp` binds each node's declared glyphs to its own
result's items, through `bind_glyphs` in `glyph_nodes.cpp`). A part holds only its own
equation's glyphs (`TexSelection._assert_valid_submobjects`, `glyphs/parts.py`). So a dot
with no source in the paragraph can be no glyph of it. 2b binds the dot as Manim does:
- **Its own equation.** Each item's dot is a `MathTex(r"\cdot")` of its own, as Manim
  0.20.1 makes one per part (`dot = MathTex("\\cdot")`, then `part.add_to_back(dot)`).
  It is an ordinary math node: its glyph's key is in its own source, and its own result
  holds the glyph. The build binds it as it binds any equation, and no key of the
  paragraph moves or is shared.
- **An explicit composite part.** The list's parts are a composite class, distinct from
  `TexSelection`. Its members are the dot equation first, then the item's glyphs (the
  paragraph's part selection, resolved by source as today).
  - `lst[i][0]` is the dot, as in Manim; indexing, Write and `fade_all_but` walk the dot
    first.
  - The selection's own-equation rule stays as it is. The composite is a separate type,
    not a selection that admits a foreign glyph.
- **Sizing, paint and placement are today's**, as `test_tex_classes.py` pins them: white,
  at `dot_scale_factor` times Manim's default size whatever the list's paint and size,
  `SMALL_BUFF` left of its item's first glyph.

Rejected: synthetic items that the build adds to the paragraph's result, with keys in a
reserved space. The declaration and the build would both have to compute them, outside
the cached paragraph. That is two producers of one structure, which One resolution rules
out for markers and which the separate equation does not need.

**Proved by:**
1. Two `BulletedList`s in one scene build into one package with every dot and item glyph
   bound.
2. `lst[i][0]` is its dot equation for every i, and Write's order puts it first.
3. An edit to a later part leaves the earlier parts, their dots and their keys unchanged,
   and builds: its colour, its members, or a transform of the list into one whose third
   item differs.

## Mode selection by environment (**binding**: each class keeps its environment)

| class | environment | the library sets it as |
|---|---|---|
| `MathTex`, `SingleStringMathTex` | `align*` (default), any math environment | `PLD_TS_MATH`, as today |
| `Tex`, `Title` | `center` (default) | a paragraph at `\hsize` 345pt, `\leftskip` and `\rightskip` 0pt plus 1fil, `\parfillskip` 0pt |
| `Tex`, `BulletedList` | `None` | a paragraph as `standalone`'s `preview` sets one (indent and skips measured against LaTeX, not assumed) |
| `Tex` | `minipage}{w`, `flushleft`, `flushright` | that environment's paragraph |
| `Tex` | any other | refused by name until measured |

Inside the paragraph:
- Each `$…$` is its own math list in text style, so a lone relation gets no space.
- `\\` and blank lines break as the environment makes them.

### The outer box and its origin (**binding**)

TeX sets each line of a `center` paragraph `\hsize` wide: the line's fil glue centres it,
and 2a's builder reports `SetBox { width: hsize }` (`paragraph.rs`). Manim never sees that
box. dvisvgm crops to ink, and Manim centres the mobject on its ink; the SDK's
`_center_on_ink` (`mobject/typeset.py`) does the same.

The layout does see the box. An in-flow typeset node's extent is its result's width,
height and depth (`layout_items.cpp`, the typeset branch). A one-word `Tex` reported 345pt
wide would push its neighbour across the frame. So a **natural paragraph** (`Tex`, `Title`
and `BulletedList` in `center`, `None`, `flushleft` or `flushright`) is reported as
follows:
- **Outer width.** The union of the lines' material at its set positions, after each
  line's glue is set: each line runs from its first box or kern to its last (its `\hbox`
  natural width), and the outer box spans the leftmost such start to the rightmost end. It
  leaves out the exterior skips (`\leftskip`, `\rightskip`, `\parfillskip` and the
  shortfall they take) but not internal glue. In `Tex(r"A\hfil B")` the shortfall is shared
  by the margins and the `\hfil` (`paragraph.rs`'s glue set), so the box runs from A's left
  to B's right with the gap included. It is not `\hsize`. A one-word centred label is that
  word's width.
  - Built as the line's material rather than a union of TFM boxes. The literal union is
    wrong in two cases. It widens `caf\'e` to 17.22pt, because the accent's box overhangs
    the next letter, where LaTeX gives 16.94447pt. And it drops an italic correction (a
    kern), so the ink after `\textit{Recipe}` pokes out of the box.
- **Origin.** The union's left edge on the first line's baseline. The height is the first
  line's height above it, and the depth runs to the last line's depth.
- **One translation.** Every item's origin, every item's ink box and the result's ink box
  move by the same vector: minus the union's left edge. Items and box therefore agree, and
  the SDK's ink centring is unchanged.

An **explicitly sized box** (`minipage}{w`, or a `\parbox` inside) keeps TeX's: width w,
and its origin as 2a sets it. The natural paragraph and the sized box are separate paths in
the library and in its tests, not one path with a flag.

**Checked by:**
- A short centred label beside another layout item: a `Flex` row of `Tex("Hi")` and a
  `Square`. The label's extent equals its natural width, its ink lies inside its box, and
  the gap between the two is the container's.
- The same row with the `Tex` in `minipage}{4cm`, which keeps 4 cm.
- `Tex(r"A\hfil B")` beside a `Flex` neighbour: the neighbour does not overlap B.

## Text metrics: cmr's TFM (ruled 2026-12-16)

Text pieces are set by TeX's metrics. Widths, heights, depths, ligatures and kerns come
from the TFM files of the fonts LaTeX's OT1 Computer Modern loads, by design size:
- cmr5–12 and cmr17;
- cmbx5–12;
- cmti7–12;
- cmbxti10;
- cmsl and cmtt as they are used.

Each glyph of a text piece is placed at its TFM position, as the DVI places it, and drawn
from the outline font. Mathematics keeps the math layout.

This closes three things measured in 2a:
- the two near-tie line breaks among the owner's 53 boxes;
- the ink-against-TFM heights (A's apex, 0.22pt);
- the sub-pixel drift of glyphs within a line.

The tables are generated from the TFM files by a committed script. They are about 1 kB
per font and ship with Knuth's licence beside them.

## Cache keys and cost (**binding**: versioned, and measured)

- **The measure cache** (`TypesetCache::key`, `cpp/daemon/core/src/measure.cpp`) already
  separates structured from plain answers by its domain string. One store of a structured
  result writes a plain companion. Kind 4 therefore takes two domains:
  `palladion.typeset-cache/tex/1` and `palladion.typeset-cache/tex/structure/1`. Each
  hashes the build id, `source`, `environment` and `markers`, so the plain companion can
  never overwrite the structured entry.
- **The tool's cache** (`TypesetToolProvider`, `glyphs/structure.py`) is keyed by the same
  semantic inputs (kind, source, environment, markers), not by the source alone.
- **The build is not cached today.** `build.cpp` typesets each node's outlines in one batch
  at every build, outside `TypesetCache`, so a paragraph's cost recurs per build. 2b
  measures cold and warm end-to-end builds of 1, 10 and 100 paragraphs, distinct and
  repeated. It reports the extra measuring compile, which 2a measured at 8.5 against
  6.3ms per new string on a loaded MacBook. If the warm build matters, the build reads
  outlines from the same keyed cache (the ledger's opt-in outline supplier). No old
  mode is kept: the trade is build time only, and every difference of the old path from
  LaTeX is a defect.

## Schema version (**binding**)

The `Equation` fields take the next unused version on the integrated schema at landing:
33, or 34 if V12 ships 33 first, as the interface ledger's queue rule states. The
fingerprint and both bindings are regenerated with it.

## Proving the gap closes (**binding**: the measure, not its thresholds)

1. **A frozen case set.** Each case is a full Manim `Tex`: its environment, its part and
   isolation markers (Manim's own `\special`s), and any embedded newlines. It comes from
   the reference set's cache files as compiled. 2a's fixture dropped the environment and
   joined the markers away; this one keeps both. The cases are:
   - the 300 strings above;
   - the 53 paragraph boxes;
   - every owner string with a marker inside a word or a colour key.
2. **The oracle is the marked file.** Real LaTeX sets the same `.tex` Manim compiled, and
   `\showbox` reads each line, its words, baselines and box. Where the reference set
   holds Manim's SVG, each glyph's position comes from dvisvgm's output. The oracle's
   groups are `R`'s, checked case by case before any layout comparison (One resolution).
3. **Both hosts, in their own form.** `pld-typeset-corpus` gains a kind-4 line format,
   JSON with `P`'s four fields, replacing `canon`'s every-line-is-math. The cases run
   through it on mac and linux and must give identical items.
4. **Results reported in four classes:** shared successes, shared failures, new failures
   (listed one by one) and new successes. These are measured against both the
   before-table above and LaTeX. The targets:
   - wrap points equal, except named cases;
   - baseline gaps within 0.3pt;
   - width p95 within 0.1pt;
   - the lone-relation and display-style rows gone.
5. **Built frames, not stand-ins.** V6's generator draws rectangles, and S14's default
   build skips the problem statement. The frame check therefore builds S14 with `--full`.
   Call 0 starts at t=0, so no frame comes before its fade. The check compares frame 0
   and the first frames of that fade against Manim's. The SDK tests of the order and
   matching section run on built structures (Glyph keys, the three verifications).

## Goldens and tests expected to move

Every pinned value of a `Tex`, never of a `MathTex`:
- `test_tex_classes.py`: the `\text{…}` sources, `Title`, and `BulletedList`'s sources (its
  boxes stay pinned);
- `test_library.py`'s `Tex` part sources;
- `test_parts.py`, `test_animated.py`;
- `test_text_groups.py` (2a's writer and its byte-identity fixture, retired with the
  writer for `Tex`);
- `geometry/tests/test_brace.py`'s `Tex("two", " words")`;
- `timeline/tests/test_owner_handover.py`'s "a Tex part";
- S14's and V6's `Tex` frames, side by side with Manim's.

The library's math tests do not move.

## After 2b

Hyphenation with TeX's own patterns (`hyph-en-us`, Liang's algorithm):
- `\lefthyphenmin` 2, `\righthyphenmin` 3, `\uchyph`;
- discretionaries inserted in the second pass only, as TeX inserts them;
- `\hyphenpenalty` read by the paragraph builder.

It is its own PR. It closes the one hyphenated case among the 53 boxes.

## Acceptance tests (**binding**, by name)

The 2b pull request's high review checks each of these by name. The SDK tests are in
`python/palladion/tex/tests/test_tex_paragraph.py`, built through the daemon unless
named otherwise.

| test | what it proves |
|---|---|
| `test_a_spanning_mark_goes_to_the_part_manims_group_puts_it_in` | `Tex(r"$\frac{a", r"}{b}$")` puts the bar in part 1, `Tex(r"$\sqrt{", r"a}$")` puts the sign and vinculum in part 0, and `Tex(r"$\sum\limits_{i}^{", r"n}$")` puts each item in Manim's group, each against Manim's groups for the same file (the part rule) |
| `test_every_frozen_case_resolves_to_manims_markers` | over the frozen set, `R`'s markers equal the file's specials, checked before any layout (One resolution) |
| `test_every_frozen_case_puts_each_item_in_manims_group` | over the frozen set, each item's part equals the Manim group its glyph is in; the count of disagreeing cases is the note's Outcome line |
| `test_a_numerator_isolate_selects_the_numerator_alone` | `Tex(r"$\frac{x}{y}$", substrings_to_isolate=["x"])`: the isolate holds `x` alone, nothing is refused, and the bar keeps its part, against Manim's groups (Manim itself cannot compile the `\frac{a}{b}` isolating "a": its first match is the a of `\frac`) |
| `test_a_spread_line_keeps_its_inner_gap_beside_a_neighbour` | `Tex(r"A\hfil B")` in a `Flex` row: its box includes the gap, and the neighbour does not overlap B (the outer box) |
| `test_a_short_label_is_its_natural_width_in_a_row` | `Tex("Hi")` beside a `Square`, and the `minipage}{4cm` variant (the outer box) |
| `test_a_refused_paint_leaves_the_paint_unchanged` | `Tex("office").set_opacity_by_tex("ff", remaining_opacity=0.1)` raises, and every glyph's paint is as before (atomic paints) |
| `test_each_provider_answers_the_marked_pair_cold_and_warm` | for the marked pair and the colour-key case: each provider's structure, the daemon's plain measurements and the build's glyphs equal the marked oracle, in both cold/warm orders |
| `test_an_edited_paragraph_pairs_at_the_atom_fallbacks_endpoints` | the edited and reordered paragraph's exact endpoints, as listed under Glyph keys |
| `test_a_reflowed_paragraph_pairs_the_same_characters` | the two-width case |
| `test_two_bulleted_lists_build_with_their_dots_first` | both lists in one package, `lst[i][0]` the dot, and an edit to a later part (BulletedList) |

## As built (2026-12-17)

Where the build and its evidence depart from the note:
- **The part rule** is the uniform rule (the Outcome line, above). `resolution.py`'s
  `PART_RULE_CONTAINED` keeps the first clause as a switch, off.
- **The numerator isolate** is `\frac{x}{y}` with "x" (the table above): Manim 0.20.1 fails
  on the note's `\frac{a}{b}` with "a".
- **The frozen set** holds 299 of the before-table's 300 strings: the 300th's only cache file
  sets `\hsize` to 40cm in its template. A case's constructor is read from its file: the
  parts and the isolated strings, a colour key and a substring to isolate being one group
  there. Manim's groups are read from the SVG dvisvgm made of the file, as Manim's own
  parse of it groups them.
- **The `\showbox` oracle** reads the lines of the file Manim compiled, and the boxes' lines
  inside it. Glyph positions are compared through the item-by-item pairing with the SVG's.
- **The cost rows' "before"** is the same scene with each paragraph a `MathTex` of
  `\text{…}`, the request a `Tex` made before 2b, built at 2b's head.
- **Targets not met**, each failing the same way before 2b: 7 boxes holding `\tfrac` miss
  the 0.3pt baseline target by 1.1–1.2pt (a text-style fraction 0.14pt taller than TeX's
  takes `\lineskip`); f0301's wrap and three widths come from a braced `{:}` or `{,}` set
  as a relation or punctuation, and `\angle`'s width. The ledger names each.
