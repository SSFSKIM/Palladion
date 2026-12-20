# Test the motion boundary before optimizing the receiver

[Contact controls](2026-12-20-contact.counts) and [full repair
controls](2026-12-20-motion-repair.counts), Linux private
`pq-motion-test` at `7afdd8e6a`, five tests passed. Generated
256×144 art, ordinal-interleaved layers, eight poses. Compare
the ordinary unsplit CPU Hybrid64 path for every packed component,
opening owner and current label, linear word, split and display
code. These counts do not include package evaluation.

**A moving edge can change a stationary edge even without emitting
a command.** The number of draws touching each 4×4 area determines
its representation. Count pre-cull participation. When one static
edge meets a mover, read the alternate static mask, not the
ordinary area value. At `d03b33e44` the negative first failed at
(100,40), step 1. Promotion alone fixed that discrepancy. Tracking
the changed class as one bit per step in the row sweep also removed
the second full contact scan. The silent visit had 72 contacts
with no mobile span headers and 288 changed packed pixel-steps.
A pan and a broad fill refused reuse; count abandoned discovery
and charge the full cold start on return.

## Rebuild or retain the alternate?

Sequential visits 0,1,13,0,leave (not the later label-only edit).
Same 81,872 raster sites and 383,612 B payload in both arms.

| Strategy | Retained B at leave | Segments | Emitted source words | Largest named build/replay B |
|---|---:|---:|---:|---:|
| Keep static rows and alternatives | 377,950 | 3,732 | 104,144 | 490,710 |
| Regenerate selected ranks on demand | 157,934 | 4,780 | 96,306 | 412,338 |

Named estimate per visit is retained + exposure + max(workspace,
consumer scratch). Add the 294,912 B canvas separately. Excludes
allocator growth, oracle and caller. Fresh built 98,892 segments
and 1,128,002 words. Do not add the reported bucket and alternate
sizes to retained bytes; both are already included. Retaining rows
saves work on repeated selection. Rank union is attractive for
space, not a proven speed winner.

## Local restoration is conditional

Save the original underlay on first overwrite. A moving cell already
present at cold start has no known predecessor and owes one ordinary
restore. The wrong save at `d56884c4d` was detected at (48,24).
On the hot visits 1,13,0,leave,label, 207 local restores reduced
sites 35,760 → 32,448 and updates 79,484 → 52,160 B. Input reads
599,830 → 525,744 B exclude the local 16-byte records reused in the
fold. The receiver paid 15,230 B map I/O, 82,560 B pool growth and
105,984 B save and restore copies, up to 53,824 B additional space.
On the covered/silent/covered sequence there were 54 saves but no
local restores, so this would be a loss.

Review found that a byte-only comparison also missed much of the
work avoided by not folding old-only static cells. The corrected
counter checks actual delivered pictures and the saved run count.
On those same hot visits: 630,016 → 259,072 B of logical held
reads, 101,360 → 94,416 paint applications, 65,744 → 42,560 packed
comparisons, 16,303 → 12,991 run closures and 9,392 → 6,080 final
pixel conversions. Local state is not necessarily memory traffic;
do not add these numbers into one speed proxy. Keep ordinary restore
as the baseline for the authored illustration.

## Authored illustration: do the gains compose?

[Ordered visits](2026-12-20-illustration.counts). Fresh uncached SDK
build of perf/c11/library/illustration/scene.py (360 frames, 60 Hz),
verified hash 9ae07be58cc0…560bd. Single-core Linux CPU at 1080p,
eight within-frame steps. Pass PLD_MOTION_ILLUSTRATION and
PLD_MOTION_HASH to pq-illustration-test. 35d468d2d passes backdrop
and both retention policies. The black shortcut in 98e5eef99 got
4282449950 instead of 4287250996: use the uploaded half background
and all ordered repetitions in each run.

Visits: cold 274; **hot 275,295,310,274** (including reverse seek);
flight 200; reacquire 290; hold 330. Settlement has 24 movers among
2,217 paths. Both policies restore 4,014 cells and skip 496,601 over
the hot visits. Both still expand 37,888 strokes (2,730,462 stroke
points) before discovering the movers.

| Four hot visits | Fresh | Resident rows | Rank union |
|---|---:|---:|---:|
| Segments | 4,454,025 | 52,905 | 72,509 |
| Source words | 40,468,170 | 3,402,202 | 3,902,632 |
| Peak retained producer bytes | — | 14,340,257 | 7,367,873 |
| Pixel poses replayed | 66,355,200 | 2,316,368 | 2,316,368 |

Projection failed at d434eeda2 (all 17,736 draws each exposure).
Both projection and direct strip comparison passed at dbc8d4cfa.
At **457b06a18**, Authored.Projected ran selection from the Worker
description before expansion, on-demand reclassification, then
spatial replay in the same test. Each hot visit submitted 192 draws
and expanded 48 strokes (20 resource fetches); each cold admission
costs 2,385 draws and 1,226 strokes. No second discovery or dense
expanded frame required on admission. Dense fields then describe
the independent control. Worker evaluation, visibility scans,
signature comparisons and repair sublists still cost work.

Proving full fills or empty 4×4 cells cut the four hot visits to
**1,447,223 pixel poses**, 212,284 rather than 348,784 final folds,
at 453,572 B additional logical reads. Cold 274: 2,616,832 → 951,472
sites; reacquire 290: 2,417,312 → 841,292. Ordinary flight still
costs 16,588,800, the hold 2,073,600. Checked packed fields, linear
bits, splits, RGBA, owners and live picks against dense controls.
Logical update bytes including labels: 2,912,940 ordinary, 1,820,940
with spatial proofs, 1,338,780 collapsing equal final records too.
These are sizes, **not a transported stream**: the witness expands
representatives at the sender, retains a 16,588,800 B canvas and
omits allocator and oracle from named estimates. Not timings.

## When all 2,217 paths move

[Flight probe](2026-12-20-flight.counts) at 7d1c1dfd3, same setup,
Authored.Flight. Keep eight four-pixel-high rows. Find identical
visible command suffixes **within** the exposure, including global
class, ordered paint, tag and aligned coverage. The payload-blind
control at 2c68fa104 got the packed sample wrong at (67,0), step 1.

On flight 200, 16,588,800 dense pixel poses became 4,974,585 with
only spatial sharing, 4,961,552 with only temporal sharing and
3,461,897 with both. The joint path used 662,040 folds, 5,321,388
payload bytes including labels and 10,101,440 named rolling bytes
excluding expanded inputs, Worker, receiver and oracle. But the
proof read 90,366,016 coverage bytes alone, **in addition** to
116,866,548 receiver source bytes. All 9,472 strokes still expanded.
On settle 274 joint replay takes only 810,306 sites but it can't
skip the dense bridge or most geometry as projection can. Keep
both approaches for comparison, not an unconditional new route.

Only 51 returns after interruptions compared with 726,652 adjacent
matches in flight; at settle, 3 vs 894,516. Test just the previous
pose before investing in a more elaborate recurrence cache.

## Limit histories, index visible spans

[All alternatives](2026-12-20-flight-adjacent.counts), pin
666d7d5ed. Authored.Flight includes discovery reads in proof plus
source, then adds index I/O separately. CPU work, not bus traffic.

| Proof and replay | Flight 200, B incl index | Settle 274, B incl index |
|---|---:|---:|
| All earlier poses, early word exit | 194,654,476 | 119,956,612 |
| Just predecessor | 159,993,264 | 116,532,692 |
| Empty or terminal opaque | 148,221,477 | 144,771,927 |
| Predecessor + reverse incidence | 137,522,104 | 104,576,064 |

Dropping interrupted reuse costs 681 extra sites on flight and
48 on settle. Terminal proof costs 2,496,253 extra sites on
settle. Prefer adjacent. A reverse index of up to 64 commands
per wide header, stopping at an opaque fill, cuts the flight to
3,331,598 sites and 6,672,684 applications. It reduces opaque
prefix work, but still needs a full expanded input and a new
geometry pass. Keep projection on the warm sparse path.

## Materialized colour and picking transport

[Whole-cell control and transition packets](2026-12-20-illustration-wire.counts).
Authored.Transport at 026b059b0 emits 17 bits of 4×4 cell address
and 15 transition bits per header, then the initial pair and one
RGBA/owner pair per change in row-major order. This buys sharing
within mixed cells. No prior picture at the sender. The receiver
keeps contiguous RGBA and owner arrays, plus the refreshed opening
label map. The dense oracle runs **after** consumption; every
pixel, owner and pick must match, including prior-only restores.
Ordinary flight and hold invalidate this receiver, not encoded
here. Five small motion controls passed in the comparison build.

Four hot visits: **854,780 B** including 35,472 B of labels vs
1,338,780 B for whole-cell equality at ac16821a6. That control
matched stock but failed the strict reduction on all six admitted
visits. The candidate spent 190,485 pair comparisons, 91,514
literals, 52 synchronous bursts and 16,456 B sender staging.
Receiver: 16,597,668 B resident, 2,790,272 B of colour and owner
writes excluding labels. Two cold starts cost 2,913,308 and
2,925,828 B respectively. This tests ordered in-process transfer,
not device traffic, dropped messages or encoder submission.

## Broad motion: share discovery and defer stroke outlines

[Wide control](2026-12-20-flight-wide.counts) at 2b1127a18. Compare
the same adjacent pose pairs by walking each wide header backwards,
discarding settled cells as their values become known. Index only
the needed representatives. On flight 200 proof and receiver reads
including index I/O fall from 137,522,104 to **99,935,984 B** at
unchanged sites, applications and payload. On 274: 104,576,064 →
65,569,616 B. Initializing fragments only on the first partial
mask cut counted reset stores on 200 from 533,055,680 to 121,038,480
bytes, not the reserved Pixel array. The verifier still checks
packed values and overflow parity for executed results.

[Projection](2026-12-20-flight-gate.counts) at c4a3f6ee5. Same
environment, Authored.GatedFlight and GateReach.*. The eager
61538e9d7 arm expanded 9,472/9,472 strokes. Bounding eligible round
strokes by the transformed controls and their outward reach saved
4,352 expansions on each exposure. Defer the rest until the first
possible row, then flatten the actual outline. On 200, 375,656
stroke points vs 682,656; 369,271 commands and 9,185,856 payload
words checked against stock. Gate plus rolling buffers 12,304,996 B
vs 11,420,168 B expanded bridge **plus** 10,083,200 B rolling.
Both still owe the Worker, snapshot, receiver and internal scratch.
Miter and unsupported cases stay on the ordinary path.

## Stroke control transfer: do not universalize the illustration win

[Illustration](2026-12-20-stroke-slots.counts). Reuse an item slot
only after the last strip while keeping the original paint order.
At 519543a9f deferring allocation also skipped appending the paint:
both the real flight and hidden-contact test rejected an empty
palette. At a0bb37b55 all three tests passed with palette identity
independent of the rolling item slots. On 200 that cut the 12,304,996
named bytes to 7,988,028, charging 774,588 B of slot accesses.
At b308f2cd7 bounds on whole closed round strokes also exclude
830 to the sides on 200, leaving 4,290 expansions, and 1,016 on
274, leaving 4,104. No change to checked stock commands or pixels.

[Held-out camera zoom](2026-12-20-linearity.counts), 9e6b86f5c.
Build the original perf/c11/library/linearity/scene.py uncached.
Set PLD_MOTION_LINEARITY and PLD_LINEARITY_HASH from the newly
verified 2,394-frame 30 Hz build. Run Authored.Linearity on frozen
535,575,605,978,1010 in the same private CPU target. Worker and
fresh snapshot bytes matched at all five, eight steps each.
All 608 strokes required expansion: **none** was eligible for
the round-only shortcut. On 575 the gated path even adds 960 B
(2,814,514 vs 1,794,232 rolling + 1,019,322 expanded).

Adjacent wide reuse still reduced 7,589,790 spatial-only sites
to 2,753,409 vs 82,944,000 dense. Named receiver+index inputs
including the temporal proof were 72,953,292 B vs 248,212,092
for indexed spatial alone. These numbers exclude geometry and
bridge costs. Keep temporal sharing independent of the stroke
gate; this is not a justification to admit unrelated joins.

### Revisit the eligibility boundary, not the sample selection

[Same five positions and same package hash](2026-12-20-linearity-miter.counts),
7a567bb3a. All four tests passed including the apex threshold,
smooth/reversal, hidden-contact and mixed-style controls. Admit
butt-cap miter strokes only with bounded device controls and
width, finite limit L in [1,10]. For unit tangents with dot k,
the stock outer join is admitted only when (1+k)L² ≥ 2. Its
offset length r√(2/(1+k)) is thus no greater than rL. Keep one
extra pixel of margin and build actual outlines for contact.

All 608 were eligible; 291 needed expansion. But the disappearing
strokes were mostly short ticks: 224,290 → 220,446 outline points
(only 1.71% fewer). The gain is in residency and scans: 59,337
admission controls + 55,493 device points + 1,000 hull points,
vs 59,337 + 225,290 previously, before common flattening. Largest
named gated footprint 2,901,422 → 2,107,550 B. Same 2,753,409 sites.
Prefer the bounded proof when the outline storage matters; do
not infer a speed ratio from the number of skipped strokes.

## An unchanged overlay can hide a moving picture

[Correlated exposure control](2026-12-20-correlated.counts) at
b7cc909b2: Authored.Correlated, Correlation.* and Damage.* passed,
same original illustration, over a synthetic moving four-sample
edge with two radiance phases, half-uploaded sky and Reinhard W4.
This is a CPU shader model. The unweighted negative at 4e04fd5cf
produced 4280116665 instead of 4280707253 on the correlation test.
The combined positive also varies light inside the exposure.

On 274→275→295 the two warm visits would leave **43,895 stale
colours and 41,227 stale picks** if skipped overlay cells also
skipped the view. These are pixel-visits, not unique pixels; the
counts overlap in scope and must not be added. Use the union of
overlay damage and view sample crossings, test opening ownership
independently and refresh even the view ID under the overlay for
future label changes. Allow for direct-to-weighted arithmetic
switches even when the changed point has zero weight (eight
guards fired). Correct repair added 79,491 overlay replay sites;
747,365 total, 312,765 output writes on the two visits.

Including cold 274 and broad flight 200, broadcasting lane zero's
final picture across uniform-overlay cells would give 7,744
wrong colour comparisons. Discarding correlation produced 111
wrong RGBA values. The tested receiver keeps 58,069,668 B including
linear values, split masks, both ID sources and labels; the
16,597,668 B colour/owner receiver alone is not equivalent.
A held raw plane is oracle evidence only. These are not aggregate
process memory peaks or proof for arbitrary 3D motion.
