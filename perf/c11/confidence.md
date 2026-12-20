# What does the delivery benchmark represent?

**The 2026-12-15 revision campaign is strong evidence against a universal
cache policy, weak evidence for choosing one on a new shot, and no
estimate of studio throughput.** It delivered 104 files from just two
short original timelines. Both are 60 Hz and both edits change about
a quarter of their positions. Repetition on those inputs can resolve a
local decision but cannot estimate variation between productions.

The [next day's 30 Hz results](screen30/README.md#results-2026-12-16)
extend the revision evidence to six original timelines from five
origin groups and test two forecasts. The length baseline chose redraw
correctly on all four added shots but missed time by [61.1% on average
in absolute relative terms](screen30/README.md#what-transferred).
The [mini](metal/README.md) reversed the winner on the math edit alone.
On the [two Noto Serif repeats](screen30/noto/README.md), using the
prior version's times gave 2.55% mean absolute relative error for
original plus edit, versus 30.77% from length on those same two shots.
This tests repeatability, adding no new timelines or origin groups.
The counts below describe the initial campaign only.

## Count the inputs, not the outputs

On a second NVIDIA L4, [vertex_form](delivery.md) contributed 8
two-arm takes (four per arm) and 18 three-arm takes (six per arm).
[Cross-pollination](https://github.com/SSFSKIM/Palladion/blob/d886adbb1003a0470535b9a31aeae1394fef8872/perf/c11/resolution.md#L75)
(shot `illustration`, size record at `d886adbb1`) contributed 8 two-arm
takes at each of 720p, 1080p and 2160p (four per arm). A take runs one
policy: a fresh daemon and empty cache delivering an original, then its
edit. Four separate verification probes each delivered another original.
That is 50 takes across five sittings, **not** 50 independent
experiments. Only one timeline was timed at 4K.

Compare those two inputs to the [library](library/README.md) at
`1e74db8d2`, excluding the four A1 excerpts. Count an original once,
without its edit, other sizes or repeated takes.

| Descriptor | Timed inputs | Development library, including timed inputs |
|---|---:|---:|
| Shots / origin groups / asset labels | 2 / 2 / 2 | 19 / 14 / 8 |
| Authored positions / screen seconds | 882 / 14.7 | 23,823 / 770.4 |
| 30 Hz shots / 60 Hz shots | 0 / 2 | 16 / 3 |
| Math / illustration / 3D / mixed | 1 / 1 / 0 / 0 | 10 / 6 / 2 / 1 |
| Adjacent CPU key changes / transitions | 771 / 880 | 15,473 / 23,804 |

Use the original frame counts, rates and group labels in `suite.SHOTS`
and the split and change counts in [the Linux census](picture-pairs-linux.jsonl).
Screen seconds sum frames divided by each shot's own rate. The denominator
for transitions excludes the first position of each shot. Key changes
include those for which [picture equality](picture_pairs.md) was unavailable.
They are not measured draw counts. In particular the two timed inputs change
key at 87.6% of transitions, versus 65.0% in the development library.
Both revisions preserve many frames (391 and 197 distinct shared keys).
Three development edits share none: circle_area, expr_surface and row_swap.

The 14.7 seconds are **1.9% of the development screen time**, not a
sampling fraction of the studio. The library itself overrepresents
technical teaching, includes imperfect translations and does not cover
acting, cinematic production or a continuous narrated master. Neither
the 14 groups nor the 23 scripts are independent finished films.

## Decisions the evidence can support

- **Within a sitting:** compare the same device, file endpoint and
  delivered picture. Cache off versus read/write disk caching on both
  files, by total time through file close for the original followed by
  one edit: on vertex_form at 1080p caching cost 3.377 s (84.7%); on
  Cross-pollination it saved 11.1% at 720p and 3.3% at 1080p but cost
  21.1% at 4K, with the same 197 prior-key hits at every size. Hit rate
  alone did not predict the sign. Only seeded vertex_form isolated
  the edit's read and write effects (read only +57.3% over ignoring the
  cache, writes another +29.3%); Cross-pollination did not. Its three
  sizes were separate bookings in ascending order, so the reversal
  cannot separate size from time drift. Nothing here identifies a
  hardware bottleneck or proves the pictures correct.
- **Across clocks:** [the warm replay audit](README.md#how-much-can-a-repeatable-measurement-mislead)
  found six of nine GPU-time choices lost on elapsed pass time. That
  is before including startup, file delivery and verification. One
  Cross-pollination 4K probe took 13.116 s through file close and
  48.627 s through verification. A single probe cannot give a tail bound.
- **Across productions:** there are no accepted independent project
  predictions in these five sittings. Do not bootstrap frames or
  repetitions to make a production confidence interval. Report errors
  and extra seconds from bad decisions on [frozen project splits](prediction.md).

## Next measurements by information gained

The [four additional 30 Hz cases](screen30/README.md) ran at a common
native 1080p with one shutter step, the same original/edit policy
comparison and a decode diagnostic. This is a targeted screen, not a
probability sample.

| Shot | Question not answered by the two existing inputs |
|---|---|
| recap | Do long equation holds and a later text revision amortize first-file cost? |
| physics | What happens with continuing motion and a speed edit changing 931 of 1,110 positions? |
| cube_shell | Does a native transparent relight with only one shared key pay to write anything? |
| foundation_seams | Can reuse of the unchanged 2D portion pay for changes confined to the 3D passage? |

This added 147.5 seconds across four asset labels and three new origin
groups. The last case includes locked speech in the solve, not evidence
of an audio track in the encoded file. Keep refusals in the record.
The [native cube transfer test](cube4k/README.md) asks whether the
illustration's 4K multiplier transfers to transparent 3D. Keep
hardware classes separate, and reserve actual long-form and concurrent
revision measurements for claims about complete production or editing
while a master runs.
