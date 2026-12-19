# What an export can omit after a revision

**Test skipping the prefix first.** Of 10,592 positions in unchanged
two-second groups on 19 C11 development edits, **9,900 (93.5%)** are
in initial runs of those groups. A general rearranger adds just 692
same-index positions here. This doesn't generalize to insertions.
The biggest danger is mistaking a requested random-access point for
a reproducible encoder restart. No partial hardware encode is certified
by this evidence.

Private source and archive analysis, no new device, file or timing run.
Paths below are at `60a36a37b` (not the research branch base);
`perf/c11/screen30/noto/README.md` includes `fec25ce76`. C11 times
are for **silent** complete files. Counts are arithmetic on the archived
one-step CPU key equality patterns, not actual bitstream divisions,
device keys, measured cache hits or time predictions.

## Two different inventories

* `cpp/daemon/jobs/src/jobs.cpp:841–906`: even a reused target is
  recorded and submitted anew. A cached hold avoids a second RGBA
  upload, **not** the conversion. `cpp/media/src/nvenc_sink.cpp:41–55`
  converts every position into a slot of the exported ring. No interval
  cache in this route. `--sink readback` instead selects **RGBA**
  (jobs.cpp:819–825); `readback.cpp:169–191` feeds RGBA to FFV1 level
  3 BGRA in Matroska. No NV12 pass there. The separate raw NV12 stream
  is not the archival master.
* From `perf/c11/screen30/noto/inputs.json`, excluding the four anchors,
  each version has 23,823 positions but only 15,492 adjacent key runs.
  A one-picture immutable NV12 hold across consecutive positions
  could eliminate 8,331 conversions per version, **zero** encoder
  inputs. The edits have 8,927 distinct keys absent from the originals:
  an ideal exact converted-picture store across both files with perfect
  retention would need that many edit conversions if encoding everything.
  Not a proposal to retain unbounded frames. A decoded HEVC reference
  is not an exact input. Neither count credits equal pixels behind
  different keys.
* Different question: same-index copy with a hypothetical reset every
  G = 2 × integer fps starting at 0; keep the short final group. Dirty
  if **any** key differs. For the 16 development 2D pairs,
  `perf/c11/parts.md` gives 204/363 dirty at G=60, 11,895 positions.
  Noto preserved every equality label (`screen30/noto/README.md`).
  Only vertex_form and illustration in that panel are 60 Hz.
  At G=120 instead, vertex_form still needs [360,522) (3→2 groups);
  illustration needs [120,360) instead of [180,300) (2→2).
  Add the three other development rows: expr_surface 540/540 (5/5),
  cube_shell 180/180 (3/3), foundation_seams 496/1,696 (9/29).
  Thus **220/393 dirty**, 11,895 + 120 + 540 + 180 + 496 =
  **13,231 inputs**, including 748 unchanged around 12,483 changed.
  This could avoid 44.46% of revision inputs or 22.23% over original
  plus edit. It cannot skip writing those samples to the output.

Audit of the 173 clean groups, zero-based half-open intervals. Initial
ends are G × floor(first changed / G); final positions are not padded.

| Shot | Clean prefix length | Other clean interval |
|---|---:|---|
| vertex_form | 360 | — |
| camera_pixels | 120 | — |
| foundation_seams | 1,200 | — |
| illustration | 120 | — |
| physics | 120 | — |
| recap | 660 | — |
| four_shapes | 960 | — |
| flask | 600 | — |
| tetrahedron | 0 | [780,872) |
| linearity | 2,280 | — |
| tangent | 1,860 | [1980,2400) |
| mvt | 1,620 | — |
| standing_wave | 0 | [360,540) |

The six other development rows have none. In
`perf/c11/part-keys.json.gz` standing_wave's labels 339…518 match
inside a change whose first and last positions both differ. The last
92 in tetrahedron include a short group. A 31-position unchanged
opening on cube_shell buys **nothing** with this policy. Illustration's
unchanged last 90 cannot be spliced as P pictures after a changed
predictor. Nor can copying the first 181 eliminate all 181 inputs:
even if their old bytes were valid, an encoder starting at position 181
lacks the prediction state. Replaying [120,181) to rebuild it still
costs 61 inputs. No savings for replayed and discarded work.

### Combined, not additive

For one dirty span [a,b), convert at a and at each following key change
through b−1. No predecessor from a skipped group. This assumes retention
within the span even across internal resets. Separate processes without
shared surfaces must also restart conversion on a cut through a hold.
These counts use the Noto `after` labels in `part-keys.json.gz`, not
the number of same-index differences:

| Edit | Cold converts = inputs | Hold-only converts | After copy: inputs | After copy + hold: converts |
|---|---:|---:|---:|---:|
| vertex_form | 522 | 487 | 162 | 127 |
| illustration | 360 | 286 | 240 | 196 |
| recap | 1,439 | 776 | 779 | 335 |
| physics | 1,110 | 1,103 | 990 | 984 |
| tangent | 2,400 | 789 | 120 | 49 |
| linearity | 2,394 | 1,266 | 114 | 59 |

Vertex removes 360 singleton runs; illustration's first 120 are
0…89 with initial hold. Recap removes 0…440 (441 runs); positions
660…676 still require labels 441…449, then 326 runs including 20
returns. Physics removes 119 runs (one held transition at 76);
the other 59 unchanged positions before 179 are all runs. Tangent
must regenerate key 592 at 1860 and 1925 around a 47-position
out-and-back pulse (only 24 new distinct keys). Linearity needs key
1156 on both sides of 57 new positions. E.g. the recap combined saving
is 1,104 conversions, not 660 + 663. And with a stock range encode
it would save **only 660**, not 1,104.

## A reusable unit with a real cold control

Use **one independently started, drained, checked video interval** as
both cold unit and reuse unit. In the present CLI, `palladion keys`
on the new package resolves device preset, epoch, shutter count and
**every** requested snapshot without rendering (`jobs.cpp:1074–1120`).
Charge it; it doesn't save or supply snapshots for later encode calls.
`palladion encode --frames 660-1438 --sink hardware --no-cache`
on that package encodes the 779-position recap suffix in a new session
(inclusive CLI ranges, `cpp/daemon/cli/src/palladion.cpp:349–408`).
An index of complete independent units can replace matching ranges,
including moved ones, with no encoder replay. Key by ordered render
keys including repeats and length, epoch/preset, dimensions, rational
rate, input conversion/tags, active codec settings, implementation and
device/driver, reset and drain convention. Bind each donor to immutable
verified bytes, sample boundaries, decoder config and decoded digests.
The existing sidecar alone binds neither bytes nor encoder settings.

Two separate claims:

1. Exact reuse vs **the same independently chunked cold export**.
   Each unit starts without incoming references or lookahead and is
   fully flushed. Match fresh isolated decodes in destination order,
   including through all joins. If even independent re-encodes vary
   in decoded samples, don't claim exact fresh equivalence.
2. Exact equivalence vs **today's uninterrupted hardware export**.
   Unknown. Keep that export as a separate control for both quality
   and speed. IDR can reset the decoder without recreating hidden
   encoder state. No per-session cold identity follows from one
   deterministic file hash over repeated uninterrupted takes.
   Changed decoded bytes vs the uninterrupted control mean a different
   quality experiment, not a transparent speedup. The Phase 1 spec
   A4 requires exact concatenation of independent decodes; C7 keys
   closed chunks at beat boundaries. This two-second grid measures
   exposure, **not** solved beats. Never let an early insertion force
   a global recut: local +1 in `perf/c11/edits.md` shifts intact moves
   with zero new distinct keys. Key a moved intact unit by its ordered
   sequence, rebase its clock; an absolute-time animation can miss.

For hardware admit only a narrow verified subset. NVENC requests Main
8-bit 4:2:0 P1, QP20, no lookahead, I/P, repeated headers and a
two-second IDR period (`nvenc_sink.cpp:200–240`, `sink.h:99–112`).
VT sets a **maximum** interval, no reordering, speed priority, quality
0.9; its callback prepends parameter sets on sync (`vt_sink.mm:59–99,
464–498`). Neither request nor a container key flag proves closure.
Require actual IDR entry, matching VPS/SPS/PPS and sample description,
no leading pictures, reordering, external reference, conflicting SEI,
parameter changes or end markers inside the composition. Reject CRA,
ordinary intra, open or unknown structure on this path. Keep complete
access units (AU), not arbitrary NALs. Validate isolated decode from
the advertised reset, continuous decode including boundaries, and
backward seeks from the finished index at each join and interior/tail
targets against the appropriate cold output. Compare every plane.
The mini camera case (`perf/c11/metal/README.md`) changes Y on 7
holds but at least one plane on 18 in the edit. The mini vertex case
had eight file hashes for one decoded stream per version.

Rebuild the destination timeline and index once. For this non-reordered
HEVC path `cpp/media/src/mux.cpp:5–18` takes Annex B, stamps by frame
ordinal at p/q, sets PTS=DTS, timescale p, VUI via hevc_metadata,
hvc1 and faststart. Check **all** starts i·q, durations q, end N·q in
track ticks, actual sync table, hvcC, dimensions, limited BT.709 matrix
and primaries, sRGB transfer, centered chroma (VUI and applicable
container tags). Don't concatenate MP4 boxes or trust clip durations.
No copying stale sidecar ordinals or inventing render counts for copied
samples. Drain/close before rename and replace the manifest last
(`jobs.cpp:919–952`); fail closed on stale key, failed submission,
missing output or invalid join. A retry pays for discarded work.
`perf/c11/delivery.py:35–126` checks starts and decode hash but not
all this; its current source counters don't represent chunk hits.

For **archival** output require decoded RGBA including alpha equal to
raw render, no RGB→420 route. A changed FFV1 frame can affect later
entropy contexts; use independently initialized sequences with matched
CodecPrivate and verified reset, not arbitrary intra-frame packets.
Rebase absolute Matroska boundaries, not sums of rounded durations
([clock proof](2026-12-17-ffv1-rates.md)). The earlier private
[beat fixture](2026-12-17-ffv1-beats.md) exercised NV12, not proof of
this BGRA production route.

No narration track enters either current pipe. For a narrated master,
reuse video only; resolve the destination audio and caption timeline
from the new solve, including locked input identities, alignment and
placements. Decode with priming/padding honored, trim, fill and resample
on one absolute sample grid; encode/mux narration once. Check first and
last audible samples, total presentation span, sync at moved cues,
captions and stream selection after close. S4 found 1,105 priming
samples on its 44.1 kHz MP3 (25.1 ms; S4 findings:113); don't apply
that number to other assets or per video cut. Audio-only changes can't
justify reusing a whole container from video keys. No claim here for
audio speed, B-frame timing, or public integration.

## What must pay for the first write?

On the Noto L4 redraw takes (indices 0,3,5,6 of `recap.json` and
`physics.json`), mean edit **client encode call** is 3.7004 s and
7.81785 s. It includes rendering and drain. Original plus edit wall
is 10.948 and 18.918 s. If only that edit call improved, even removing
it entirely would cap pair speedup at about 1.51× and 1.70× respectively.
Not attainable estimates. More usefully, to win **10% less pair time**,
a prefix-only design must save net 1.095 s / 660 = 1.66 ms per skipped
position on recap, vs 1.892 s / 120 = 15.77 ms on physics, after
charging all first-file overhead. These are break-even prices, not
uniform costs. Original elementary streams were 3,702,204 and
22,395,433 bytes; no byte share follows from prefix length. Charge
key discovery, cold forced resets and retention, surface high water,
donor validation/reads, all new encodes, restamping, full output I/O,
index finalization, sidecars and failures. Compare to uninterrupted
redraw **and** fresh same-cut, through both file closes; through full
verification separately (recap's single original took 5.662 s through
close vs 34.677 s through verification). No host measurement here.
