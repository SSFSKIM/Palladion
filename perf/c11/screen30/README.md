# Does a short 60 Hz result predict a longer 30 Hz revision?

These four shots are the **original** screen, before the Text change.
The [Noto Serif repeat](noto/README.md) has its own package identities,
forecast and observations. Do not pool the repeats as new scenes.

**Length picked the faster two-file policy on all four shots, but its
mean absolute relative time error was 61.1%.** Always redrawing would
have made the same choices. [Full screen and limits](#what-transferred).

This is a **development stress test** of two intentionally simple forecasts,
not an independent production holdout. [Inputs](inputs.json) are an untimed
Linux CPU check of every original and revision at `ff98fed29`:
4,425 positions per version across the four [targeted shots](../confidence.md).
[Forecast](forecast.json) was frozen before the first validation on
2026-12-16 (SHA-256 `ec5c0d69eb615b03045621a894c2f5cb542768432dd2e32c2c61e6eb712f4d8e`).
Only recap and physics were initially booked. No averaging over missing
shots. Keep device, timing boundary, codec, one-step setting and 1080p
master preset fixed. The 60 Hz and 30 Hz clips retain their own authored
cadences, different content and different lengths. This cannot identify
an effect of frame rate.

```sh
tools/env python3 -B -m perf.c11.transfer30
tools/env python3 -B -m perf.c11.transfer30 "$COLLECTED_SITTING"
```

The first command reproduces the predictions; the second takes the
directory from one accepted `revision-collect`, **not** a pending set
of timings or a component benchmark. Both built package hashes must
match the frozen CPU inputs, not just one another across repeated takes:
the same scene script can build differently after an SDK change.
Offline scoring reconstructs the plan from the frozen catalog. Live
collection still checks the input on disk. This matters for the mixed
shot: the example's surface resolution argument changed from 40 to 39
with the SDK's resolution convention. The old record belongs to the
old pin, not today's sources. The decision is redraw (cache off) vs
reading and writing the disk cache on both invocations. Four takes
per policy, each a cold daemon and empty frame cache for the original
then the edit, clocked through file close. Quality is measured separately.

- **Length:** scale the four vertex_form file times by the ratio of
  requested positions. An equal-cost-per-position baseline should fail
  where startup or spacing of expensive pictures differs.
- **Family and work counts:** transfer from vertex_form for recap,
  Cross-pollination for physics. No analogues for 3D or mixed work.
  Scale redraw by consecutive key runs (including the first position).
  Charge each distinct original at the cached original's time divided
  by distinct originals. Price each shared hit by subtracting that
  price for each new edit key from the exemplar's cached edit time,
  then dividing the remainder by observed prior hits. Assume every
  shared distinct key hits once. No independent startup term. CPU keys
  are a predictor, not measurements of cache behavior. The inferred
  prices bundle overlapping work; they do not isolate I/O costs.

Use mirrored estimates of actual original, edit and **both together**,
the last reduced from per-take sums. Signed error is (predicted − actual)
divided by actual. Mean absolute relative error weights the two policies
equally within each endpoint. Regret charges the measured excess time of
the forecast's choice. If mirrored differences span zero, leave the winner
and regret unknown. These intervals show the observed spread, not a
confidence interval.

## Results, 2026-12-16

**Both forecasts chose redraw on both shots. Neither reliably predicted
how long it would take.** Both reversed the policy advantage previously
seen on the short 1080p Cross-pollination example; that earlier
comparison was a separate sitting on a different physical host. The
two new comparisons ran alone on a second NVIDIA L4, on one boot with
the same binary, separate validation and timing per shot. Compare
policies within each sitting. Do not infer a cadence or device effect.

| Shot | Redraw: first + edit (s) | Cache: first + edit (s) | Extra cache seconds, two mirrored blocks |
|---|---:|---:|---:|
| [recap](recap.json) | 5.747 + 5.334 | 8.320 + 7.695 | 4.912–4.956 |
| [physics](physics.json) | 10.137 + 9.553 | 14.273 + 13.766 | 7.994–8.704 |

| Shot, policy | Actual both (s) | Length (s, error) | Family and counts (s, error) |
|---|---:|---:|---:|
| recap, redraw | 11.08 | 10.99 (−0.8%) | 6.35 (−42.7%) |
| recap, cache | 16.01 | 20.30 (+26.8%) | 11.69 (−27.0%) |
| physics, redraw | 19.69 | 8.48 (−56.9%) | 73.37 (+272.6%) |
| physics, cache | 28.04 | 15.66 (−44.1%) | 81.99 (+192.4%) |

Length got the **order** of the shots wrong. Physics is shorter but
requires 1,103 new draws per redraw file vs 776 for recap. The
count-based forecast got that order right but transferred a much too
high price per draw from another illustration. Choosing redraw always
would also have lost zero seconds on these two shots. This is not
evidence that either predictor has learned a general decision rule.

All 450 and 116 eligible prior keys hit respectively. The cache path
still read back 758 + 308 pictures on recap and 1,041 + 925 on physics,
8.84 and 16.31 GB respectively vs zero cache readback on redraw. This
does not isolate the cost of readback. One extra uncached original each
took 5.80 and 9.55 s through file close but **34.48 and 39.17 s through
verification**. Do not add the nested stage clocks or infer a tail
distribution from one probe.

## Did the files change?

For each version, all eight timed files matched the validation clip
byte for byte, as did the additional original probe. The [recap](recap.frames.json.gz)
and [physics](physics.frames.json.gz) series retain the per-position
K4 measurements (`first`, `edit`) against each version's own pre-encode
NV12. All 70 and 54 comparison windows respectively passed; the
overlapping boundary picture is counted once. These are codec errors,
not fidelity to an independent rendering reference.

- Recap: in each version, 673 adjacent source pairs were identical,
  ten more than the renderer's 663 reused positions. Decoded luma changed
  on 664. Original median held change was 0.0051 code values RMS, maximum
  0.6664 at position 1,140 (zero-based). Its eight largest held changes
  all fall on multiples of 60. This suggests checking two-second encoder
  boundaries; it does not establish frame type or visible flicker.
- Physics: all seven holds changed on decode in both versions. The worst
  held luma change was at position 600: 0.8172 original, 0.8242 edit.

Run `python3 -m pytest perf/c11/test_screen30.py` in the test environment
to recompute the scores from the eight takes and check the plane and
temporal summaries. The extracts preserve run IDs and hashes, not the
original videos or the full gate records; they cannot recertify isolation
or rerun the decoder.

The first two shots plus the [prior campaign](../confidence.md) covered
99.7 of 770.4 development seconds (12.9%) from four math and illustration
originals. The [native 3D follow-up](#native-3d-follow-up-cube_shell)
and [mixed scene](#mixed-scene-validation-and-two-rejected-timings)
extend that coverage. Independent production performance remains unmeasured.

## Native 3D follow-up: cube_shell

The [transparent relight](cube_shell.json) adds a fifth original and a
fifth origin group to the two campaigns: 105.7 of 770.4 development
seconds (13.7%). It is a six-second native 3D example, not a distribution
of 3D productions. The single-step 1080p30 protocol is unchanged. Its
only forecast was length: there was no 3D exemplar to transfer from.

| Policy | Original (s) | Edit (s) | Both (s) | Predicted both (s) | Error |
|---|---:|---:|---:|---:|---:|
| Redraw | 1.343 | 0.923 | 2.266 | 1.375 | −39.3% |
| Write-cache | 1.751 | 1.342 | 3.094 | 2.540 | −17.9% |

Redraw won by 0.739–0.916 seconds across the mirror pairs. The cache
hit its only shared key and read back 121 + 120 frames. A short shot
also has little room to amortize launch and first-use costs; the
comparison does not isolate them. An additional uncached original took
1.334 s to close, 5.259 s through verification.

**Zero CPU frame bytes does not mean zero synchronization.** The probe
reported zero CPU frame bytes and 124 host visibility barriers alongside
121 rendered positions. At `8a9ec6b5f`, the [encode job](../../../cpp/daemon/jobs/src/jobs.cpp)
takes a device counter delta. [Vulkan](../../../cpp/rhi/src/vulkan/device_vk.cpp)
counts visibility for host-readable writes at submission, including
[Tier 1](../../../cpp/render/tier1/src/tier1.cpp) build and resolve
counter readbacks. Neither 124 stalls nor three retries follows from
that delta. Attributing time would require retry counts and measured waits.

All timed files and the additional probe matched their validation files
byte for byte. All ten [K4 windows](cube_shell.frames.json.gz) passed.
In both versions every one of 59 held NV12 transitions changed decoded
luma. The maximum held change was only 0.1662 code values RMS in each;
the largest single-sample luma error anywhere rose from 27 to 33 at
position 123. A per-frame extremum and a whole-plane temporal error
answer different questions.

## Mixed scene: validation and two rejected timings

The 1,696-position foundation_seams edit changes the key light in the
last 468 positions. The solve reads a locked speech blob to place cues;
the file clock covers **silent video**, not audio delivery. Both package
hashes matched the forecast inputs. At `6b5461696` on 2026-12-16:

- Validation `20261216-182339-main-c11-foundation-6b54616-37591`:
  82 K4 windows passed across both versions.
- Timing `20261216-183940-main-c11-foundation-6b54616-94099`: refused
  at the post-take GPU check after index 3, redraw.
- Timing `20261216-184115-main-c11-foundation-6b54616-1140`: refused
  at the same boundary after index 0, redraw.

**No timing from either attempt is used.** The strict marker returned
76, which could be an active compute client or an unreadable sample.
The later outer samples saw no clients, but cannot establish the state
at the refusal. The original failure summaries said “process” because
the caller lost the marker's output. The CLI can observe shutdown by
socket EOF before the server process finishes destroying device state.
The next pin waits for actual Linux daemon exit by pidfd outside both
clocks, with the same single strict GPU check and no retry within a
take. This closes a race; it does not retrospectively identify a client.

### Accepted pair

[New sitting](foundation_seams.json) at `2d3cec4af`: 8/8 takes, same
daemon binary as the rejected attempts, new validation and isolated timing
on one boot. The validation receipts for the two versions, including every
window digest, reproduced the earlier ones. Every measured file and the
extra verification probe matched the validation bytes for its version.

| Policy | Original (s) | Edit (s) | Both (s) | Length forecast (s) | Error |
|---|---:|---:|---:|---:|---:|
| Redraw | 3.339 | 2.873 | 6.212 | 12.956 | +108.6% |
| Write-cache | 4.457 | 3.677 | 8.134 | 23.929 | +194.2% |

The original has 1,353 immediate repeats and just 343 draws. The cache
hit all 268 eligible prior keys on revision and cut new renders to 75.
It still cost 1.810–2.034 seconds extra across the two mirrored blocks,
**30.9% more time** by the paired estimates. The original and edit
read back 2.845 and 0.622 GB to write the cache, respectively.

The [stage breakdown](../README.md#one-paired-revision) shows where
to investigate. Each row is an arithmetic mean over four takes, seconds
per file. Only these disjoint client intervals sum to file wall time
(before rounding). The encode request includes rendering, cache work
and encoder drain. It is not a codec timer.

| Invocation | Scene to wire | Build call | Encode call | Other |
|---|---:|---:|---:|---:|
| Redraw original | 0.159 | 0.023 | 2.671 | 0.486 |
| Redraw edit | 0.043 | 0.005 | 2.352 | 0.473 |
| Cache original | 0.156 | 0.022 | 3.802 | 0.476 |
| Cache edit | 0.043 | 0.006 | 3.151 | 0.478 |

The encode calls account for +1.929 s of the +1.922 s difference,
with a small offset elsewhere. On every take the Vulkan host barrier
counter was 75 on both redraws, 418 then 150 with cache writes. The
media path's CPU frame bytes stayed zero on all four routes. Neither
observation measures the time spent moving the cache bytes.

One extra redraw original took **3.312 s to close and 36.181 s through
verification**. This gap is not part of the delivery comparison. Across
the [K4 series](foundation_seams.frames.json.gz), in each version 1,357
adjacent source pairs had identical NV12; 1,028 changed luma after
decode. The median held change was 0.00139 code values RMS; the largest
was 0.325 at position 1,320 in both versions (rounded).

## What transferred?

The full four-shot 30 Hz screen tests the length baseline on 4,425
positions per version. On original plus edit, its mean absolute relative
error was 51.4% on redraw and 70.8% on write-cache. The 61.1% headline
gives each shot and each policy equal weight: mean of the four
`score.both.baseline.mean_absolute_error` values. The alternate forecast
did not cover 3D or mixed work; there is no four-shot aggregate for it.
The longest scene (mixed) finished both redraw files in less than a
third of the time of the shorter physics shot. Counting total positions
alone misses the cost of each new image and how often one is needed.

Together with the two short 60 Hz originals, the revision campaigns
cover **six originals from five origin groups**, 162.2 of 770.4
development seconds (21.1%). The mixed scene shares the examples group
with vertex_form. Testing the same math scene again on the mini adds
a stack, not a project. These deliberately chosen shots do not supply
a production distribution. The four replayable policy choices say
nothing about the cost of a different number of edits, higher shutter
counts, or a concurrent preview. No independent film was timed.
