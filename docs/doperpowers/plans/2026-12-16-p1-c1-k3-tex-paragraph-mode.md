# K3 2b: `Tex` set in LaTeX's paragraph mode (design note, not built)

Status: second draft, for a second architectural read; nothing here is built. It follows
2a (#453), which put TeX's paragraph builder in the library for `\parbox` and `minipage`
and made the SDK keep a brace group opened in text whole. **Binding** marks what a
build must hold; the rest is advisory and gives way to evidence. This draft answers
the first read's findings (2026-12-16) point by point, and records the owner-place
ruling of the same day: 2b measures text with cmr's TFM metrics.

Order of work (coordinator, 2026-12-16):
- first, Tex glyphs drawn from Computer Modern's own Type 1 outlines, the dvisvgm set;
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
  each resolved isolated substring, the `tex_to_color_map` keys included (item 3).

The same `P` is carried, unchanged, by every path that measures or builds the
equation. Measuring as math and building as text is impossible by construction.

| path | today | 2b |
|---|---|---|
| SDK request | `TypesetRequest(kind, source, engine, …)` (`mobject/typeset.py`) | kind `"tex"`, plus `environment` and `markers` |
| layout request | `_node_request` (`layout/measure.py`) | the same three fields, read from the node |
| measure wire | `MeasureItem` (`cpp/daemon/ipc/schema/measure.fbs`) | `MeasureKind.TexParagraph = 3`, appended fields `environment: string`, `markers: [uint]` |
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
- **External TeX** (`engine="tex"`) stays refused at build, as today.

## The library's entry point (**binding**)

Appending fields to `PldTsRequest` changes its size. That changes the stride of the
array `pld_typeset` reads: `ffi.rs` forms a slice of its own request type before
reading any kind. A caller compiled against ABI 6, linked with an ABI-7 library, would
read the wrong request or past the array's end. Today the only version check is a link
test (`tests/link_test.cpp`).

So 2b changes the entry point as well as the struct:

- `pld_typeset` is replaced by
  `pld_typeset_v7(uint32_t abi, size_t request_size, const PldTsRequest*, size_t count,
  PldTsResults**)`.
- The library returns `PLD_TS_ERR_VERSION` before it reads any request when `abi` is not
  its `ABI_VERSION` or `request_size` is not its `sizeof(PldTsRequest)`. The message
  names the expected and the linked versions.
- The old symbol is removed, so a stale caller fails at link time.
- The daemon and `pld-measure` each check `pld_typeset_abi_version()` against their
  header at start. Each refuses to start on a mismatch, naming both versions.
- `PLD_TS_ABI_VERSION` becomes 7. `PLD_TS_TEX` adds `environment: PldTsStr` and
  `markers: (const uint32_t*, size_t)`.

The promise is about semantics, not old bytes. After recompilation, kinds 1–3 give the
same results for the same requests. Compatibility with ABI-6 binaries is not promised.

## Markers: tokenization, shaping, selection (**binding**)

A Manim marker is a `\special` whatsit, and the library treats an offset in `markers`
the same way in all three places it matters:

- **Tokenization.** A marker ends a token: a control word ends there. Joining
  `test_library.py`'s split control word gives `$\pi$` then `x`, not `$\pix$`.
- **Shaping.** No ligature or kern crosses a marker (the main loop of TeX's §1034 ends at
  a whatsit). Each piece is shaped in runs split at its markers.
- **Selection.** The isolated substrings and colour-map keys of `mathtex.py` create no
  parts, but they do create markers. They are resolved at construction, before the
  request is made, so their spans are marker-bounded and hold whole glyphs:
  `Tex("office", tex_to_color_map={"ff": RED})` sets ff and i apart, as Manim's marker
  does, and the key selects exactly the ff.

`select_tex` called later adds no markers; it queries, it never mutates. It keeps its
full-containment rule, and a span that cuts a glyph is refused by name rather than
returning a partial selection. Part keys and their spans are unchanged.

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

**Verified on a reflowed paragraph.** One mixed paragraph is set at two widths, so that
its line breaks move. Indexing (`t[0][k]`), Write's order and `TransformMatchingTex`
between the two settings pair the same characters. Checking the static ink is not
enough.

## BulletedList (**binding**)

`BulletedList` keeps its pinned defaults: `tex_environment=None` (`test_tex_classes.py`)
and `\\` after each item.

Its bullets leave the paragraph source. Today each part gets the math-only prefix
`{\cdot}`, found by a span outside the author's bytes. In 2b the bullet is a synthetic
member:
- one `\cdot` glyph, typeset alone and keyed as the list's own;
- placed `SMALL_BUFF` left of its item's first member;
- white, at `dot_scale_factor` times Manim's default size, whatever the list's paint and
  size;
- shifting no author span.

Its sizing, paint and placement are today's, as `test_tex_classes.py` pins them.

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
   holds Manim's SVG, each glyph's position comes from dvisvgm's output.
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
   build skips the problem statement. The frame check therefore builds S14 with `--full`
   and compares frames before call 0's fade against Manim's. The SDK tests of the order
   and matching section run on built structures.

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
