# C11 benchmark record

**[What we can predict](confidence.md).** Keep the delivered-file
evidence separate from the [executable library](library/README.md),
[reference population](panel/masters.md) and [native raster comparisons](grid-transfer.md).
The [full narrated revision](panel/ripple.md) measures work through
actual file assembly and verification, not time from a Palladion scene.

[Replay the four native file trials](confidence.md#how-much-faster-does-an-inner-clock-look)
with `tools/env python3 -B -m perf.c11.endpoints`. On the same files,
counting only the daemon encode job overstates the delivered position
rate by 15–94%. This comparison uses no GPU timestamps.

The [native revision panel](native-panel.md) measures six silent
examples and their edits, including duration changes. Its ordered CPU
keys, solved timings and 1080p overlay digests are separate from the
historical translations and hardware measurements.

**Text changed with #444.** The [Noto Serif recording](screen30/noto/README.md)
separates that build from earlier trials. Identical scene names, durations
and cache-hit counts do not imply the same pictures. The CPU catalog
records the schema, package hash and ordered one-step keys for each
version. It contains no serialized packages. Rebuild from source after
a schema change; use the original pin to reproduce a historical trial.

Use the terminal event to interpret a row. *Frame replay* is a warm renderer
completion, *synthetic sink* starts with supplied frames, *file* in the first
revision experiment starts before Python and ends on successful process exit
after the daemon drained the encoder, closed the file and wrote the manifest.
They are not interchangeable. A2 and NA4 stay open: a successful report for
one experiment does not close the performance record.

From the repository root:

```sh
tools/env python3 -B -m pytest -q perf/c11
b() { tools/env python3 perf/c11/bench.py "$@"; }
b baseline
b replay-audit                        # predict take 2 from take 1, within host
b quality "$GATE_RUN" --host mac       # or l4; requires the K9 encode-check job
b quality-clip "$K4_COMPARISON"         # standalone, aligned pld-compare yuv JSON
b coverage "$GATE_RUN" --host mac      # or l4; requires the examples job
b pressure "$GATE_RUN" --host mac
b transfer "$FORECAST_GATE" "$CAPACITY_GATE"
b replication                          # offline; optionally --policy "$POLICY_GATE"
b slice "$N1_ROWS" w_math 8 --arms new merged
b verify-file "$ENCODE_OUTPUT"
```

- `baseline` reconstructs historical controls from C1's checksummed files.
  Arrays follow take order (edit medians keep the original take numbers).
  See [the C1 record](../baselines/c1-recomposition/README.md#record) for
  disturbed rows, cache write noise and why those runs cannot rank a new arm.
- `replay-audit` tests two proxies on those historical runs. See below.
- `pressure` accepts the four-arm N4 forecast and capacity gate formats.
  It checks the requested range, demand agreement, lag and summary counts.
  The maximum saving in a sliding ten-frame window and the residual
  indicate dependence on a burst. The windows overlap. They are not
  independent observations or an estimate of speed. The 4K capacity
  experiment compares IDs and counts, not full color.
- `transfer` joins [the two Metal pressure records](resolution.md) at the
  same position and shutter step. It is deliberately limited to two reviewed
  pins. The matched raw counts are available without either host.
- `replication` tests whether each ratio of totals predicts demand at later
  positions of the same shot. With `--policy`, verify those pairs and four
  repeat controls against the reviewed policy log.
- `slice` inspects older N1 cost records named by seed, head, workload
  and steps. Supply the actual producer labels, never guess the control.
  Use `--seeds 6` only to read the original deep test. This diagnostic
  cannot establish driver, binary, clean checkout or sitting.
- `verify-file` accepts successful scene.py build-to-encode output, not
  a handoff stream or a render-only job. It checks the sidecar and decodes
  the frame sequence, including presentation times and an image digest.
  A delivery comparison still needs its applicable parity control.

## How much can a repeatable measurement mislead?

In the [C1 replay matrix](../tools/w3d/replay.sh), choosing how many frames
to run in flight by the smaller median GPU time would have picked the slower
wall time in **six of nine configurations**. Both takes agree on every GPU
choice, and separately on every wall choice. Repetition alone would not
have exposed the problem.

Use the first take's GPU choice (one or three frames in flight) and price
it using the second take's measured wall times on the **same host**. The
table shows extra elapsed ms for the complete 60-frame pass relative to
the faster wall choice. Three had lower elapsed time everywhere here.

| Host and transparency | W-3d 1080p | W-3d 4K | f12 1080p |
|---|---:|---:|---:|
| mini, A-buffer | 120.06 | 0 | 24.84 |
| mini, tile | 0 | 270.48 | 0 |
| palladion-l4, A-buffer | 316.44 | 321.00 | 14.16 |

For example, W-3d at 1080p on the L4: 27.9562 vs 28.7867 ms on the
GPU favored one, but 34.357 vs 29.083 ms per frame elapsed made that
choice **18.1% more expensive**. A queue can overlap work even when
individual frames take longer. Some decisions here are close: three
of the six misses differ by less than 2% on the first GPU reading.
This tests a literal minimum, not significance or a policy for deployment.

Resolution is another source of error. For all nine W-3d configurations
with matched eight-step 1080p and 4K runs (including oracle sync), the
first 1080p wall time times four **overpredicted** the second 4K wall
time: by 42–48% on the mini, 14–26% on the L4. Predicting instead with
the first actual 4K run missed by at most 0.15% and 3.67%, respectively
(absolute error relative to take 2). This is not a new universal scale
factor. See also [how pressure changes at 320](resolution.md).

These are retrospective checks on two fixtures, not nine independent
productions. Both clocks come from [profiled warm replay](../tools/w3d/tools/pld_w3d.cpp):
the GPU median of 60 complete timestamp pairs versus the elapsed pass
through the last finish divided by 60. They differ in both boundary and
aggregation. The fixed run order, profiling overhead, memory cost of
concurrency and lack of file delivery rule out selecting a production
default here. Use the intended consumer's clock for that decision.

## What a merge's examples actually exercised

`coverage` reads the five 640×360 preview example reports from a clean
passing examples job. The [runner](../../tools/lib/run_examples.py)
uses `--all` and a fresh cache per scene, **not per job within the scene**.
The sheet warms the render, then the render warms the encode. Check both
jobs' actual frame sources before using an encode to exercise a renderer.

For landings 26–30 (heads `ff0d0c08a`, `ad038af64`, `091dc3493`,
`66a1b0fa8`, `a356a2b7b`), all five scene counts repeated on both
the mini and palladion-l4. Per host per landing:

| Phase | Rendered | Cache hits | Reused | Positions |
|---|---:|---:|---:|---:|
| Raw frame output after sheet | 1,560 | 51 | 1,658 | 3,269 |
| Hardware encode after raw output | 0 | 1,612 | 1,657 | 3,269 |

The encode still does uploads, conversion, encoding and file work. It
does **not** exercise new scene rendering into that sink. Even the
continuously moving `expr_surface` got all 540 positions from cache.
This is useful coverage of a warm route, not an integrated render rate.
Keep the correctness job; use a separate direct-to-encode run to measure
delivery. Count repeated positions in both timelines, not as fresh draws.
Neither the mixed 30/60 Hz scene set nor the job clocks supply a studio fps.

A **different** job, [K9 encode-check](../../examples/tools/encode_check.py),
does render fresh work while encoding. It provides a decoded quality
record, not an isolated timing. See [quality and delivery](quality.md).

## One paired revision

For the [word-cue retime](cue.md), use the special `unroll` workload,
not the historical `circle_area` title edit. It compares direct redraw
with paying for the first write and reading or bypassing that cache
on the edit. No observed write is expected on an all-hit revision.

[Measured delivery and cache attribution](delivery.md): two completed
1080p experiments on a second L4. Neither is a reference-machine baseline.

The [shot library](library/README.md) builds whole scenes and their
edits without rendering, distinct from the following timed pilot.

See [the edit controls](edits.md) for the CPU-evaluated key overlap in
both revision cases and the separate one-frame insertion/deletion experiment.

The [sampling panels](panel/README.md) distinguish targeted feature
coverage from a chapter sample with no feature filters. The first
**executable pilot** instead uses a known scene, vertex_form at 1080p60
(522 frames), with one shutter step. A single late change to the rider's
motion competes with the original file for cache space. Both arms make the
original and then the revision. One disables cache IO; one pays for cache
writes on both builds. Each take records how many positions changed key,
how many distinct edit keys existed in the original, and how many of those
were loaded on first use. The original must render each key on first use
to establish a cold start. Either file can see its own writes on a revisit;
those hits do not prove the original cache helped the edit. The two routes must
agree on the full ordered render-key sequences, not only the decoded film.
A fresh daemon and cache per take, not cold OS, driver
or compiler caches.

For a different [library shot](library/README.md), pin the same selectors
on both gate commands in a clean experiment commit, e.g. append
`--workload physics --preset master-1080p --height 720` to both invocations
of `pilot.py`. The two locked examples also need the K9 blobs on the host.
Only the default 1080p vertex_form job is registered. Select one shot per
booking, not an automatic sweep. An available plan is not a tested render.

`--height` requests a native 16:9 encode at 180, 360, 720, 1080 or 2160
without changing preset. Omit it for the preset's own size. Preserve the
source frame rate. Use the same size override on `revision-spec` offline.
Library plans fingerprint the edit and staged inputs including config and
locks, and group the examples as one project. This starts a new series:
old plans remain reportable but do not mix with these in a merge screen.

**Separating cache reads from writes.** The default trial changes both.
For a shot with shared keys and new work (start with vertex_form), use
`--isolate-cache` on both gate commands and on `revision-spec` instead
of `--verified-original`. Each take writes its own original to an empty
cache. On the edit, `seed-redraw` ignores that cache, `seed-read` reads
without writing, and `write-cache` reads and writes. Validation runs
all three. Timing rotates and mirrors all three orders (18 two-file
takes, no uncached original probe). Require both reading arms to hit
every shared key on first use. An eviction or a zero-overlap case cannot
answer this question. Compare **edit** times, not the original times:
the first contrast measures choosing reads over redraw after the same
seeding work; the extra read-only vs read/write contrast includes any
within-edit reuse enabled by writes. These are policy effects through
delivery, not component timings or device bandwidth.

```sh
# Offline only. Use a new path for each experiment.
b revision-spec mini vertex_form master-1080p --verified-original > "$SPEC"
b plan "$SPEC" "$NEW_DIR"
b report "$NEW_DIR"                 # shows every missing take
```

The two gate jobs are **opt-in, by booking only**, one host and one job at
a time. Use a clean exact-commit checkout with the daemon device record
and full Metal layer observation. Build the same pin as the runner.
The first job is `tools/gate run c11-revision-check --host mac`, or
`--host l4 --machine l4=palladion-l4` on the booked L4. It validates both
routes, with no timing. Inspect the summary and checked.json before
requesting a separate quiet sitting for `c11-revision-time` on the same
pin and device. Do not use a worktree-sync hold: the runner refuses it.

On an explicitly booked L4 standby (listed under `host.l4.standby`
in `ci/hosts.toml`) use `--host l4 --machine l4="$STANDBY"`
for **both** jobs. This is a separate time series, never pooled with
`palladion-l4`. Keep the same boot through validation and timing. A move
or restart requires another validated run; collection checks the boot hash.

Both jobs stop on errors. The timed job runs under tools/measure. Inspect
the booking, load, process markers and gate record; process checks cannot
prove host exclusivity. Before the first take only, allow up to 180 s for
load from the build to settle (one-minute average below 8 for validation,
4 for timing). Record the average throughout. It includes our own
previous renders: after admission, gate on current capacity instead.
Before **every** take (including the first and verified probe),
require fewer than 8 busy logical CPUs for validation or 4 for timing
over a fixed one-second interval outside the clock. Count all non-idle
ticks: Linux `/proc/stat` includes I/O wait and steal; the mini uses
Mach host CPU ticks (user, system, idle, nice). These count logical
CPUs, not equal throughput across cores. A load refusal (`host-load`) stops the job;
no adaptive pauses or retries between takes. The measured arm order is rotated and reversed.
Both jobs check the paired files after the last take. Only compact records leave the
host. Raw files and daemon logs live in private temporary directories.
Report the reason for a rejected sitting; do not silently keep its good rows.

```sh
# On the driver. CHECK and TIME are gate run directories; ROLE is mac or l4.
# Pass --quiet-run only after confirming exclusive use for that named run.
b revision-collect "$TIME/$ROLE/c11-revision-time/artifacts" "$RESULT" \
  --summary "$TIME/summary.json" --checked "$CHECK/$ROLE/c11-revision-check/artifacts/checked.json" \
  --check-summary "$CHECK/summary.json" --quiet-run "$TIMED_RUN_ID"
b report "$RESULT" --strict
```

Within one deferred collection only, files with the same full-file SHA-256,
extent, rate and position count share a decode. Every report and manifest is
checked separately. The timed verification probe always decodes its own file.

The timed pilot also makes **one separate original through verification**.
After all eight two-file takes, launch a ninth fresh private daemon via
the original script with no frame cache. No later timing can be perturbed
by the extra decode. `control_counters.direct_encode.verified_original`
has two monotonic readings from just before Python launch:
`file_ns` through successful process exit and `verified_ns` through local
file inspection (sidecar, decode, timestamps, decoded-picture and file
hashes). Subtract the two for the check's cost. The separate comparison
of these hashes and keys to the paired original, daemon evidence checks
and cleanup happen later. This one observation is not a paired speedup
and enters neither the original nor edit rates. The runner's stage
seconds are nested diagnostics, not additive components. This is local
verification of a silent clip, not narration mux, upload or user review.

**Where the file time went.** For new paired runs, the offline collector
retains `file_stages.first` and `file_stages.edit` on each timed take.
Neither the launch nor the clock boundary changes. The two arms' counters
sum each phase over **all** takes. Sum `intervals_ns` and the signed
`rounding_ns` to recover the corresponding delivery-rate denominator,
not a sum of medians. The runner rounds each client interval to 100 µs;
an overrun beyond the combined rounding allowance is invalid.

- `wire` is the runner's scene-to-wire interval, not the entire Python
  invocation. Build, optional lint and encode are disjoint blocking
  client calls. Encode includes rendering, cache work and drain; it is
  neither isolated GPU time nor codec-only time. `other` is the residual
  (imports, scene construction, connection setup, reporting, exit and
  other unmeasured work), **not** a startup measurement.
- `nested_ns` keeps daemon job durations inside the corresponding calls
  and package writing inside build. Per-take build stages are diagnostic.
  Never add nested durations to client intervals. Separate encoded bytes,
  host visibility barriers and CPU frame bytes from cache readback bytes
  in the file receipts. The barrier counter is Vulkan-only: it measures
  neither CPU waits there nor the absence of visibility work on Metal.
- The separate verification probe is excluded. Older observations without
  this breakdown are still reportable; missing stages are not zero cost.

The proposed first per-merge screen uses `control_counters.direct_encode`:
the four original files from the redraw arm, with no preceding sheet or
raw render. The row retains elapsed time, rendered and reused counts per
take, and total delivered positions divided by total elapsed time. It
requires fresh work, no frame cache hits or writes and complete drain.
This costs no extra renders beside the pilot. It is not yet scheduled on
every merge. A shift across merges is a signal to remeasure interleaved,
not evidence attributing a slowdown to a particular change.

Run `b screen "$BASE" "$HEAD"` on two collected pilot directories.
The command rechecks both full reports separately. It needs the same
plan, device, boot and driver, matching original package, preset and
decoded image sequence, and different checked commits and sittings.
It reports the range of all head-minus-base direct file durations.
Strictly separated ranges flag a shift in either direction; overlap is
not evidence of no change. This is a conservative retest trigger, not
a confidence interval, attribution, or a gate on speed. Retain the run
IDs and observation digests when sending a signal to the producer.
An extra verified file is shown if available but is outside the ranges.
On a host restart or output change establish a new baseline.

For `cold-then-revise` the top-level speedup and fps refer to the **edit**.
Read `first_file` for the cost of populating the cache and `two_files` for
whether the edit actually paid that cost back. Both use the same comparison
as the edit: add times **within** a take before reducing across mirrored
blocks or link seeds. The raw medians in the counters do not correct for
order. For throughput across all takes, each arm's counters give
`delivery` for the edit (`wall_ns`), `first_file_delivery` for the original
(`first_ns`), and `two_files_delivery` for both. The last counts both
timelines' positions and both intervals, including any slow original.
No time between invocations (such as a human review) is charged.
A single local edit does not estimate warm sheet latency under master load
or how often actual projects hit this cache. Identical decoded hashes are
a deliberately strict first control; investigate a nondeterministic codec
before comparing rates, rather than accepting unequal images on trust.

### Archiving a measured revision

For a pilot with `--decode-quality` in validation and a verified original,
use the accepted collection and its corresponding validation directory.
This supports redraw vs write-cache, or redraw alongside both seeded
controls (populate then ignore, populate then read). A seeded-only
comparison has no direct original and cannot use this join.

```sh
tools/env python3 -B -m perf.c11.revision_archive "$RESULT" \
  "$CHECK/$ROLE/c11-revision-check/artifacts/decode-quality" "$NEW_DIRECTORY"
```

This offline step binds both validation clips to the measured files,
checks each K4 window's digest and the overlap, and preserves the
incoming temporal difference at each join. It retains failures rather
than turning a series of window verdicts into a whole-clip pass.
`receipt.json` records the per-take route counts, file hashes, stage
clocks, verification probe and the digest of `frames.json.gz` (the
original and edit position series). Distinguish matching decoded samples
from identical containers. Inspect the extract before publishing; keep
the gate logs and observations separately. A compact receipt cannot
attest isolation, re-decode a movie or reproduce an independent render.

The [native cube comparison](cube4k/README.md) uses these receipts
at two resolutions with a single frozen forecast.

## Lossless closed-part comparison (offline reader only)

The [FFV1 reader](lossless.py) uses the same fixed-binary plan, mirrored
original/edit clocks and gate attestation as the hardware experiment.
It is **not** a timing result or a command to time the software Vulkan
correctness fixture. The latter shares work or runs extra checks. A
timing-capable native producer is still required.

- Use a revision file case with `codec: ffv1`, which selects this reader;
  the plan then requires `cache: cold-then-revise` and `sink: readback`
  and rejects any other. Give one `layout` per comparison (`rgba8` or `nv12`),
  `rate: [num, den]`, `source_start` (zero-based package position)
  and `package_sha256` (original and edited package byte digests in order).
  Case `frames` counts the delivered clip. Use mode `same-executable`.
- Control `monolithic` redraws the entire clip. `closed-6` and `closed-12`
  copy clean parts and redraw dirty ones. `selected-6` and `selected-12`
  can also recover old pictures to patch. Use `extra_pairs` to compare
  selected against closed at the same cut. Compare complete output,
  not time divided by only the pictures sent to the encoder.
- Give each take a fresh private root and its own original, retaining
  that daemon for the edit only. `first_ns` and `wall_ns` each start at
  client launch and end at successful return through publication,
  including planning, retention, proof, retrieval, fallback, child exit
  and final remux/close where applicable. No work left to a later phase.
  Verify all outputs against the independent fresh control **after**
  all takes. Never put that oracle or daemon teardown on a file clock.

Each observation keeps `files: [first, edit]`. The [example fixture](test_lossless.py)
shows the fields with invented durations. Each file binds the actual
package, settings (the `preset` string and positive integer `steps`, both
equal to the case's, besides `preset_key`), clip and policy (arm without the cut suffix; zero
part frames and one part for monolithic). Digest conventions are SHA-256
of the complete output file, the native decoded stream as in
[delivery](delivery.py), the decoded raw stream explicitly in the staged
layout including alpha where applicable, the ordered key list by
`evidence.digest`, and the concatenated lowercase hex description
digests without separators. Container bytes may differ; the input and
both decoded hashes must match per version. File `parity` attests the
external oracle including count, timestamps and tags. The reader checks
the receipts, not those files or whether the producer actually isolated
its seed work.

The `lossless` counters total all takes separately for original and
edit. Count output parts including copies, all encoder input positions
including holds, and decoder processes, part opens (including reopens)
and raw output positions separately. Do not count remux copies as
decoded or encoded pictures. Decoder starts and opens include failed ones during a successful
fallback, even with no output. Only a selected edit may have any: a start
may have no open, an open no decoded position, but an open needs a start and
a decoded position an open. `new_readback_bytes` includes discarded
attempts; every original and monolithic redraw, and an encoded closed
redraw, must read back at least one whole tight frame (staged holds
need none), so the total need not equal the encoded positions. `decoded_source_bytes` is raw decoder output, not disk traffic;
`pipe_bytes` counts actual tight encoder input. Do not add these byte
streams as a time estimate.

## One long video

[Eleven of the library's shots as one narrated scene](film.md): what a
frame costs once its shot stands inside eleven minutes of others.
[A five-minute film, finished again after an edit](film-edit.md), in place
and in files of its shots, as an author works.
[Forty-three shots with the new renderer and the one before](renderer-transfer.md),
at 1080p and 4K: whether its lead holds on shots nobody tuned it on.
[Its pictures against the exact area](renderer-quality.md), before and
after encoding.
[Thirteen shots by new authors](unseen-1.md): what the aims by subject come to on
scenes that nobody here had seen, and what each author waits for.
[The same thirteen on the forty-eighth](unseen-1-48.md): twice as fast in 3D, and what the default motion blur costs.
[How they are drawn, written and read](unseen.md).
[Where a scene script's seconds go](script_time.py) before anything is drawn;
[the first reading](../../docs/doperpowers/ledgers/2026-12-23-script-and-build-time.md).

## Edits during a master

[How much of a finished video an edit encodes again](chunk-edits.md):
the shipped chunk cuts over 32 videos, each with an edit and with a
longer hold.
[How long an edit's picture takes while the same daemon makes a
video](edit-during-master.md): one and two authors beside three films.
[A daemon after a day's work](used-daemon.md): 250 edits and 80 videos leave it as quick
as it was.

Distinguish sheet completion from inspection of a revision. In the
[12-cell audit](sheet-audit.md) three edits never appear at the
default positions, even before downsampling. An overview can still
complete successfully without showing the changed passage.

Use `suite: revision`, `endpoint: master`, `method: wall` and a nonempty
`requests` list on the case. See [one complete synthetic take](test_interaction.py)
and [the reader](interaction.py). This is the C11 projection of the loop's
record, **not** a replacement for its raw stream/attempt log or a hardware
result. The loop and real sink must supply those events before a native run.

- Freeze edits (`request_id`, `kind` = pick/sheet/preview, `scheduled_ns`,
  `deadline_ns` or null) in arrival order. Bind content, edit targets,
  cache state and master input in the workload hash. Offer by wall clock,
  not when the previous edit completes. Each job's `trial_order` rotates
  and mirrors master alone, edits alone and both together. Restore the
  same starting state before each trial. One ordered master stream here.
- The observation adds `interaction` with `clock: CLOCK_MONOTONIC`, actual
  `order`, `master_only`, `edits_only` and `together: {master, edits}`.
  All times are integer ns offsets from the **same trial zero** across
  harness and daemon. A deadline is an absolute offset, not a duration.
  The concurrent master starts at zero. Its `end_ns` equals `wall_ns`,
  through drain and file close. Both masters require `drained: true`
  and `positions` in stream order, each with zero-based `position`,
  `scheduled_ns` (eligible, not PTS), `admitted_ns`, `gpu_done_ns` (null
  without a submission) and `delivered_ns` (sink commit returned). Join
  on the winning attempt and stream position, never a repeated render key.
  Verify both outputs offline; the adapter attests parity as for other runs.
- Each edits list includes **every** offered request once by ID. Record
  `sent_ns`, scheduler `arrival_ns`, integer `job`, first `admitted_ns`,
  `first_frame_ns`, `backlog_bound_ns` (duration estimate if known),
  `useful_ns` (first correct consumer-visible result) and client terminal
  `end_ns`. Use null for unreached stages. A sheet's first rendered cell
  is not a usable contact sheet. `outcome` is ok with null `cause`, else
  missed/cancelled/timeout/error with a cause. Preserve late completions;
  an eventual success can still miss its deadline.

[offers.drive](offers.py) launches a trial by wall clock, using a separate
master thread and a bounded pool for blocking edit clients (`client_workers`
on the case, default 4). For unsuccessful requests only stages reached by
client termination count toward latency. Keep later daemon activity in the
raw record so abandoned work stays visible. A late launch counts against the original
schedule; expiry before send produces a missed request. Callbacks must
own independent clients with bounded waits. Return on consumer receipt
or report an earlier absolute useful time for a progressive result. A
callback exception voids the trial. Record raw receipts and loop events
separately; [offers.project](test_offers.py) joins by request after timing,
checks the ordered controls, and converts absolute times to offsets. The
loop adapter passes the master position list without reordering, and
matches requests to jobs before projection.

For the [M2 record](../../docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md)
use `offers.project_loop`. Its adapter takes a named clock and `origin_ns`
(zero for absolute readings), `requests`, and, when present, one `master`
with ordered winning positions, delivered `count`, `end_ns` and `drained`.
The last means all obligations were discharged, even if `drain_needed`
was false. Preserve loop finish as `loop_end_ns` separately from the
client's file-close receipt. Keep the loop's `state` and `cause` even
when the client timed out first. Supply the producer's actual success
state for the cross-check. This is a projection of the agreed fields;
the sidecar reader awaits M3. No job is registered for this driver
until the native adapter and parity controls exist.

Each arm reports the median concurrent/solo master duration ratio and
latencies per kind. First frame and useful latency start at intended
arrival, including launcher delay. `useful_ns.p95` covers successes;
`offered_p95_ns` ranks **all** offers with unserved ones last and is null
when that rank was not served. Percentiles are descriptive; inspect sample
counts and repeat independent sittings. The overlap window starts at first
master admission and ends just before last sink delivery. The report counts
requests scheduled, received and admitted in that window separately. If
either arm drops edits or any request misses the window at any of those
stages, the report keeps latencies and both measured master rates but
withholds a speedup. Queuing an edit until file close does not count as
concurrent admission. Overlap alone does not prove saturation or admission
priority. A recorded cancellation is evidence, not a missing row. Missing
events are invalid evidence.

## Predicting independent productions

Use [forecast and score](prediction.md) to commit a two-arm time
prediction before running a separately held-out file set. Report wrong
choices in elapsed time as well as ranking accuracy.

## Adding a producer

For the [renderer comparison](reuse.md), use `extra_pairs` in the plan
for contrasts that do not start with production. Use `bench.py reuse`
on separate traces, never to time an instrumented path.

`plan SPEC.json DIR` takes a host alias, an ordered list of arms (control
first), and cases. Use the revision spec above for the fields. Default
comparison is shuffled lld links, not same-executable. Provide at least 12
distinct positive link seeds per head for shuffled placement; only use
`mode: same-executable` for routes in one binary. Freeze the input digest,
project, split, extent, preset, shutter steps, budget, cache, endpoint,
frame count and method, not just the scene name. For NA4 use the exact
section 5 first-column text as `id`. A spike or estimate in that table is
context, not an implementation measurement. Missing implementation cases
are visible even for unrelated reports.

Each observations.jsonl line repeats the planned job fields **as actually
executed**, in launch order. Include format palladion.c11.observation/1,
plan_sha256, provenance, host, boot, sitting, driver, hold, binary SHA-256,
commit, dirty, alone, actual device validation, actual_route, success,
parity and parity_ref, profiled, wall_ns, committed and drained. See
[evidence.py](evidence.py) and [the record tests](test_evidence.py).
Use one `parity_ref` for the case's shared reference, not an arm-specific
log path. Record the actual adapter in `device` on every take. A missing
device (even on every take), mixed devices or different references withhold
the comparison. Only a CPU-only wall measurement declared with
`sink: cpu-only` may omit `device` consistently, never a file, master,
sheet, pick or GPU timing method.
For non-wall methods add gpu_ns; slope also takes control_ns and extra_work.
Per-class peaks are maxima, not a sum of peaks from different times.
Counters are totals over the recorded takes. p95 is nearest rank; inspect
n before interpreting tails. Each adapter owns the correspondence between
its raw observations and these fields. A plan digest binds the experiment;
it is not authentication.

`report DIR` is offline. Exit 2 rejects malformed evidence including timing
with validation, missing parity or successful short delivery. Exit 1 with
`--strict` means a gap in this plan. A failed job, fallback, missing arm or
incompatible sitting withholds the case instead of selecting only fast
pairs. No universal score. Compare the distribution of seed medians across
shuffled links; overlapping ranges are indistinguishable here. For a single
binary the unit is a rotation and its mirror. The reported range is the
observed spread, **not a confidence interval**. The comparison reports
median times (`control_ns`, `candidate_ns`), their ratio (`speedup`, control
divided by candidate) and a `status` based on the spread of differences.
For files and masters, `control_fps` and `candidate_fps` instead report
throughput across **all** takes, exactly each arm's `delivery.fps`: total
committed positions divided by total wall time. A stall outside the median
can reverse the throughput ranking, so `speedup` is not the ratio of fps.
Do not promote a small or single-sitting win
to a recommendation without repeating across independent shots and sittings.
