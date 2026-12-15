# C11 math: reference shots to port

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
