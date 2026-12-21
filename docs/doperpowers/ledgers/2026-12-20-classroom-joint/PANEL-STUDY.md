# After an edit: reuse the view transform and choose the packet separately

[Private CPU study](parallax-study.counts) at `b8250a950`. Five frozen SDK
trajectories plus a return to the first. Same two 16×90 moving-eye
exposures as the [revision trial](PARALLAX-EDITS.md). There are two
independent questions. The **stock** resolve supplies the viewer and
the run-reuse comparison. The **alternative** only enters an offline
picture and scratch comparison. The pictures below never select work.

## Stock: one encoder choice per publication

Send either the full RGB8 preview plus opening tags, or their change
from the last preview. For the final send either the new 24−8
correction, or the change in that correction. Even a replacement is
bound to the previous receipt. The [selector](parallax-switch.h)
compares the number of differing bytes vs the prior version to the
number of changes from the previous pixel in the row (or zero for a
correction). Use the temporal predictor only on a strict win.
The mode fits the existing 84-byte envelope. No extra trial encode
or peek at the subsequent publication is needed on the live path.

| Lift, in order | Chosen B | Always full B | Always delta B |
|---|---:|---:|---:|
| 69.995, cold | 6,480 | 6,480 | 6,480 |
| 69.990 | 1,040 | 6,455 | 1,040 |
| 35 | 5,099 | 5,099 | 8,203 |
| 105 | 6,801 | 6,801 | 8,934 |
| 70 | 6,459 | 6,459 | 8,842 |
| 69.995, return | 941 | 6,480 | 941 |
| **Five updates** | **20,340** | **31,294** | **27,960** |

Each row includes both frames and both phases. The comparison
encodes were made **after** each publication to measure the alternative.
All 20 noncold choices matched the smaller packet here. The selector
read 424,800 logical bytes. The previous separate-packet cold format
would use 31,795 B across those five updates. Retained viewer and
sender including comparison bookkeeping were 63,888 B across both
positions. All 24 publications and 17,280 tagged picks agreed;
stale replacements and deltas after a round trip were refused.
The clocks are already present here. This measures delivery, not
time to first picture or eligibility for early SDK evaluation.

## Stock: where reuse actually came from

[Rebuild each adjacent pair](parallax-increment.h) with a paid cold
donor, then a new table. Intern exact normalized radiance operands
of the fixed AgX transform. Separately intern each display-linear
contribution by packed paint, covered fraction, view ID and duration.
Keep both colours. Unchanged ordered sequences can inherit their
result. Otherwise re-add in new order. Never subtract from an old
rounded sum. Before comparing to the reference, both outputs are
sealed. Ten frame pairs matched all 12 fields per site for both
versions, including continuous and linear values.

| Five updates, both material colours | Requests | Repeated in current frame | From previous version | New |
|---|---:|---:|---:|---:|
| AgX RGB | 58,046 | 53,344 | 1,724 | 2,978 |
| Weighted contributions | 103,692 | 92,103 | 8,230 | 3,359 |

Most hits did **not** need a persistent donor. This includes repeated
material variants; do not quote the two-colour reduction as a single
film speedup. The retained tables plus output cost 837,072–865,744 B
per two positions, excluding the old donor. Discovery still reads
all 345,600 poses, 5,529,600 B of raw words and 11,837,784 B of
light fields on updates alone. On the 35 → 105 edit only 53 of 940
distinct view inputs were recoverable from the donor. Try a much
smaller current-frame cache before retaining a second directory.

## Alternative only: inspect the narrow band's cost and picture

The [previous estimate](PARALLAX-EDITS.md#cost-of-softening-one-boundary)
used gain 64 and a fixed 24-slot array. The root writer retained the
stock rule at `fd5d303c9`; the trigger to reconsider it now requires
a **stock native frame**. These private analytical crops are not that
evidence. This is an investigation of the same alternative, not a
replacement or a change of band.

![Paired native-size RGB8 crops](panel-paired.png)

Five groups left to right: 69.995, 69.990, 35, 105, 70. In each group
the four adjacent 16-pixel strips are **200 stock, 200 alternative,
201 stock, 201 alternative**. At output resolution the wing position
is much more apparent than the change of resolve. Here are the bottom
26 rows of the first two groups enlarged 8× without interpolation.

![Reflection and wing detail](panel-glint.png)

The [link removal diagnostic](parallax-islands.h) shows the same
mechanism at the benefit and the cost. In frame 201 of 69.990,
removing just the link from the 1/255 overlay to a clear run at
(930,425) restores 233.49 instead of 243.38 red. In frame 200 at
(923,416), an analogous link moves red from 184.31 to 196.85;
removing it gives 184.32. There were no point-only links here.
[Motion checks](parallax-hold.h) found no introduced or removed
nonzero rounded frame changes or same-channel sign reversals, but
the magnitude of a red transition changed from −50 to −63. Two
frames cannot establish stability across a shot.

| Lift | Linked sites / 2,880 | Changed RGB8 vs stock | Above one | Peak byte difference |
|---|---:|---:|---:|---:|
| 69.995 | 380 | 12 | 10 | 13 |
| 69.990 | 378 | 13 | 11 | 13 |
| 35 | 278 | 2 | 0 | 1 |
| 105 | 348 | 9 | 1 | 2 |
| 70 | 383 | 12 | 10 | 13 |

[Four slots](parallax-bounded.h) suffice to reproduce the **alternative**
bitwise. When a chain overflows, emit its tail, keep the suffix sum and
crossing weight, and reread only the unresolved prefix. The ring uses
480 B instead of 2,880 B (600 B including arithmetic work, 720 with
counters). Across five unique pairs 92 chains spilled, costing 546
additional step visits on 345,600. The synthetic 24-run chain needs
60 extra visits by itself. Inputs must remain accessible.

With a stock picture **already paid**, the [packed route](parallax-sparse-soft.h)
can reject any site with no linked distinct neighbours. Combining
the route and the ring in the [consumer](parallax-study.h) selected
1,767 of 14,400 sites, rebuilt only two decoded states at a time and
matched every dense alternative colour bit. It still read 323,147
packed records for classification and decoded 43,018 states including
rereads. Named serial scratch was 1,184 B excluding the 34,560 B
output, pre-existing full samples, stack temporaries and verifier.
This is not evidence for GPU allocation, occupancy or speed.

## Reproduce

Under the [same Linux CPU guard](PARALLAX-EDITS.md#reproduce) and
private environment, build `pq-panel-study pq-beam-clock48 palladiond
pld-ir`. Run `beam_revise.py --study` with a new empty PLD_CUT_EXPORT,
verify all five hashes against the earlier estimate and revision
receipts, then `pq-panel-study DIR PIXELS < room.txt` from the checkout.
Only after success, [parallax-proof.py](parallax-proof.py) on PIXELS
verifies that the last four RGB8 crops repeat the first four and
emits the PNGs. The movement, camera, material and lighting are those
of the private mixed experiment, not a production preset.

Crops use the [illustration and Microsoft Fluent licence](HOLDOUT.md#inspection-at-output-resolution)
and modified geometry from [Japanese Classroom](http://www.blendswap.com/blends/view/75940)
by NovaZeeke, [Mitsuba adaptation by Benedikt Bitterli](https://benedikt-bitterli.me/resources/),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/).
Conversion and licence: `01fd2283d:perf/c11/library/classroom/LICENSE.txt`.
Geometry only; modified materials, light, camera and overlay.

## One small table, no persistent view donor

[CPU check](parallax-tiny.counts) at `e139e8511`.
The two-colour table above benefited from matching the auxiliary eraser
colour to the base. Instead, measure **only base RGB**. Clear a
[direct-mapped table](parallax-tiny.h) per exposure and per rate, even
on a return. Compare the bits of all three binary64 operands **after**
the chronological sum and division by covered mass. No approximate
comparison, no reuse across views. A collision costs one transform.
An auxiliary query can reuse its paired base answer but cannot warm
or evict the base cache. No auxiliary input differed on this panel;
the synthetic one-slot control forces different values, one ULP apart.

| Five unique pairs, one site at a time | Bytes with counters | Base AgX evaluations | Evictions |
|---|---:|---:|---:|
| No table | 0 | 29,023 | — |
| One slot | 96 | 8,802 | 8,792 |
| 16 slots | 816 | 5,379 | 5,219 |
| 64 slots | 3,120 | 4,913 | 4,273 |

The 16-slot test also ran in the [actual split revision](parallax-revise.h),
where the outer loop iterates over poses and only damaged sites need
a new film. Over 35 → 105 → 70 including cold start, base evaluations
fell from 8,007 to 1,987 for the previews and 15,522 to 2,907 for
the finals. On just the two edits, 4,979 → 1,192 and 10,440 → 1,874.
This excludes the independent eight-step audit, which still does
all 8,007 pilot evaluations per colour. Neither result is a latency
ratio: even on the site-major 16-slot run, comparing keys read
692,712 logical bytes from occupied slots, and misses wrote
258,192 B. No shared mutable GPU table is proposed.

All continuous and linear fields matched fresh solves. The three
revision bindings, bills for the existing viewer, five dense clock
hashes and all 103,680 RGB proof bytes matched. The inspection file
is now created exclusively after all checks. Reproduce both the
three-version stream and five-clock study at the new pin.

The alternative's motion comparison is unchanged. Of 7,200 frame
pairs at individual pixels, 943 had a visible pre-view channel above
one at some pose in either exposure; all 32 jump departures above one
rounded code were in that group. This is a highlight proxy, not a
surface label. No new stock native evidence is implied.

## Combined live result under the current rule

[Six ordered publications per position and rate](parallax-live.counts)
at `9a50a5436`: the 16-slot view table and adaptive packets now run
inside the actual split 8mid → 24mid repair path. On **every** version
both pilots with opening picks reached the two in-memory receivers
before either frame's complementary poses were realized. No soft
grouping, precomputed full exposure or future package was used to
select the transmitted packet. This is ordering, not measured latency.

| Lift | Visible poses reused / visible at 24mid | Final sites resolved / 2,880 | Actual base AgX calls, both rates | Viewer B, both rates |
|---|---:|---:|---:|---:|
| 69.995 | 0 / 41,134 | 2,880 | 1,781 | 6,480 |
| 69.990 | 36,603 / 41,135 | 916 | 823 | 1,040 |
| 35 | 30,047 / 45,954 | 1,814 | 1,211 | 5,099 |
| 105 | 20,558 / 42,031 | 2,341 | 1,658 | 6,801 |
| 70 | 25,300 / 41,135 | 1,996 | 1,408 | 6,459 |
| 69.995 | 36,602 / 41,134 | 929 | 829 | 941 |

The return was rendered against the **immediately preceding** version.
It reproduced the original Screen packets; no lookup by package name.
On the five changes, 149,110 / 211,389 visible responses were reused.
The centre samples are included once in these 24mid counts. Across all
six presentations the fresh comparison required 54,192 base views.
Skipping unchanged sites left 44,600; exact input reuse left **7,710**
(2,888 preview, 4,822 final). This excludes the reference paths and
the eight-step in-resolver audit. There were 7,326 table evictions.
Maximum retained state between versions was 1,018,558 B, excluding
World, transient decode and verification, not a peak RSS.

All 414,720 bank entries and 24 images were checked at full internal
precision. Every decoded preview/final and all 17,280 tags matched.
All packet choices and byte counts equalled the offline study, including
the 20,340 B for five updates. After all publications, five independent
dense clocks matched their earlier hashes, and the return matched the
first dense control. This still pays for Screen preparation and all
intermediate packets. These are two crops, not an estimate for a
full 1080p mixed frame.

Under the same guard as [the three-version revision](PARALLAX-EDITS.md#reproduce),
use `beam_revise.py --live < room.txt` with the fresh private SDK
environment. The unflagged path retains the three-version comparison.
