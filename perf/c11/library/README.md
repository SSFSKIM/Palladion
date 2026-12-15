# Executable development shots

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

The 10 original timelines here cover **7,942 positions**, and the edits
repeat those durations. An edit, repeated take, resolution or sample
count is not another workload. Count the five in-tree examples together
as one origin, and keep shared art families (including Fluent Emoji, also
used by W-illus) visible. The six origin groups and seven asset labels
are organizational, **not** a count of independent productions. The
[reference panels](../panel/README.md) are separate: selecting an existing
movie is not a port. A null visual match means this report does not
certify fidelity.

## What the edits exercise

One shutter step. Verified by `pld-ir` on the SDK of `9cab1df93`
(the two calculus shots on `353c4da2c`).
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
| physics | 1,110 | listener speed | 931 | 116 | 925 |
| cube_shell | 180 | light intensity | 149 | 1 | 120 |
| recap | 1,439 | fourth gloss | 762 | 450 | 306 |
| four_shapes | 1,584 | highlight opacity | 569 | 456 | 358 |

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
  follow the reference. The visual track is silent and uses a substitute
  face; neither source pixels nor audio are reproduced exactly.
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
but deliver silent visuals. See each script's docstring for the SDK
refusals and the clock adaptations. Neither is a new holdout.

- [Five-move recap](recap/source.json) exercises writing text, equations,
  staggered placement and a group pulse. The substitute face is lighter.
  The CPU display-list exporter cannot represent 40 pulse frames with
  fractional colour codes. These have direct CPU raster checks at 1080p,
  not exact-area comparisons. The pixel overlap with the movie is poor
  even where the content, timing and overall layout agree.
- [Four Shapes](four_shapes/source.json) draws a plot, sign cards,
  highlights and interval cuts. Glyph outlines differ during writes.
  The late opacity edit changes a key before the first highlight has
  visible length; a changed frame key need not imply changed pixels.

## How much would a retained picture help?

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
For the eight library edits with shared keys, keeping the first 129
matches the upper bound on all eight. Read/write LRU gets no prior hits
on seven. But just changing the original curve reveal to constant speed
instead of changing the late rider reverses which end is worth keeping.
That control changes 82 positions between 49 and 131, preserving 404
distinct keys. It is another edit of one shot, not another project.
Do not tune a retention policy to this panel without early changes and
different replay orders.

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
