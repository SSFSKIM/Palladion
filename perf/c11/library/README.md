# Executable development and anchor shots

Use `tools/env python3 -B perf/c11/suite.py` to list the trusted inputs.
`--check` builds and verifies each package and evaluates every frame;
`--edits` also builds the corresponding revision. Optional names select
shots. These probes require the release tools. They neither render nor time
anything; a missing input or failed build is a gap and the command exits
nonzero. They do not fetch assets or synthesize speech.

```sh
tools/env cmake --preset release
tools/env cmake --build --preset release --target palladion palladiond pld-ir
tools/env python3 -B perf/c11/suite.py --edits
tools/env python3 -B perf/c11/suite.py --edits illustration physics
```

The 31 timelines cover **44,139 positions**, and the edits
repeat those durations. An edit, repeated take, resolution or sample
count is not another workload. Count the five in-tree examples together
as one origin, and keep shared art families (including Fluent Emoji, also
used by W-illus) visible. The 23 origin groups and ten asset labels
are organizational, **not** a count of independent productions. The
[reference panels](../panel/README.md) are separate: selecting an existing
movie is not a port. A null visual match means this report does not
certify fidelity.

Nine shots are [native cuts](native-cuts.md), which anchor their actions
in frames: `area_scale`, `linearity`, `mvt`, `projectile`, `recap`,
`row_swap`, `standing_wave`, `tangent` and `tetrahedron`. Each also
answers to its name with `_native` appended, which committed records and
pages use. The two names are one shot, and a selection takes only one of
them. Records and pages made up to `60c9de8e6` mean another script by the
plain name: the shot as it was timed by Manim's frame clock, with the same
movie, edit and length. That commit has those nine scripts, and is the last
whose SDK can build them.

The [opaque classroom](classroom/README.md) adds one artist-built set
and a moving camera. With it and
[One raindrop](#a-film-that-never-holds-still) the development subset
covers 27 timelines and 1,156.1 seconds. Keep earlier coverage
fractions with the inventories they measured.

## A film that never holds still

[One raindrop](raindrop/scene.py) is a thirty-second illustrated film at
60 frames per second: six scenes with a cut between each, 1,800 frames and
1,800 different pictures. [Cross-pollination](illustration/scene.py) was
the library's only illustration that isn't a lesson. It lasts six seconds,
holds about a fifth of them, and moves its paths without ever reshaping
one, so it could not tell what a renderer does with an illustrated film.
The art is original and all in the script. Colours are flat: the engine
has no gradient fill yet, so a sky is a stack of bands.

What each asks of a renderer, one frame in thirty. The counts are of
evaluated frames; nothing is drawn or timed:

```sh
tools/env python3 -B -m perf.c11.load illustration
tools/env python3 -B -m perf.c11.load raindrop --parts 330 330 300 360 270 210
```

| Median in view | Paths | Points | Ink, in frames | Reshaped | Only moved |
|---|---:|---:|---:|---:|---:|
| Cross-pollination | 1,034 | 22,520 | 1.07 | 0% | 67% |
| **One raindrop** | **1,655** | **23,161** | **12.1** | **43%** | **54%** |
| the sea at dawn | 1,538 | 23,309 | 12.4 | 45% | 50% |
| inside the cloud | 1,478 | 23,189 | 13.8 | 32% | 67% |
| storm over a forest | 1,728 | 22,552 | 12.4 | 57% | 42% |
| a town on the river | 1,764 | 23,139 | 9.1 | 28% | 71% |
| under the sea | 1,727 | 22,858 | 8.7 | 62% | 31% |
| the planet | 1,634 | 22,974 | 8.4 | 39% | 60% |

Ink is the summed area of the fills inside the frame, so 12 means that a
pixel is painted twelve times on average. Reshaped paths have other points
than one frame earlier; the share is the mean over the sampled frames. Two
openings are lighter than their scene: the storm's first second, before
the camera has come down to the trees (1,320 paths and 16,700 points at
the least), and the planet's, seen from close by (830 and 13,600).

- The new core draws all 1,800 frames on a software Vulkan device with
  validation on, at 320 × 180, by today's 2D pass and by `coverage2d`: none
  refused, none reused.
- Its registered edit slows the mill wheel, 52 of the 1,760 paths in view in
  the town. It changes 359 positions, all in that scene.
- The film is 11,531 paths. On `palladion-eng2` Python takes 2.0 s to build
  it and 1.6 s to write its 20 MB wire file, before the engine starts. That
  needs the build's `palladion_expr` and `palladion_wire`: on Python's own
  expression nodes and writer the same took 14 s.

## What the edits exercise

The [Noto Serif recording](../screen30/noto/README.md) covers the
initial 23 shots and their edits. The table below is historical.

One shutter step. Verified by `pld-ir` on the SDK of `9cab1df93`
(`four_shapes`, `flask` and the four anchor excerpts with the release tools
from `353c4da2c`). The rows of the nine native cuts are from the records of
[their comparison](native-cuts.md).
“Shared” and “new” count distinct frame keys of the edit present and
absent in the original. “Changed” counts positions whose key differs from
the original *at the same position*. A new key can cover many positions.

| Shot | Positions | Edit | Changed | Shared | New |
|---|---:|---|---:|---:|---:|
| vertex_form | 522 | rider endpoint | 131 | 391 | 96 |
| camera_pixels | 180 | zoom during follow | 59 | 106 | 45 |
| circle_area | 331 | title wording | 331 | 0 | 91 |
| expr_surface | 540 | ripple frequency | 540 | 0 | 540 |
| foundation_seams | 1,696 | key-light intensity | 468 | 268 | 75 |
| illustration | 360 | butterfly approach | 89 | 197 | 89 |
| raindrop | 1,800 | mill wheel speed | 359 | 1,441 | 359 |
| physics | 1,110 | listener speed | 931 | 116 | 925 |
| cube_shell | 180 | light intensity | 149 | 1 | 120 |
| recap | 1,439 | fourth gloss | 762 | 450 | 306 |
| four_shapes | 1,584 | highlight opacity | 569 | 456 | 358 |
| unit_circle | 1,854 | point radius | 1,854 | 0 | 1,265 |
| experiment | 1,221 | electron emission seed | 1,069 | 116 | 1,066 |
| flask | 1,520 | wall-hit ink | 878 | 641 | 876 |
| discs | 2,280 | cutting plane opacity | 185 | 1,102 | 185 |
| formula | 2,490 | shaded area opacity | 2,447 | 35 | 1,209 |
| tetrahedron | 872 | electron lobe ink | 756 | 103 | 715 |
| linearity | 2,394 | result highlight padding | 57 | 1,157 | 57 |
| tangent | 2,400 | pulse scale | 47 | 665 | 24 |
| mvt | 2,115 | point radius | 460 | 1,350 | 416 |
| area_scale | 625 | square fill | 579 | 43 | 290 |
| row_swap | 1,412 | parallelogram fill | 1,412 | 0 | 630 |
| projectile | 3,025 | subject ink | 2,978 | 47 | 2,089 |
| standing_wave | 1,518 | sum stroke width | 1,262 | 255 | 1,159 |

- [The five example scenes](../../../examples/SUPPORTED) are integrated
  workloads. Two require the locked audio blobs of `ci/blobs/k9.json` in
  the local blob store. That speech drives their solve; this does not
  establish audio in the delivered video. The measured change to a
  single title reaches **every** frame in its scene. A small visual
  edit is not necessarily a small frame-cache invalidation.
- [Cross-pollination](illustration/scene.py) is an original illustrated
  shot. Its five parallax planes and independently animated wings include
  2,217 paths. The approach edit changes positions 181–269, not the
  surrounding holds. It uses solid inks and selected MIT-licensed
  geometry, not arbitrary SVG filters, masks or gradients.
- [The moving listener](physics/source.json) is a complete visual shot
  adapted from an existing AP Physics 2 lesson. All 115 tally increments
  follow the reference. The silent visual track uses Noto Serif at
  the authored sizes. Ink extents are tested, not pixel identity.
- [Cube Shell](cube_shell/scene.py) is the original C12 development lesson
  on 6³ − 5³ = 91 (generator blob `d31be965d`, private trial `3ec62bed0`).
  It places 216 translucent copies of one indexed cube. One second each:
  hold, change key intensity, rotate the light, move a corner, orbit,
  hold. A separate ID edit inserts a tracker before the surfaces: the
  opening snapshot changes with unchanged color keys. Lighting is sampled
  at shutter opening here. This is not evidence of per-step lighting,
  native reuse, or coverage of opaque geometry.

Two development shots from the frozen math panel now have executable
ports. Both match the source frame counts and keep the narration gaps,
but deliver silent visuals. Neither is a new holdout.

- [Five-move recap](recap/source.json) exercises writing text, equations,
  staggered placement and a group pulse. [Its page](recap/README.md)
  says how it is timed. The following raster findings are for the earlier
  script, before Noto Serif, when the substitute face was lighter.
  The CPU display-list exporter cannot represent 40 pulse frames with
  fractional colour codes. These have direct CPU raster checks at 1080p,
  not exact-area comparisons. The pixel overlap with the movie is poor
  even where the content, timing and overall layout agree.
- [Four Shapes](four_shapes/source.json) draws a plot, sign cards,
  highlights and interval cuts. Its docstring lists the SDK refusals and
  the clock adaptations. Glyph outlines differ during writes.
  The late opacity edit changes a key before the first highlight has
  visible length; a changed frame key need not imply changed pixels.

### Thirteen more shots from SDK discovery

These are adaptations of the owner's lessons, deliberately selected to
exercise SDK gaps, **not** a random draw or replacements for unported
panel entries. **Four are anchor excerpts**: unit_circle, experiment,
discs and formula share the three A1 master projects. Keep these out
of both tuning and independent evaluation; results on them do not
validate the full productions. The other nine are development shots;
count both determinant scenes together. All 13 are silent.
Each `source.json` identifies the
input translation before packaging (a native cut's, that of the script it
replaced) and the reference source and movie by SHA-256.
Compare by position: the video packet counts agree with
the built frame counts, and the largest departure of sorted presentation
timestamps from a 30 Hz grid starting at the first packet is under 0.07
frames. Only unit_circle's reference is 720p; the rest are 1080p.
The catalog separately hashes what actually runs, including the flask
initial conditions and cues and the compressed disc geometry.

These measure **the scripts as written**, including build work. Eight are
native cuts. The docstrings of the other five describe the SDK as of
`b60c79f4b`. A change to one of their workarounds is a workload change, not
an engine speedup.
Keep fidelity issues visible when picking shots:

- [unit_circle](unit_circle/scene.py) uses expressions for live triangle
  branches and readouts. [experiment](experiment/scene.py) steps the
  electron cloud in Python and samples its tables. [flask](flask/scene.py)
  bakes collisions and drives a trail from a segment pool, with a separate
  pass for the hit counter. Its chaotic simulation diverges between arm64
  and x86-64; do not pool its pictures across architectures. The
  hand-written He/CO₂ fade also accumulates rotation instead of resetting
  from the initial group on every frame. C3's bake-admission comparison
  against Manim CE 0.20.1 reported a 39.7 px discrepancy at frame 38 of
  that fade. This port measures work, **not** visual parity. Replacing
  the workaround changes the benchmark input; regenerate both packages
  and frame-key streams before comparing new producer decisions.
- [discs](discs/scene.py) uses unlit translucent surfaces, tubes for axes
  and projected strokes while the camera is stationary. No checkerboard;
  not a lighting reference. [formula](formula/scene.py) substitutes
  replacement morphs. [tetrahedron](tetrahedron/scene.py) samples two baked
  charge trajectories, turns by a tracker and depth-sorts projected shapes;
  it is a 2D workload, not native 3D.
- [linearity](linearity/scene.py) manually restores a roughly 95× camera
  zoom. [tangent](tangent/scene.py) drives its dot, line and readout from
  one tracker and morphs the last reading into the answer.
  [mvt](mvt/scene.py) builds its moving tangent and number from expressions.
  Its ink overlaps the movie's by only 75%.
- [area_scale](area_scale/scene.py) applies a matrix to a group containing
  a plane. [row_swap](row_swap/scene.py) uses replacement arcs. Its number
  placement and morph interiors differ from the movie's, and its area
  readout stays yellow where the movie's turns red: the colour is on a node
  that draws nothing. Committed records hold the scene by its digest, so it
  is left as it is.
- [projectile](projectile/scene.py) trims one curve for the flight's trail and
  drives the slow replay from a tracker. [standing_wave](standing_wave/scene.py)
  drives its waves from a tracker of their phase; its displacement arrows
  hold their pose through the fades, as the movie's do. Both overlap the
  movie's ink by over 98%.

### Mixed camera and deformation

[Volume](volume/README.md) adds 1,103 positions. Count the determinant
origin once across Volume, area_scale and row_swap. The comparisons
below predate this addition.

## How much would a retained picture help?

The counts below are from before `60c9de8e6`: those of the nine native cuts
are of the scripts they replaced.

Run `tools/env python3 -B perf/c11/suite.py --retention`. This is a
**key replay**, not a renderer or measured cache speed. Only the first
use of each distinct edit key can count as a hit from the original.
Assume one size and setting within a replay, with no sharing below a
whole picture. Payloads are tight, excluding pitch, alignment, placement,
metadata, IDs and scratch. Pre-transform linear RGBA32F, packed sRGB8
with alpha and video-only NV12 are different products, not interchangeable
ways of serving one consumer.

At 1080p the 391 common keys of the vertex_form late edit would occupy
12.97 GB, 3.24 GB and 1.22 GB respectively. Even enough space to keep
the common keys need not suffice. Compare three policies on the actual
ordered keys. Read/write LRU admits misses while replaying from the
start. The other two keep only the most recently used or first distinct
originals, without replacing them on edit misses. The upper bound allows
advance knowledge of the edit.

| Edit and slots | LRU | Keep recent | Keep first | Upper bound |
|---|---:|---:|---:|---:|
| Late rider, 129 | 0 | 34 | 129 | 129 |
| Late rider, 391 | 1 | 296 | 391 | 391 |
| Late rider, 485 | 1 | 390 | 391 | 391 |
| Late rider, 486 | 391 | 391 | 391 | 391 |
| Early reveal, 129 | 0 | 129 | 50 | 129 |

**A development-set bias:** 1 GiB fits 129 packed 1080p pictures.
For the eight edits with shared keys in the first ten shots, keeping the first 129
matches the upper bound on all eight. Read/write LRU gets no prior hits
on seven. But just changing the original curve reveal to constant speed
instead of changing the late rider reverses which end is worth keeping.
That control changes 82 positions between 49 and 131, preserving 404
distinct keys. It is another edit of one shot, not another project.
Do not tune a retention policy to this panel without early changes and
different replay orders.

On the 13 additions, 11 edits share keys and keeping the first 129
reaches the bound on only **seven**. With a fresh budget per shot the
sum of bounds is 1,118. Keeping the first gives 770 hits, keeping the
most recent 415, smallest hashes 574 and read/write LRU just **two**.
For experiment and standing_wave neither end retains a single usable
picture; the smallest hashes retain 13 and 25 respectively. For
tetrahedron the first gives one, the recent end all 103. These are
distinct key counts, not saved time or a production weighting.

### Can looking ahead fix eviction?

The simulation also evicts the picture whose next use is farthest,
including the newcomer as a candidate. Beyond the window (64, 512 or
all subsequent **positions**), the next use is unknown. On an absent
tie, either evict the least recently used entry, or bypass a tied new
arrival. Without advance notice, looking ahead during the original
stops at its end. Only the explicitly pre-announced queue can look
through that boundary. This is not a forecast of a future human edit.

At 1 GiB for packed 1080p, the cells below are **late / early** prior
hits out of 129 possible. The immediate repeat is supplied separately
within each job (`free_holds_hits`); those positions still consume
lookahead distance. `hits` also charges repeats to this store.

| Visible future | Evict oldest tie | Bypass tied arrival |
|---|---:|---:|
| Unannounced edit, 64 | 0 / 0 | 129 / 50 |
| Unannounced edit, 512 or whole job | 34 / 129 | 129 / 50 |
| Announced together, 512 | 121 / 129 | 129 / 51 |
| Announced together, whole queue | 129 / 129 | 129 / 129 |

The last row becomes 128 / 129 if the same store must serve immediate
repeats. Farthest-next targets misses in general, not only edit hits.
For an unknown edit, another control freezes the smallest distinct
frame-key hashes of the original. It gets 110 / 107, near the expected
104 / 107 of a uniform sample without replacement. At the same byte
budget, bottom-k gets 27 / 28 in linear RGBA32F (32 slots) and 279 /
285 in video-only NV12 (345 slots). The hash choice is deterministic;
the expectation describes a sampling model, not independent trials.

The missing families matter. A butterfly with animated wings is not
character acting, a lit math surface is not a cinematic environment, and
a narrated example is not a continuous production. Keep a separate
development row for each distinct source. Never count the same project's
edited cuts as holdouts.

## Unfiltered chapter sample

[The chain rule](../panel/chain/README.md) adds two shots chosen without
filtering for engine support. Its 3,406 positions count as one origin.
It is development material, not a new holdout.

[The science draw](../panel/science.md) adds three other origins and
5,862 positions: an impulse derivation and cart, a thin-film optics
lesson, and a compression experiment with reacting gas. The complete
motion comparisons concern the originals. The revisions change force,
line weight and reaction emphasis respectively.
