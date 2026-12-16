# K3 2b's evidence: a `Tex` set in LaTeX's paragraph mode

The evidence the design note asks for (`docs/doperpowers/plans/2026-12-16-p1-c1-k3-tex-paragraph-mode.md`,
"Proving the gap closes" and "Cache keys and cost"), measured at the 2b branch's head on
palladion-eng3, with LaTeX (TeX Live 2026) run on the owner's Mac. Every number below is
read from a file in this directory or from the frozen set's tests.

## The frozen case set (step 1)

`rust/palladion_typeset/corpus/tex-frozen.jsonl`, written by `tex_frozen.py` beside it from
the reference set's Tex cache files, read in place. 375 cases, each a full Manim `Tex` as
the pinned release compiled it: its environment as Manim writes it, its source with the
`\special`s taken out and its newlines kept, the byte offsets of the specials, and the parts
and isolated strings that file was compiled from.

| set | cases | what |
|---|---|---|
| `before300` | 299 | the note's before-table strings; the 300th's only cache file sets `\hsize` to 40cm in its template, which a `Tex` cannot express |
| `boxes53` | 53 | every distinct string with a `\parbox` or a `minipage` |
| `marker` | 24 | every distinct case with a part marker between two letters, or an isolated group |

One case is in two sets. Environments: `center` 351, none 12, `flushleft` 9, `tabular}{l`
3. 85 cases were compiled under a template that adds packages (mhchem, mathrsfs), which
leave text as it is set. A cache file cannot tell a colour key from a substring to isolate;
both make the same group, so the cases name them together (`isolate`).

Manim's groups are read from the SVG dvisvgm made of each file
(`python/palladion/tex/tests/manim_frozen_groups.json`): each glyph's part and ink centre,
at Manim's scale, centred on the ink as Manim centres a `Tex`.

## R, then each item's part (step 2, and the part rule's Outcome)

`test_every_frozen_case_resolves_to_manims_markers`: the `Tex` built from each case's parts
and isolated strings has the case's source, and its markers equal the file's specials, in
372 of 375 cases. The other 3 are refused by name at construction (`tabular}{l`, an
environment a `Tex` is not set in until measured).

`test_every_frozen_case_puts_each_item_in_manims_group`: of the 340 cases that typeset, 334
pair item by item with Manim's glyphs (nearest ink centre, one to one, within 0.1 units
after the median offset), and in none is an item in a part other than Manim's group for its
glyph. The 6 that do not pair are layout differences of the four-class report: f0009 and
f0301 (`{:}` set as a relation), f0314 (LaTeX hyphenates), f0317–f0319 (`\tfrac` lines,
below). 32 do not typeset (`\ce`).

The uniform rule is kept. The rule as first written (an item inside one part's span stays
in that part) gives the same parts as the uniform rule in all 340 cases, so the frozen set
does not distinguish them. The acceptance test's `\sum\limits_{i}^{` / `n}` does: Manim puts
∑ and i in part 1, which the first clause contradicts. No case shows anything the uniform
rule breaks.

## Both hosts (step 3)

The `typeset-corpus` job hashes every frozen case's items (`tex_frozen_items.py`), and
`typeset-corpus-tex-identity` compares the two hosts' hashes, naming a case that differs.
Two runs on palladion-eng3 gave identical hashes for all 375 cases (340 typeset). The
mac/l4 comparison is the gate run's.

## Four classes (step 4)

`report.py` judges each case before 2b (the merge of #472 into 2b's base, 39019431b: each
string as the SDK then sent it, a math request) and at 2b's head, each against LaTeX's
lines of the same file (`oracle.py`). A side succeeds when it typesets, has LaTeX's lines
with LaTeX's text-font letters and digits, its width within 0.1pt and every baseline gap
within 0.3pt. `report.json` holds every count.

| | shared successes | shared failures | new failures | new successes |
|---|---|---|---|---|
| all 375 | 246 | 47 | 0 | 82 |
| `before300` | 227 | 38 | 0 | 34 |
| `boxes53` | 3 | 9 | 0 | 41 |
| `marker` | 16 | 0 | 0 | 8 |

Before 2b a box's text was math's `\text`, set in the bundled face, so its line text is read
from every item outside the math fonts; a box's failure before 2b may be partly that reading.

The 47 shared failures, at 2b's head:
- 35 refused: `\ce` (32) and `tabular}{l` (3);
- 3 width: f0009 `$4{:}58$` (+5.56pt) and f0010 `$10{,}200$` (+1.67pt), where a braced
  `{:}` or `{,}` takes a relation's or punctuation's spaces instead of an ordinary atom's,
  and f0074 `$\angle AFE$` (+0.56pt);
- 2 wrap: f0301, whose two `{:}` lengthen a line that then breaks one word early, and
  f0314, which LaTeX hyphenates (hyphenation is 2b's follow-up);
- 7 baselines, 1.1–1.2pt: boxes holding `\tfrac` (f0300, f0315–f0319, f0332). Our
  text-style `\tfrac{3}{4}` is 8.588pt high where TeX's is 8.44843pt, so with the line
  above's depth it passes `\baselineskip` and our builder adds `\lineskip` where TeX does
  not.

All of them are mathematics' metrics or spacing, or a refused command, and fail the same
way before 2b.

The targets:
- wrap points: every case that typesets has LaTeX's number of lines, and all but the two
  named (f0301, f0314) its text on each;
- baseline gaps: 52 of the 59 multi-line cases within 0.3pt (the largest 2e-5pt); the 7
  `\tfrac` boxes are not;
- width, ours minus LaTeX's: median 7e-6pt, p95 0.0088pt (338 cases; the target is 0.1pt);
  before 2b the one-line cases' p95 was 5.55pt, the maximum 25.5pt;
- the lone-relation row: of 19 cases with a lone relation between text, none is more than
  0.1pt off (one, f0163, is a `\ce` refused); before 2b 18 were;
- the display-style row: of 7 cases with a fraction, sum or integral inside `$…$`, none is;
  before 2b 3 were.

## Cost (the note's "Cache keys and cost")

`cost.py` on palladion-eng3 (16 vCPUs, one-minute load 8.6 to 9.6 from other lanes), each
row the median of 3: a scene of n paragraphs stacked, built end to end (`scene.py --build`).
Cold is a new daemon and an empty cache; warm is the same build again on both. The
comparison builds the same scenes with each paragraph a `MathTex` of `\text{…}`, the math
request a `Tex` made before 2b.

| n | strings | `Tex` cold, warm (s) | `MathTex \text` cold, warm (s) |
|---|---|---|---|
| 1 | | 0.511, 0.356 | 0.539, 0.341 |
| 10 | distinct | 0.552, 0.348 | 0.549, 0.339 |
| 10 | repeated | 0.528, 0.378 | 0.553, 0.362 |
| 100 | distinct | 0.726, 0.496 | 0.765, 0.533 |
| 100 | repeated | 0.647, 0.453 | 0.688, 0.485 |

The measuring compile, per new string, through the daemon in one batch of the 100
distinct strings: 0.481ms for a paragraph against 0.493ms for the math request, and
0.352ms against 0.220ms answered from the cache. A paragraph costs what its math request
did. Warm, 99 more distinct paragraphs add 0.15s to a build (1.5ms each), so the build's
reading outlines from the keyed cache is not worth proposing on these numbers.

## S14's frames (step 5)

`tests/parity/camera/s14/statement.py` builds S14's whole translation (`--full`, which
builds since 2b) and compares frames 0, 1, 2, 3, 4, 5, 10 and 20 (call 0 fades the
statement from t = 0) with the pinned release's PNGs (a blob, checked by hash), over the
whole frame and over each band of Manim's frame 0's ink. The gate job `k3-s14-statement`
ran it on palladion-l4-spot2 (Vulkan) at d7eb2961b (`s14-statement-l4.json`; Tier 0's CPU
renderer on palladion-eng3 gave the same frame-0 numbers). A band's aligned IoU is its ink
masks' after the best whole-pixel shift within 4px:

| band (rows) | holds | frame 0 | frame 10 | frame 20 |
|---|---|---|---|---|
| 1 (213–268) | the statement's line 1, the `Tex` | 0.837 | 0.838 | 0.833 |
| 2 (282–333) | its line 2 | 0.851 | 0.852 | 0.859 |
| 3 (414–499) | the system's line 1 (`MathTex`) | 0.879 | 0.876 | 0.981 |
| 4 (541–630) | the system's line 2 | 0.906 | 0.913 | 0.956 |
| 5 (711–773) | the choices (`MathTex`) | 0.913 | 0.876 | gone |
| 6 (1002–1039) | the credit, a `Text` | 0.16 | 0.16 | 0.16 |

The statement's glyphs agree with Manim's: aligned mean differences 3.4 and 1.2 codes on
its two lines. It sits 3px lower, and the choices 3px higher: Manim's arrangement holds
the system and the choices 6px further apart, the `MathTex` system's or choices' extent,
not the `Tex`'s. The fade keeps Manim's progress: the statement's ink is 0.99 of Manim's
in every frame (line 2 0.93 at frame 20, where the transformed system enters its band).
The credit is a face difference of `Text` (our Latin Modern against the Noto Serif
fontconfig gives Manim's default, 85px wider at 1080p), which open PR #444 changes; it is
re-scored after #444 lands. The whole frame's mean difference is 4.02 codes at frame 0 and
2.99 at frame 20.

## Reproduction

From a checkout at the PR's head with a release build, inside `tools/env`; MANIM_REF is
the reference set, kept outside the repository.

    python3 rust/palladion_typeset/corpus/tex_frozen.py BEFORE_JSON            # the frozen set
    python3 $L/oracle.py rust/palladion_typeset/corpus/tex-frozen.jsonl > latex.jsonl
    jq -c '{id,kind,source,environment,markers}' rust/palladion_typeset/corpus/tex-frozen.jsonl \
        | build/release/cargo/release/pld-typeset-corpus items > after.jsonl

BEFORE_JSON is the before-table's own record (each string's parts joined). For the
before side, build `pld-typeset-corpus` at 39019431b and send each case's
`Source(parts, "", text_mode=True).source` from that commit's SDK as `{"id", "tex"}`
(before_req.jsonl), then

    python3 $L/report.py rust/palladion_typeset/corpus/tex-frozen.jsonl after.jsonl before.jsonl \
        before_req.jsonl latex.jsonl --json report.json --failures
    python3 $L/cost.py rust/palladion_typeset/corpus/tex-frozen.jsonl cost.json
