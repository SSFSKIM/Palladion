# O12: P2's twelve visible oracle controls, by shape, at main and thirteen pending heads

C3 V10, 2026-12-16. P2's control pass (`../p2/`, its README's "readers are checked" section,
`../p2/control/oracle_control.jsonl`) found 12 generated oracle cases. They build at b60c79f4b but differ visibly from
the pinned Manim CE 0.20.1. Here "visible" is P2's `case_verdict`: a box error above 1 px, or a presence or paint-order
difference on some aligned frame. Three more cases differ only in frame count. The bar is root `I1`'s: 1 px at 1080p,
135 px per unit.

**The clock.** Every SDK reading below except the "on manim" columns ran on the **exact** frame clock. That was main's
default at the time (`Scene(frame_clock="exact")`, `python/palladion/timeline/scene.py`), and the oracle adapter's
(`tests/parity/oracle/adapter.py` `spell`, with no `set_clock` from P2's `populations._oracle`). A play-form translation
of these Manim scripts under (a2) (`c3/v3-play-form`, `Scene._resolve_clock`, not landed) gets **manim** where nothing
pins an item. None of the 15 cases pins one. The exact readings still describe today's default and the
`FRAME_CLOCK_FALLBACK` path. The manim rerun (K1, 2026-12-16, at origin/main f304a1160, the same `python/` and
`tests/parity` bytes) sits beside them, in the "on manim" columns and `results/manim/`.

**Result (exact).** None of the 15 cases is fixed or refused at any head, and every head's per-frame reading is
byte-identical to main's. Their S parts (v1-13, v1-57 and the two hS cases) build on exact with `AD18`'s named
difference (the owner's ruling of 2026-12-12, choice A: two animations of one object in one play compose per
property); every other shape is still silent everywhere. Each difference has one or more shapes, each confirmed by a
hand-reduced case. No case is an oracle spelling defect.

**Result (manim).** Shapes T, B and F do not occur on Manim's clock: their hand cases read 0 px with no presence
difference, and v1-8, v1-19 and v1-60 lose their T and B parts. S and E are refused by name (`_f1_cowrites`' two
writers; `_refuse_short`). A and D remain silent at the same figures. Of the 12 visible cases:

- 3 stay silent: v1-8, v1-19 and v1-60, all through A.
- 9 are refused by name. One of them, v1-30 (a nesting refusal), falls back to exact under (a2)'s generic
  fallback in a play-form translation, where its exact reading stands.

The three timing-only cases read equal, frame counts included.

Three of the findings belong to the oracle, not the SDK:

- v1-6 and v1-35 are reader-visible only (exact). No pixel differs.
- The frame-count difference of the three timing-only cases is a reader artefact, on the exact clock only. The
  evaluated package has the release's frame count, and on manim the adapter's count agrees too.
- A real SDK difference hides inside those plays, **on the exact clock**: the SDK's progress finishes on the last
  whole frame below R·fps, where Manim's runs on t/R. This shape (T) is not an issue of `frame_clock='manim'`, whose
  progress matches Manim's to 0.00 px on every frame (`results/manim/detail/rawpair-hT-*.txt`). Its owner exposure, 31 [42]
  scenes (a shape match), applies only to a scene that builds on the exact clock.

## Method

- **Spellings.** Each case's `grammar.release_lines` and `grammar.sdk_text` were read side by side, as the oracle's
  triage rule asks (`tests/parity/oracle/README.md`, "Triage: rows are candidates"). Every case spells the same
  objects, times and operands on both sides. The differences reproduce in hand-written cases spelled the same way on
  both sides (`hand/cases.jsonl`, `shrink/`).
- **Readers.**
  - `harness/detail.py` is P2's oracle reader (`../p2/harness/admit.py` `measure_oracle`), unswitched. It prints, per
    run of aligned frames, the presence, paint-order and box differences by object. For an object only the SDK
    shows, it also says whether the package draws it, and with what box.
  - The per-case figures (max px, frames over 1 px, presence and order frames) are P2's `admit.py` itself, run with
    no switch (`results/out/<head>.jsonl`; verdicts by P2's `summarize.case_verdict`, `results/matrix.json`).
  - `harness/framecount.py` and `harness/rawpair.py` compare the release with the evaluated package (`pld-ir
    evaluate`) frame by frame, without the adapter's alignment.
- **Release records.** The control's records with boxes (`~/c1/c3-v10-admit/control/release/`, P2's, read-only).
  Hand and shrink cases were recorded fresh under the pinned Manim with P2's `release_geo.py` (`ADMIT_NO_WATCH`).
- **Shrinking.** By hand, plus one-removal delta rounds for v1-55 (`harness/variants.py`, `shrink/v55r1..3`). The
  signature is on the box and presence reading, not `shrink.py`'s (row, message) signature. Each shape below names
  its minimal case.
- **Heads.** For each head, `git archive` of `python`, `tests/parity` and `tools` was unpacked on the host, with
  b60c79f4b's `deps.lock` and `deps.d` added (identical blobs on every head). The head's own `cpp/ir/schema`,
  `cpp/ir/diagnostics`, `cpp/daemon/ipc/schema` and `cpp/daemon/jobs/schema` were added too. Each head ran from its
  own tree (`ADMIT_ROOT`; `palladion.__file__` checked on `v5-silent-c`) with b60c79f4b's `pld-ir`.
- **Owner shapes.** `harness/owner_shapes.py` is a conservative static AST match (not a run) over P1's population of
  432 distinct scenes [557 with copies]. Distinct scenes are counted by P1's `copies.json` `kept`. It walks the scene
  class's methods and the module helpers they call, as `../redraw/redraw.py` does. The fps is 30, the owner's render
  setting (`--fps 30` in 453 of the reference set's render lines). Every owner scene is refused at b60c79f4b in P1's
  census (556 refused, 1 release-error). So each count is what a lift or a later admission would expose.

## Shapes

Each shape is confirmed by a hand case (`hand/cases.jsonl`, read in `results/detail-main/h*.txt`) that is identical at
all 14 heads. "Measured" is on the exact clock. "On manim" is the same hand case on Manim's clock at origin/main
(`results/manim/handshrink-auto.jsonl`, P2's `admit.py` reading; `results/manim/detail/`), against the same release
records, re-recorded under the pinned Manim.

| shape | what differs | minimal case | measured (exact) | on manim |
|---|---|---|---|---|
| **A** reuse after replacement | `ReplacementTransform(s, t)` leaves s morphed (t's shape at t's place). A later use of s (as a morph operand, `self.add(s)`, `FadeOut(s)`) draws that in the release; the SDK draws s as it was made | hA-target: `RT(a,b)`; `RT(z,a)` | 810 px (hA-source 810, hA-readd 675, hG~3 810) | **survives**: the same figures (810, 810, 675, 810) |
| **B** sub-frame morph | an `RT` shorter than one frame gets Manim's one frame and then retires its source. The SDK (whose adapter counts no frame for the play) leaves the source drawn, in the target's shape, for the rest of the scene: a stray copy that shows once the target moves (v1-8) | hB-10fps: `RT(c,z,0.05)` at 10 fps | the source drawn on 20 of 20 frames after it | **absent**: hB-10fps, hB-60fps within tolerance, no presence difference, frame counts equal |
| **D** member pulled out of a shown group | `LaggedStartMap(Indicate, g)` with g on screen: the release's `Scene.add` of the group's Group lifts g's members to the top of the paint order; the SDK keeps g's slot. A plain `AnimationGroup` of top-level objects matches (hD-animationgroup), and so does `group=` (shrink/hD) | hD-laggedstartmap | paint order on every frame; pixels only where members overlap later objects | **survives**: paint order on 138 of 138 frames |
| **E** morph shorter than its play (oracle reader artefact) | after a morph ends inside a longer play, the release keeps the morph's mobject (the source morphed into the target; FadeTransform's target copy `b'`) until the play's end, co-located with the identical target. The reader counts it as an extra name | hE-rt, hE-fadetransform | presence by name only; no pixel differs | **refused by name** (`Compiler._refuse_short`: the target "would come on screen at ReplacementTransform's end") |
| **F** off-screen object, later introduced | `Rotate(x)` of an x never added puts x on screen in the release. If x's later `Write` sits in a play holding a zero- or sub-frame member (`Wait(0.05)` at 10 fps, a `Wait(run_time=0)` in a Succession), the SDK hides x until that play. Without that member, or with `Wait(1.0)`, it matches (hF-*, shrink/v55r3~2, ~3) | shrink/v55r3~0: `play(Rotate(x,1.0,0.35))`; `play(Write(x,0.5), Wait(0.05))` at 10 fps | x missing for the whole earlier play | **absent**: v55r3~0 within tolerance, no presence difference. The variants with a `ChangeSpeed` (hF-changespeed, v55r3~1, ~6, ~7) are refused by name (`_f1_cowrites`: no ChangeSpeed on Manim's clock) |
| **S** one object, two animations in one play | Manim's later animation interpolates from the copy it took at its own begin, after the earlier one's `interpolate(0)`. `g.animate.scale(1.5)` with `FadeOut(g)`: the release drops the scale. `Write(z)` with `FadeIn(z)`: the release leaves z degenerate (drawn as nothing) for the rest of the scene | hS-animate-fadeout; hS-write-fadein | builds on exact, with AD18's named difference: 67.5 px; 21.6 px | **refused by name** (`_f1_cowrites`: "Write ... and FadeIn ... both write Dot 'z' in the play") |
| **T** run time not whole frames | both sides have the same frame count (results/framecount.txt). The SDK's progress reaches 1 on the last whole frame below R·fps, Manim's at t/R, so mid-motion the SDK is ahead (results/rawpair.txt) | hT-shift (0.35 s at 30 fps); hT-write (0.35 s at 10 fps) | 8.17 px mid-move; 66.8 px on one frame where a partial outline passes a vertex | **absent**: 0.00 px on every frame (`results/manim/detail/rawpair-hT-*.txt`). An exact-clock shape |

**The reader's frame count.** The oracle adapter's list reading (`adapter._list_reading` → listdiff `read.end()`) counts
one frame fewer per play whose R·fps is not whole. Examples: 0.77 s at 30 fps gives 23, where Manim and the evaluated
package give 24 (v1-40: adapter 53, package 54, release 54). The reader then aligns by those segments, so each such
play's last frame goes unread. The px figures for T are therefore lower bounds. All of this is on the exact clock: on
manim the adapter's count is Manim's (v1-40: 54, 54), and every case below aligns frame for frame.

## Cases (exact figures are the same at all 14 heads; manim figures at origin/main)

"On manim": max px / frames over 1 px / presence / order frames, and the shapes left, from
`results/manim/control-auto.jsonl` (every one of these cases resolves to manim: none pins an item). A refusal names
its site. Under (a2)'s generic fallback a play-form translation that Manim's clock refuses falls back to exact,
where the exact reading stands.

| case | fps | shapes, exact (the visible one first) | max px | frames > 1 px | presence / order frames | at every head (exact) | on manim |
|---|---:|---|---:|---:|---|---|---|
| v1-6 | 60 | D (`LaggedStartMap(Indicate, g)`: g0, g1 on top), E (`RT(a,y,1.0)` in a 2.05 s play) | 0.0 | 0 | 63 / 180 | still silent; reader-visible only, since nothing overlaps g0, g1 and E is co-located | refused: `_refuse_short` (E's morph inside a longer play) |
| v1-8 | 10 | A (an RT chain reusing replaced sources), B (`RT(c,z,0.05)`: c stays drawn at (2,2) for the rest of the scene) | 810.0 | 40 | 41 / 0 | still silent | **still silent**: 810.0 / 41 / 0 / 0; A only (B's stray copy gone, frames 63 = 63) |
| v1-13 | 30 | S (`g.animate.scale(1.5)` with `FadeOut(g)`); T (Create, Write in `LaggedStart(run_time=0.77)`: up to 4.3 px) | 67.5 | 38 | 0 / 0 | S builds on exact, with AD18's named difference; T still silent. Not refused by `FOLLOW_ON_COPY_GEOMETRY` on `c3/v5-silent-c`: that diagnostic needs an updater reading its object's shape, and the oracle's SDK spelling carries no updater | refused: `_f1_cowrites` (a ChangeSpeed in the case) |
| v1-15 | 10 | T (`ChangeSpeed(RT(a,b,2.05))`) | 29.8 | 15 | 0 / 0 | still silent | refused: `_f1_cowrites` (ChangeSpeed) |
| v1-19 | 60 | A; T (1.2 px) | 810.0 | 221 | 0 / 0 | still silent | **still silent**: 810.0 / 179 / 0 / 0; A only (T gone) |
| v1-25 | 30 | A; paint order around replaced sources; presence of a, g0, g1 during `FadeOut(a, g)`, shown by the release only (not isolated: a bare `FadeOut` of an absent g matches, shrink/hG~1) | 810.0 | 171 | 101 / 225 | still silent | refused: `_check_frame_clock` (a Sequential below a Parallel) |
| v1-30 | 60 | A; B (`RT(b,c,0.0083)`); paint order | 810.0 | 368 | 401 / 77 | still silent | refused: `_admitted_shapes` nesting; falls back to exact under (a2)'s generic fallback, with the exact reading |
| v1-35 | 60 | E (`FadeTransform(z,b,1.0)` in a 2.05 s play: `b'` co-located with b) | 0.0 | 0 | 63 / 0 | still silent; reader-visible only: no pixel differs | refused: `_refuse_short` |
| v1-55 | 10 | F (x missing for 45 frames); T (5.5 px); paint order in the third play (not isolated; nothing there overlaps) | 5.5 | 15 | 45 / 40 | still silent | refused: `_check_frame_clock` (a Sequential below a Parallel) |
| v1-57 | 10 | S (`Write(z)` with `FadeIn(z)`: z drawn by the SDK only, 21.6 px for 62 frames); T (1.3 px) | 21.6 | 62 | 0 / 0 | S builds on exact, with AD18's named difference; T still silent | refused: `_f1_cowrites` (ChangeSpeed) |
| v1-59 | 10 | T (`Write(c,0.35)`: 66.8 px at frame 1; Create z 19.4 px; Write g 6.3 px); E (`RT(c,a,0.5)` in a 2.05 s play) | 66.8 | 2 | 15 / 0 | still silent | refused: `OrderRefused` (the scene-list model) |
| v1-60 | 30 | A (c re-added after `RT(c,z)`: release z-shaped at (2,2), SDK the triangle at (0,2)); T (7.7 px) | 270.0 | 84 | 0 / 0 | still silent | **still silent**: 270.0 / 40 / 0 / 0; A only (T gone) |

Timing-only (P2's "within tolerance" with a frame-count difference):

| case | fps | construct | frames (release, adapter), exact | reading (exact) | on manim |
|---|---:|---|---|---|---|
| v1-12 | 30 | `FadeIn(g, 0.0167)` with `FadeOut(x, 2.05)`: 61.5 frames | 92, 91 | reader artefact (package 92). T's opacity error sits inside the play; the reader measures no style | equal; frames 92, 92 |
| v1-40 | 30 | `FadeOut(c, x, 0.77)`: 23.1 frames | 54, 53 | the same (package 54) | equal; frames 54, 54 |
| v1-41 | 30 | `g.animate(0.77).set_color(RED)`: 23.1 frames | 54, 53 | the same (package 54); the colour is not measured | equal; frames 54, 54 |

## Heads

These are exact-clock readings; the manim rerun was taken at origin/main only. Every head below holds the same 15
verdicts and figures (`results/matrix.json`), and the same per-frame reading
(`results/detail-main/`; the other 13 heads' `detail-<head>` directories are byte-identical to it, checked with
`diff -r` on the host):

| head | sha | status of all 15 |
|---|---|---|
| main | f0c7676b3 (its `python/` and `tests/parity/oracle` are byte-identical to b60c79f4b and to 1009188f2) | still silent |
| c3/v5-silent-c | 1f8b2432d | still silent |
| c3/v5-m1b | 69c3d1b3e | still silent |
| c3/v5-morph-after-write | 4bd716085 | still silent |
| c3/v5-remove-head | d24f22746 | still silent |
| c3/v11-silent | 16c3462c2 | still silent |
| c3/v11-forms | 4ffdfb298 | still silent |
| c3/v11-errors | 6f5a81d4c | still silent |
| c3/v11-diagnostics | a0a0da468 | still silent |
| c3/v11-3d | 5742ce98f | still silent |
| c3/v12-transform | ddd330d16 | still silent |
| c3/v12-transform-gate | 74b14c7aa | still silent |
| c3/v3-release-spans | 5bb9f1c9a | still silent |
| c3/v3-scenelist-seam | 23013cf2a | still silent |

## Lane map (proposed; owners are C3's to confirm)

The owner-shape counts are static matches, independent of the clock. A play-form translation under (a2) builds on
manim, so the exact-only shapes (T, B, F) reach an owner scene only where it builds on the exact clock: the timeline
form, a narration or pin, or `FRAME_CLOCK_FALLBACK`.

| shape | cases | owner shape (distinct [with copies]) | proposed owner | proposed fix or named refusal |
|---|---|---|---|---|
| T | v1-13, 15, 19, 55, 57, 59, 60 (plus the opacity inside v1-12, 40, 41) | T30: 31 [42] scenes, 65 sites (T60: 7 [8]) | the exact clock's placement on the frame grid (`timeline/compile.py`) | **Exact clock only**: on manim the progress is Manim's t/R to 0.00 px. Whether the exact clock should follow Manim inside a play whose R·fps is not whole is a frame-clock design question. It reaches an owner scene only through the exact clock (above) |
| S | v1-13, v1-57 | 30 [40] scenes with two writers of one object, 51 [71] with the pairs of unknown overlap (a shape match over the whole set; `wholeset/`, below) | the frame clock's admitted shapes (`_admitted_shapes`, which already refuses Blink's two writers of one object) | **Refused by name on manim** (`_f1_cowrites`, naming both writers). **On exact it builds, with `AD18`'s named difference** (owner's ruling 2026-12-12, choice A: two animations of one object compose per property): a warning, not a refusal, so nothing is carried over from manim |
| A | v1-8, 19, 25, 30, 60 | 0 [0] (A-morph, A-play, A-add); `ReplacementTransform` appears in 109 [126] | V5 (morph; the mirror of morph after Write: a source's state carried out of a morph) | **Both clocks** (silent on manim too: v1-8, 19, 60, the hA cases). Refuse by name: "the source of a ReplacementTransform is used again after it was replaced, where Manim draws it as the target". Carrying the morphed geometry is the fuller fix, but no owner scene needs it now |
| B | v1-8, v1-30 | B-morph 0 [0]; any sub-frame play or member 1 [1] | the frame clock | **Exact clock only** (absent on manim: hB-10fps, hB-60fps equal). On exact: retire a sub-frame morph's source at its end, as Manim does after its one frame (`_count_at` already counts that frame), or refuse a sub-frame morph by name |
| F | v1-55 | at most 1 [1] (it needs a zero or sub-frame member, and only one owner scene has one; the off-screen part is not matched) | V3 (the scene-list model's presence) | **Exact clock only** (absent on manim: v55r3~0 equal). On exact: a zero- or sub-frame member in the introducing play must not move the object's first appearance. Probably shares a cause with B |
| D | v1-6 (and the order part of v1-55, not isolated) | D-strict (`LaggedStartMap`) 0 [0], since `LaggedStartMap` appears in no owner scene; D-broad (a `LaggedStart`/`AnimationGroup` over `g[i]` or `for m in g`, g shown) 6 [6] | V3 (scene lists) | **Both clocks** (hD-laggedstartmap silent on manim too; v1-6 is refused there for its E). Fix: model `Scene.add` of an animation group's Group restructuring a shown group (its members painted on top) |
| E | v1-6, 35, 59 | 1 [1] | V10 (oracle reader) | Reader fix on the exact clock: pair a finished morph's mobject (and FadeTransform's target copy) with its target until the play's end. No SDK change. On manim the SDK refuses it by name (`_refuse_short`) |
| reader frame count | v1-12, 40, 41 and every T case | — | V10 (oracle adapter) | **Exact clock only**: on manim the adapter's count is Manim's. On exact: count a play's frames as `np.arange` does (`len(np.arange(0, R, 1/fps))`), so the box reader stops dropping each play's last frame |

Oracle spelling defects: none.

## Other silent-miss entries (V10's, filed here)

| entry | owner | owner shape | status | files |
|---|---|---|---|---|
| AD14 live dot | V12 | strict 1 [1]; with a live reader 0 [0]; broad candidates 24 [28] (a shape match) | fixed by the AD14 lift | `ad14/` (run on palladion-cpu 13:54:39–13:55:29Z, start load 40.52, exit 0) |
| C3's suspension miss (`calls.py` returns at a suspended parent, so the children are never called) | V5 | 0 [0] (a shape match) | not reached by any owner shape | `ad14/` (the same run, `ad14_extra.json` `nest`) |
| V11's two unheld shapes: an always_redraw plotted curve, and an always_redraw surface, each animated by its own play while a tracker moves in that play | V11 | 0 [0] for both (a shape match). Curve sites: 30 [44] scenes, 39 [64] sites; 5 [13] scenes are animated by their own play with no tracker moving in it; no surface sites | item 28 holds expression paths; curves and surfaces are not held; no owner shape | `curves/` (13:59:08–13:59:37Z, start load 44.56, exit 0) |
| AD15 S08 outline difference (glyph-to-glyph morphs) | V12 | 84 [106] scenes: whole morphs 80 [102], indexed 7 [7]; all refused today (a shape match) | AD15 S08 gate; reach once the lifts land | `glyphs/` (14:08:58–14:10:46Z, start load 26.96, exit 0) |

## Whole-set shape matches (K1, 2026-12-16, `wholeset/`)

Static shape matches over the whole owner set, 4232 distinct scenes [5674 files], with glyphs_all.py's population and
copy rules and `../redraw/redraw.py`'s walk. They are not runs: counts are distinct scenes [files] and play sites in
the source, where a play in a loop counts once.

**S as `AD18`'s named difference** (`sa_all.py` → `sa_all.md`, `sa_all.jsonl`). The match finds two leaf writers in
one play, flattened through AnimationGroup, LaggedStart, Succession and ChangeSpeed. TransformFromCopy's source and
Flash, FocusOn, Circumscribe and Broadcast are not writers. Index chains are compared level by level: different
constant keys, disjoint constant indices or slices, and one name at two constant offsets count as disjoint.
- Definite overlap (same object, group and member, or overlapping families): 30 [40] scenes, 41 play sites (31
  without patch/repair copies), 26 videos.
- Only pairs of unknown overlap (g[i] with g[j]): another 21 [31] scenes, 39 sites, 19 videos.
- In all: 51 [71] scenes, 80 sites, 41 videos.

On exact each is a build with the named difference; on manim, `_f1_cowrites` refuses each by name. The pair table
(writer classes in the play's order, overlap, wrappers, two example paths) is in `sa_all.md`. A shape is 3 [4]
scenes there (A-morph 2 [3], A-play 1 [1]).

**Against `AD18`'s figure** (38 plays in 17 videos that draw differently, of 78 plays in 35 videos;
`cmp_ad18.py` → `cmp_ad18.out`, over `../../2026-12-12-p1-c3-ad18-default-clock/population.out`). The counts
differ because this is a shape match and `AD18`'s is a run record. A run record counts plays per execution and keeps
only pairs that change different properties. The shape match counts source sites, is blind to properties, and
cannot name an object given as an inline group, a comprehension's writers, a call result, or another object's
attribute. Of `AD18`'s listed plays, S finds 18 of the 38 and 4 of the 6 that agree.

**A following number animated by a copying play** (`fn_all.py` → `fn_all.md`, `fn_all.jsonl`).
- Population: a DecimalNumber, Integer or Variable x with `x.add_updater(f)`, where f is a lambda or a def whose
  `.set_value(...)` argument contains `T.get_value()`. `always_redraw` is excluded. The play comes later in the same
  function, with no clear_updaters, remove_updater or suspend_updating on x between them in source order. Its leaf
  animation (through groups) is a fade, Write, Indicate, `.animate` or the Transform family, on x or on a group
  built from x.
- Totals: 63 [82] scenes, 104 sites. Direct form (`T.get_value()` alone or under int/round/float): 27 [40] scenes,
  44 sites. Derived form: 41 [47] scenes, 60 sites.
- Split (i), whether the play changes a channel the follow writes, follows the pinned `DecimalNumber.set_value`.
  set_value rebuilds the glyphs, keeps the current size and the fixed edge's point, and ends in `init_colors()`.
  That call re-applies the parent's current colour but the stored opacity attributes. So set_value rewrites points
  and opacity, and carries position, size and whole-object colour. Changed: fades, Write, the Transform family, and
  `.animate` opacity, fill, stroke or style setters and become. Kept: Indicate and every other `.animate`.
- Split (ii), whether the tracker moves: `T.animate` or `T.set_value`/`T.increment_value` is among the play's
  arguments.

The cells count scenes, and a scene with several sites can sit in more than one cell, so the cells overlap and do
not sum to the total:

| | tracker moves | tracker still |
|---|---|---|
| channel changed | 1 [1] | 46 [65] |
| channel kept | 0 [0] | 19 [20] |

**V5's recount under the rule as built** (`fn_recount.py` → `fn_recount.out`, from `fn_all.jsonl` with no new
scan). A site is refused if the tracker moves, or if its leaf is Write/Unwrite, the Transform family (with become)
or rotate.
- Refused: 3 [3] scenes, 5 sites: quant-firms S24_Knight:222 (the tracker moves), ladderval-u1c02 S06_Singular:149
  (Transform ×3), and pilot-walka-u9c01-k2 S01_Hook:55 (Write).
- Admitted: 60 [79] scenes, 99 sites.
- No FadeIn/FadeOut site (45 [64] scenes, 77 sites) passes `suspend_mobject_updating` other than True.
- 19 [24] of those scenes reach the number through a group. The pinned `suspend_updating` is recursive by default,
  so the group's play suspends x too.

**Since corrected (V5, 2026-12-16): 2 [2] refused, 61 [80] admitted.** S06_Singular is admitted. A Manim CE 0.20.1
row on S06's own construction reads 0.0 between the live and the held number on all 26 frames of the 0.8 s play and
the 0.4 s after it, for both `Transform` and `ReplacementTransform` of a following number whose tracker is still,
so the build admits that case. Counting every Transform-family site as refused over-counted. On this population the
build refuses 2 [2] scenes and 2 sites (S24_Knight:222 and S01_Hook:55), and admits 61 [80] scenes and 102 sites.
The row and its test are on V5's copies-record branch.

**ApplyMethod or MoveToTarget of a follower inside an AnimationGroup or LaggedStart** (V5's;
`am_follow.py` → `am_follow.md`). A follower is any name with an add_updater, an always_redraw result, `.always` or
f_always earlier in the same function and not ended between. The result is 0 [0] scenes, 0 sites. `ApplyMethod`
appears nowhere in the set, and none of `MoveToTarget`'s 38 source lines is a follower's inside either group.

Runs, on palladion-eng2 under `~/c1/c3-v10-k1/` with nice 10:

| run | start (load) | end | rc |
|---|---|---|---|
| `sa_all.py` (run 4; runs 1–3 superseded) | 16:54:24Z (5.39) | 17:00:49Z | 0 |
| `cmp_ad18.py` | 17:14:26Z (3.88) | 17:15:13Z | 0 |
| `fn_all.py` (run 3; runs 1–2 superseded) | 17:34:14Z (2.93) | 17:40:18Z | 0 |
| `fn_recount.py` | 17:42:54Z (22.69) | 17:43:45Z | 0 |
| `am_follow.py` | 18:14:57Z (12.38) | 18:20:39Z | 0 |

## Runs (palladion-cpu, nice 10, each started below a one-minute load of 48 in the same command, own runtime directory)

Start and done markers are in `run/`: UTC time and load, and `rc` where the step exits.

| run | start (load) | end (load) | rc |
|---|---|---|---|
| detail at the b60c79f4b tree, 12 + 3 cases (`detail-main2`) | 13:54:05Z (36.29) | 13:54:13Z (35.87) | 0 |
| hand cases, pinned release (`hand-release2`: 17 cases) | 14:04:14Z (34.91) | 14:04:14Z (38.68) | 0 |
| the heads: admit + detail + hand detail (`admit-<head>`, three drivers `heads-*`) | 14:08:20Z (33.91) | 14:10:37Z (35.36) | 0 for all 14 |
| owner shapes (`owner-shapes3`, the committed output) | 14:11:50Z (22.83) | 14:12:22Z (17.04) | 0 |
| v1-55 shrink rounds and D, O, G probes (`shrink-*`) | 14:13:40Z (11.92) | 14:15:59Z (7.72) | 0 |
| the head import check (`importcheck`) | 14:14:59Z (8.69) | 14:14:59Z (13.92) | 0 |
| frame counts and raw pairs (`framecount`, `rawpair`; outputs in `results/`) | 14:22:20Z (8.90) | 14:22:49Z (18.21) | 0 |
| leak check of the staged files (`leak1`) | 14:17:55Z (11.80) | 14:17:56Z (11.80) | 0 (212 files, no leak) |
| leak check of every committed file (`leak2`; the MacBook's literals passed in the environment) | 15:01:22Z (31.77) | 15:01:24Z (31.77) | 0 (226 files; the only hits are the allowed alias palladion-cpu in this README and `raw.sha256`) |

K1's manim rerun (2026-12-16; markers in `run/k1/`, every step single-process through `harness/k1/fg.sh`, rc 0).
It ran at the b60c79f4b tree on the host, whose 923 files under `python/`, `tests/parity`, `deps.lock`, `tools/env` and
`cpp/ir/schema` were checked blob-identical to origin/main f304a1160:

| run | start (load) | end (load) | rc |
|---|---|---|---|
| hand and shrink release records, pinned Manim (`rel-*`: 73 cases; byte-identical to O12's, `raw.sha256`) | 15:15:15Z (41.42) | 15:15:21Z (40.66) | 0 |
| admit readings: control, hand and shrink, P2's oracle and grid samples, plain and stacked, on manim/auto and exact (`control-*`, `handshrink-*`, `sample-oracle-*`, `grid-*`) | 15:22:05Z (19.15) | 15:22:35Z (13.83) | 0 |
| detail and raw pairs on auto (`detail-manim`) | 15:22:37Z (18.09) | 15:22:55Z (14.12) | 0 |
| the oracle census on auto (`census-oracle-auto`: 50046 cases) | 15:22:55Z (14.12) | 15:35:06Z (9.33) | 0 |
| P2's records folded and re-summarised (`fold2`; `fold` was superseded) | 15:36:50Z (15.68) | 15:36:53Z (15.68) | 0 |
| leak check of the staged files (`leak`; the MacBook's literals passed in the environment) | 15:39:33Z (46.73); final staged set 15:40:08Z (29.89) | 15:40:09Z | 0 (117 files; the only hits are the allowed host alias in the two READMEs and `raw.sha256`) |

Earlier attempts are kept on the host under `~/c1/c3-v10-o12/run/{failed-nodeps,failed-noschema,stopped-1}`, with no
results. The head trees lacked `deps.lock`, `deps.d`, then `cpp/ir/schema`, so every case failed at import. Those
results were discarded and the runs were repeated above. The `detail-main`, `hand-detail-main`, `hand-release` and
`owner-shapes`/`owner-shapes2` markers belong to superseded runs of the same scripts. The host was idle (booked) from
14:30Z to END at 14:57Z.

## Raw outputs not committed (on the host under `~/c1/c3-v10-o12/`)

Listed by sha256 in `raw.sha256`: the hand and shrink release records (`hand/release.jsonl`,
`shrink/*/release.jsonl`). The control's release records are P2's (`../p2/raw.sha256`).

## Files

- `harness/`: `detail.py`, `framecount.py`, `rawpair.py`, `matrix.py` (readers); `mkhand.py`, `variants.py` (cases);
  `owner_shapes.py` (shape match); `fg.sh`, `heads.sh`, `all.sh`, `shrinkrun.sh` (runs); `leakcheck.py` (the oracle's
  `host_literals`/`exact_leak` over the staged files, plus the MacBook's literals). They import P2's harness
  (`../p2/harness/`) unchanged.
- `hand/cases.jsonl`: the 17 hand cases. `shrink/`: the v1-55 rounds and the D, O, G probes, with their readings.
- `results/`: `matrix.json`, `out/<head>.jsonl`, `detail-main/`, `framecount.txt`, `rawpair.txt` (all exact).
- `results/manim/`: K1's rerun at origin/main, with each record's `clock`:
  - `control-auto.jsonl`, plus `control-exact.jsonl`, which reproduces P2's control figure for figure;
  - `handshrink-{auto,exact}.jsonl`;
  - P2's samples (`sample-oracle-*`, `grid-*`), folded into `../p2/results/`;
  - `detail/` (detail.py and rawpair.py on auto).
- `harness/k1/`: K1's drivers. `k1.py` runs P2's `admit.py`, `detail.py`, `rawpair.py` and `census.py` with the
  clock set. `fold.py` names each P2 record's clock and folds the manim reading in. Also the job files and the run
  scripts.
- `owner/`: `owner_shapes.md` and `owner_shapes.jsonl`.
- `ad14/`, `curves/`, `glyphs/`: V10's shape matches, filed here.
- `wholeset/`: K1's whole-set shape matches (S as `AD18`'s named difference, the comparison with `AD18`, the
  following number, V5's recount and V5's ApplyMethod/MoveToTarget count), each script beside its output.
