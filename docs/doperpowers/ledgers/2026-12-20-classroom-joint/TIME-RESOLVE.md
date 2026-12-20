# Equal-time shutters through the packed overlay

**Keep both layers at eight genuine midpoints and pick separately
at opening.** The synchronized sweep (`2a8fd6e15`, receipt
`d40229f46:docs/doperpowers/ledgers/2026-12-20-classroom-joint/sweep.counts`)
checked every eight-sample endpoint against Runs: 8,640 paired
linear and continuous comparisons, no bit drift. The 16×90 panel's
RGB jump RMS vs 64mid was 11.808 for 8left, 8.027 for 8mixed and
0.894 for 8mid (peak 5.693, 233 jumps over one rounded level).
128left vs 64mid was 0.565. These are clock sensitivities for
this moving highlight, not evidence for a continuous limit.
8mid closed 5,654 runs across both frames: 3,081 views per colour
vs 14,016 with a separate view at every visible step. The audit
slot accounted for 184 of 368 bytes per stream.

Private CPU study, `99d1167c7` time-resolve.h, after transfer.h from
`7545a66ca`. Keep the original Japanese Classroom and AgX notices.
One resolver per site, exposure, and sampling policy. The caller
submits actual selected SDK records in chronological order. With
11,760,000 Flicks/frame, one 128-step interval is exactly 91,875
Flicks. The old 30 Hz Classroom clock does not set these times.

For n equal-weight steps, close each maximal consecutive run of
identical decoded stock (encoded premultiplied RGB, area alpha,
four point alphas). A changed point alone can split a run. An
owner-only change does not. A pose or transmission change can
alter the incoming light without altering the run. Never merge
a later return to the same state across an intervening state.

For run length m, accumulate pre-exposed scene RGB S and scene
weight W in input order. Sky contributes zero to both. Backdrop
= sky × (1−W/m) + AgX(S/W) × (W/m), omitting the view when W=0.
Use the original encoded over and decode; opaque runs bypass the
backdrop. Accumulate **display-linear** contributions with weight
m/n and encode only after the shutter closes. The same order
applies to the second colour. No fixed-size block means.

Every n=8 exposure is independently run through the old Runs;
paired linear and continuous RGB must match bitwise. The optional
audit slot takes space even for other rates, but only n=8 pays
for a second resolve. The short, point-only, A/B/A, unequal run
duration and full-span controls cover the extension separately.
The fixed RunBill belongs to the audit; TimeBill counts actual
run closures and views, not geometry or shades.

The 64-mid ticks are odd indices of 128-left, but the displayed
128-left result is not generally the average of two resolved
64-step subsequences. An omitted intervening state can turn
A/B/A into a single pooled A; AgX is nonlinear. Compare selected
clocks as complete estimators. Run and singleton counts help
distinguish changes in the pooling partition. No finite arm is an
independent continuous reference.

## Direct eight without dense playback inputs

`a79df43cf` → `78ed0847e:docs/doperpowers/ledgers/2026-12-20-classroom-joint/eight.counts`.
Direct MID used the original eight-step Runs: 5,654 runs and 3,081
views per colour, matching the sweep; LEFT used 5,683 and 3,057.
Both reverse reductions agreed within 5.69e−14 codes. Only after
sealing did the dense-clock check match all 23,040 display records
and 2,880 opening labels **per arm**. The MID−LEFT jump RMS of
11.854 is the distance between clocks, not a new accuracy estimate.

Keep the separate opening. Borrowing the first midpoint for Screen,
3D or both changed 47, 100 or 147 picks respectively. MID's opening
labels cost 261 wire bytes, but two additional snapshots expanded
4,434 draws (only five flattened); 1,457 3D queries were still
needed. This proves the separation works on one panel. It does
not establish the cost on a different shot or authorize changing
the renderer's default clock.

## What grouping actually contributes

Use the existing `viewTerm` jump rows, no new render. Let G be
grouped minus per-step view at a given clock, S the per-step view
difference from 64mid, I = G − G₆₄, and T the grouped difference
from 64mid. All are signed RGB jump fields. T = S + I. Report
||I||/||G₆₄|| for grouping stability and recover the signed
alignment of the two residuals from the three sums of squares:
(SSE(T) − SSE(S) − SSE(I)) / (2 √(SSE(S) SSE(I))).

* 8left: 31.48%, alignment +.190. At (926,417,R), |I| is at
  least 70.8049 − 30.6433 = 40.16 codes by the global S peak.
* 8mixed: 1.115%, −.009. This shares **exactly the same stock
  partition** as 8left. A different light history alone can
  change the grouping effect.
* 8mid: 1.106%, −.008. G itself is large (21.634 RMS, 91.304
  peak), but I is only .238 RMS, 1.407 peak. At the worst T
  pixel (931,383,G), T and S agree to 1e−12.
* 32mid: .984%, −.797. Partial cancellation produces .161 total
  RMS from .266 sampling and .211 interaction. Do not add their
  RMS values or interpret smaller T as smaller I.

The singleton comparison changes the tone-mapping rule, not just
the clock. It neither measures a pure split-count effect nor
supplies a more accurate target.

## If the opening requires an expensive extra snapshot

Analytical fallback only, **not** in the trial. One synchronized
opening plus seven interior colour times can save one distinct
evaluation time, not one of the eight full colour solves. It still
requires the correct opening query. Against 8mid's worst unit-step
integration discrepancy 1/16, the best possible with an opening
is 1/15: its weight is at most discrepancy D, each other weight
at most 2D. Nodes 2j/15, j=0…7 with weights (1,2,…,2)/15 attain
this but have mean 112/225 instead of 1/2.

To integrate a linear ramp exactly, shift only the seven positive
nodes by 1/420 (28,000 Flicks). Their offsets are 1,568,000j +
28,000; worst discrepancy 29/420 ≈ .06905. This is near optimal:
for opening weight u, every interior time is at most the preceding
cumulative weight plus D. Thus mean ≤ (1−u²−(1−u)²/7)/2 + D(1−u).
Maximizing over u gives D ≥ √(8/7)−1 ≈ .069045 for exact mean 1/2.
These bounds concern one scalar step or ramp, not a nonlinear
glint or a pooled overlay. Weight scene, sky and run duration
together; the proposed times need true SDK samples and a separate
key. They cannot reproduce 8mid generally. On this particular
six-pixel shift the fallback also increases ideal distinct
subpixel phases from four to six, before checking actual reuse.
