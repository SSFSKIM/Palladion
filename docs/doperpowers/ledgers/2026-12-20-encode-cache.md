# Why a cache-only revision can still fill the encoder

**Measure where the encoder runs out of work before changing the cache.**
The 1080p Metal cue-only revision removes all 104 renders. It still
expands and uploads 862,617,600 bytes, converts 331 pictures, and
submits all 331 timestamps. A reported zero readbacks or host barriers
does not measure any of those costs. This is an analysis of C3's existing
paired evidence and the implementation at `69178c77a`, not a new timing.

## Paired evidence

Warm hardware encode, one revised package (all eight copies SHA-256
`8f78e331d0d78e39e14b6ceacca883dd099e8a57774fe34e1cf032a8297658f3`).
The existing ring-pairs reports for C3 #575 record these job seconds;
N = no cache, C = read cache. Exclude the preliminary 0N. All eight
report 331 frames, 227 reused and 937,911 bitstream bytes; N rendered
104, C hit 104. Byte count does not establish visual parity.

| Order | N | C | C − N (ms) |
|---|---:|---:|---:|
| NC | .668444 | .670832 | 2.388 |
| CN | .649023 | .657728 | 8.705 |
| NC | .638248 | .643896 | 5.648 |
| CN | .638066 | .653519 | 15.453 |

The ratio of arm medians is +1.86%; median of paired differences
+7.1765 ms (median of ratios +1.11%). This small sample without
stage attribution does not identify a regression mechanism. The
first uncontrolled observation is not a usable estimate.

## All-hit edit on Vulkan: the penalty is inside the daemon job

**Try removing the raw round trip before tuning startup.** Separate
evidence from the Metal pairs above: C11's exclusive L4 unroll retime,
measured build `1859df3dd4352262e2a2584be819ab500e131cea`, receipt at
`ea27c3f5c017100a0e20aadf09761e8d0391f40a:perf/c11/cue-run/`.
No new hardware run. All 18 takes agree per version on the container
hash and length (original 374,535 B; revision 379,353 B). Each
read edit hit 104 prior keys, rendered zero and reused 227 holds.

| Candidate minus control, ms | Rotation 1 | Rotation 2 | Rotation 3 | Mean |
|---|---:|---:|---:|---:|
| Read vs redraw edit, both after write | +323.430 | +232.376 | +273.358 | +276.388 |
| ↳ daemon encode job | +319.822 | +230.190 | +261.007 | +270.340 |
| ↳ outside job | +3.609 | +2.186 | +12.351 | +6.049 |
| Write vs redraw original | +307.956 | +423.117 | +357.457 | +362.843 |
| ↳ daemon encode job | +311.140 | +418.692 | +374.019 | +367.951 |
| ↳ outside job | −3.184 | +4.425 | −16.563 | −5.107 |

Replay from `receipt.json`: group takes in order into mirrored blocks
of six. In each block subtract the two-take control mean from the
two-take candidate mean, separately for file wall (`first_ns` or
edit `wall_ns`) and `file_stages[phase].jobs_ns.encode`. Subtract
the latter difference from the former before rounding. Use
seed-read minus seed-redraw on edit, seed-redraw minus redraw on
first. Both wall vectors and the two same-policy controls reproduce
`score.json` deltas exactly, including half nanoseconds. Both controls
cross zero on wall and job. The client encode call minus the nested
job changes by <0.35 ms in each contrast in each block (client 0.1 ms
precision). 97.8% of the aggregate read excess falls inside that job;
on write the remainder offsets part of the job excess. These are
means of paired differences, not C11's typical time or a GPU timer.

At the measured build, `cpp/daemon/jobs/src/jobs.cpp:763–961` times
setup through publication of the sidecar. In the all-hit path:

- No outstanding render tickets hide the next load. The delegate
  delivers inline (delegate.cpp:408–425). The cache allocates a
  value-initialized vector then checksum-decompresses into it
  (frame_cache.cpp:162). On a new key, VkDev::writeTexture copies to
  mapped staging and queues the upload (device_vk.cpp:2254). This
  is **not** a device-idle wait per key. Each pass over all distinct
  RGBA payloads touches 862,617,600 logical bytes, not a measured bus
  count. Holds already skip this upload.
- The default hardware sink converts on every submission. The
  CUDA timeline wait is stream-side. In steady state, before reusing
  a slot the producer collects the old bitstream with a blocking
  lock and hands bytes to the muxer (nvenc_sink.cpp:41,339).
  With depth 16 that's 315 receives during record, 16 at drain.
  Neither a blocking API nor a zero host-barrier count tells us how
  long it stalled.

A discriminating next comparison keeps conversion, submission order,
sink depth, output and hit schedule fixed. Contrast inline hits with
a prevalidated, resident RGBA donor, then with device-resident hits,
charging donor construction and peak retention separately. Record
load, staging, receive, drain and publication boundaries without extra
synchronization. A faster read path would still have to beat redraw;
the observed difference is **not** the sum of isolated decode costs.

### A conversion control that needs no extra donor

In `frames.json.gz`, split before every position whose
`quality.source_held` is not true. Exactly seven runs per version
are longer than one. In order their lengths are 29/33/33/46/49/10/34
and 29/55/11/46/49/10/34. These are measured source holds, not an
online identity test. Using a validated consecutive-key run token
from the caller, a depth-16 round-robin slot would already hold
the same input for sum(max(length − 16, 0)) = **128 original / 133
edit** positions. That leaves 203 / 198 conversions without an extra
copy. A distinct pitched NV12 donor could cover the remaining 99 / 94
holds but costs 3,317,760 B at pitch 2048 and needs a seed and a
successful producer outcome. Both ideas target costs common to
redraw and read; neither explains the gap above.

Conditional work model only. A slot hit depends on verifying that
the encoder preserves its input and that a released, unmapped slot
can be remapped for another read while still externally owned.
Keep the real hand-off serial separate from the new submission,
check both outcomes, collect the previous bitstream and unmap before
reuse, and take back before a new write. Never infer identity from
a Texture pointer: jobs.cpp:841–876 overwrites the same upload
texture for different keys and FrameSink::record receives no key.
Keep all 331 timestamps, encodes, failure checks and mux writes.

### The same source returns at 146; the decoded differences persist

The collector ran `cue.check_pair` on **device** timelines:
only [71,146) changed key and original [70,125) equals revised
[92,147). It also bound the validation NV12 replay to each key
sequence (`paired_clip.match_source`). Assuming the same key yields
the same source on this device, **at least 93 additional positions**
decode differently despite equal input. This comparison is between
versions, not routes. Source bytes per position were not archived.

| Zero-based positions | Different per-plane error totals | Largest absolute plane PSNR change |
|---|---:|---:|
| [0,71) | 0 / 71 | 0 dB |
| [146,180) | 34 / 34 | 1.12835 dB |
| 180 | 0 / 1 | 0 dB |
| [181,240) | 59 / 59 | 0.00613 dB |
| [240,331) | 0 / 91 | 0 dB |

Reproduce from `frames.json.gz` (compressed SHA-256 checked against
`frame_metrics_sha256`). For each frame in first and edit, invert
`tests/reference/src/compare.cpp:54,384`: round
`N * 255² * 10^(-plane_psnr_db / 10)` to the nearest integer,
N = 2,073,600 / 518,400 / 518,400 for Y/U/V. Every result was within
1e-6 of an integer. Count positions where any component differs.
At 180 both triples are (153333,32653,31756); at 181 they are
(117909,31678,31893) vs (117905,31680,31897). Even when realigning
the 55 moved poses by 22, 27 differ.

A conservative lower bound on differing sample locations summed
across the equal-key suffix is **5,191** (5,069 before 180, 122
after). Per plane and position divide the absolute difference of
squared-error sums by the square of the larger observed peak error
and round up, counting zero for zero difference. Each differing
sample can contribute at most that square. This is neither the
actual pixel count nor a visibility threshold. Equal totals do not
prove equal pictures. Exclude temporal residual deltas: those also
depend on the previous picture. The configured 60-picture GOP, I/P
only, constant QP and disabled lookahead do **not** establish an
observed restart or a safe splice. Do not infer packet boundaries,
a codec mechanism or perceptual harm from these numbers.

### Even an ideal donor lookup by source picture misses

Separate CPU diagnostic, not L4 or a reconstruction of missing L4
samples. Use `bc8db6618:perf/c11/cue-run/reconstruction.json.gz`:
same two packages, CPU overlay, RGB24 to NV12, software x265.
The archive retains tight source and decode hashes at every position.
For each mode separately, map each original source hash to the set
of **all** decoded hashes it ever produced. All 104 input pictures
recur in the revision. Seven original inputs have multiple distinct
decodes (up to ten each for CRF, 33 for QP).

| Revised positions / 331 | CRF 23 | QP 23 |
|---|---:|---:|
| Match original decode at the same position | 211 | 220 |
| Match some original decode for that source, any position | 211 | 221 |
| Best one original decode per source, chosen with hindsight | 157 | 90 |
| No matching original decode even without requiring same source | 120 | 110 |

For the third row, for each original source choose the most frequent
**available** decode paired with it in the revision, counting zero
if none; sum those frequencies. The second row gives every position
its own choice. The only extra match from searching other positions
was revised QP position 72 against original 70. **None of the 55
moved poses** has any matching original reconstruction in either
mode. In CRF, eleven positions already differ before the first changed
source; in QP, two. Keep the prefix in exact comparisons too.

This bounds a bank of *decoded pictures* targeting the precise
reconstruction of each fresh encode. It says nothing against reusing
all 104 lossless source pictures, and a matching decoded picture
does not grant permission to transplant an inter-coded packet.

## What the counters omit in the Metal pairs

- The retained cache has 104 entries totalling **4,413,155 B**
  including headers (min/median/max 23,139/39,192/62,023). Inspection
  of sizes and header fields only: all 104 keys matched their filenames,
  declared lengths matched extents, dimensions 1920×1080, raw size
  8,294,400. No payload or timing measurement. The
  [load path](../../../cpp/render/delegate/src/frame_cache.cpp#L136)
  reads a bounded file, checks the header and Zstd frame, allocates
  a raw vector and verifies the content checksum while decoding. An
  optional extra full raw digest is off by default. That 195× expansion
  makes the directory size a poor proxy for a hit's work.
- [Dispatch](../../../cpp/render/delegate/src/delegate.cpp#L393)
  snapshots and keys every request before testing consecutive reuse.
  In this all-hit case a load and delivery complete inline before the
  next lookup. The four-entry pending limit is **not** a prefetch queue:
  hits can accumulate only behind outstanding render tickets.
- [Encode](../../../cpp/daemon/jobs/src/jobs.cpp#L841) retains a single
  upload texture across a hold. The 104 distinct pictures each incur
  [a mapped staging copy](../../../cpp/rhi/src/metal/device_mtl.mm#L1771)
  and an upload before conversion. This is logical volume, not a DRAM
  counter. [Host barriers](../../../cpp/rhi/include/palladion/rhi/rhi.h#L712)
  count GPU visibility to mapped reads, not CPU waits or uploads.
- Both arms [convert again](../../../cpp/media/src/vt_sink.mm#L191)
  for each held timestamp. The 227 holds alone correspond to 706,060,800
  logical NV12 bytes, excluding padding. At default depth 16 the
  [producer can wait or force completion](../../../cpp/media/src/vt_sink.mm#L149).
  [VideoToolbox delivery](../../../cpp/media/src/vt_sink.mm#L450) and
  [mux handoff](../../../cpp/media/src/vt_sink.mm#L495) are distinct;
  output credit is returned only after the latter.

## The comparison that would change the decision

Capture one fixed-size CPU record per timestamp with no new GPU wait:
key-ready, cache read and decode boundaries, upload return, conversion
submission, GPU callback, encoder call boundaries and mux enqueue.
Record depth waits, forced completions, outstanding counts, final
drain and close separately. Align by output position and use wall
intervals; adding overlapping durations double counts.

If the pipeline empties during hit supply, compare one lookahead
decode against serial supply, charging the extra 8,294,400 B raw slot,
bounds, cancellation and fallback. Keep validation before publishing
a hit. If output cadence is unchanged and the saved work turns into
depth waits, reduce repeated *conversion* under consumer ownership
instead. Holding a source texture does not permit writing an encoder
surface that is still in use. Skipping timestamps or altering the
codec is not an equivalent control. No scheduling or default change
is justified by these totals alone.

## What this exercises in the port

Do not use the current hit count as the target for the new loop.
The N4 [cache policy](../plans/2026-12-14-p1-c12-n4-frame-loop.md#L278)
explicitly excludes 2D-only frames from automatic reads and writes.
For a 2D-only revision like this one, compare forced reads against
no reads to isolate the transport cost, and verify automatic mode
does not depend on populating the disk cache. Keep adjacent holds
distinct from disk hits. For a mixed scene eligible for automatic
reads, measure both paths against the same output and reuse schedule.
A conversion or codec bottleneck common to both can put the same
floor under both paths even if drawing and loading have different
costs. The observed job difference is not a per-frame load price.

## Unchanged inventory is not an unchanged movie

Use ordered identity, not a set of keys. In the separate recorded
Linux cue control (`5d368fba1:perf/c11/cue.json`), each cut has
331 positions, 104 distinct keys, 104 runs, and no key is new.
Moving 55 poses by 22 positions changes **75 positions** (71–145)
and the ordered digests differ. This rejects whole-video reuse.
It does not prove the key sequence of the Metal runs above.

The standalone [identity check](2026-12-20-movie-identity.counts)
at `ec4210237` takes that exact JSON as its negative. Its positive
is synthetic: 96×64 swatches, 331 at 30 Hz with stock FFV1. A
closed donor copy was independent of the original; mismatched
profile, ownership, requested side effects, substituted bytes and
ordering were refused. Using actual key flags, the check copied
[0,60) and [156,331), re-encoded [60,156), and compared the joined
sequence to a fresh whole encode. All 96 fresh and 235 copied
positions passed independent stretch and joined decoding and packet
comparison. A stale but decodable middle was rejected.

A **hypothetical** shared 60-frame closed grid leaves 211 reusable
positions, not 235. Neither count transfers to hardware HEVC.
A maximum keyframe interval is not an aligned closed random access
schedule, and independent rate control can change quality at a join.
No production movie identity, approval or reuse has been installed.

## Real 1080p retime: only two histories need a fresh encode

[Writer and closed-file evidence](2026-12-20-window-surgery.counts)
at `feeb9a864`, using the earlier **lane sender**, not the newer
grouped fold. This private FFV1 study uses the synthetic 2,337-path
package and its actual eight-step exposures. Hold source 58 through
position 64, then play 60,62,64,66,68 and resume identity at 70.
The untouched file disagreed at **11 pictures (59–69) but 13 packets
(59–71)**. Reusing a packet just because its decoded picture looks
unchanged would have missed the extra history.

Rebuild [48,72) independently. At the observed 12-picture reset
interval the other 576 packets survive. The revised encode submitted
24 pictures (199,065,600 B of codec input vs 4,976,640,000 B),
including 21 partial updates. The split still copied all 600 packets,
discarding the old 24; joining copied 37,660,065 B of donor payload
and 1,574,537 B of replacements. No measured wall-time benefit.
This relies on independent lossless stretches and a matched profile;
no HEVC, arbitrary timing, audio, production cache or container-byte
identity claim.

Reproduction in fresh private scratch with the normal pinned package,
installed CLI and one thread. Run `MathPackage.StreamOnly` once with
`PLD_STREAM_ONLY=1 PLD_WINDOW=1`, once with
`PLD_STREAM_ONLY=1 PLD_REPAIR=1`, logging each separately. Set flags
per command. Run `python3 -I cpp/media/tests/delivery/window_surgery.py
assemble "$TMPDIR"` before generating any new reference. Only after
CLOSED run `MathPackage.UnprunedWindow` with
`PLD_WINDOW=1 PLD_FRESH_RETIME=1`. Run the same script with `verify`,
the scratch path and the three logs in that order. All ordered
payloads, clocks, profile and pixels matched the separate fresh
600-picture encode. The verification pass probed and decoded 2,424
pictures including isolated cuts and the stale negative; that work
is not the revision cost.

## Discover a repair interval from two authored packages

[Private CPU build and offline replay](2026-12-20-tangent-plan.counts)
at `5cdf1d3c1`. In a fresh private TMPDIR with matching SDK, daemon
and pld-ir, run [tangent_plan.py](../../../cpp/media/tests/delivery/tangent_plan.py)
as `capture "$TMPDIR/pair.json"`, then `replay` on that file with
the emitted digest. Two uncached 30 Hz builds of the translated
tangent lesson, changing one emphasis scale 1.05 → 1.15. The
[1800,2040) one-step CPU rows matched in forward and reverse order
in each version. Between versions 47 positions changed, with
24 distinct new keys.

If **both** movies have independently restartable units aligned
every twelve pictures, the minimum repair interval is [1872,1932),
60 of 240. Substituting the original first dirty unit fails at
1878. Offset one version's interior starts by one and no internal
common cut remains: repair all 240. This proves planning on
actual CPU keys only. Neither reset schedule was observed here;
no device keys, encoded output or reusable bytes certified.

## Render and join those packages, not a hypothetical key schedule

[Closed CPU experiment](2026-12-20-tangent-surgery.counts), `c8b25e43a`.
The donor actually had 20 twelve-picture starts. Rendered only
[1872,1932) from the edited version for the repair. Split all 240
old packets, discarded 60, joined 11,333,445 B of old payload with
3,802,405 B from the new run, then sealed the output **before**
rendering the fresh control. The revision submitted 497,664,000
raw RGBA bytes instead of 1,990,656,000. That omits neither the
need for a donor nor the cost of remuxing the entire file.

All 47 changed keys [1878,1925) changed pictures. **54** compressed
packets changed, through 1931: copying by pixel equality alone
would have retained seven packets from the wrong coding history.
The join matched all 240 fresh ordered packet hashes, timestamps
and decoded pictures. Probed and decoded 1,020 pictures including
each isolated stretch, repair and stale controls. Not evidence of
byte-identical containers or arbitrary twelve-frame cut safety.

Reproduce with the private Linux release build, one pinned CPU
and fresh private TMPDIR, as in [tangent_surgery.py](../../../cpp/media/tests/delivery/tangent_surgery.py).
Build `pq-tangent-frames` and `palladiond` first. Use the locked
CMake dependencies: reconstructing the compiler command by hand
missed the FlatBuffers headers. The stock CPU overlay feeds a
test-only one-step fold and a single-thread FFV1 CLI. This does not
add a donor to FrameSink, certify a device key, fix a production GOP,
exercise HEVC or audio, or measure elapsed savings. The exact cut
times (2400 and 4400 ms after the window starts) make this a weak
test of shifted endpoints. A revised duration needs timestamps from
global output order, not the sum of separately rounded durations.

## Insert or drop a frame before an unchanged suffix

[Shift control](2026-12-20-tangent-shift.counts), 5f7e61c78,
same setup with [tangent_shift.py](../../../cpp/media/tests/delivery/tangent_shift.py).
Encode [1878,1896) once as 1+1+1+12+3 independent FFV1 units.
Duplicate or remove the third unit. A packet-only libavformat join
read and wrote all 19 or 17 packets, **zero revision encodes**.
Seal before decoding. All 108 decoded verification pictures across
five units and five joins matched the intended source order.

This catches a failure that checking ordered pixels and compressed
payloads alone cannot see: preserving local times plus rounded
offset produced 166 instead of 167 ms at position 5, and four
further 1 ms errors. Shortening just the last duration produced
566 instead of 567 ms even with every start correct. Both negatives
had the same decoded hashes as the corresponding good joins.
Compute boundaries from absolute **output** ordinal including
the end, never by adding rounded local durations. This moves whole
independent units, not an interior splice, a free cut at any frame
or a production chunking policy.

## Paint into the 60 repair frames without a dense intermediate

[Two passes](2026-12-20-tangent-borrow.counts) with the same stock
CLI donor, joins and independent fresh checks above. Also build
pq-tangent-borrow and run tangent_surgery.py with `--borrow`.
First use e234406df, then 945141dd7 with PLD_TANGENT_UNDO=1.
This uses pinned CPU pixel arithmetic, not the production GPU sink.

Use the union of all command spans per 64×4 header. Resolve the
original program with original 4×4 classification at each supported
column. Write the four BGRA pixels directly on the writable codec
surface, including transparent holes. Restore *previous-only*
columns to backdrop (omitting them failed at 0,0 in 0793d1894).
Reset on new surface without history or changed backdrop. With
the inverse journal enabled, first verify each scene snapshot's
frame key against the plan. Hold an identical picture or undo one
edge on the exact predecessor key. Mark the restored columns for
future clearing. A miss goes through normal production; eviction
discards the chain, never a partial transition.

| 60-frame interval | Dense CLI | Borrow | Borrow + inverse |
|---|---:|---:|---:|
| Expanded frames / strokes | 60 / 1,020 | 60 / 1,020 | 25 / 425 |
| Resolved sites | 124,416,000 | 3,763,472 | 1,570,336 |
| Final pixel writes, B | 497,664,000 | 23,102,336 | 8,305,216 |
| Raw pipe bytes per crossing | 497,664,000 | 0 | 0 |
| Logical codec input, B | 497,664,000 | 497,664,000 | 497,664,000 |

The 11 holds and 24 reversals left only 1,352 changed words
worth saving. This cost 6,031,872 B of old canvas reads, 10,816 B
of delta writes and as much again in reads. The prototype reserved
1 MiB for deltas plus edge metadata and 64,800 B of column history.
The first full paint already costs 8,294,400 B. The 60 pictures
still incur all snapshot/key checks, encoder inputs and packet
writes; the joined FFV1 stream has **identical ordered packets**
to fresh, not necessarily identical container bytes. All 1,020
verification pictures matched in each pass. No natural copy on
write. A further 12 submissions separately checked padded stride,
a retained frame forcing one 8,294,400 B active copy, poisoned
reset and exact decode. No timing claim or general cache policy.

## Trade packet size for fewer codec submissions

[Independent packet bank](2026-12-20-tangent-bank.counts),
2a4b8b51d, same inputs, `--bank` instead of `--borrow`, journal
off. The one-frame GOP had incompatible CodecPrivate. Do **not**
edit the header. Instead start stock G12 for each new key and
keep only its first packet. Count 25 codec opens including the
rejected profile. The extra pass over the donor found one
matching independent packet. With 24 new keys and 36 packet hits,
that covered all 60 positions. Packet backing 1,739,433 B; decoded
or uncompressed frame storage is not used for these hits.

The revision submitted **24 frames**, 199,065,600 B of codec input
instead of 497,664,000. On this arm 55 packets differ vs fresh G12
within the repair, none outside. Joined file 15,503,033 B instead
of 15,139,090 (+363,943 B, 2.40%). Swapping two replay packets at
1872 and 1902 was rejected. Ordered pixels and clock still match
fresh; verified 1,020 pictures. This is the smallest submission
count tested here, not a timing win: repeated codec setup, extra
donor reads and a larger result may outweigh it. Prefer the
inverse journal when preserving the actual G12 packet sequence
is required. Neither strategy assumes inter-coded hardware packets
are independently reusable.

## Integration boundary

Keep these private tests out of the live sink. Independent closed
units belong above ordered frame commits. A reusable unit needs
the ordered **full** render identities, the effective encoder
profile including restart and rational clock, and a verified
closed artifact. Neither these CPU frame keys nor a short record
join ID establishes that. A donor-dependent packet layout is not
automatically a reproducible cold profile. Preserve normal stop,
drain, output ownership, audio and caption obligations. C11's
lossless protocol counts raw pipe bytes per encoded position;
a linked writer with zero pipe traffic and different submission
and output counts cannot be reported under that protocol unchanged.

At combined 4d7fcbcce, all seven motion and painter tests and the
1,020-picture journal path passed after integrating the bank. The
shared-host load guard stopped the command at 5.42 before the
last 12-picture decode. Rebuilt the same pair under the guard
and checked just that padded/retained/reset control against an
independent dense [1872,1884) encode: matching profile, packets,
clock and raw RGBA (both decoded hashes 117ea2b49b5d…e01ad5).
