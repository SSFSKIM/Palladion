# What does the delivery benchmark represent?

**Use the benchmark to make decisions on the measured shot and
device. Don't quote it as a studio rate.** Seven default timelines
from six origin groups have paired file measurements.
The [current library](library/README.md) has 27 development timelines
from 20 groups, covering 1,156.1 seconds: 12 math, ten illustration, three
3D and two mixed. Four additional anchor excerpts do not count here.
The seven timed timelines cover 172.2 seconds by identity (14.9%),
**not** at a single common build. The separately timed word-cue
alternate is not the default title edit or a new project. Only two
timelines have paired 4K results. A repeated take resolves local noise;
it does not supply another production.

| Question | Evidence to use | Still unmeasured by that evidence |
|---|---|---|
| Is the sample typical? | [Native motion census](panel/motion.md): the original math draw predicts total length within 1.05% yet overestimates broad transitions by 46.55%. | Rendering time on the population, or the mix of future styles. |
| Which productions can enter the sample? | [Science draw](panel/science.md): relying on the standard directory missed all base clips in 35/155 chapters, including 14/21 in linear algebra. Alternative layouts recover all 155. | Whether the base scene actually shipped unchanged, or how fast a port will render. |
| Does the isolated mechanism represent its scene? | [Volume](library/volume/README.md): over 911 positions only three key runs separate the six-face control from the mixed shot, but the latter adds 362 overlay changes. | Device work and the price of compositing. |
| Can a small test choose a 4K mode? | [Matched CPU grids](grid-transfer.md): the 180p MSE winner loses at 4K on 15/53 positions; the 1080p winner loses on 5/53. On three new science shots, including the [recovered chemistry frames](grid-transfer.md#filling-the-missing-positions-changes-the-result), the counts are 5/9 vs 2/9. | GPU time, native temporal quality and post-encode appearance. |
| Does time transfer? | [Historical delivery](screen30/README.md) and [a prospective ordering test](panel/chain/delivery.md) where length and key runs predict opposite winners. | An independent production rate, concurrent editing, or the result of the prospective test. |
| Do single shots predict a whole video? | [Eleven shots as one narrated scene](film.md), timed to finished files at 1080p and 4K: from nothing now, after an edit not. At the forty-sixth landing it takes 30 s, as its shots do one by one, and 13.3 s after an edit, where a shot alone takes 1.8 s. Written as a list of shots it takes 4.7 s after an edit at the next landing. [Five minutes in six files](film-edit.md), edited in place, take 0.9 s after an edit to a picture at the forty-eighth, 1.6 to 1.7 after one to the sound. | Shared parts and fades between shots, 3D. |
| Does a lead on the videos a renderer was tuned on carry over? | [43 shots before and after](renderer-transfer.md): at 1080p 3.3× on 14 untouched shots against 4.2× on the four tuned ones, at 4K 2.7× against 3.4×, the difference being one shot. None of the 43, nor an illustrated film made afterwards (7.3× and 8.4×), is slower. | Other makers' videos, other devices. |
| Do our own shots show what a new author gets? | No. [Thirteen shots by new authors](unseen-1.md) on the forty-seventh landing: mathematics takes 14 s for five minutes where the library's takes 7.5, science 63 for 10, an illustrated film 458 for 28, and one of the thirteen can't be finished. | Narrated shots, a second maker, 3D with real shadows. |
| Does the faster renderer give up picture quality? | [22 shots against the exact area](renderer-quality.md): its 2D pass has the smaller error in all 264 pictures; its files are 3% smaller and up to 1 dB further off, where a picture is held. | 3D against anything but the old renderer (the same to one code in two shots of nothing else), motion blur, 10 bits, and whether anyone prefers one of them. |
| How much work does a revision disturb? | [56 chapter repair attempts](panel/masters.md) and [one narrated FFV1 reconstruction](panel/ripple.md): 2,021 versus 19,409 newly encoded positions after moving part boundaries. | Speed from source through render, file close and verification. Both plans still write almost the same number of file bytes. |

Match the endpoint to the decision. The production evidence above
starts from existing Manim movies. A verified narrated file proves a
different property from a fast renderer, or from a silent hardware
encode. None substitutes for timing a continuously built and delivered
Palladion production at native settings.

## How much faster does an inner clock look?

**Even the full daemon encode job overstates the file rate by
14.7–94.2% on these nine routes.** This job includes rendering, not
just compression. It is broader than GPU execution time, not a GPU
timer or a way to estimate one. [Replay](endpoints.py) the same positions
twice: divide by the sum of encode job intervals, then by the sum of
elapsed times from before Python through successful process exit after
file close, drain and manifest. Include every original, edit and hold.
Never average rates. Verification is a separate measurement.

| Silent 30 Hz shot | Route on original → edit | Pairs | Encode job positions/s | File positions/s | Overstatement |
|---|---|---:|---:|---:|---:|
| [Cube 1080p](cube4k/1080/receipt.json) | Redraw twice | 4 | 267.22 | 154.24 | 73.3% |
| Cube 1080p | Read/write twice | 4 | 174.99 | 118.39 | 47.8% |
| [Cube 4K](cube4k/2160/receipt.json) | Redraw twice | 4 | 129.42 | 95.69 | 35.3% |
| Cube 4K | Read/write twice | 4 | 54.00 | 47.07 | 14.7% |
| [Cue 1080p](cue-run/receipt.json) | Redraw twice | 6 | 418.84 | 215.68 | 94.2% |
| Cue 1080p | Write → redraw | 6 | 340.33 | 193.31 | 76.1% |
| Cue 1080p | Write → read | 6 | 300.12 | 179.29 | 67.4% |
| [Classroom 1080p](library/classroom/delivery/receipt.json) | Redraw twice | 4 | 376.17 | 199.62 | 88.4% |
| Classroom 1080p | Read/write twice | 4 | 201.98 | 137.28 | 47.1% |

Both clocks rank the policies the same way **within each trial**.
That does not make them interchangeable for planning. For the same
cube, the encode clock suggests that moving from 1080p to 4K costs
2.06× on redraw and 3.24× with cache writes. Through file close
the factors are 1.61× and 2.52×. The uncounted fraction of the work
doesn't stay constant as the picture gets larger.

Run `tools/env python3 -B -m perf.c11.endpoints`. These four trials
shared one boot and an exclusive hold on the replacement
`palladion-l4-spot2` on 2026-12-21. All validation and timing gates
passed with matching packages and decoded output per version; every
take was retained. Three different binaries, one per shot, so compare
policies within a shot, not machines or builds. HEVC, one shutter
step. The records reproduce the clocks, not the operator's isolation
attestation. The one original-only verification probe per trial adds
decode and verification work after close; for the 4K cube that changes
2.120 s to 18.082 s. Don't budget the verified endpoint from the table.

* [Size](cube4k/README.md): the historical illustration multiplier
  underpredicted both 4K relight times (24.61% mean absolute relative
  error). Scaling in proportion to pixels was worse (101.38%).
* [Edit](cue.md): all 104 distinct revision keys hit; even with seeding
  already paid for, reads took longer than redrawing on this input.
* [Scene](library/classroom/README.md): predicting the opaque interior
  from the older transparent cube cost per key run missed by 45.58%,
  versus 21.82% by length. Both also cross a machine replacement.
* [Quality](quality.md): all 808 source holds in the eight validation
  clips had a nonzero change in at least one decoded sample. The largest
  held-transition plane RMS was 0.303 code units. Neither a count of
  changed samples nor a small average establishes visible flicker.

## Are our historically timed lessons typical?

**Treat the timed Doppler lesson as a sustained-motion stress case
when generalizing.** On its source scene, nearly every pair changes
broadly. Even its *chapter* is unusually active for Physics 2. The
timed calculus recap goes the other way in absolute terms: almost
all changes are small. It still has seven times its chapter's rate
of broad motion.

Compare the **reference movies**, not the port or hardware files.
Use the same native luma definition at all three levels (not the
YUV union). The first two rows correspond to previously timed
identities; the other three are from the [science draw](panel/science.md).
Every pair stays in the denominator, including holds.

| Source scene | Broad pairs | Scene | Finished chapter | Finished series |
|---|---:|---:|---:|---:|
| Doppler listener | 1,095 / 1,109 | 98.74% | 52.53% | 7.03% |
| Separation recap | 27 / 1,438 | 1.88% | 0.25% | 0.71% |
| Impulse | 0 / 2,721 | 0% | 0.14% | 0.24% |
| Thin film | 37 / 1,206 | 3.07% | 3.64% | 7.03% |
| Squeeze | 178 / 1,932 | 9.21% | 12.44% | 5.77% |

Scene numerator: last **row** sum of `reference_to_port` in the
[earlier controls](panel/chain/controls.json) and the three new
motion records. Chapter and series: sum `y_broad` divided by sum
`pairs` in the [finished-file census](panel/chapter-motion.md).
Different cuts and compression can contribute, and a base scene
need not survive intact. A 14× disparity in a motion rate is **not**
a 14× rendering penalty. Keep the stress input, but don't use its
timing as the price of an average science frame.

## Historical delivery campaigns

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
The [native cube transfer test](cube4k/README.md) now adds a second
4K timeline. Next, the [two shots drawn from the same calculus
chapter](panel/chain/delivery.md) test opposing forecasts. Keep
hardware classes separate, and reserve actual long-form and concurrent
revision measurements for claims about complete production or editing
while a master runs.
