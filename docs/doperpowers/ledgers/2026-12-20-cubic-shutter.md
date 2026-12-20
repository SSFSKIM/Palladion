# Which math animation can use a small shutter accumulator?

**Use the verified resource index and ordered draw alignment.** Two workloads called
W-math have 2,337 paths apiece and different geometry ownership. The
archive exercise below is real CPU replay, but applying its numbers
to the N1 benchmark would predict savings where the original arm
selects the dense path. Keep both the input representation and the timing
of the eight positions in any comparison.

## What ran: generated outlines from the archive

Private controls on the line-only `4b3e49ad7` branch, separate from
the two native comparisons. At `54fd71e60`, release
`pld_motion_composite_test` passed 11 tests and failed all three new
ones: no local plan, e.g. zero instead of 480 row tiles for the first
blink. At `1ba06193f` the same target passed 16/16 including
[all five hull tests](../../../cpp/render/regions/tests/hull_test.cpp).
For the optional fifth test set `PLD_CUBIC_PDL` to a temporary copy
of `5197ba019:spikes/s1/data/W-math.pdl` (git blob
`9e1b17a5d48f3a7ee86a677a65faf3f1c14768b7`).
An ordinary test invocation without that file **skips** this result.

The [fixture](../../../cpp/render/regions/tests/cubic_lift.h) uses
eight consecutive recorded animation positions as one artificial
exposure at 1920×1080, dropping only zero-opacity draws. In 15 groups,
all 120 strip buffers from the serialized N1 descriptions matched
independent PDL playback via `StripBuffer::same_content`, including paints
and entities. No changed pixel outside the proposed tiles in any of
the 105 opening/later comparisons of the CPU mirror's four colour and
four sample-alpha floats. This checks inputs to the fold, not device
rounding, the final folded image, picking on device or elapsed time.

| Per group, eight positions | Active 8×8 tiles, sum over 15 | Mean run slot + maps, bytes |
|---|---:|---:|
| Full (also the old fallback) | 486,000 | 132,710,404 |
| Whole rows, all transformed controls | 309,600 | 84,753,600 |
| Guarded 64-wide columns × rows | 73,440 | 20,203,200 |

A nonempty local map costs 4 × (32,400 + active) bytes plus 4,096
bytes of storage per active group. These are logical sizes without
rounding, not peak residency. The actual changing tiles **before**
half packing by group were 490, 454, 426, 453, 392, 370, 323, 314, 334,
344, 379, 401, 440, 441, 468 (6,029). The 6,025 reported at
`3d86ba169:perf/c11/pq_incremental/mixed.md` are **after** half packing.
Neither oracle is available at planning time.

The [horizontal proof](../../../cpp/render/regions/src/composite.cpp#L27)
needs **both** Tier0Standard64 and Hybrid64, raster width ≤4096
and transformed controls within ±4096. The last two restrictions
bound the bit shifts and floating error, respectively. Other supported
Tier 0 cases retain full-width rows; unknown producers and changed
strokes, resources, header-relative draws or missing view bounds
take the full path. The map accounts for every pose, including a
transient returning to the opening value. It never suppresses strip
preparation, output writes, validation, opening picks or retries.

## What the package benchmark needs instead

[The N1 driver](../../../cpp/scene/tools/d19/chain.sh#L166) builds
[a synthetic scene](../../../cpp/ir/tests/py/bench_builder.py#L26).
Its opacity changes, not the path coordinates. The SDK writes PathData
resources and [the writer](../../../cpp/scene/src/writer.cpp#L387)
retains those references for whole untrimmed paths. These are Direct
fills with no view group and zero stroke width. A changing middle with
even one such resource fails the generated-path guard.

### Actual package, frame zero: the guard rejects it

Private Linux Release baseline `5dc38c734`, not a device or timing row.
[The fixture](../../../cpp/render/regions/tests/w_math.h) used the
[benchmark builder](../../../cpp/scene/tools/m4/prep.sh#L61) with
`pld-ir build`, not the archived geometry. Two separate opens, one
N1 worker and one production evaluator. The worker's serialized
description matched the production snapshot byte for byte, including
entities. Tier 0 resolved the latter at 1920×1080 with the standard
Hybrid64 pattern. Eight instants in one 60 Hz frame, 1,470,000 Flicks apart,
from 0 through 10,290,000, gave:

- **2,287 opening fills → 2,337 closing fills**; 2,337 distinct
  resources overall, all Direct fills. An ordinal-only comparison
  cannot assume equal-length lists, even within one frame.
- **1,157 of 32,400 tiles (3.57%)** differed from opening at some
  later step in RGBA or any of the four sample alphas, before packing.
  This is an oracle measurement, not a mask available to the planner.
  It says nothing about whether a held tile is blank.
- `PLD_W_MATH=<built package> pld_motion_composite_test
  --gtest_filter=MathPackage.FirstExposure` failed **only** at
  `plan.local()`: false, expected true. The generated-path guard
  left the run allocation dense at **132,710,400 bytes**, before
  its dummy map. No resource optimization ran.

Package SHA-256
`3ae5f41db69abddc807aaf512f6256a381cca4fd6f3b76e1ea26707d14dcf4e9`,
package key
`170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac`.
The N1 owner hashed the timed host’s file after its hold: same SHA-256. Versus `f06983c5b`, the
builder, IR and scene writer agree in source; the evaluator includes
a later snapshot-builder scratch reuse change.

### What ran on the same package

Private Linux Release, 1920×1080, eight steps. This is the sequential
[0,600) [verdict window](../../../cpp/scene/tools/m4/batch.sh#L67),
not a timing run or the entire 47-second package. One worker, all
4,800 lists: 11,217,100 draws, ten frames with length changes.
No path fetch through the renderer while planning. The separate
[optional index](../../../cpp/scene/src/open.cpp#L36) held 2,337 keys
(112,200 B including vector control, excluding allocator overhead).
Its construction still costs a pass over the prepared nodes, full-key
resource lookups and sorting; no open-time improvement is claimed.

| Plan | Active 8×8 groups, sum | Run allocation including maps, mean B/frame |
|---|---:|---:|
| Dense | 19,440,000 | 132,710,404 |
| Y only | 2,736,000 | 18,825,600 |
| XY at 64-wide | 2,188,800 | 15,086,400 |
| Ordered alignment + width neutrality | 1,550,460 | 10,724,410 |

`075fcb9e8` passed 18 structural and frame-zero checks, then
`MathPackage.SequentialWindow` and `MathPackage.FirstFifteenPages`
separately. The first 15 CPU reference rasters had 1,157 changed
groups at frame zero and 1,148 on each of the next 14, all inside
the 3,648 reserved each frame. At `ca5b94aae`, a transient insertion
beside an unchanged stroke fell back to dense and frame one still
reserved all 3,648; both controls failed. At `318b1cb2c`, both
passed, as did the ten selected non-archive window, context, hull
and grid checks. Every finer mask was a subset of XY. The peak fell
to 2,641. The fresh exterior check at float precision included
frames 0–14 **and** the nine later insertions, every 60th frame
through 540. This is not a pixel check of all 600 frames.

The [alignment](../../../cpp/render/regions/src/composite.cpp) drops
only equal encoded draws paired in order. Between a common prefix
and suffix, place one gap in the longer side where the count of
equal pairs is highest. Mark both sides of every unequal pair and
all draws in the gap. Thus even arbitrary multiple insertions or
reordering only make the mark set more conservative. Do not match
sets: two equal paint lists in different orders can composite
differently. The narrow arm additionally requires a producer
promising 8-wide equivalence on **each pose**; an unknown producer
gets no such shortcut.

### Fold and file, first 15 frames only

At `736f77ffa` the [counts](2026-12-20-resource-fold.counts) use
the 64-wide XY proof. The CPU harness measured 8 distinct section
keys in each frame. Counting logical overlay reads and run transfers,
not all traffic: 2,123,366,400 B/frame dense; 163,921,920 B with a
local 32 B serial run; **59,326,464 B** gathering directly with the
same mask. All splits and outputs matched the dense recurrence and
a separate scan. A serial arm is still worth considering if it allows
real release of earlier planes. These counts include no such release.

The paired compact producer actually resolved 25,064,448 sites vs
248,832,000 dense and passed 12,060,444 B including directories
vs 124,416,000 raw. The first linked file at `7bb837066` agreed on
codec configuration, colour, timestamps, payload and decoded bytes,
but omitted the CLI’s progressive field declaration. The original
PASS did not check this. At `1724a3a56`, in-process submit from
borrowed page spans with `PLD_BORROW=1` and `PLD_GRID_EXPORT=1`
agreed on those fields, **including** progressive and sample aspect.
Closed sizes: 981,834 B linked vs 981,869 B CLI, 981,081 B video
payload in both. The linked sender did not read a candidate file
or use a raw pipe. The independent CLI and dense oracle still used
the exported control files. The codec still consumed 124,416,000 B;
the canvas wrote 20,233,728 B including initialization and three
disappeared pages. No new public wire or output format.

### Retaining geometry, not paint

In `3e2b63ccd` the frame-zero exposure rebuilt two coverage programs,
including the first one, not eight. All five arrays, palettes, stats,
unrounded colours and sample alphas, IDs and overflow counts agreed
with fresh. Packed word arrays fell from 45,258,640 to 11,221,024 B;
all 895,008 B of paint records still changed hands. The separate
600-frame signature census predicted 610 misses resetting per frame,
20 keeping only the last program, **11** with one retained slot and
shorter misses bypassing it. This last count is not a 600-frame render.
Only the ten 2,287-draw openings differed in geometry from the common
2,337-draw program. Length selects replacement, never admission.

`4bbdb371f` passed both standalone seek and rebinding controls but
failed the grid build count (8 instead of 2). Two further boundary
tests failed at `a04fffb8f` (empty paths counted toward the paint
limit and failed calls reported installation). `f17d2faf1` passed
all four including the 65,536th paint with an extra empty resource.
The [producer](../../../perf/c11/pq_incremental/n1/retained.cpp)
holds an ordered resource, transform and rule signature, immutable
strip words, original unpruned column masks, and a replaceable current
palette. Borrowed views expire at the next build. The 8 MiB limit is
for the retained entry, not transient construction, the package, or
codec memory.

On the pre-tight `f17d2faf1` baseline, frames 0–14 required **two actual builds,
118 hits**, 4,624 resource callbacks, peak retained 6,032,092 B and
24,679,744 B of materialized words plus paints. The independent
oracle still prepared every step. With alignment, 24,150,528 sites
were resolved and 18,299,712 packed records read. Page and fresh
digests were unchanged from the earlier counts and both checked
movies passed the strengthened progressive comparison. A single
needed column group still caused the entire 64×4 tile to resolve.

At `6f6d82c86` the equal-work assertion failed on frame zero:
1,607,168 sites vs 1,217,024 loads. In `0e3b19980` an atlas page
names an original tile and one of its eight column groups. Source
coordinates still select the original complexity class, commands,
coverage and palette, while writes use contiguous 8×4 destinations.
The inverse is the first page index plus a popcount of lower bits.

[Counts and checks](2026-12-20-tight-pages.counts): **18,299,712
resolved and read**, down 92.65% from 248,832,000 dense. Four-byte
source IDs total 2,287,464 B across the 15 frames instead of 1,509,408 B
of selected headers. This costs an extra 778,056 B of selection data
to avoid 5,850,816 unused records (93,613,056 B at 16 B each). Original
header storage, 3,888,000 B of inverse maps, the opening pick plane
and the final encoder input are separate. The four retained controls,
the nonblack ragged grid, the complete fifteen-frame comparison
and both closed-file checks passed again. The page stream still
has the digest in [the pre-tight receipt](2026-12-20-resource-fold.counts).
No claim that the extra indirection improves native occupancy.

### Independent compact-only delivery

At `bf969988f` the candidate still tried to index a missing reference
(`vector::_M_range_check`). With `4fc9153d3` in `bcb086f23`,
`MathPackage.StreamOnly` passed on the same first 15 frames, with
`PLD_STREAM_ONLY=1`, `PLD_W_MATH` set and `PLD_GRID_EXPORT` unset.
No second scene open, full snapshot, dense reference traversal,
raw pipe or page file. Two program builds, 4,624 path fetches and
18,299,712 resolved sites. The producer process reported 302,848 KiB
peak; that includes the linked encoder and is not GPU memory.

The only new output was a closed 981,834-byte Matroska file. Outside
that process, ffprobe reported progressive FFV1 BGRA at 1920×1080,
60/1, BT.709 primaries, sRGB transfer and packet times 0,17,33,…,233
ms. A strict FFmpeg decode to RGBA with passthrough timestamps gave
SHA-256 `48472380c58b13b5f5b047abc99e45f78d940a7a75ce08abbc997e539af79404`,
the preceding independent fresh result. This tests isolation, not
container byte identity, picking, a full shot or throughput.

### Pay for motion rather than re-resolving the whole support

Private CPU, same package and first 15 frames. **Prefer lane overrides
and direct replacement on a known canvas** for this workload. Keep
the tight atlas when the additional opening cannot be retained. The
figures count different things: a site is one pixel at one shutter
instant sent through the pixel program; a load is a packed record
consumed during folding, not during difference detection.

| Candidate | Resolved sites | Fold loads | Anchor bytes compared¹ | Later patches B | Encoder handoff B |
|---|---:|---:|---:|---:|---:|
| [Tight atlas](2026-12-20-tight-pages.counts) | 18,299,712 | 18,299,712 | — | — | 12,060,444 |
| [Opening + exact pages](2026-12-20-opening-replay.counts) | 14,164,128 | 8,183,840 | 203,970,048 | 66,898,432 | 12,060,444 |
| [Also skip clean folds](2026-12-20-dirty-output.counts) | 14,164,128 | 6,193,152 | 203,970,048 | 66,898,432 | 4,097,692 |
| [Also exclude blockers and pack lanes](2026-12-20-lane-overrides.counts) | 6,857,664 | 3,026,977 | 87,066,624 | 17,284,920 | 4,097,692 |

¹ One opening operand per non-seed candidate page, 512 B. Not a
hardware traffic counter. Later patch payload includes an 8 B
first-index/bitset per differing page in the lane arm. Charge header
directories separately; anchor payload includes its own directory.
Peak later patch vector capacity dropped from 7,340,032 to 1,949,696 B.
The lane arm retains **4,234,700 B in addition to** the 6,032,092 B
program peak, excluding allocator overhead and transient compilation
or staging. It still resolves the opening when seeding and does not
eliminate the 124,416,000 B of dense codec input. This isn't a native
speed or memory measurement.

- [Opening](../../../perf/c11/pq_incremental/n1/opening.cpp):
  seed unpruned records and rank+1 owners. Rebind IDs independently
  of colour. Later overrides are relative to that same opening, not
  to the prior pose. Retain it through the last consumer, including
  replacement of the underlying geometry program partway through a
  shutter. A missing ordinary page means blank; a missing override
  means opening. Supplying an external opening revokes pairing.
- [Blockers](../../../perf/c11/pq_incremental/n1/prior.h):
  the high posting byte can replace the conservative mask only on
  the same program with white premultiplied paints and unchanged
  opaque flags. Treat point samples separately. A simple pixel has
  one blended area, not independent sample colours. A complex one
  needs a bounded common refinement or a full reset. The diagnostic
  [five paired visits](2026-12-20-white-prior.counts) included two
  visits to frame 1: 125,034 candidate page-steps became 53,123
  before replay; 46,847 changed. The serving arm keeps no diagnostic
  masks beside the posting.
- [Delivery](../../../cpp/render/regions/tests/grid_test.cpp):
  on the same program, fixed black view and uninterrupted ordered
  writer, union the previous exposure's later differences, the change
  between openings and the current later differences. Outside that
  union both shutters contain the same repeated record. This is a
  colour proof, **not** a pick proof. Mixed support or an unavailable
  predecessor forces full delivery. The receiver retains the last
  full support even across partial updates. Two full pushes and 13
  patches: 31,064 pages and three restorations, 12,270,976 canvas
  bytes written including initialization. No prior RGBA at sender.
- [Comparing finished pictures](2026-12-20-delivery-delta.counts)
  instead sent 2,719,531 B but had to compare 22,512,496 B and did
  not avoid any fold. Do not credit it with upstream savings.
  [Split folding](2026-12-20-split.counts) is a different CPU arm
  on the original candidate sets, not part of this writer.

At `9f8fc6d0a` an identical exposure replayed all 1,220,192 sites.
At `f3d577de9` a supplied opening exposed a stale pairing, and all
12,060,444 B were still sent. At `d6294479f` all three tighter work
checks failed. At `bdc3023aa` seven controls passed, including full
packed, linear, RGBA and pick comparison on 19 requests (0, 1, 1,
2–14, 60, 599, 1), an external opening, white and partial barriers,
and independent decode of the closed sequential file to the original
fresh digest. The repeated request and seeks are not part of the
15-frame totals.

### Discontinuous requests, continuous video

The [edit reel](2026-12-20-edit-reel.counts) asks for source frames
1, 2, 2, 59, 60, 61, 62, 599, 540, 539, 0, 1, 120, 121, 14.
The encoder sees positions 0–14. A seek is safe here because the
producer compares against the last **submitted** exposure, not a
guess about a predecessor on the source timeline. Only one serial
producer/receiver pair exists in this test. A dropped canvas, retry,
interleaved command stream or changed view needs a new proof.

At `fb6890e0c` the sequential candidate failed against the edited
reference at output 0, (879,125), red 11 instead of 12. At
`fec918283`, run `MathPackage.StreamOnly` in fresh private scratch with
`PLD_EDIT_REEL=1` in addition to the previous settings. **After close**,
unset `PLD_STREAM_ONLY` and run `MathPackage.EditReelReference` with
the same package. The reference uses all eight dense CPU rasters
and no page selection. The original 124,416,000-byte reference digest
matched. From that scratch directory, using the installed FFmpeg
and the release region test directory as `region`:

```sh
"$PALLADION_INSTALL/bin/ffmpeg" -v error -nostdin -n -filter_threads 1 \
  -f rawvideo -pix_fmt rgba -s 1920x1080 -framerate 60/1 -threads 1 \
  -color_primaries bt709 -color_trc iec61966-2-1 -i edit.rgba \
  -c:v ffv1 -threads 1 -level 3 -pix_fmt bgra \
  -color_primaries bt709 -color_trc iec61966-2-1 -f matroska cli.mkv
"$region/n1_check" --check stream.mkv edit.rgba cli.mkv
```

Nine full supports and six patches, five restorations, 8,411,036 B
handoff. Five preparations including four short bypasses. Both files
decoded exactly, with equal configuration, tags, progressive order,
sample aspect, timestamps, packet flags and 984,699 B of packet payload.
The containers differed by 35 B. A repeated source frame still emits
its own encoded picture.

### Full ten-second comparison

**Carry the sparse arm forward alongside the unpruned atlas.**
This is an actual 600-position CPU encode on the matched package, not
40 times the first clip. The [receipt](2026-12-20-window-delivery.counts)
includes all 20 full sends; the other 580 were replacements. Both
outputs have the same SHA-256 over all **4,976,640,000 decoded RGBA
bytes**, with a separate dense CPU reference on 24 distinct frames.
The two long arms share geometry preparation, support encoding, CPU
pixel and fold arithmetic and the linked codec. This comparison tests
motion pruning, record reuse and patching across **all** frames;
it does not independently establish the common implementation on
the other 576, nor cover the other 37 seconds of the scene.

| [0,600), eight shutter steps | All supported columns at every pose | Opening, lane overrides, dirty delivery |
|---|---:|---:|
| Resolved pixel-poses | 955,076,928 | 231,866,944 |
| Packed records read by fold | 955,076,928 | 75,478,572 |
| Pages submitted | 3,730,809 | 914,135 |
| Encoder handoff B | 482,403,552 | 121,869,280 |
| Canvas writes B | 485,839,104 | 125,304,832 |

The candidate really made 11 preparations and 25,207 path fetches.
It compared 3,514,277,888 B of opening data and materialized
621,446,856 B of later differences plus directories. Both arms
still send a full picture to FFV1 for every timestamp. The table
is work accounting, **not a throughput measurement**.

To reproduce, use the release target above, the matched package
and new private scratch with `PLD_STREAM_ONLY=1 PLD_WINDOW=1` and
`PLD_EDIT_REEL` unset. Run `MathPackage.StreamOnly` for `stream.mkv`
and `MathPackage.UnprunedWindow` for `unpruned.mkv`. Run the
[post-close checker](../../../cpp/media/tests/delivery/window_check.py)
separately on each movie and compare the printed full RGBA digests.
At `ac41adbd2` the check rejected 15 rather than 600 packets.
`75ea66143` passed packet, clock and decode checks. On review the
checker was missing the short-container guard. An extended 12-packet
fixture reached packet counting before that fix. At `ea639d82f`
the checker rejected both truncation and trailing bytes before
probing, then accepted the 600-frame movie with unchanged decode
digest. At `ce69b7c71` the unpruned arm passed the same checks.

### Skip stable pixels before replay

**Prefer the lane mask over whole-page replay on this package.**
The [new comparison](2026-12-20-lane-mask.counts) uses the same
600-frame input and decoder check. All decoded bytes still match the
unpruned stream above; no change in fold loads, patch payloads, picks
on the 19 dense requests, or encoder handoff. The new saving is
upstream. The earlier high-byte posting is the control at `d56503f76`.

| Eight-step window | Whole candidate pages | Masked replay |
|---|---:|---:|
| Resolved pixel-poses | 231,866,944 | 64,020,993 |
| Logical opening operand B | 3,514,277,888 | 828,742,672 |
| Peak retained opening + index B | 4,234,700 | 4,387,512 |

One command may span eight pages. Its posting now carries one
32-bit mask per spanned page, including zeros. OR the masks of changed
paints at the compact opening addresses. The proof scratch addresses
a cell as 4x + y; the page addresses a lane as 8y + (x mod 8).
Include point-only changes. Incompatible palettes replay whole spans.
Rebind all opening labels even without a nomination. If the enlarged
index exceeds the retained limit, use the ordinary path.

The [CPU resolver splice](../../../perf/c11/pq_incremental/n1/retained.cmake)
skips excluded lanes before the pixel body; the [record comparison](../../../perf/c11/pq_incremental/n1/opening.cpp)
walks only the set bits. Work counts use mask populations and one
16-byte operand per comparison. Of 64,020,993 sites, 51,796,417
were compared; the other 12,224,576 are seeds and ordinary replay.
No claim about physical loads: the loop still visits each slot and
initializes the temporary page buffer. The compact OR scratch costs
four bytes per supported page (24,872 at 6,218 pages), plus four per
selected page for the masks sent to resolve. Compilation additionally
uses transient per-command proof data. These are not elapsed times.

At `0c04146eb` both work checks failed at the earlier first-15 totals.
At `c7cbd4a25` all six controls passed. At `88f1f9bdc`, an independent
full-white two-page test observed 64 IDs without masks, then only
lanes 9, 31 and 32 across the two pages, with no excluded colour or
point-alpha writes. The ten-second decode uses the same recipe as
above, substituting this head for the candidate only.

Do not infer that removing all comparisons is better. Frame 1
nominates 86,961 later records over 10,724 page-steps, of which
72,881 records on 9,507 page-steps differ. Writing and reading every
nomination rather than just the differences adds
2 × (16 × 14,080 + 8 × 1,217) = 470,032 B before extra dirty work.
That is less than the 1,391,376 B of separate opening reads, but
more than two reads of the same 12,423 lanes (397,536 B) **if**
the seven masks coincide and a grouped consumer can retain the data.
The grouping is conditional, not a measured second implementation.
Keep exact change detection for the current writer.

### What can be held under moving ink?

**Hold the individual view samples, not their average or the previous
overlay's weighted result.** Two [CPU controls](../../../cpp/render/regions/tests/grid_test.cpp#L527)
use display-referred red only (no scene weight or tone curve).
They test a possible shortcut, not an error in the
[current shader](../../../shaders/regions/compose.slang#L95).

1. A black half-opacity panel crosses from the left half of a pixel
   to the right halfway through eight poses. Real Tier 0 records and
   opening pick, constructed four-sample view edge. The edge has two
   white samples and two black. Moving it with the panel, holding it,
   or moving it in opposition gives the **same** summary red, 0.5,
   on every pose. Yet total transmission is 3 and the white samples
   supply either 1 or 2 of it. Reweighting per run gives **117, 140
   and 160** respectively (darkest to brightest). Each moving case
   fetched two immutable sample sets, the held one just one; changing
   the panel still changed the weights used on the held set.
2. Even when all four point alphas equal 0.5, the half-rounded
   [summary](../../../shaders/tier1/tier1_list.slang#L75) is unsafe.
   Take three samples of 1432 × 2⁻¹⁹ and one of 1433 × 2⁻¹⁹.
   Through uniform half-opacity black, the red after compositing
   is 1432.25 × 2⁻²⁰. Rounding the mean to half first gives
   1432 × 2⁻²⁰. Both use linear sRGB branches but straddle code 4.5.

The summary control at `c2eb2c452` gave 140 for all three orientations
and 4 instead of 5 in the rounding case. At `fd1962b6b` both
`CompactGrid.MovingHalfPanelOverMovingDisplayEdge` and
`CompactGrid.UniformTransmissionStillNeedsUnroundedSamples` passed.
These are constructed display-edge witnesses, not measured view
reuse rates or native GPU results. The overlay-only delivery proof
above does not cover a changing view.

### Resource association

The [index](../../../cpp/scene/include/palladion/scene/path_bounds.h)
uses the same private prepared state as N1:
for Path2D nodes prepared as PathResource, match the **resource hash**
against the package-pinned path and its [local control extrema](../../../cpp/eval/src/scene.cpp#L735).
No change in eval, package format, draw hashes, or renderer access to
eval internals is necessary. Never bind a box by label, draw rank,
or the bounds of a node's subtree. Do not use the original path box
for a trimmed, displaced or newly generated replacement. A miss,
unverified association, non-finite conversion or stroke is not a proof
of absence. The index is an additional cost: a flat 32-byte digest
and four float extrema for each distinct path would cost up to
112,176 bytes here before indexing overhead. Compare with the cold
open and full execution without the index; don't parse resources or
build strips speculatively on a hit.

Narrow the extrema to binary32 **before** placement, as the path
reader narrows each control. With no contraction, each output coordinate
of the placed affine is monotone in each input separately (direction
set by its coefficient). Thus the four narrowed box corners evaluated
by the same float map enclose every mapped control, including under a
flip or shear. Applying a double world transform and rounding only the
result is a different operation. For changing paths include both old
and new boxes. Compare unmodified dense production and the plan at
`Worker::describe`'s actual instants, including frames where the live
list changes length; the archive cannot stand in for these.

**Source envelope, not a replay.** At 1080p the default eight-unit
height gives 135 pixels per unit. Even granting every outline in all
47 groups a change at once, the six baseline Y coordinates are
135, 270, 405, 540, 675 and 810. Radius ≤.07 plus .01 pixel of
rounding allowance gives half-open 8-row ranges [15,19), [32,35),
[49,52), [66,69), [83,86), [100,103). The extra .01 dominates
roundoff of the local coordinates (magnitude <6), exact integer
translations and float pixel scale in this unrotated fixture. That is
≤19 × 240 tiles or **18,825,600 bytes**. Even with the one-pixel X
guard, the leftmost possible edge is at least 409.54, after the first
six 64-wide columns. The farthest control is below 2170; the guarded
XY arm would need ≤19 × 192 tiles or **15,086,400 bytes**. These
bounds concern varying exposures if admitted; a held step already has
a different fast path. Neither says how often the arm wins.

## The stronger control changes what is worth optimizing

For **no view** and all eight overlay products already live, compare
a single ordered gather with the *same* locality proof, not a smaller
run against an intentionally dense gather. The [older dense experiment](2026-12-14-c12-execution-ceiling.md)
at `48ad0dd03` supplied the addresses. It did not use the cubic guard.
A gather needs no rank or inverse: a 32-bit word per eight rows covers
30 wide columns at 1080p. With no view the sample pointer is unused;
charge the mask as a declared read. Do not omit absent steps from
exposure time or deduplicate repeated positions. Opening IDs still
come from opening, regardless of colour reuse.

With only a held/exact-change proof and A active pixels among P, each arm reads 16(P+7A) logical overlay
bytes. Seven run stores and seven reads add 14 × stride × A. On
the **archive** A averages 313,344. Per group this gives 349,028,352 B
at 64 bytes, 208,650,240 B at 32, or **68,272,128 B** with direct
consumption. This excludes mask traffic, production, admission, output,
and picking. A dense direct gather already costs only 265,420,800 B.
This is why reducing the run alone can lose. Do not manufacture
simultaneous residency: eight distinct 1080p products cost 265,420,800 B
vs 33,177,600 B for one genuinely recyclable product. A serial arm may
win on live memory instead. The [recycling rule](../../../cpp/graph/include/palladion/graph/exec.h#L411)
requires a whole write and actual last-use evidence; the overlay node
at `822ddea49` does not declare that property.

Keep **all four words** in the run equality test even with no view.
`a01804a2a:perf/pq_shot/overlay_fold.md` gives a discriminating
nonblack-background control: switching only the sample alphas between
two equal-colour records splits a 7-step run into 2 and 5 before an
opaque last step. The resulting binary32 rounding difference sends the
red code to 4 instead of 5 in the scalar model. Not a device result.
The 32-byte alternative stores raw, closed RGB and run length; the
fixed background comes from half precision, so at ≤8 equal additions
the original sum is representable in float. Preserve the division and
close order, not just the real-number mean.

## Blank is stronger than held

For the co-resident no-view gather there are **three**, not two,
useful cases. Per 8×8 tile, let S mean some step may contain ink
and V mean some step may differ from opening.

| Condition | Overlay colour reads per pixel | What enters the ordered fold |
|---|---:|---|
| Outside S | 0 | Eight all-zero records |
| Inside S, outside V | 1 | The same four words eight times |
| Inside S and V | ≤8 | Each logical record in order |

In particular, *held does not imply blank*. Before strips, a safe S
is the union of V and the complete opening footprint: outside V every
record equals opening. A common stroke with no footprint proof can
force S full without poisoning V. With only the package envelope
above, no equality proof and all eight records present, ≤3,648 ×
8,192 = **29,884,416 B** suffice versus ≤59,326,464 B from using
that same envelope for V alone. These are upper bounds on logical
overlay reads, not predictions of a ratio.

After strips, a tile with no command intersecting any of its pixels
has initial colour zero (also in the fixed fragment path) and all four
transmittances one. Thus [Tier 0](../../../shaders/tier0/tier0_resolve_common.slang#L227)
stores four positive-zero words. A nonempty header is sufficient to
mark its entire 64×4 extent; reading command X spans instead marks
only the intersected groups. Include both four-row halves. Never
use an alpha threshold. Zero substitutes for **input**: it is not
a black output, a missing time interval, or permission to drop picks.

On the 15 archive groups at `1e7157b9c:perf/c11/pq_incremental/mixed.tsv`,
columns 6 and 7 sum to 46,560 and 17,256. With no V test,
8,192 × sum(S) / 15 gives **25,427,968 B** mean for header union
and **9,424,077 B** for span union. Both beat the held-only large
outline projection in each group. This reprices existing observations;
it is not a run of a zero-skipping consumer. The counter counts one
count word per header and one first word per visited command:
259,200 B and 300,272 B mean respectively, *excluding* locating
nonempty lists, cache lines, packing, mask upload and device lookups.
Even granting the CPU ordered test's 6,029 rejections as V, the
additional payload saving over span union is at most 5.37 MB on
average, against about 5.05 MB of host word reads for that test
(column 22). These are different resources; try spans first.

The integration point is a fixed-size, declared Stream mask in the
[composite upload](../../../cpp/render/regions/src/composite.cpp#L240),
not sizing after admission. At 1080p two bit planes take 8,100 B
before alignment. Use only successfully prepared, matching sections
of the actual producer (`822ddea49:cpp/render/overlay2d/src/frame_data.cpp`,
`FrameData::find`, not `build`). Missing on a cache hit means unknown;
assume ink or use the pre-strip proof. A failed production still fails.
No shared mutable scratch or late rewrite on a continued unit. Even
if every step is unknown, initialized masks must select safe dense
reads. A declared absent step always supplies zero. The optional
per-step mask can substitute zero at individual steps, but the union's
early-outs in `mixed.cpp` do **not** prove its scan cost.

The present exterior check only tests equality against opening. A
zero-skip comparison also needs every skipped word compared to zero,
a held coloured prefix outside V over a nonblack background, a blank
middle between two equal nonblank steps, and a missing-section hit.
A deliberately stale empty mask must change the result. Keep a tiny
positive-alpha opening pick even if all rounded colour words vanish.

## The archive's remaining gap: where a contour actually fills

**Refine large changing outlines only.** Archive geometry counts at
`1e7157b9c:perf/c11/pq_incremental/bands.tsv`, same 15 groups.
Going from 64 to 8 columns alone still reserves 59,404 groups. The
larger error is treating each long curved outline as one box.
Using per-primitive boxes and a winding test only on draws spanning
≥256 tiles in the ordinary 8×8 box gives 15,460 groups (4.36 MB mean
run + maps; 40.57 MB mean overlay reads). Applying it to every draw
saves just another 724 groups across the whole capture while raising
crossing events from 25,108 to 76,550. These smaller masks have
**not** passed the fresh exterior test. There is no reason to buy
a geometric clipping pass here either: intersecting control hulls
rather than control boxes with a row saved only 259 groups across
all 15 groups of the simple contour-envelope comparison.

A sufficient argument for the proposed gap test:

- Use a width-8 program or a producer with the standing width-neutral
  contract (D11 at `c16551c37`, [the CPU control](../../../cpp/render/tier0/tests/determinism_test.cpp#L58)).
  Apply that equivalence *per pose*. A 64-wide tile can switch between
  simple and complex kernels on a change far from this pixel. The fact
  that both contain a similar float expression isn't proof for arbitrary
  producer binaries. Without neutrality use the real dispatch width.
- For each changed fill mark the full control box of each primitive,
  start included, padded one pixel on **both** axes within the whole
  draw's bucket rows. Include implicit closing lines. At an unmarked
  column in a band, divide primitives into those whose padded X box
  lies entirely left and the rest. Any of the rest that intersects
  this band must lie entirely right. Thus every contributing chord of
  the first set has already supplied its winding delta; no delta of
  the second set can have reached this gap.
- At a fixed sample Y, the first set contributes the signed sum of
  `[end.y > Y] - [start.y > Y]` per primitive: the intermediate chord
  endpoints cancel, even on reversals, by the same half-open threshold
  on both incident pieces. In that sum all shared vertices cancel
  except transitions into or out of the left set. Such a vertex cannot
  be in the band: its incident non-left primitive shares its X, so
  cannot be entirely right, and would mark this column. Its Y is
  outside the band by the guard. The net is therefore constant at
  both bit-zero gap samples. One threshold inside the band suffices.
- Apply each such delta at the first column *after* the padded box,
  including column zero for off-left edges. Never combine windings
  across draws. Retain any gap with nonzero winding (odd for EvenOdd);
  a zero signed sum is zero in the bit-sliced counters as well.
  This relies on Hybrid64 gap selection, not floating area accumulation.
  Render retained regions with their full original input, not a crop.

A necessary negative: isolate node 915 at position 1 between blank
steps. Column 79 of band 111 is filled despite no edge there. All
186 such fill incidences in the archive are masked by other marks in
the aggregate union, so even a matching total would miss this bug.
Conversely node 963 at position 119 leaves columns [86,154) of band
83 empty. These distinguish a safe gap test from both an edge-only
shortcut and a full contour interval.

## Deliver changes inside a page

**Preserve the lane masks through final colour and the encoder handoff.**
For the same black backdrop and fully paired program, previous later
changes OR opening edits OR current later changes is a conservative
union at pixel granularity. Previous-only bits restore the opening.
Save the **current later changes**, not that union. No previous
output colours at the sender. Never infer that a hold preserves IDs.

The [edited stream](2026-12-20-lane-delivery.counts), including seeks
and a repeat, used 7,544,972 B rather than 8,411,036 B. Nine full pushes
account for 7,163,776 B of pixels alone. The six updates used 7,402
nonempty group descriptors (29,608 B), then 57,522 literal RGBA pixels
(230,088 B); every position including full pushes has an 8,100 B map.
The prior union used 24,872 B at peak instead of the prior 8,100 B
page map, plus a submitted section digest. There is also one mask
per opening page during change detection and temporary copies to form
the union. Peak is not just the handoff count.

- At `c17ef0250` the old producer failed the new checks. The second
  request for frame 2 refolded 44,576 pixels. At `7c0d60ebd`, an
  identical submitted section digest within this fixed session,
  after a fully paired exposure, sends an empty update. The position
  still emits its own packet. No source-index equality test is used.
- The independent post-close edit check matched all 124,416,000 fresh
  bytes and the CLI's codec configuration, tags, packet clock, flags
  and payload. Same reproduction as the edited stream above.
- [Receiver controls](../../../cpp/media/tests/delivery/lane_check.py):
  in fresh private scratch run with python3 -I. First and last groups,
  high bit, row transition, nontrivial alpha, empty update and a
  subsequent full removal all matched after decoding. Rejected an
  empty descriptor even with the right total population, a change
  outside support, incorrect group count, short and trailing payloads.
  Only the last full push defines support. The codec still consumes
  the whole picture on every timestamp.

### Same 600 exposures, lane handoff

The [full sequential run](2026-12-20-lane-delivery.counts) at
`7c0d60ebd` reduced handoff from [121,869,280 B](2026-12-20-lane-mask.counts)
to **46,479,264 B** (−61.86%; −90.37% vs 482,403,552 B unpruned).
The total includes 4,860,000 B of page maps, 15,919,232 B of full
pixel pushes on 20 positions, and 3,159,064 B of masks plus
22,540,968 B of literals on the other 580. The number of resolved
sites stayed at 64,020,993; fold reads fell from 75,478,572 to
55,841,302. This still compares 828,742,672 B and materializes
621,446,856 B of shutter patches **before** the handoff. Removing
that intermediate is a separate opportunity.

`MathPackage.StreamOnly` with `PLD_STREAM_ONLY=1 PLD_WINDOW=1`,
then `python3 -I cpp/media/tests/delivery/window_check.py` on the
closed movie: packet and decode checks passed, the digest over all
4,976,640,000 decoded RGBA bytes matches both earlier streams, and
24 distinct positions matched independent dense pictures. No
reduction in codec input or inference about elapsed time.

## Change traversal order before compressing shutter patches

The [spatial control](2026-12-20-group.counts) at `690ac32b2`
staged six later palettes (673,056 B) and seven masks per supported
page (174,104 B). Replay finished one 8×4 page across all poses
before advancing, with 3,424 B of resolver and fold scratch. Compare
858,684 B including adapter storage against the exposure-major
control's ≥3,941,360 B on frame 1; neither figure includes the
common retained program/opening, ordinary miss generation or oracle.
The earlier setup at `c2c63706d` exceeded 128 KiB on every tested
opening. Batching brought observed estimates down to 45,452 B on
the first seed and 70,324 B on frame 2. All five independent
controls passed, including mixed/external refusal, owner rebinding,
restoration after an absent pose and seeks.

Do not infer a speed win. Frame 1 still cleared 12,354,048 B via
10,724 calls into the page resolver and this control still emits
whole changed pages. The [first 15 sequential pictures](2026-12-20-lane-delivery.counts)
from the separate lane sender took only 2,381,468 B of handoff;
combining the two must preserve its output and charge the extra masks.

## Through decode without packed shutter patches

[Grouped lane stream](2026-12-20-group.counts): `f46b28cd5` still
materialized 17,284,920 B of overrides in the first 15 pictures.
`4723ba27c` folded the ordered runs within a single group; `f73ceabd4`
combined the rank remap, scalar pixel route and shared hold. The
15 sequential pictures match the previous digest. The edited reel
matched all dense bytes and CLI packets, including the repeated frame.
An initial check matched the payload then failed to create the final
hard link in an occupied working directory. The rerun in private
scratch passed, and the stale link was verified and removed.

With separate fallback accounting at `460d05cd3`, the 600-picture
decode and packet checks passed. Same 46,479,264 B handoff and
64,020,993 evaluated sites. Opening and fallback reads in the fold
were 20,623,900 vs 55,841,302 packed reads previously. On 590
grouped exposures the 621,446,856 B of override patches disappeared,
replaced by 160,673,520 B of mask and paint staging. Grouped replay
peaked at an estimated 213,436 B beyond the retained program,
opening, history and outbound buffers. **Ten mixed exposures still
allocated 189,276,672 B of ordinary raw grids, up to 19,407,872 B
at once**. Neither estimate is a process peak. Forced shared-frame
controls detached only for three real writes; the 600 run already
had zero detachments.

On frame 1 the direct pixel path removed 10,724 later Overlay calls,
but still made 280,658 paint references. Block indirection alone
can read 2,245,264 B of logical operands at that count. The separate
`db8b7cbde` control (10 tests passed) bound one common 16-bit
offset row after verifying equal supports, and nominated directly
from the changed-colour roles. Its modeled lookup plus scheduling
operands are 691,159 B vs 2,921,520 B on this frame. Reprice if
command or pose bindings are hoisted. No elapsed-time claim.

## Joint control: a different opening need not invalidate the shutter

**Use the first compatible pose as the reference for the remaining
poses, not as a substitute for the actual opening.** A whole-program
match still takes the original route. If only k0 is different, retain
the k1 program, supply k0 through a separate temporary view, and
compare k0→k1 across the union of both supports. On one-sided pages
the other side is transparent. Include every raw half in equality,
even when an RGB comparison alone would permit a longer run. Send
a full colour scatter and revoke history at this boundary. The
temporary's k0 is not a source of reusable k1 owners or vice versa.
This is a colour-only output control. Other mixed schedules still
require ordinary production.

[Private Linux results](2026-12-20-group-stream.counts) from the same
synthetic 2,337-path package. Compare the two actual sequential runs:

| Work over 600 | Before (`460d05cd3`) | After (`a2ff3a8f8`) |
|---|---:|---:|
| Exposures grouped | 590 | 600 (10 with distinct opening) |
| Pixel-poses resolved | 64,020,993 | 54,725,728 |
| Opening or ordinary packed reads in fold | 20,623,900 | 10,588,060 |
| Mask and palette staging B | 160,673,520 | 74,165,888 |
| Ordinary fallback grids B | 189,276,672 | 0 |
| Reference comparisons × 16 B | 828,742,672 | 872,558,592 |
| Encoder handoff B | 46,479,264 | 46,479,264 |

Comparison work **increases**. It includes 1,990,048 mixed opening
transitions, not just 1,981,888 k0 samples. The first measurement
omitted that term. Review also caught a missing concurrent peak;
`a2ff3a8f8` measures 6,010,544 B for temporary program plus adapter
and replay together, not the sum of isolated maxima. The previous
mixed grids alone peaked at 19,407,872 B. Exclude the common retained
program, anchor, history, output vectors, stock miss generation and
codec; this is not RSS. Away from the extra program the maximum
observed adapter plus replay was 92,796 B.

Where exact colour roles and guards agree, stage a single shared
nomination mask. Paint and colour equivalence are separate; neither
can be inferred from cardinality. A page now scans commands once,
applies the shared coverage to ordered pose states, and keeps a
common edit ordinal, not seven pointers. Fall back to ordinary
scalar evaluation on posting overflow, before any output. On frame 1
the command operands were 252,128 B vs 12,070,128 B, coverage
305,888 B vs 2,141,216 B. Still 280,658 applications, 3,461,276 B of
modeled local staging and 13,913,760 B of local reset work. These
are source-level counts, not device traffic or elapsed time.

`363611a9d` passed all 14 `pq-group-test` cases, the independently
decoded edited reel including seeks and a repeat, and the 600 frame
window. The review correction at `a2ff3a8f8` passed the window again:
same 600 clocks, exact original digest over 4,976,640,000 decoded
bytes plus 24 dense checks. Reproduce with the earlier pinned
package and window recipe. None of these private targets changes
automatic rendering or establishes a GPU gain.
