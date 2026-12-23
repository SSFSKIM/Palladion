# C11 math: reference shots to port

**[Finished chapter motion](chapter-motion.md).** A math-only rate
missed broad transitions in the remaining 104 chapters by 81%.
The [science draw](science.md) checks which chapters a standard scene
directory leaves out.

**[Full development motion census](motion.md).** Across all 632 movies,
the unfiltered chapter draw missed total length by 1.05% but broad motion
by 46.55%. The 116-movie panel retains all 106 selections. Count the ten
extremes once, then draw and weight each chapter pair from the remainder.
This tests reference motion, not engine timings.

[manifest.json](manifest.json) freezes **14 whole Manim scenes from 14 chapters**,
not Palladion workloads or timing results. The draw covers 7 development shots
(328.3 s) and 7 holdouts (268.5 s). Keep the narration pauses, ordinary edits
and full transitions when porting; do not turn each into a loop of its busiest
frames. Compare ports with their reference movies before timing them. Report
missing or unfaithful ports rather than substituting convenient shots.

**Tune on development only.** The entire AMC 10 series, including alternate
takes and future ports, is reserved for evaluation after the implementation,
presets and measurement procedure are frozen. Report that split separately;
if its results guide changes it is no longer an independent holdout. This is
one different series, not seven independent styles or a random estimate of
production throughput. Other parts of the project have used this corpus for
correctness work; these are not guaranteed never-before-seen scenes.

## Reproduce from the local reference set

From the repository root (`REF` is the directory containing `index.json`):

```sh
tools/env python3 -I -B perf/c11/panel/sample.py "$REF" | diff -u perf/c11/panel/manifest.json -
tools/env python3 -B -m pytest -q -p no:cacheprovider perf/c11/panel
```

The first command parses source as data and CPU-decodes existing movies; the
tests need no reference set. For a row, look under `<project>/source/` at
`scenes.py` (class and line) and `media/videos/scenes/1080p30/<scene>.mp4`.
Hashes pin those two files, not dependencies or final edits. Matching names
alone cannot prove a movie was made from that revision. The inventory digest
covers the eligible scene records before the draw.

## How the panel was drawn

- Match numbered math chapters in the reference index: calculus AB/BC, real
  analysis and linear algebra for development; AMC 10 for holdout. Require a
  top-level scene with a recognized entry method and a matching 1080p30 movie.
  No pilot, regression, repair-tree or fork draws. Duplicate chapter keys fail.
  A1's precalculus and physics projects are outside those series; calculus AB
  unit 8 chapter 5 is excluded in full. Keep all three as full-video anchors.
- This gives 632 scenes in 53 development projects and 498 in 33 holdout
  projects. Source tags can overlap: camera animation, plot, directly animated
  text/number position, matching transforms and redraw/updater calls. Two
  ordinary slots per split require 2–8 `self.play` sites and a wait or cue
  idiom without the other tags. These are syntax proxies: loops, name reuse,
  inherited behavior and helper calls can mislead. `plays` counts sites, not
  executed plays. Only one holdout camera candidate matched.
- Fill slots in manifest order. Among unused projects with that tag, take the
  smallest SHA-256 of `seed/slot/project`, then of `seed/slot/project/scene`
  within it. This keeps long chapters from getting more chances. Missing slots
  fail. The seed and procedure do not depend on render speed or motion counts.

## What was measured

For each selected movie, FFprobe supplies frame count and video duration
(nominal 30 Hz, not necessarily exact). FFmpeg takes every sixth frame from
frame zero, area-downsampling luma to 320×180. `intervals` counts consecutive
sample pairs with zero (**quiet**), some but <1% (**local**), or ≥1% (**broad**)
of cells changing by ≥16 luma levels. For example the four ordinary scenes
have 344 quiet, 244 local and 9 broad intervals. Small movements, color-only
changes and between-sample activity can disappear; compression can introduce
changes. These are visible-change proxies, not exact holds, dirty regions,
cache hits, render costs or evidence that the SDK supports the shot.

## How representative is the draw?

[Whole chapters and actual revisions](masters.md) extend the reference
evidence beyond individual scenes to published math, physics and chemistry.
This checks video payloads and edit scope, not Palladion throughput.

**Keep the seven development shots as feature tests, not as an average.**
In a census of the same 53 development chapters, 248 of 632 scenes
(39.2%) matched **none** of the slots. No seed could have selected them.
They occur in 51 chapters and account for 420,473 of 1,122,487 video
positions (37.5%). Conversely the two “ordinary” slots came from only
12 scenes (1.9%). That label describes a scripting pattern, not prevalence.
The seven shots averaged 1,407 positions, 20.8% below the population's
1,776 per scene. That is a difference in length, not estimated render cost.

[An unfiltered development panel](population.jsonl) adds two shots per
chapter, 106 whole scenes including 42 without tags. The chapter is the
sampling stratum, not each frame or each take. Rank **all** eligible
scenes in each chapter by SHA-256 of
`c11-math-chapters-v1/<project>/<scene>` and take the first two without
replacement. Never discard a scene because a feature is unsupported;
record a missing port. Leave AMC 10 untouched. This sample adds shots,
not 106 independent productions. The chapters share series and assets.
It contains 44 calculus AB chapters, seven linear algebra, one calculus
BC and one real analysis; it cannot represent the studio's future mix.

As a check on the method, estimate something known: the total number of
video positions in these development movies. For each chapter of N scenes
multiply the two-shot mean by N, then sum. This gives 1,134,221.5,
**1.05% high**. Taking the hash ordering as random, the estimated standard
error is 20,222 positions: sum N(N−2) times the within-pair sample
variance divided by two, then take the square root. Two shots allow this
estimate where one would not. That uncertainty covers the shot draw only,
not generalization, timings, port fidelity or future projects. A close
frame total does not establish a close time estimate.

The same calculation can estimate total cost to render these scenes
separately, once both shots per chapter have faithful ports and comparable
timings. Use paired elapsed-time differences to estimate a change; don't
expand per-scene fps. Keep continuous full productions separate: they
pay different startup costs and can reuse assets across shots.

The frozen file records one row per project with source and selected
movie hashes, FFprobe video frame counts at nominal 1080p30, and a digest
of the sorted (name, frames, movie hash) inventory. No scripts are run.
The first command needs no reference media; the second probes all 632
development movies. Neither command decodes frames or measures Palladion.

```sh
tools/env python3 -I -B perf/c11/panel/population.py
tools/env python3 -I -B perf/c11/panel/population.py "$REF" | diff -u perf/c11/panel/population.jsonl -
```

## How often does the thumbnail miss change?

Use the small proxy for drawing a varied panel, **not for finding reusable
frames**. [The native audit](cadence.jsonl) checks only the seven development
movies. Never use it to prune the timeline. The 7 chapters differ in length;
the following pooled interval counts are descriptive, not production weights.

Of 1,636 complete six-frame intervals, 711 looked quiet in the thumbnail.
At 1920×1080:

- **210** of those 711 changed at the same two endpoints. An additional
  **83** showed change only when looking between the endpoints.
- All 293 changes were local (<1% of pixels). The definition includes even
  one changed pixel, so it is sensitive to compression. At a floor of
  208 pixels (0.01% of the image, rounded up), **70** intervals still
  showed change, with at least one in each shot. At 1,000 pixels, 25 did.
- Example: `S16_Recap`, decoded positions 990–996 (zero-based). At 320
  the largest endpoint difference was 11 luma codes. At 1080p the largest
  was 59; 9,073 pixels changed by at least 16 at the endpoints, and 11,095
  ranged that far somewhere in the interval.

For each interval the span is the per-pixel maximum minus minimum over
seven pictures including both endpoints. It can detect a transient **or**
small steps accumulating in either direction. It is not a concurrent area
of damage, a perceptual score, proof of animation or a GPU cost. Across
9,843 adjacent native pairs, 3,996 had no change at the 16-code threshold
but only 299 had identical decoded luma. Neither measure tests chroma,
raw source pixels, picking IDs or render-key equality.

Each matrix uses quiet/local/broad order for both axes, rows → columns:
`thumbnail_to_native` keeps endpoints fixed; `native_to_span` keeps
resolution fixed. `thumbnail_quiet_span` is the span histogram restricted
to quiet thumbnails. `quiet_changes` lists only nonzero spans within that
subset as [end frame, changed endpoint pixels, changed span pixels].
`native_pairs` includes the trailing partial intervals (27 adjacent pairs
across the seven movies); matrices include only complete intervals.

```sh
tools/env python3 -I -B perf/c11/panel/cadence.py "$REF" | diff -u perf/c11/panel/cadence.jsonl -
```

## Do the executable shots preserve holds?

The audit uses pre-Noto keys, and for nine of the 12 development shots those
of the script that a [native cut](../library/native-cuts.md) has replaced
since. New [CPU identities](../screen30/noto/README.md) do not update this
historical join or repeat the source movie decode.

[Hold audit](holds.jsonl), SDK inputs at `82ab68e85`, release tools
from `353c4da2c` on arm64. Compare adjacent **positions**, never across
shot boundaries. The port side is a one-step CPU-evaluated frame key. The other
side is decoded native luma from the matching source movie, including
compression. Count pixels moving by at least 16 codes in either direction.
`held` and `changed` classify the **key**. Each histogram splits the
**movie** into zero such pixels, (0, 0.01%), [0.01%, 1%) and ≥1%.
Indices are zero-based, naming the second position of a pair. Run
bounds are inclusive. No chroma test, timing or pixel agreement claim.

| Source group | Port key | Pairs | Quiet | Tiny | Local | Broad |
|---|---|---:|---:|---:|---:|---:|
| 12 development shots, 11 chapters | Held | 6,541 | 6,209 | 279 | 53 | 0 |
| Same | Changed | 13,461 | 655 | 2,130 | 8,203 | 2,473 |
| 4 anchor excerpts, 3 chapters | Held | 2,621 | 2,426 | 180 | 15 | 0 |
| Same | Changed | 5,220 | 325 | 1,265 | 3,588 | 42 |

**Every broad change had a key change.** This is weak evidence about
other styles: physics and standing_wave alone account for 2,189 of
the 2,473 broad development changes. And held keys do not imply a static
movie: 53 development pairs changed at least 0.01% of pixels, never
more than two such pairs in succession. These are candidates for
inspection, not proven translation errors. Conversely only 54 of the
655 quiet development pairs with changed keys had byte-identical luma.

### Two long quiet runs with opposite answers

For each of the two longest `longest_quiet_change` runs in development,
include the preceding position and rasterize the port. Neither the
movie's threshold nor the key sequence alone tells us what can be reused.
The native cuts of both shots have the same keys at every position.

- [mvt](../library/mvt/scene.py), 1139–1198: 60 keys, **60 distinct**
  1080p CPU Hybrid64 RGB8 images. No adjacent channel changed by more
  than four codes. Round clipped float RGB with `floor(255*x+0.5)`.
- [linearity](../library/linearity/scene.py#L129), 621–666: 46 keys,
  **one image** within each of four checks: CPU exact area and Hybrid64
  at 1920×1080 and 3840×2160. Every float RGBA byte repeated within
  each check. Position 620 differs in all four. The zoomed dashed
  tangent keeps growing past the viewport: the last path's right bound
  moves from x=2,067 to 23,916 at 1080p. The whole path still crosses
  the viewport, so discarding entirely off-screen objects is not enough.
  This is a reuse opportunity for these color outputs, not a claim
  about IDs, shutter integration, GPU bytes or time saved.

Use the [library release build](../library/README.md), plus `ffmpeg`.
`REF` is needed only to replay the movie audit. Hashes reject changed
movies; port key digests can change with the engine or architecture.

```sh
tools/env python3 -B -m perf.c11.panel.holds "$REF" > "$NEW_AUDIT"
```

To check the two runs independently, use the display-list export and
CPU commands in [render_quality.py](../render_quality.py) at every
position above, one step, `--frames 0 --threads 1` on each list. Compare
SHA-256 within each size and implementation, not between rasterizers.
