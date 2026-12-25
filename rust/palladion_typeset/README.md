# palladion_typeset (K3)

The typesetting library of C1's `FD13`: LaTeX equations, `Tex` paragraphs, text and layout trees in; glyph
outlines with provenance and solved boxes out, through one C call
(`include/palladion_typeset.h`, contract `Y6`). `palladiond` links it; nothing else
typesets. It also carries the C interface of `rust/palladion_vector` (C2).

## Layout

- `src/emitter.rs`, `src/texspace.rs`, `src/texclass_table.rs` — LaTeX to Typst math with
  a source map, and TeX's spacing model (below). Ported from `S2`'s spike.
- `src/math.rs`, `src/text.rs`, `src/frame.rs`, `src/outline.rs`, `src/syntax.rs` — compile,
  read the frame into items, attribute each item to a node of the LaTeX syntax tree.
- `src/faces.rs` — the author's own font files, given by their digests (`pld_typeset_add_font`) and named in a
  text's font string with its features, axes and line distance (the header, Fonts). A given file stays for the
  process's life.
- `src/runs.rs` — the same string's alignment, styles of parts of the text, and lines along them, by characters.
- `src/texpar.rs`, `src/tfm.rs` — a `Tex` (`PLD_TS_TEX`) as LaTeX's paragraph in Manim's
  environment: text set from cmr's TFM files as TeX sets it, each `$…$` a math list in text
  style, lines broken by `src/paragraph.rs`; Manim's group markers end control words,
  ligatures and kerns.
- `src/layout.rs`, `src/css.rs` — taffy layout trees, styles as CSS declarations in em.
- `src/ffi.rs` — the C interface; `src/bin/pld-typeset-corpus.rs` — the `typeset-corpus`
  job, latency measurement and diagnostics.
- `src/vector.rs` — the C interface of `rust/palladion_vector`, SVG import and shape operations
  (`include/palladion_vector.h`), here because a program links one Rust static library.
- `inputs/` — links to what the crate builds from outside its directory. The store of built
  libraries (`cmake/rust_prebuilt.py`) keys a build by the files under this directory, so a new
  path outside it needs a link here.
- `vendor/typst-layout/` — Typst's layout engine with TeX's script and delimiter rules
  (`vendor/typst-layout/PATCHES.md`).
- `vendor/ttf-parser/` — what the shaper reads a font with, and a variable font's kerning at its weight
  (`vendor/ttf-parser/PATCHES.md`).
- `vendor/mitex/` — the LaTeX parser, patched (`vendor/mitex/PATCHES.md`); `mitex-specs/` —
  its command specification, embedded as committed JSON so that the build never runs a
  `typst` binary.
- `fonts/` — the seven families the library links. Two are GUST-licensed faces patched to
  Computer Modern's metrics, renamed, with their licence, change notices and generating
  scripts: Palladion Math, New Computer Modern Math with classic TeX script constants,
  primes, ring and delimiter sizes (`fonts/README-PalladionMath.txt`); Palladion Text,
  Latin Modern Roman 10 with Computer Modern's kerns (`fonts/README-PalladionText.txt`),
  generated from GUST's archive pinned in `deps.d/k3.lock`. The third is Noto Serif,
  Debian's faces unmodified (OFL), the face of Manim's Pango text in the owner's render
  image (`fonts/README-NotoSerif.txt`). Noto Sans and Noto Sans Mono are the sans and the
  monospace face a text can name (`sans-serif`, `monospace`); Noto Sans Symbols 2 and Noto
  Sans Math lend text the symbols, arrows and relations its own face lacks, in one fixed
  order (`FALLBACK` in `src/world.rs`; `fonts/README-NotoSans.txt`). `tests/fonts/` has the
  small parts of three open faces that the tests set as an author's. Every linked face is in one allowlist, `FACES` in
  `src/world.rs` (GUST or OFL only; no GPL face is linked, ledger rule 028f9cb).
  Equations and text in a LaTeX family are set against a font book of the LaTeX faces
  alone (`Shared::world`), so linking another face changes none of them. The faces lay
  glyphs out; in LaTeX content (Tex and MathTex, not Text, whose outlines Manim takes from
  Pango) a glyph LaTeX sets as a Computer Modern character is drawn with that character's
  own Type 1 outline, as dvisvgm traces it (`src/cm.rs`, `fonts/cm-outlines.bin`,
  `fonts/README-CM.txt`).
- `layout/outlines_manim.py` — every drawn glyph's outline against Manim's (its points as
  Manim's SVG import builds them, from Manim CE 0.20.1's own latex and dvisvgm).
- `layout/score_manim.py` — equation layout against Manim's own output (`S2`'s
  second-registration measure), over a drawn sample of the owner's Tex cache read in
  place; `layout/draw_manim.py` rebuilds `S2`'s population and draws `FD15`'s holdout;
  `layout/score_lualatex.py` (with `measure.lua`) is `S2`'s first-registration measure
  against LuaLaTeX, for information. Local only, and only their figures are committed.
- `corpus/` — the 20 amsmath equations and 100 malformed strings (written for Palladion);
  the public corpus is a blob (`ci/blobs/k3.json`), see `corpus/README.md`.
- `gen/gen_texclass.py` — writes `src/texclass_table.rs` from LaTeX's own mathcode and
  symbol declarations (`fontmath.ltx`, `amsfonts.sty`, `amssymb.sty`).
- `gen/gen_dots.py` — writes `src/dots_table.rs`: amsmath's `\dots` decision after each
  command, made by running amsmath's own lookahead (`\mdots@@`) in `latex`.

## TeX's rules, as measured

The emitter's closed list (`S2` 3.5) is checked against LaTeX (amsmath, 10 pt,
`\displaystyle`, widths from `\wd`), and `tests/typeset.rs` holds the numbers:

- `\frac`, `\dfrac`, `\binom` are ordinary atoms, not Inner: LaTeX braces them
  (`a\frac{1}{2}b` = 16.98 pt, the same as `a\mathord{\frac{1}{2}}b`;
  `a\mathinner{\frac{1}{2}}b` = 20.31 pt).
- `\left…\right`, `pmatrix`-style matrices, `cases` and braket's `\bra`/`\ket` are Inner:
  `a\left(x\right)b` = 26.40 pt against 23.07 pt ordinary. Typst has no Inner class, so
  the emitter writes the thin spaces TeX adds.
- `\iff`, `\implies`, `\impliedby` are padded with `\;` on both sides (amsmath).
- `\left…\right` delimiters cover at least `max(0.901·2δ, 2δ − 5pt)` (TeX's
  `\delimiterfactor` and `\delimitershortfall`), emitted as `lr(size: 90.1% + 0.1em)`
  because Typst's own target falls 0.1 em short.
- `aligned`: rows carry `\strut` and `\jot`, so rows whose content fits sit 1.5 em apart,
  the block is centred on the axis (two rows: 16.0 pt up, 11.0 pt down, as LaTeX), and
  column pairs are `\minalignsep` (1 em) apart. Rows taller than the strut sit 0.1 em
  closer than TeX's `\lineskip` puts them.
- `cases`: `\arraystretch` 1.2 struts with abutting rows, a quad between the columns
  (one row: 11.5 pt up, 6.5 pt down, as LaTeX).
- A `+` or `-` first in a row, a cell or a group is ordinary (rule 5), and its class is
  always written out, since what Typst sees before it (a row's strut, the cell or group
  before) is outside the list. The second column of each pair in the aligned family starts
  with amsmath's `{}`, so a binary operator first there stays binary and a space or a
  relation there is spaced from it (`tests/row_starts.rs`).
- Primes are TeX's `^{\prime}` (LaTeX's `\prime@s`): one superscript of the primes and any
  `^{…}` after them, with a subscript before or after belonging to the same nucleus
  (`x_0'` = `x'_0`), stepping by cmsy7's prime width (0.2306 em).
- A subscript beside a superscript drops to `max(v, sub2)` (Appendix G rule 18d, sub2 =
  0.247 em) and the two separate by rule 18e (`vendor/typst-layout/PATCHES.md`).
- Scripts follow the italic correction (rules 17–18): a subscript at the character's
  width, a superscript δ further right (cmmi's and cmex10's CHARIC), and `\scriptspace`
  after each; `V_1^2` puts the 1 at 0.583 em and the 2 at 0.806 em.
- `\text` is one ordinary box set in text mode, as LaTeX's `\hbox`: word spaces and
  text punctuation inside, its edge spaces kept, math spaces outside it ignored.
- Commands in a run of text are set as LaTeX's text mode sets them (`src/textmode.rs`):
  `\ ` and `~` are the interword space, `\,` `\;` `\quad` and their kin kerns of their
  text widths, `\#` `\%` `\S` `\o` and the like their characters, `\ldots` LaTeX's text
  ellipsis, accents composed with their letter, `\small` or `\bf` to the end of their group.
  A command whose specification names only a math value is refused there: its name would
  otherwise be set as letters. A space after a sentence's end or a colon takes cmr10's extra
  space (TeX's space factor under `\nonfrenchspacing`).
- `\parbox[pos]{width}{…}` and `minipage` are LaTeX's paragraph boxes (`src/paragraph.rs`):
  the body broken into lines by TeX's algorithm (its three passes, badness and demerits,
  space factors, `\raggedright` `\centering` `\raggedleft`, `\\[skip]`, `\par`,
  `\tolerance` and its kin), stacked by `\baselineskip` and `\lineskip`, the box a `\vtop`,
  `\vbox` or `\vcenter`. Each run of text between breakable spaces is one piece, set and
  measured as `\text` sets it; LaTeX's own breaks for the owner's boxes are the fixture
  `corpus/paragraph_lines.jsonl`. Not modelled: hyphenation, a box's height and inner
  position (refused), and cmr's metrics (a glyph's ink, not its TFM height, bounds a line).
- A `Tex` is LaTeX's paragraph in Manim's environment (`src/texpar.rs`; parameters read
  with `\showthe` in standalone's preview box: `\hsize` 345pt, `\tolerance` 9999,
  `\emergencystretch` 30pt): `center` sets `\leftskip` and `\rightskip` to 0pt plus 1fil and
  `\parfillskip` to 0pt, none is justified. Its text is cmr's TFM metrics, ligatures and
  kerns (`A\hfil B` 124.72225pt from A to B, `Hi` 10.27781pt, `f` marker `i` 5.83336pt, as
  `\showbox` gives them), its accents TeX's `\accent`, its spaces the font's under the
  space factor; each `$…$` is set in text style (`\frac{1}{2}` 8.59pt high, LaTeX's 8.45).
  A natural paragraph reports the union of its boxes; a `minipage` TeX's box. Not built:
  hyphenation, breaks inside a formula (`\relpenalty`, `\binoppenalty`), display math.
- Ellipses are three punctuation dots in an Inner atom (`\cdotp` or `\ldotp`), amsmath's
  `\dots` choosing by the next token and adding `\,` or `\!` where amsmath does.
- An operator followed by `\left…\right` or a delimited matrix takes TeX's thin Op–Inner
  space, which Typst, seeing an opening delimiter, would omit.
- A fraction is flanked by `\nulldelimiterspace` (1.2 pt in every style, rule 15e).
- Long arrows are LaTeX's joined relations (`\relbar\joinrel\rightarrow`, 1.611 em).
- `\not` is cmsy's negation slash, a relation of no width set before whatever follows
  (`\not\exists` a thick space apart); `\neq` and `\ne` are `\not=`, and `\notin` is
  fontmath.ltx's `\c@ncel`, cmmi's slash over `\in` (`\hfil\mkern1mu/\hfil`). A symbol LaTeX
  builds from several characters is written piece by piece in the order TeX ships them out
  (the emitter's `composite`), which is Manim's order of glyphs.
- Script glyphs take the widths of the fonts TeX loads at each size: cmr7, cmmi7, cmsy7
  in scripts, the 5 pt fonts below them (`p_{1\to 2\to 3}` = 3.287 em; the list of corrected
  advances is `fonts/PalladionMath-metrics.tsv`).
- Math spacing in scripts is in TeX's mu of the script font (cmsy7's quad, 1.170641 of its
  7 pt; cmsy5's 1.472241 of 5 pt): automatic spacing and `\,` `\;` `\!` alike.
- `\bmod` is amsmath's: a binary "mod" with `\mkern5mu` and `\nonscript\mskip-\medmuskip`
  on each side.
- amsmath's environments keep the text size in scripts, cells and struts (their cells are
  `\textstyle` in `\hbox{$…$}`); `smallmatrix` keeps its `\scriptstyle`.
- A `\left…\right` delimiter or radical in a script tries the text-size character before
  the large variants (TeX's `var_delimiter`): cmr10's parenthesis around a script fraction.
- amsmath's `\big` family keeps the text size in scripts (it is measured in `\hbox{$…$}`).
- Operator names (and `\operatorname` of letters) are cmr letters, script variants in
  scripts, with the kerns of the style's roman font (Palladion Text's, cmr7's, cmr5's;
  `fonts/operator-kerns.tsv`) and amsopn's `lim\,inf`.
- `\circ` is cmsy's ring at each size (0.389 em across at 10 pt, 0.301 em in a superscript).
- Delimiters come in TeX's sizes: the text size (1.0 em), cmex10's 1.2, 1.8, 2.4 and 3.0 em,
  then the extensible recipe in whole repeats (3.6 em and 0.6 em steps for parentheses,
  brackets and braces; multiples of 0.6 em for `|`). New Computer Modern's in-between
  sizes are not used.
- amsmath's matrices are arrays: every row carries the array strut (8.4 pt up, 3.6 pt
  down) and rows abut, so a one-row `bmatrix` takes the 1.2 em bracket and six rows 7.2 em.
- Glyph outlines are Computer Modern's (cmr, cmmi, cmsy, cmex at 10, 7 and 5 pt, msam,
  msbm, eufm, cmbx, cmmib, cmss, cmtt, cmti and the text fonts): each glyph's contours,
  their order, starts, directions and points, are the ones Manim reads from dvisvgm. A
  stretched delimiter TeX builds from cmex10's recipe is TeX's pieces, top first; a rule
  runs as Manim's rectangle. A character that does not fit its glyph's box keeps the
  face's outline (`fonts/README-CM.txt`, Fit). What still differs from LaTeX's glyphs is
  issue #467.
- Not built: `\binom`'s delimiters keep Typst's fixed size (Typst 0.15 gives them no size
  parameter).

## Commands

- `cargo test --release` (registered in ctest for the release preset).
- `tools/gate blobs run ci/blobs/k3.json 'build/release/cargo/release/pld-typeset-corpus run "$PALLADION_GATE_BLOBS/public.jsonl" rust/palladion_typeset/corpus/malformed.jsonl OUT'`
  — the `typeset-corpus` job outside the gate; `pld-typeset-corpus latency FILE` for the
  per-equation latency, `one 'TEX'` to see an equation's Typst and items.
- `tools/env python3 corpus/owner_coverage.py harvest|run|report …` — the library's
  coverage over the owner's own `Tex` and `MathTex` strings as the SDK sends them, from the
  Tex caches of the reference set read in place, grouped by cause; local only, its output
  outside the repository. Exits 77 (skipped) without the reference set.
- `python3 layout/score_manim.py SAMPLE_JSON --bin .../pld-typeset-corpus [--rows]` — the
  layout figure against Manim, printed as aggregates; `--rows` also writes per-string
  results into a fresh private directory under `~/.local/share/palladion-k3/`. Exits 77
  (skipped) without the sample or the owner's Tex cache it names.
- `fonts/cm_glyphs.py PLD_TYPESET_CORPUS fonts/cm-glyphs.tsv` then
  `fonts/make_cm_outlines.py [--check]` — pair each drawn glyph with LaTeX's character, then
  write the outline table; `--check` compares every outline with dvisvgm's (Manim's
  options). Need TeX Live, fontTools and freetype-py.
- `outlines_manim.py strings fonts/cm-glyphs.tsv S.json`, then under Manim CE 0.20.1's
  Python `outlines_manim.py extract S.json M.json`, then `outlines_manim.py compare S.json
  M.json --bin .../pld-typeset-corpus [--rows]` (in `layout/`) — the outlines against
  Manim's, as counts.
- `python3 layout/score_lualatex.py SAMPLE_JSONL --bin .../pld-typeset-corpus [--rows]` —
  the same against LuaLaTeX with `unicode-math` (needs TeX Live), over a sample file
  `S2` drew; exits 77 (skipped) without `lualatex`.
- `python3 layout/draw_manim.py check|holdout` — rebuild `S2`'s second-registration
  population and check it reproduces `S2`'s count and draw; `holdout` draws `FD15`'s holdout
  once into `~/.local/share/palladion-k3/holdout-20261209/sample.json` and prints its
  identity. Both exit 77 (skipped) without the owner's data.
- `fonts/make_cm_text.py [--check]` — the text fonts' TFM bundle and outlines a `Tex` is set
  in (`fonts/README-CM-text.txt`); `--check` compares every outline with dvisvgm's.
- `python3 mitex-specs/regen_spec.py` after editing the Typst scope (needs `typst` 0.15.1);
  `fonts/make_palladion_math.py`, `fonts/make_palladion_text.py` (needs fontTools and TeX
  Live's `tftopl`; reads `$PALLADION_LATIN_MODERN`), `gen/gen_texclass.py` and `gen/gen_dots.py` regenerate
  their outputs.
