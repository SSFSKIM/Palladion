# Can a quick preview become a better exposure without starting over?

The [flight crops](HOLDOUT.md#inspection-at-output-resolution)
show why the question matters. Moving eight samples to their centres
aligns the image better but leaves visible bands. Sixteen smooths
them substantially, at the cost of a second, disjoint set of times
if the user already has the eight-sample preview. This test is for
a **progressive preview**, not a replacement for a one-pass export.

## Frozen before the refinement run

Use the [same five pairs](HOLDOUT.md) and fixed SDK. Colour samples
are midpoints; picks stay at the actual opening. For a shutter of
length L, the centre of bin j out of 8 is also the centre of bin
3j+1 out of 24. This even survives floor-to-integer Flicks:
(2(3j+1)+1)/48 = (2j+1)/16. The remaining 16 instants are **not**
16mid. Preserve all 24 logical weights and order, including runs
crossing a borrowed sample. Never average finished display codes.

For each frame separately, mark exactly those 4×4 blocks where any
pixel's eight packed half words vary across the eight pilot poses.
Include point-only changes. No dilation, content-specific thresholds,
previous or next frame, future poses or reference hints. Request
only the marked positions at the 16 missing times. Keep complete
64×4 footprints when rejecting contributors; stock classification
and winding must survive. The candidate pays for obtaining the
pilot, retaining its samples, finding changes, constructing the
additional strips, replaying and folding, and updating delivery.

## What would change the decision

1. **Exactness within the policy.** Seal both pictures and openings
   before dense audit. The pilot must match 8mid. The update must
   match independent chronological 24mid on marked sites and 8mid
   elsewhere at every continuous code bit and rounded byte. Opening
   labels must match the true one-step control. Refuse a resource
   whose representation would silently depend on the time partition.
   Verify a recipient can reconstruct the update without resending
   the opening or reading a future frame.
2. **Quality of the policy.** Compare the pilot, update and full
   24mid against 64mid, not against each other alone. Report misses,
   signed jumps, narrow extrema and boundary/switch behaviour, not
   just a global RMS. Compare also the existing 16mid results; the
   64mid reference is finite and not nested in this schedule. An
   unobserved transient can be absent from every pilot sample.
3. **Work.** The alternative for someone who already has 8mid is
   another sixteen fresh display poses, or twenty-four from scratch.
   Neither comparison assumes the pilot itself was free. Report
   selector, storage, additional preparation and replay and actual
   transfer, distinguishing logical operations from wall time. A
   full display update can be cheaper than a sparse message; retain
   the losing cases.

This is a test-only Screen policy on a fixed background, using the
private Linux CPU guard. No production cache, mixed 3D estimate,
new preset or native performance assertion.

## Result: useful preview, not a guarantee of uniform quality

[Full measurements](refine.counts) at `99e8f590c`. Every pilot and
every selected and unselected region matched its own uniform
schedule, including all continuous channel bits and rounded bytes.
All 20,736,000 opening labels and 1,296,000 policy bits matched
independent reconstruction. This is **not** a proof that the pilot
finds all movement. On the zoom the update reduced jump RMS by
6.1× but retained a peak error of 21.67 codes, compared with 4.75
for 24mid everywhere.

| Pair | Selected pixel-exposures / 4,147,200 | Jump RMS vs 64mid: 8 → mixed → 24 | Rounded jumps differing from 24 (by >1) |
|---|---:|---:|---:|
| Parallax | 909,056 | .8495 → .0910 → .0815 | 214 (126) |
| Zoom | 113,568 | .6546 → .1074 → .0726 | 109 (77) |
| Pulse | 18,592 | .10305 → .02103 → .02102 | 2 (0) |
| Frame table | 138,912 | 0 → 0 → 0 | 0 |
| Held | 0 | 0 → 0 → 0 | 0 |

![First preview, regional update, uniform 24, uniform 64](refine.png)

Same [flight crop and artwork licence](HOLDOUT.md#inspection-at-output-resolution);
left to right: **8mid, mixed, 24mid, 64mid**. The separate bands
along the pale lower edge largely disappear. At this scale the
middle two columns look alike. Some individual pixels still differ
substantially. On parallax the largest mixed-minus-24 jump residual
was 23.77 codes at (796,568). At horizontal zoom mask boundaries,
the RMS error in the spatial difference of frame changes was 1.214
for mixed versus .645 for uniform 24, on the same 7,776 pairs.
No switched site on these five pairs acquired rounded motion when
both uniform schedules had none. That test alone misses the error.

**Within exposures**, parallax had 5,061 missed variations versus
4,300 for uniform 24, using instantaneous composited linear RGB
against 64mid, not point-only changes. Of these, 1,070 vs 309
were outside the mask. On zoom, misses were 580 vs 424; on pulse,
231 vs 197. The gap comes entirely from unselected sites. The
[metric definitions](../../../../perf/c11/pq_incremental/n1/refine_score.md)
separate lost motion, rate switches, and spatial boundaries.

### Does it beat a new sixteen-sample image?

For a one-pass render, [16mid](HOLDOUT.md) is another alternative.
For an editor already holding the eight pilot instants, **24mid
needs the same sixteen new times by count**, but at different
locations. It preserves all eight earlier evaluations. This does not
hold for a preview that started on the legacy eight left edges.

| Pair | Jump RMS on moving sites: 16 / mixed / 24 | Peak on all sites: 16 / mixed / 24 |
|---|---:|---:|
| Parallax | .567 / .261 / .234 | 11.54 / 22.81 / 5.18 |
| Zoom | 1.389 / .784 / .530 | 11.94 / 21.67 / 4.75 |
| Pulse | .566 / .360 / .360 | 5.22 / 3.16 / 3.16 |

All use the same rounded motion cohort from 64mid. The first two
mixed results improve the typical error but **roughly double the
worst error** versus uniform sixteen. Of 214 and 109 rounded jump
differences from uniform 24, 159 and 80 were at sites that switched
rates. The rest stayed at the pilot rate in both frames. In
particular, on zoom, the worst residual versus 24mid was 18.31
while the switch-only peak was 15.77. Protecting switch sites
alone would still miss that pixel.

### Adding one ring

After seeing the [first three results](refine-first.counts), we
modelled the same policy extended by one 4×4 cell in all eight
directions, clipped, without recursively propagating the extension.
The unmodified pilot mask alone selects cells. **Post-seal model
only:** use the corresponding dense 8 and 24 outputs, not a second
producer. On these pairs the model had zero continuous endpoint
and jump residual against uniform 24, but parallax would need
112,028 instead of 56,816 selected cells, zoom 13,052 instead of
7,098 and pulse 2,184 instead of 1,162. It still cannot detect an
isolated flash between all pilot times. Do not treat this fitted
observation as a correctness guarantee.

### What the update costs

The first preview here is dense, including 33,177,600 display
resolves per moving pair. At each non-collapsed exposure retaining
the pilot additionally compares 2,073,600 samples to zero and
14,515,200 to the previous sample, separate from fold comparisons.
The held pair needed only one slab per frame and no incremental
samples. The frame table still requested extra samples despite
the final colours being identical. A static *result* is not an
admission proof.

| Pair | Additional pixel resolves | Additional command visits | Missing strokes built / examined | Peak retained pilot and fold B per frame |
|---|---:|---:|---:|---:|
| Parallax | 14,544,896 | 149,459,120 | 16,917 / 37,888 | 52,052,624 |
| Zoom | 1,817,088 | 4,432,208 | 480 / 480 | 9,713,232 |
| Pulse | 297,472 | 1,354,592 | 128 / 160 | 6,729,680 |
| Frame table | 2,222,592 | 5,316,736 | 192 / 192 | 9,816,976 |
| Held | 0 | 0 | — | 21,989,712 |

The selected path still builds strips over whole admitted draws.
On parallax, 2,789,060 extra segments and 1,470,668 emitted commands
remain. The full-sized images, evaluator and strips are not included
in the retention column. Peak resident process size before audit was
472,488 KiB on parallax; the full audit reached 722,416 KiB. Counts
are not speed measurements.

For delivery we compared an update bound to the exact pilot against
a fresh compressed replacement of the **same mixed picture**.
Zstd1 or literal, whichever is smaller, with framing. Both versions
reconstructed every RGB value independently at each precision.

| Pair | RGB8 update / replacement B | Float32 update / replacement B |
|---|---:|---:|
| Parallax | 293,153 / 1,095,088 | 3,368,407 / 4,630,859 |
| Zoom | 37,698 / 84,843 | 219,857 / 284,028 |
| Pulse | 11,617 / 27,656 | 81,774 / 108,678 |
| Frame table | 168 / 58,697 | 168 / 163,798 |
| Held | 168 / 789,642 | 168 / 1,779,884 |

No opening labels are resent. The first transfer is common, not
free: including it takes the parallax RGB8 comparison to 1,364,216
vs 2,166,151 B. A no-change message costs 84 B per exposure. Float
channels are used only after verifying exact round-trip of the
widened codes.

Reproduce with `pq-refine palladiond pld-ir` and `refine.py SHOT FIRST`
under the [holdout guard](HOLDOUT.md#reproduction-and-limits).
The optional inspection export was taken on `a99deef16`. Review
added variation checks, separate comparison charges, logical strip
sizes and single-slab held admission. The first three cases retained
identical pilot, mixed and dense hashes, score lines and delivery
rows. The 24-tick resource audit uses the entire ordered grid,
not just contiguous groups of eight or the extra subset.

## Exact alternative: two independent change histories

A safe way to avoid the missing-flash problem is not to guess a
spatial margin. Keep the first eight samples, but let every one of
the sixteen new times **independently** contribute wherever the
stock drawing program could change. The initial state of each
stream is transparent. A lane absent from the pilot can light up
in the next stream; an empty replacement for a previously drawn
lane still owes a zero. Prove unchanged programs within each stream
using the [ordered comparison](SKIP.md), not colour or final alpha.

Merge the two histories at publication, not by averaging their
pictures. A hold in one stream can alternate with a different hold
in the other, so a span crossing an intervening pilot time may have
to be split again. A constant pixel can reuse its finished pilot
colour only when both histories prove the same constant packed
state under this fixed backdrop. Both observations matter even
with no camera movement.

The useful comparison for a viewer who wants an immediate preview
is **both publications** against a full 8mid pilot plus new work
for the final exposure. For a viewer who wants only the final
picture, compare to a single selected solve instead; the first
publication is then a cost, not a benefit. Keep initial preparation,
additional solves, proof operands, history storage, history reads,
delivery and the opening query separate. In particular do not add
the initial RGB transfer to just one progressive method.

### What exact refinement costs

**Prefer independent replay to the spatial mask on these moving
pairs.** [Both publications](progress.counts) at `729de8bf6`
matched fresh dense solves, including continuous channel bits,
rounded RGB and opening labels. All twenty image and owner hashes
also match the earlier [uniform controls](refine.counts). In the
synthetic flash, three disconnected blocks invisible to the pilot
were recovered, including events whose rounded values reached 58
and 82. This is equality to the chosen 24mid schedule, not a
guarantee against aliasing between its samples.

The [final-only comparison](direct24.counts) at `32cdf687a` uses
the same sparse solver and all 24 times in order, preserving its
last program and open runs across three SDK groups of eight. It
checks even the first pose of the next group against its predecessor
and can omit the whole group without advancing the physical strip
rotation. It matched all ten dense finals and openings.

Display pixel resolves per pair, excluding opening queries and
independent audits. First two columns add to the third. No repeat
shortcut here.

| Pair | First 8 | Missing 16 | Both publications | Direct 24 | RGB8 update / full final B |
|---|---:|---:|---:|---:|---:|
| Parallax | 5,209,907 | 7,688,287 | 12,898,194 | 9,862,956 | 294,074 / 1,095,362 |
| Zoom | 327,451 | 445,351 | 772,802 | 551,031 | 37,986 / 84,952 |
| Pulse | 126,161 | 165,873 | 292,034 | 200,883 | 11,627 / 27,664 |
| Frame table | 274,655 | 274,655 | 549,310 | 274,655 | 168 / 58,697 |
| Held | 2,106,048 | 2,106,048 | 4,212,096 | 2,106,048 | 168 / 789,642 |

* **After preview**, the exact update on parallax resolved 7.69M
  positions vs 14.54M for the masked method. The mask pays for
  every lane of each selected cell at every new time. Exact replay
  pays instead for proving equality between programs. The pilot
  implementations also differ: the earlier experiment rendered
  all 33,177,600 pilot positions. Do not credit the policy change
  with the savings from a different pilot.
* **Final only**, the direct solve avoids a second seed and compares
  closer temporal neighbours. Parallax paid 113,357,482 command
  visits vs 146,037,033 progressive, but 452,756,337 vs 424,024,553
  logical comparison bytes including rank flags. Peak light-state
  budgets were 43,439,656 vs 98,164,668 B per frame, excluding
  strips, evaluator and outputs. Both built 48 display programs,
  4,188,096 segments (dense: 6,722,124) and expanded 25,375 of
  56,832 strokes. Neither avoids preparing continuous motion.
* **Delivery**, the exact parallax correction cost 921 B more than
  the mixed correction. With the 1,071,063 B pilot it totals
  1,365,137 vs 2,166,425 B for pilot plus full replacement. Someone
  who did not request a preview only needs the 1,095,362 B final.
  The byte comparison uses actual framed packets, not storage or
  runtime. Both progressive arms keep the opening labels in place.

Build `pq-progress` or `pq-direct24` with `palladiond pld-ir`, then
run `progress.py SHOT FIRST` or `direct24.py SHOT FIRST` under the
[holdout guard](HOLDOUT.md#reproduction-and-limits) at the indicated
pin. All work counts here are private CPU observations, not timings.

### When can the second replay disappear?

The last two rows above did exactly the same display work twice.
At `724e8a952`, [compare](../../../../perf/c11/pq_incremental/n1/progress_repeat.h)
the complete ordered poses of the two new samples surrounding each
centre with that centre, within one package and fixed view. If all
agree, even a varying pilot may be copied. Each maximal packed run
of length m becomes one run of length 3m. Its weight is unchanged,
and ≤24 repeated copies of the same uploaded half backdrop sum
exactly in float. This does not authorize reuse across a camera,
light, shutter or package change.

In the [focused controls](repeat.counts), frame table and held
now both cost **zero additional strip builds or pixel solves**.
The table still compared all 16 sides per frame. The fully collapsed
pair needed only one comparison of 2,217 ordered draws per frame.
The second snapshot, retained pilot, actual pilot evaluations and
49,766,400-byte copy per exposure remain charged. The copy size in
`progressBypass` is the same read as in `progressLight`, not an
extra transfer. Zoom rejected reuse on both frames, retaining the
same solves and outputs as before. Mutating any single side in a
stepped control also forced rejection. All twelve publications
matched their fresh dense controls. The initial bypass report omitted
pilot work; these receipts use the corrected accounting.

## Compare each new sample to its own preview pose

**Keep the exact centre-relative method for preview research, not
for final-only work.** At `b7aa04312`, retain the eight pilot strip
programs without dispatch queues and index them by logical pilot
time. Each of the sixteen missing poses is only one 24mid step from
its own centre. Compare against that program, including both sides
of every held centre. An omitted lane inherits the centre, not the
previous side. A zero override is a real erase. Free the program
after its last use.

Only changes in the pilot's packed state become literals. When the
first actual side difference arrives, start a 24-step fold for
that pixel, replaying the intervening pilot runs in order. If no
side differs, the pilot's runs have all tripled and its colour can
be copied, even if the pilot itself varied. This applies per pixel
as well as to the earlier whole-shutter shortcut.

[All five pairs](anchors.counts) matched both uniform controls
including picks, with independent post-seal checks. Compared with
two independent histories, the pilot is unchanged:

| Pair | Extra resolves after preview | Total incl. preview | Direct only | Max pilot strip bank B | Max light budget B |
|---|---:|---:|---:|---:|---:|
| Parallax | 5,382,923 | 10,592,830 | 9,862,956 | 40,900,336 | 49,634,156 |
| Zoom | 312,337 | 639,788 | 551,031 | 2,180,688 | 4,641,364 |
| Pulse | 92,576 | 218,737 | 200,883 | 3,813,880 | 1,620,924 |
| Frame table | 0 | 274,655 | 274,655 | 1,033,440 | 2,560,644 |
| Held | 0 | 2,106,048 | 2,106,048 | 5,162,464 | 21,664,236 |

On parallax the preview premium fell from 30.8% to 7.4% in
pixel solves. Command visits dropped from 146,037,033 to 122,546,685,
but rank comparison operands rose from 424,024,553 to 447,442,593 B.
Copying the programs alone read and wrote 81,682,320 B each way.
Do not add independent maxima to estimate RSS: the bank drains as
side state grows. Peak process RSS before audit on this pair was
442,092 KiB vs 462,772 for two histories and 238,048 for direct.
Full images are retained in this comparison. All 48 display
programs still need preparation.

### Deliver the exact correction, not a second picture

Two additional fixed encodings used the same verified pilot, same
84-byte update envelope, same lossless Zstd1-or-literal choice,
and exactly the same changed pixels. Store gaps between touched
cells and their masks separately. Take modular differences of the
channel words, predict red and blue differences from green, fold the
sign and separate byte planes. The second version also transposes
complete octets into bit planes. With continuous values this acts
on *bits*, not floating-point subtraction. Every decoded pixel was
checked, including those not written.

| Pair | RGB8: XOR / bytes / bits (B) | Float32: XOR / bytes / bits (B) |
|---|---:|---:|
| Parallax | 294,074 / 195,946 / 181,944 | 3,375,195 / 2,620,294 / 2,615,489 |
| Zoom | 37,986 / 23,342 / 26,281 | 220,939 / 182,618 / 234,812 |
| Pulse | 11,627 / 7,995 / 7,228 | 82,079 / 68,938 / 70,764 |
| Table or held | 168 / 168 / 168 | 168 / 168 / 168 |

Use **byte planes** as the conservative choice here: they reduced
bytes on every nonempty update at both precisions. Bit planes gave
the smallest parallax RGB8 update, but even lost to XOR on continuous
zoom. Both new layouts scan all pixels and then reread the changed
ones. For parallax RGB8 the reread alone is 5,862,576 B; bit planes
also transpose 45,801 octets in each direction. The pilot, recipient
storage and comparison work are not free.

Build `pq-anchors palladiond pld-ir`, then `anchors.py SHOT FIRST`
under the same guard. The correction trials are post-seal; they
cannot steer sampling or change the opening query.
