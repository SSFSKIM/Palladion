# Spike C, frame values: findings

Measurement spike for the clean-sheet design's sections 4.2–4.4 (the resident scene, a frame's two
inputs, the frame key). The question was whether a "resident scene plus a per-frame block of values"
holds on real packages, what it costs against production, and what the data contract between the
evaluator and the renderer should be. The deliverable is this report and a proposed contract, not a
merge. Everything here was measured against `origin/main` at `69f15f36` (after the seventeenth landing,
before the eighteenth; PR #260 is not in it).

- Prototype: `spikes/framevalues/` on the local branch `spike/frame-values` (C++23, links the
  production evaluator). `src/program.{h,cpp}` is the model, `src/reconstruct.cpp` rebuilds
  production's `FrameSnapshot` from it, `src/variance.cpp` is the analysis of what varies,
  `src/main.cpp` the commands (`verify`, `cost`, `edit`, `sheet`). `tools/` builds the packages,
  the edits, the timed batch and the correctness matrix; `notes/` holds the working notes.
- Hosts: correctness and development runs on `palladion-cpu`; every figure in a table marked "L4"
  is from the L4's CPU under `tools/measure`, one batch, one boot (section 3).

## Verdict

PENDING

## 1. What the prototype does

Opening a package (`Program::open`):

1. Creates production's `SceneEvaluator` (the oracle stays the real thing).
2. Runs the analysis of what varies over all time (`Variance`), a copy of `cpp/eval/src/static_path.cpp`'s
   with one added dependency (section 10). A step outside `maybe` never varies.
3. Evaluates the scene once at `t = 0` (the resident scene). Every node whose steps are all outside
   `maybe` is resident: its records are made once, with their leaves.
4. Lays out draw slots: one per (node, fill | stroke) that can ever draw, in paint order at the
   resident ZIndex.
5. Static generated geometry (a constant curve's sampling, a constant clipped curve, a constant
   `ExprPath`) is narrowed to float32 and hashed once; the package's own path resources keep their
   package hashes.
6. The 3D sections (view, Tier 1) are built once when nothing in them varies.

A frame (`Worker::frame`), per worker thread:

1. One persistent `EvaluatedScene` per shutter step. Only the steps that vary between the worker's
   previous instant and this one run again (`Variance::between(t0, t1)`); a backward, first or random
   step runs all of `maybe`. A frame in which no step ran is the previous frame's description.
2. A geometry step of a generated node first looks in memo M1 (keyed by the values of everything the
   generator reads: step reads, runtime inputs, time where read directly, Choice / MorphProgress /
   Trim / Dash, the curve tolerance's exponent). A view clip looks in memo M2 (the source's value hash,
   the world's bits, the box's bits). Both are bounded, FIFO, keyed by values only, and an entry is
   held by the frames that read it (shared ownership), so eviction cannot free it under a frame.
3. Records are remade only for nodes a step touched this frame; a record is {geometry ref (a package
   resource hash, or the hash of a generated output), transform f32×6, scene map f32×6 when under the
   view group, fill rule, stroke {width, join, cap, miter}, colour f32×4, opacity}, with the entity id
   beside it and outside the key.
4. Leaf = BLAKE3 of the canonical record. Overlay step hash = BLAKE3 over the step's leaves in resolved
   paint order, in one flat pass. Steps collapse when their hashes are equal (exactly today's rule).
   View and Tier 1 are hashed by production's canonical encoding. Frame key = H(view, Tier 1, overlay).

`reconstruct()` turns a frame's description back into production's `FrameSnapshot` bytes from the
records alone; equality of those bytes with `SceneEvaluator::snapshot` on a separate evaluator is the
check on every frame.

## 2. Reproduction

**Every frame of every package, in every mode, reconstructs byte for byte.** The correctness matrix
(`tools/verify_all.sh`; JSON per run in `spikes/framevalues/notes/verify/`) ran 12 packages in 6 modes
each: 1 shutter step in order; 8 steps on 4 threads with both memos capped at one entry (forced
eviction); 1 step shuffled; 8 steps at random access; 1 step with every step treated as varying on
3 threads; and 1 step with the paged key and no unchanged-frame shortcut. That is 72 runs and 59,130
frame comparisons against production's `SceneEvaluator::snapshot` on a separate evaluator: no byte
differs, no frame is refused by one side only, and in every run the prototype's equal-key classes
are production's (no class split, none merged). The morph scene passes with the morph dependency of
section 10, where production itself evaluates every step (its plan is off).

The packages: the four `examples/SUPPORTED` scenes, built at their scripts' defaults; `static_paths`
at 10⁴ paths and W-math (`cpp/ir/tests/py/bench_builder.py`, the W-math-sized scene) from
`perf/workloads`; glyph tiling at 715 and 7,143 copies (10⁴ and 10⁵ `Glyph` nodes; frames 0–119 and
0–23); two composed scenes for what the examples lack, `morph_algebra` (a ReplacementTransform chain
of six MathTex lines and a square → circle → triangle, 47 morph nodes, with Write and Create) and
`camera_grid` (a 2D view group over a grid of lines and 400 marks, zoomed ×3 and panned, with three
HUD paths outside it); and two edited packages (section 4).

Per frame, at one shutter step (frame means over the whole scene; bytes as section 8 defines them):

| package | frames | nodes | steps / in `maybe` | dynamic nodes | draws / dynamic | value block B | changed B | generated drawn B | new generated outputs | key classes | paint-only / changed | repeat frames |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| circle_area | 331 | 5 | 130 / 9 | 3 | 4.3 / 3.3 | 93.0 | 12.7 | 0.0 | 0 | 91 | 87 / 90 | 237 |
| vertex_form | 522 | 36 | 972 / 51 | 19 | 26.2 / 10.2 | 300 | 109 | 3,042 | 713 | 486 | 47 / 486 | 0 |
| expr_surface | 540 | 8 | 208 / 10 | 4 | 2.8 / 2.8 | 295 | 7.5 | 0.0 | 0 | 540 | 0 / 539 | 0 |
| foundation_seams | 1,696 | 40 | 1,040 / 36 | 21 | 24.1 / 8.1 | 330 | 15.0 | 6,367 | 2 | 343 | 263 / 342 | 1,348 |
| morph_algebra | 534 | 133 | 3,724 / 651 | 132 | 30.9 / 30.9 | 1,506 | 115 | 1,683 | 1,510 | 273 | 0 / 272 | 261 |
| camera_grid | 420 | 451 | 11,726 / 449 | 447 | 849 / 846 | 23,688 | 13,705 | 0.0 | 0 | 241 | 0 / 240 | 177 |
| W-math | 2,820 | 2,385 | 62,010 / 2,666 | 2,384 | 2,336 / 2,336 | 65,413 | 7,850 | 0.0 | 0 | 2,820 | 2,726 / 2,819 | 0 |
| static_paths 10⁴ | 600 | 10,101 | 262,626 / 0 | 0 | 20,000 / 0.0 | 0.0 | 0.0 | 0.0 | 0 | 1 | 0 / 0 | 599 |
| glyph tiling 715 | 120 | 10,726 | 278,876 / 0 | 0 | 10,010 / 0.0 | 0.0 | 0.0 | 0.0 | 0 | 1 | 0 / 0 | 119 |
| glyph tiling 7,143 | 24 | 107,146 | 2,785,796 / 0 | 0 | 100,002 / 0.0 | 0.0 | 0.0 | 0.0 | 0 | 1 | 0 / 0 | 23 |
| foundation_seams_plot | 1,696 | 41 | 1,107 / 38 | 22 | 24.1 / 8.1 | 334 | 42.2 | 6,406 | 32 | 373 | 263 / 372 | 0 |
| vertex_form_late | 552 | 36 | 972 / 53 | 20 | 26.4 / 11.4 | 335 | 112 | 3,044 | 713 | 515 | 47 / 515 | 0 |

- *Value block*: the bytes a frame's dynamic values take if sent whole (slot id and the field groups
  its node can change, the order when it can vary, the 3D values); *changed*: the part of it that
  differs from the worker's previous frame (28 B per remade draw); *generated drawn*: verbs and
  points of the generated paths the frame draws; *new generated outputs*: misses of the narrowing
  memo M2 over the run, an upper bound on the distinct outputs made and uploaded (each is uploaded
  once per distinct hash).
- `foundation_seams` draws 6.4 KB of clipped curve per frame, all of it two outputs made once.
  `vertex_form`'s three per-instant `ExprPath`s make at most 1.4 new outputs a frame (713 over 522
  frames), about 3 KB drawn.
- *Repeat frames* are frames in which no step ran (the previous description, reused whole).
  `foundation_seams_plot` has none where its base has 1,348: the analysis of what varies treats a
  curve that reads a value through a read as varying at every instant (section 11), so its geometry
  step runs every frame, and memo M1 returns the same output for 1,665 of its 1,696 lookups.

## 3. Cost against production (L4)

PENDING_COST

## 4. The key contract

**Definition used** (design v3, 4.4): one leaf per active draw, the hash of its canonical record (the
geometry's content hash, then its values); generated geometry counts by the hash of its output, never
by its inputs; only the resolved paint order enters (ZIndex and PaintRank values do not); today's
normalisations (`cpp/eval/src/frame_snapshot.cpp:15-29`) all kept, because the record is exactly a
snapshot draw.

**Partitions.** On every scene, in every mode of section 2, the frames' equal-key classes are
production's in both directions: no class of production's is split by the prototype and none merged.

**Edits** (`tools/make_edits.py`; production and the prototype each key the base and the edited
package, and the frames whose keys are new after the edit are compared as sets):

| Edit (base → edited) | Frames | New keys, production | New keys, prototype | Same frames | Re-keyed by bookkeeping | Missed changes |
|---|---|---|---|---|---|---|
| colour: a ghost curve GREY_D → GREY_C (`vertex_form`) | 522 → 522 | 389 (133–521) | 389 (133–521) | yes | 0 | 0 |
| the same at 8 shutter steps | 522 → 522 | 390 (132–521) | 390 (132–521) | yes | 0 | 0 |
| position: the vertex label moved 0.25 units (shown from frame 271) | 522 → 522 | 251 (271–521) | 251 (271–521) | yes | 0 | 0 |
| an inserted `Wait(0.5)` | 522 → 552 | 0 | 0 | yes | 0 | 0 |
| a late animation on a constant node (the x axis, constant until then, shifts after a rest at the end) | 522 → 552 | 29 (523–551) | 29 (523–551) | yes | 0 | 0 |
| ranks set (z 1, 2 on two nodes, order unchanged) | 522 → 522 | 0 | 0 | yes | 0 | 0 |
| ranks renumbered without reordering (z 1, 2 → 10, 20) | 522 → 522 | 0 | 0 | yes | 0 | 0 |
| a constant plot made read-driven later (`foundation_seams`: y = b·x², b = 1 until a tween to 1.2 at the end of its sequence, frame 1273) | 1,696 → 1,696 | 423 (1273–1695) | 423 (1273–1695) | yes | 0 | 0 |

"Re-keyed by bookkeeping" counts aligned frames whose prototype key changed while production's did
not; "missed changes" the reverse. In every edit the edited package's resident records all equal
records of the base's (16 of 16; 15 of 15 for the late animation) and all of its resources are the
base's by hash (29 of 29; 31 of 31 for the plot), which is what an incremental open would reuse.

Three things in that table are the contract's tests rather than its features:

- **A late animation on a constant node** re-keys only the frames that exist because of it. The node
  was resident in the base package and dynamic in the edited one; its records in the frames before the
  change hash the same either way (a resident record and a remade record are the same bytes).
- **A constant plot made read-driven later** re-keys only the frames from the change on. The curve is
  resident (sampled once at open) in the base and generated in the edit; for frames 0–1272 the base
  draws it from its resident record and the edit from a generated output, and every one of those
  frames has the same key in both, so the two forms of the curve hash equal (**one hash function
  per logical form**, tested directly). No ulp difference could arise in this edit: before the tween
  the curve is `1.0·x·x`, and a product by exactly 1.0 is exact in binary64 and in the interval
  evaluator. An edit that folds a constant inexactly (a value Python computed differently from the
  IR's evaluation) could move a sampled point by an ulp; that frame would then re-key, which is
  correct, since its pixels may differ.
- **Ranks renumbered without reordering** (z 1, 2 against 10, 20) gives zero new keys.

**Groupings never shape the key.** The same frame under two reuse groupings has one key: on every
scene, every frame's key with resident records (the default grouping: static runs made once at open)
equals its key with every step treated as varying (nothing resident, every record remade every frame)
on 3 threads. The key's own tree is fixed by the logical list alone: the default hashes a step's
leaves in one flat pass; the paged variant hashes fixed 64-leaf pages of the resolved list and then the
page hashes (a fixed-fan-out tree, a different but equally canonical function), and reuses a page's
hash only when its 64 leaves are equal to the previous frame's.

**Proposed sectioning.**

| Section | What it holds | What equality recognises |
|---|---|---|
| view | camera steps, exposure | a still camera |
| 3D scene | Tier-1 draws, lights, environment (view-relative, as today) | a still 3D view under a moving overlay |
| card content, one per in-world card | the card's 2D draws in card space | a moving card whose content holds still |
| overlay, one per shutter step | the 2D draws in resolved paint order | equal shutter steps (today's collapse) |
| later: one per isolated group, clip, filter, blend (C2) | that group's draws | an unchanged layer |

The overlay is not cut further by anything the engine chooses (pages, runs of resident draws): those
are private. A section boundary is a node the author made semantic. Today's scenes have none below the
overlay, so a 2D "layer" section waits for C2's isolated groups.

**The flat leaf pass is cheap enough that reuse of partial hashes is not worth having.** BLAKE3 over
the concatenated 32-byte leaves of 2×10⁴ draws costs about 0.1 ms on one core (PENDING L4); the paged
variant, which rehashes only the pages a change touched, was slower whenever changes spread across
pages (W-math at 8 steps: 920 against 248 µs on `palladion-cpu`), and never much faster. A page's
hash is still a possible private optimisation for 10⁵-draw frames; it cannot change a key.

## 5. The generated-geometry class

**5.1 In the IR** (read from `cpp/eval/src/scene.cpp` `run_geometry`/`run_step`, `frame_snapshot.cpp`,
`morph_bake.cpp`, `plot.h`, `expr_path.h`, `curve_clip.h`, `path_ops.h` at `69f15f36`). "Inputs" are
everything the generator reads at an instant; the prototype's M1 key (`Program::geometry_key`) hashes
exactly these, and every frame reconstructs with M1 capped at one entry, so the list is complete on
the scenes measured.

| Source | When it is generated per frame | Inputs at an instant | Output |
|---|---|---|---|
| `ParametricCurve` | it reads Time, or a read that varies, or its world stretch crosses a power of two | its expression; Time if read; the values of the reads it reaches; every runtime input; the tolerance exponent (frexp of `curve_tolerance / stretch`) | adaptive sampling with breaks from the interval evaluator; `complete = false` refuses the frame |
| `SampledCurve` | never | none | the resource's polyline |
| `ExprPath` | `per_instant`: a point reads Time or a read | fixed verbs; Time if read directly; the step's read values; runtime inputs | one point per output pair; non-finite segments dropped at narrowing |
| `Morph` | while MorphProgress varies | MorphProgress (f64) | `morph_at` (straight or Manim's `path_along_arc`); style from `morph_style` at the same progress |
| Warp clip (Geometry track) | while a warp clip runs, unless `warp_fixed` | the clip in force, its local time, its live reads, its captured geometry and frame | the map applied to the captured points |
| Path operations (`trim_mode`, `Dash`) on any source | while TrimStart, TrimEnd or DashOffset vary | the source path, the three values (f64) | `apply_path_ops`; at the identity the resource goes by hash |
| Glyph `Choice` | while Choice varies | Choice (f64 → item) | a resource swap by hash, not new geometry |
| View clip of a curve (`clipped_curve`) | its path, world or stroke reach changes | path, local bounds, world (f64×16), half extents | `clip_curve` in double-double, cut to a box about the view |
| `ParametricSurface` | its expression reads Time or a read | Time, reads, inputs | the GPU kernel (K8); the CPU also evaluates `surface_bounds` every frame (section 11) |

Everything else (transforms, opacity, colours, stroke width, visibility, ZIndex, stroke scale) is a
value over resident geometry.

**5.2 On the packages measured.** `vertex_form`: three per-instant `ExprPath`s, about two generated
draws and at most 1.4 new outputs a frame. `foundation_seams`: two constant clipped curves, made once
and drawn from the memo on every frame. `morph_algebra`: 47 morphs and 20 trims (Write, Create), 3.3
generated draws a frame, at most 1,510 distinct outputs over 534 frames. `foundation_seams_plot`: one
read-driven curve, re-sampled only while its read moves (31 samplings over 1,696 frames). The rest
generate nothing.

**5.3 In the owner's scripts** (static census of 4,239 scenes in 329 videos, `notes/census.md`;
counts only, upper bounds because a scene's sites are summed over its beats).

- **What needs a binary64 or interval decision every frame is small.** A curve whose function reads
  a tracker or time: 72 scenes (1.7%). A growing plot (only the range follows a tracker): 90 (2.1%).
  An area under a moving curve or bound: 56 (1.3%). Together 223 scenes (5.3%), at a median of one
  curve of 130–400 points, about 3.6 KB a frame (p90 7.2 KB, max 95 KB), about 0.3 ms of sampling per
  shutter step on the L4 in the typical scene and 8 ms in the worst, only while the inputs move.
- **Fixed-topology shapes rebuilt from moving inputs are common**: 1,841 scenes (43.4%): segments
  and arrows with moving ends (31.8%), boxes and circles sized by a value (12.1%), polygons (9.6%),
  dashed lines (7.5%), arcs (5.3%), braces (0.8%). The SDK makes them per-instant `ExprPath`s. None
  needs a binary64 decision: their points are values over fixed verbs. Whether the class is 5% or
  45% of scenes depends only on whether these travel as values (points in the value block over a
  resident verb list, or a GPU-evaluated expression) or as generated outputs; the key is the same
  either way (the points are hashed by value).
- **Per-view regeneration is essentially absent**: no grid plane sits under any 2D zoom or pan;
  planes appear at all in 63 scenes (1.5%); axes under a 2D zoom in 5. The deep-zoom plane is a
  capability, not a load this content imposes.
- **Two of the SDK's own choices enlarge the class.** It re-traces a growing plot and a `Create`
  reveal of a plot rather than trimming a resident sampling (`python/palladion/plot/functions.py:361-372`);
  as trims they would leave the per-frame decision class at the 1.7% core instead of 11.7% of scenes.
  And constant plots (884 scenes, 20.9%) and static dashes (476, 11.2%) are written inline into every
  frame's snapshot today and clipped or dashed again each frame; in this model they are resident.
- **Typeset swaps** (a number's `set_value`, a rebuilt `MathTex`) are in 30.2% of scenes. They map to
  glyph `Choice` (a resource swap by hash, a value), which the SDK refuses until the Choice work lands
  (`python/palladion/tex/following.py:180-187`).

## 6. The owner's content per frame

Measured by running a seeded random sample of the owner's rendered scenes under the pinned Manim CE
0.20.1 with rasterizing replaced and every animation's per-frame interpolation left as it is, then
classifying each draw against its own previous state (`notes/change-classes.md`; tools in
`spikes/framevalues/tools/manim_dryrun/`). 99 scenes from 99 of the 331 eligible entries, one scene
each, all at 30 fps: set A (items 0–59, 92,313 frames, aggregate tables only) and set B (items 67–105,
67,403 frames, with per-frame data); items 60–66 were lost to a tooling error, not selected out. The
sample stopped at 106 items of a planned 120 because of host load. Captured frame counts equal the
rendered videos' in 94 of 99 scenes (the rest within 10 frames). Draws are Manim's: every glyph is its
own VMobject, as every glyph is its own `Glyph` node in Palladion.

| Per frame (set A / set B) | |
|---|---|
| draws, median / p90 / p99 / max | 98 / 210 / 1,027 / 1,083 and 101 / 262 / 340 / 433 (the 10³ tail is one 3D scene's surface faces) |
| draw-frames unchanged | 86.7% / 87.1% |
| draw-frames changing style only | 4.2% / 3.6% |
| draw-frames moving affinely (translate, similarity, general) | 7.9% / 8.0% |
| draw-frames needing new geometry (non-affine, count changed, or new) | 1.2% / 1.3% |
| frames wholly static (bit-identical in float32; essentially all inside `wait`s) | 34.5% / 40.2% |
| frames with at least one draw needing new geometry | 31.3% / 25.4% |
| … in such a frame, the share of its draws that need it (median, p90) | 2.2%, 10.0% / 1.9%, 8.2% |
| changing frames whose changes are only style or affine moves (no new geometry, none leaving) | 51.7% / 56.7% |
| frames in which the camera moves | 2.2% / 0.3% |
| **paint-only frames, of the frames that differ from their predecessor** | **8.0% / 10.7%** (bootstrap over scenes, 95%: 6.4–9.8 / 7.1–13.9) |

The paint-only share uses the definition of section 4's geometry part: the drawn list in order, every
drawn draw's points and stroke widths identical in float32, and a draw whose alpha reaches or leaves
zero changes the list. Requiring every paint's visibility to hold as well gives the same numbers.

**Why a changing frame is not paint-only** (set B, 35,991 frames, 89% of its changing frames; a
frame with several causes credited to the first in this order, and to every cause in the second
column):

| Cause | First | Any |
|---|---|---|
| morph (Transform family and other morph-like animations) | 6.9% | 6.9% |
| camera move | 0.5% | 0.5% |
| regeneration (updaters, `always_redraw`, a tracker through an updater, code outside animations) | 24.7% | 25.4% |
| trim (Create, Write and other partial drawing) | 15.6% | 17.0% |
| moving transform (an affine move of a shape) | 49.0% | 76.2% |
| new or removed draw that nothing above explains | 0.3% | 19.0% |
| other (a stroke width or visibility change) | 3.1% | 3.1% |

Regeneration is concentrated: in 6 of the 39 set-B scenes it is the first cause of more than 70% of
the changing frames, while the median scene regenerates in 0.3% of its frames. Updaters that rebuild
number and text labels make 88% of the new draws (82% of them glyphs: in Palladion, glyph `Choice`).
Write accounts for 82% of the draws whose point count changes (a trim of a resident outline here).

What this means for the model:

- **Its premise holds strongly.** A frame of the owner's content is mostly what the previous frame
  was: 87% of draws unchanged, a third of frames wholly static. Per changing frame about 12% of draws
  change values over resident geometry and 1–2% need new geometry; the per-frame block is
  proportional to that, not to the scene.
- **Coverage reuse on paint-only frames (design 4.7, lever 2) pays little on this content**: about
  one changing frame in ten. The common change is an affine move (76% of the frames that are not
  paint-only contain one), which changes coverage. Whole-frame reuse by key (the static third) and
  per-draw reuse of resident geometry under a moved transform are the levers this content rewards.
- **The model's worst cases are rare here.** A camera move is 0.3–2.2% of frames; whole-scene
  regeneration is a minority of scenes. The morph scene and the camera scene of section 2 are
  stress cases, not typical ones.
- **The examples undersell the load**: the owner's frames hold 4 to 40 times the examples' draws.

## 7. Opening and editing

**A contact sheet after an edit** (12 evenly spaced frames of a package opened cold: read and verify,
create or open, the frames and their keys; L4, best of 5):

PENDING_SHEET

- **Opening is never slower than production's path, and the sheet is faster on every package.** The
  prototype pays production's evaluator creation and then its own open stages (the analysis of what
  varies, one resident evaluation, path ids, slots and records, the 3D sections); it wins them back
  on the frames.
- **What dominates opening at scale is production's, not the model's.** At 10⁵ glyph nodes, creating
  the evaluator and verifying the package on read are most of the sheet; the model's own stages
  (resident evaluation, sections, analysis, slots and records) are a fraction of creation (section
  3's open table). A sampling profile of creation at 7,143 copies is per-node work throughout: the
  reflection walker over each node's table, `read_graph`, `NodePrep` construction, node-name strings.
  All of it is indexed by node and depends on that node's own table and reads, which is what makes
  an incremental open by content hash possible: after an edit, prepare only the nodes whose table or
  reads changed.
- **After an edit the old and new packages share almost everything by hash.** In every edit of
  section 4 all of the edited package's resident records equal records of the base's and all its
  resources are the base's. An open that is incremental by hash would therefore evaluate and upload
  only the changed nodes; the prototype does not do this (it opens the edited package whole), so the
  sheet figures above are the cold cost, an upper bound on the edit loop's.
- **A second job on the same package** needs no open at all when residency is kept by package hash
  and runtime-input values: the prototype's open is a pure function of the two (its resident state is
  made from the package and the inputs only, and the reproduction holds whatever order frames are
  asked in). Not measured as a daemon.
- **Lazy residency** (realize a resident record at its first use) is not built: the prototype makes
  every resident record at open. Its cost is small next to creation (slots and records at 10⁵ draws
  are tens of ms against hundreds for creation), so laziness matters less than making creation
  incremental.

What the edit loop gains: frames after the open cost microseconds rather than production's
milliseconds at scale, so a sheet's cost becomes its open's. What it loses: nothing measured; the
model's extra open stages are smaller than what it saves on twelve frames in every package.

## 8. The proposed contract

What the evaluator hands the renderer, in three parts, every one of which the prototype realises and
`reconstruct()` turns back into production's snapshot byte for byte. Binding below means: the key and
the pixels depend on it, so changing it is an epoch change. Everything else is the engine's choice.

**8.1 Logical form (binding).** A frame is exactly today's flat `FrameSnapshot`, canonical by value,
with every normalisation of `cpp/eval/src/frame_snapshot.cpp:15-29` kept: a package path resource goes
out by its hash only where its path operations are the identity at every shutter step, else inline;
a draw, card or light that cannot show is left out; opacities and alphas clamped to [0, 1] with NaN
as 0; a stroke draw is NonZero; the miter limit only for a Miter join; the sentinel camera when there
is no 3D; per-step vectors collapse to one entry exactly when bit-identical. A draw's transform is its
chain composed in binary64 on the CPU and narrowed once to float32; a draw's opacity the clamped
binary64 product of its own and its ancestors', narrowed once; whether it shows (the float32 product of
its colour's alpha and its opacity is nonzero, `cpp/render/tier0/src/overlay.cpp:139`) follows from
those float32 values. Paint order: siblings by (ZIndex, then
PaintRank once AD17 lands), stable in node order, NaN as 0, a node before its children; only the
resolved order is in the form.

**8.2 Resident (per opened package and runtime-input values; private).**

- Geometry by content hash: the package's path resources (their package hashes) and the static
  generated paths (a constant curve's sampling at the view's tolerance, a sampled curve, a constant
  `ExprPath`, each cut to the view where clipped), narrowed to float32 in local coordinates, hashed by
  the same function as per-frame generated output (BLAKE3 over verbs and points), so a curve has one
  hash whether it is resident or generated.
- Draw slots: one per (node, fill | stroke) that can ever draw, in paint order. A slot whose node has
  no step in `maybe` carries its whole record and leaf, made once.
- 3D: meshes and kernels by hash; the view and Tier-1 sections whole when nothing in them varies.
- Kept by package hash and runtime-input values, so a second job on the same package and inputs
  opens nothing (section 7).

**8.3 Per frame.**

- **Records** of the dynamic slots, remade only for nodes a step touched this frame. A record is
  {geometry ref, transform f32×6, scene map f32×6 (under the view group only), fill rule,
  stroke {width f32, join, cap, miter f32} (stroke draws only), colour f32×4, opacity f32}: 80 to
  114 bytes in canonical form (`DrawRec::finish`). The entity id travels beside it, outside the key.
  The geometry ref is a package resource hash or the hash of a generated output.
- **The value block** (what crosses to the GPU when the frame is not a repeat of the previous one):
  per dynamic slot drawn, the slot id and the field groups its node can change (transform 24 B,
  scene map 24 B, paint 24 B, geometry ref 4 B, or a 32 B hash on a resource swap); the resolved
  order (u32 per active draw) only when a ZIndex can vary; 3D values (model matrix 64 B per step,
  material, kernel parameters, camera steps). Sizes measured: section 2's table.
- **Generated geometry**: `{hash, verbs u8[], points f32×2[] local}`, uploaded once per distinct
  hash. Found privately by the values of the generator's inputs (M1: everything a geometry step reads;
  M2: the source's value hash, the world's bits, the box's bits), bounded; an entry is held by every
  frame that reads it until that frame completes.

**8.4 Key (binding).** Leaf = BLAKE3 of the canonical record. An overlay step's hash is over its leaves
in resolved paint order; steps collapse when their hashes are equal; view and Tier 1 are hashed by
today's canonical encoding (or, when they gain leaves, by the same rule); frame key = H(view, Tier 1,
overlay steps); the render key adds the preset and the epoch as today. Sections as proposed in
section 4. Anything grouped for reuse (resident runs, pages) has at most a private hash.

**8.5 What CPU consumers read** (`g1` section 6).

| Consumer | Reads |
|---|---|
| Lint `OFF_FRAME`, the layout dump | `EvaluatedScene`; the workers' persistent per-step scenes are `EvaluatedScene`s, so lint over every frame can ride the incremental evaluation; at listed frames `SceneEvaluator::evaluate(t)` as today |
| Overlay to PDL (K4's exact reference), `pld-ir snapshot`/`keys`, K4's closed-form fixtures, `pld-w3d`'s hand-built snapshots | the flat `FrameSnapshot`, reconstructed from the description; a hand-built snapshot converts to a description with every draw a resident record |
| The delegate's reuse, the frame cache, `palladion keys`, C6's pins | the frame key only |
| Picking (entity buffer) | the entity ids beside the records |
| The self-check mode | the full path (`EvaluatedScene(t)` and a flat snapshot) on a separate evaluator, compared byte for byte, as `pld-fv verify` does |

`EvaluatedScene(t)` stays a query on the evaluator, not something the renderer reads.

**8.6 The anchor (design 4.3 rule 5; trunk's `K5.d`, not yet on `main` when this was measured).**
A draw reaches the GPU in anchor form, `px = M·(p − a) + b`, with `a` a float32 local point in view
and `b` computed on the CPU in binary64. In this model the anchor is a per-draw value of the record:
`(M f32×4, a f32×2, b f32×2)` replaces the transform's f32×6, made on the CPU with the rest of the
record, resident with it while the view and the node's values hold, remade with it when they change.
It enters the key only through the record it produces: the leaf hashes the float32 `a` and `b` the
renderer reads (and, for a path regenerated about the anchor under rule 5b, the output points, by
the output's hash), never the procedure that chose it or any memo of it; M1 and M2 take `a`'s bits as
one more input value, privately. Two conditions keep that true and cheap:

- **The anchor must be memoryless**: a function of the view and the node's values at that instant
  only. An anchor kept from the previous frame until it drifts out of range (hysteresis) would make a
  frame's bytes depend on the order frames were produced in, which breaks random access, the
  any-order tests and the key's purity.
- **It should be snapped** (a coarse grid in the node's local space, its spacing set by the scale),
  so that ordinary camera moves leave it in place. Then only `b` changes when the view moves, the
  resident points `p` stay resident, and the GPU's `p − a` is exact for points near the anchor. If
  `K5.d` instead re-bases inline points on the CPU (`p − a` in binary64, then narrowed), an anchor
  that moves with every camera step makes every inline draw under a moving view a new generated
  output each frame; snapping bounds that to the frames where the anchor jumps.

The reproduction check is to be re-run after a rebase onto the nineteenth landing with `K5.d`; the
prototype's `reconstruct()` must then emit the anchored form, and its records gain `a`.

## 9. Where the model breaks or does not pay

Nothing broke: no frame, mode or edit gave a byte difference, a merged class or a bookkeeping re-key.
What follows is where the model costs most, or saves least, and what each case costs on the owner's
content.

1. **A 2D camera move remakes every record under the view group.** Inheritance is resolved on the
   CPU in binary64 and narrowed once (8.1), so a moving view group changes every descendant's
   transform, and every such draw's record and leaf is made again each frame. `camera_grid` (about
   850 draws, 846 of them under the moving group) is the scene with the smallest gain (section 3).
   On the owner's content the camera moves in 0.3–2.2% of frames (section 6), so this is a rare
   case, not the common one.
2. **An inherited value fans out.** A group's opacity (FadeIn/FadeOut of an equation) or a group's
   transform (`.animate.shift` of a VGroup) remakes every member's record: a 40-glyph equation
   fading in is 40 records a frame. Style-only and affine draws are 4% and 8% of the owner's
   draw-frames (section 6): the commonest change after none.
3. **Tier-1 model matrices are view-relative** (`cpp/eval/src/frame_snapshot.cpp:13-14`), so any
   camera translation changes every 3D record; with a moving 3D camera the whole Tier-1 section is
   made every frame. In `expr_surface` the 3D view changes on every frame (no frame has a still
   view and Tier 1).
4. **A ZIndex that can vary forces the order to be resolved every frame** (a traversal of every
   node). None of the packages measured has one, and how often the owner's scripts animate
   `z_index` was not counted.
5. **"Varies at some time" is coarse in morph-heavy scenes.** In the morph scene 132 of 133 nodes
   are dynamic somewhere, so almost nothing is resident; the savings come from the per-frame
   analysis (`Variance::between`) and from remaking only the records of nodes a step touched, not
   from residency. A finer residency (per interval of the timeline, not all time) would make most
   of those nodes resident between their animations; not built.
6. **Regeneration-heavy scenes are at the floor.** In 6 of 39 sampled owner scenes most changing
   frames regenerate geometry (`always_redraw` plots, updaters that rebuild labels). There M1 never
   hits (its inputs change every frame) and the model is evaluation plus generation per frame, the
   floor of section 3 ("every step and record made every frame, no memo, random access"), which is
   still no slower than production.
7. **Per-worker state.** The prototype gives each worker a full `EvaluatedScene` per shutter step
   (about 1.4 KB per node per step): some 150 MB per worker and step at 10⁵ glyph nodes, 4 GB for
   the L4's 28 workers at one step. A real implementation holds per-worker state for the dynamic nodes only (the resident
   part is shared and read-only); the prototype does not, and its per-worker setup is inside the
   thread-scaling figures.

**Carrying a shared camera or group value by reference (not built).** For cases 1 and 2 the record
could hold the draw's resident part (its local chain below the group, already a binary64 product
narrowed once, or its own opacity) and a reference to the group's value, with the composition done
where the draw is consumed (on the GPU, per draw or per vertex). A camera move would then change one
value a frame, not 850 records, and the leaves under the group would hold still, so the key would
section naturally by group. Two rules stand in the way, and both are in 8.1. First, exactness: a
draw's transform is the binary64 product of its whole chain narrowed once to float32; composing two
float32 factors on the GPU gives a different float32 in general, so pixels change from today's (once,
at an epoch) and, worse, two draws that abut exactly because one code path composed both would stop
abutting if one is composed by reference and the other is not, and deep zooms (a 10³ scale over
local coordinates of 10⁻³) lose the precision the binary64 product exists for. Emulating binary64
on the GPU (float-float) rounds twice and does not equal the CPU's binary64-then-float32 in every
case either, so it needs a registered tolerance or a proof per case. Second, the key's logical form:
records would hold factors instead of products, so the key would change from "by value of what is
drawn" to "by value of what is drawn, as factored by the scene's groups"; that is still independent
of the engine's bookkeeping only if the factoring is semantic (an authored camera or group, never one
the engine chose), and it gives a picture two keys when the same product is reached by two
factorings (a cache miss, not an error). Group opacity has the same shape plus one more condition:
whether a draw shows is decided from the float32 of the clamped product, so presence must stay a CPU
decision made on the product even if the multiply moves. **Recommendation: don't.** Remaking a record
and its leaf costs about 0.25 µs per draw on one core (`camera_grid`, development figures), so a
camera move over 10⁴ draws is about 2.5 ms of CPU per frame, spread over frames in parallel, while
the value block it sends is already small (W-math 7.8 KB a frame). Revisit only if a workload whose
frames are dominated by a moving camera over many draws shows record making as the bound.

## 10. Morphs: an independent cross-check of PR #260

The design (4.4) assumed that a package with a morph cannot take the static path because a morph
writes its style at its geometry step (`cpp/eval/src/static_path.cpp:148-153` on `69f15f36`). On the
evaluator as it stands that is not so: a morph node's five style properties (FillColor, FillOpacity,
StrokeColor, StrokeOpacity, StrokeWidth) are each their own property step, whose base value reads the
node's MorphProgress (`Impl::base_value` → `morph_style`). What the analysis of what varies lacks is
that dependency, and nothing else.

The prototype's `src/variance.cpp` is `static_path.cpp`'s analysis with that one dependency added (a
morph's style step varies wherever its MorphProgress step does) and without `static_plan.off`. With
it, the morph scene (47 morph nodes, a ReplacementTransform chain of six MathTex lines and a
square → circle → triangle, plus Write and Create) reconstructs byte for byte on every frame at 1 and 8
shutter steps, in order, shuffled, at random access, on 4 threads with the memos capped at one entry,
and with every step treated as varying; its key classes equal production's (which evaluates it in
full, its plan being off).

PR #260 (`c3/v1-morph-static`, `faf7a5ff`, accepted for the nineteenth landing) makes the same change
in `static_path.cpp`: the same dependency (`is_morph_style` steps follow `MorphProgress`) and the
removal of `off`, with no change to evaluation. This spike reached it independently and is a second,
independent check of it on a different scene, with a different harness (byte equality of whole
snapshots against a full evaluation, rather than replay frames). The redesign does not have to make
this change; it inherits it from trunk.

## 11. Production observations

None of these is a correctness defect on `main`; each is something the redesign should not carry over.

- **`surface_bounds` runs on the CPU every frame for a time-varying `ParametricSurface`**
  (`cpp/eval/src/scene.cpp:1689`, an interval evaluation over the parameter grid), though no render
  consumer reads a surface's bounds; only lint and the layout dump would. In a design where the GPU
  kernel (K8) makes the surface, this is pure per-frame CPU cost (on `expr_surface` it is most of the
  evaluation that remains). It should move to the consumers that need it, at the frames they ask for.
- **The within-frame clip memo matches its source by pointer** (`cpp/eval/src/frame_snapshot.cpp:198-207`).
  It is correct where it is (inside one frame, every step's scene keeps its paths alive) and must not
  be lifted across frames as it is: the prototype's M2 keys the same reuse by the source's value hash,
  the world's bits and the box's bits instead, and held byte identity with the memo capped at one entry.
- **A curve that reads a value is treated as varying at every instant.** `NodePrep::curve_time` is set
  when a curve "reads time, itself or through a read" (`cpp/eval/src/scene_impl.h:175`), and the
  analysis of what varies counts its geometry step as varying over every span
  (`cpp/eval/src/static_path.cpp:105`), however briefly the read's source moves: production's static
  plan reruns it at every shutter step, and in the model no frame of such a scene is ever a repeat.
  The last-sampling cache (and the prototype's M1) keeps it from re-sampling, so the loss is the
  skipped work, not the sampling: `foundation_seams` with its plot made to read a value tweened only
  at the end has no repeat frame, where the base has 1,348 of 1,696. Deciding a read-driven curve's variation
  through the steps it waits on (as every other read is decided), and keeping `curve_time` for a
  direct read of Time, would restore them. Read-driven plots are in 1.7% of the owner's scenes and
  growing plots in 2.1% (section 5).
- **The comment at `static_path.cpp:148-153` is stale** (a morph does not write its style at its
  geometry step; section 10). PR #260 removes it.
- **Call history.** `plot.cpp`, `expr_path.cpp`, `curve_clip.cpp` and `path_ops.cpp` hold no static,
  thread-local or atomic state. The two caches inside generators are keyed by the exact bits of their
  inputs (the morph's last path by its progress, `MorphPrep::Data::last`; a read-driven curve's last
  sampling by its read values, runtime inputs and tolerance exponent, `NodePrep::LastSampling`). No
  output depended on call history on any scene measured (section 2's shuffled, random-access,
  threaded and capped runs).

## 12. What remains provisional

- **Thread scaling of the model is a lower bound.** Each prototype worker copies the whole resident
  scene per shutter step when it starts, and that setup is inside the frames-per-second figures; a
  real implementation shares the resident part read-only and holds only the dynamic nodes per worker
  (section 9, case 7).
- **Incremental and lazy opening are argued, not built.** The open measured is production's creation
  plus the model's stages, cold; the reuse after an edit is measured as what is shared by hash, not
  as a faster open.
- **The renderer's side is not tested.** The prototype proves the description is complete (it rebuilds
  production's snapshot) and what it costs to make; whether the GPU layer can consume records by
  reference, and how fast, is spikes A and B's.
- **Trunk moves under it.** PR #260 (section 10) and `K5.d`'s anchor (8.6) change the evaluator and
  the snapshot writer the prototype compares against. The reproduction check must be re-run on the
  nineteenth landing with `K5.d`; the anchor's cost (a per-draw `a` and `b`, and regeneration about
  the anchor for paths with large local coordinates) is not measured.
- **The owner's content is measured in Manim's terms.** Mapping Manim's drivers to Palladion's
  mechanisms (trim, morph, regeneration, Choice) is a judgment stated in the notes; the census is a
  static read with upper-bound counts; the dry-run sample is 99 scenes, with the cause split over 39.
- **Not covered by any package:** a ZIndex that varies, PaintRank (AD17 had not landed at the base),
  C2's isolated groups, clips, filters and blends (the proposed sections for them are untested),
  Tier-1-heavy 3D (only `expr_surface`), warp clips, and glyph `Choice`.

## Reproducing

From the checkout root of the spike branch, inside `tools/env`:

```
cmake --build build/release --target pld-fv
spikes/framevalues/tools/build_packages.sh            # fv-out/pk/
python3 spikes/framevalues/tools/make_edits.py        # fv-out/edits/, then build_packages.sh name:path ...
spikes/framevalues/tools/verify_all.sh fv-out/verify  # section 2 and the edits
tools/measure spikes/framevalues/tools/l4_batch.sh fv-out/l4   # section 3, on the measuring host
python3 spikes/framevalues/tools/summarize.py fv-out/l4
```
