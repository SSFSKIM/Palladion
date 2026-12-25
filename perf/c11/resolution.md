# W-3D pressure does not scale with image area

Use measured queue occupancies at the output resolution to select stress
cases. A large image of a shot that exercises one path at thumbnail size
can miss that path entirely. Keep a separate deep transparency fixture.

Two validated Metal runs on the mini (Apple M2 Pro, macOS 27.0 build 26A428),
different sittings, **counts only**. W-3D movers without a screen overlay;
camera and cards held within each exposure. Compare the same 16 positions
195–210 × eight ordered shutter views. These positions were chosen for a
burst at 320, not held out, and are one scene. Do not compare warm retries:
the 4K test starts its history here, while the 320 run already had feedback.

| Accepted work over 128 matched views | 320×180 | 3840×2160 | Ratio |
|---|---:|---:|---:|
| Image area per view | 57,600 | 8,294,400 | 144× |
| Fragment nodes | 22,826,904 | 1,428,617,547 | 62.58× |
| Unresolved edge records | 1,083,808 | 14,604,403 | 13.48× |
| Pixels with 9–32 links | 905,923 | 53,094,811 | 58.61× |
| Pixels with 33–128 links | 30,639 | 148 | 0.00483× |
| Pixels with more than 128 links | 0 | 0 | undefined |

These are raw links, **not** unique transparent layers. The 33–128 bucket
was active on all 128 low-resolution views, but only 59 at 4K. Screen area
alone would predict 4.41 million tickets, rather than 148. This test cannot
tell which mix is typical. The ratios are not timings or byte multipliers.

[movers.jsonl](movers.jsonl) keeps the accepted reports, one pair per frame
(low then high, each eight views of nodes, edges, tail32, tail128, tail512,
tail4096). Each of four arms agreed on every count. Do not count those arms
as four more samples. Neither failed attempts nor abandoned suffixes are
in these numbers. The shader and producer trees and the W-3D generator
match between the two pins. The harnesses differ: 4K keeps the picture on
device, compares IDs and counts, and releases idle chunks between treatments.
320 also compares linear and packed color across arms. The earlier 4K job
at 6f5b97685 stopped at the frame pool limit and is **not** a complete run.

Recompute with `bench.py transfer` (see [how a trial is run](trials.md)); source
`mac/<job>/log.txt` within each gate run, SHA-256 before rejoining interleaved
delivery diagnostics:

- `20261215-030024-c12-advisor-stream-f83064e-20661`, n4-view3d-forecast:
  `99a6c108eb533f7979072182f33011152eaeba834e590673100ca3090e69697f`.
- `20261215-042600-c12-advisor-stream-12fd49f-32200`, n4-view3d-capacity:
  `e67c872fcf9348ba0324b3d47d37e2a3d3af209ada183f728b98868dfec46b41`.

## Prospective test: does pixel count predict delivery time?

Before opening the 4K result for a shot, freeze the two predictions
below. Use three independent bookings in ascending size order, each
with its own validated revision pilot. Keep the preset name fixed with
`--height`: the resolved key includes the size, so it need not match
between bookings. Require the same device, driver, boot, daemon binary,
render epoch, shot inputs, settings and two built packages. When using
separate gate commits, check that only the size selectors differ.

```sh
# LOW, MID, HIGH are collected 720p, 1080p and 2160p directories.
# Retain the prediction and its digest before examining HIGH.
b size-forecast "$LOW" "$MID" > "$NEW_PREDICTION"
b size-score "$LOW" "$MID" "$NEW_PREDICTION" "$HIGH"
```

Use the arithmetic mean of all wall intervals for a given file and
policy, including stalls. Fit each original and edit separately. The
area rule predicts four times 1080p. The affine rule fits fixed time
plus time per pixel to 720p and 1080p, then predicts 2160p. Keep even
negative estimates and flag negative slopes or intercepts. Error is
(predicted − actual) / actual, so a positive error is an overestimate.
The separate through-verification probe is not a fifth file timing.
This tests transfer across sizes on one development shot. It cannot
separate time drift from size, certify equivalent visual quality, or
predict unseen films. Missing 4K leaves both forecasts unscored.

### Cross-pollination: scaling by area picks the wrong 4K policy

On a second NVIDIA L4 the disk cache **saved 11.1% at 720p, saved
3.3% at 1080p and cost 21.1% at 2160p** for an original followed by
one flight edit. This counts Python launch through file close, not
verification. Same 360 positions at 60 Hz, one shutter step, silent
hardware HEVC, master-1080p preset at three native extents. Fresh daemon
and empty cache per take, reused for its edit. Four takes per arm and
size. Means include the slowest 4K cached edit (15.022 s).

| Height | Redraw original + edit (s) | Cache original + edit (s) | Extra time with cache, both files (s), range of paired differences |
|---|---:|---:|---:|
| 720 | 8.463 + 8.082 | 9.091 + 5.624 | −2.137 to −1.242 |
| 1080 | 9.731 + 9.293 | 11.661 + 6.736 | −0.839 to −0.152 |
| 2160 | 13.052 + 12.626 | 17.868 + 13.227 | +4.629 to +7.497 |

All four adjacent comparisons at each size agreed on the winner for
**both files together**. These are observed ranges, not confidence
intervals. For the 4K edit alone there was no clear winner. All cached
edits hit the same 197 prior keys, repeated 74 positions and drew 89.
The original's cache readback grew from 1.054 to 9.489 GB; this comparison
does not isolate which transfer or computation accounts for the change.
At 1080p even the sign differs from [vertex_form](delivery.md).

**Prospective time predictions.** The formulas were fixed before the
experiment. The 4K gate had finished when the numerical predictions were
recorded, but its measurements were not opened until after the forecast
file digest was shared. Positive errors mean overprediction.

| 4K file | Actual (s) | Area (s) | Error | Affine (s) | Error |
|---|---:|---:|---:|---:|---:|
| Direct original | 13.052 | 38.923 | +198% | 16.578 | +27% |
| Direct edit | 12.626 | 37.171 | +194% | 15.832 | +25% |
| Cached original | 17.868 | 46.645 | +161% | 25.542 | +43% |
| Cached edit | 13.227 | 26.945 | +104% | 12.743 | −4% |

**Retrospective decision check.** `size-score` sums the frozen predictions
for both files and reports the actual mean cost of taking that choice
above the cheaper observed policy. Area chose caching, losing **5.416 s**.
Affine chose redraw, losing no time despite missing the absolute costs.
Tied totals or nonpositive component predictions yield no choice.
This is a decision on one shot, not accuracy over projects.

For a user who might make this edit once or not at all, expected extra
time is the initial premium minus the probability of editing times the
edit saving. The observed means break even at **25.5%** at 720p and
**75.5%** at 1080p. At 4K there is no break-even probability. This
sensitivity calculation assumes the same costs and a surviving cache;
it neither estimates user behaviour nor prices repeated edits.

**Verification is a different endpoint.** One separate direct original
per size reached file close / completed local checks in 8.447 / 12.860 s,
9.903 / 19.088 s and 13.116 / 48.627 s respectively. The 4K encode job
reported 12.247 s inside the file interval, no CPU frame readbacks and
no host barriers. Never substitute that stage for the verified endpoint.

[Run IDs, timings, hashes and probe stages](illustration-delivery.json)
are a compact extract, not a replacement for the strict gate records.
Each size passed validation, then 8/8 timed takes with validation off,
same daemon, driver, boot, packages and preset name across sizes.
All 51 files had one byte digest and one decoded digest per size and
version. This checks policy parity, not fidelity to a reference.

Two earlier timed attempts on `43f1c6b89` stopped before take four
on the one-minute load test (4.47 and 4.22); neither supplied data.
The replacement series kept initial admission and sampled non-idle
logical CPUs for one fixed second before every take. Despite a minute
average as high as 9.46, every such sample was below 0.3 CPUs. The
coordinator confirmed exclusive bookings; boundary samples showed no
other GPU applications and no steal. No host reset between sizes.

## Does a per-pool multiplier work on later frames?

Even after calibrating the resolution change on the first window, the
9–32-link queue is **underpredicted on every one of 96 later views**.
Use the ratio of totals from 195–210 separately for each pool, and apply
it to each 320 count in positions 317–328. Error below is the sum of
absolute per-view misses divided by total real 4K demand. Overestimates
cannot cancel underestimates. Predictions are fractional; no allocation
rounding, headroom or retry strategy is being tested.

| Pool | Predicted at 4K | Actual at 4K | Error | Views underestimated |
|---|---:|---:|---:|---:|
| Nodes | 1,152,600,241 | 1,134,452,428 | 1.6% | 0/96 |
| Edges | 16,276,701 | 15,286,649 | 6.6% | 8/96 |
| 9–32 links | 41,123,082 | 47,794,595 | 14.0% | 96/96 |
| 33–128 links | 207 | 72 | 255.2% | 5/96 |

The last percentage has a tiny denominator. At 320 the same views had
42,820 tickets in that class. At 4K it was empty on 69 views; even
overpredicting its total nearly threefold does not cover its peak (18).
Neither deeper pool was exercised. This is a retrospective transfer check
on a different part of **one shot**, not an independent project, a timed
comparison or a test of the renderer's actual forecasting policy.

[Later counts](movers-later.jsonl) come from one validated Metal job on
the same device and driver, `20261215-051006-c12-advisor-stream-5dcb597-49340`,
`mac/n4-view3d-policy/log.txt` SHA-256
`5987d17286305e943a7f828ad7815745b4f3c43366af3ce3537895d20174a46f`.
Use only the intersection of the 100 low and 12 high positions. That job
also repeated 195–198 at 4K: all 192 counts agree with the first run,
excluded above. The longer workload changes the progress bar, which
Movers removes; motion uses frame time, not fraction of film completed.
As before, the job checks all four arms for matching demands and IDs;
4K does not read back full color.
