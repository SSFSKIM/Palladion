# Adjacent transform reuse: what the W-3d counts can bound

**Do not quote an observed hit fraction from the private geometry
traces.** The f17/51/83 [moving-frontier](2026-12-17-moving-frontier/README.md)
triplet fixes the camera, removes the overlay and uses reciprocal-depth
diagnostic colour. [Edge words](2026-12-17-edge-words/README.md) use
face colours. [View runs](2026-12-17-view-runs/README.md) shade other
reconstructed shots. The [stock f17 comparison](2026-12-13-c12-motion-findings.md)
reports 84,683 edges at 320×180 across eight steps, **not** adjacent
radiance or active transform counts. Even a pixel without an edge can
change its radiance every step. No new render, device capture or host run
for this note. The argument below is for an alternative estimator, not
an optimization that preserves I4.

## Ceiling independent of radiance

One frame, one previous value **at the same pixel**, no carry over a
frame boundary. At 53fa0e555 see `shaders/frame/composite_3d.slang:18–46`,
`shaders/frame/composite_common.slang:124–133` and
`shaders/regions/compose.slang:73–108`. For each step:

* Form the actual contribution Y = (O',W',S'). When the edge index
  is nonzero, dereference **that step's own** four records and compute
  q from the current overlay b, with the original sum, fallback, sample
  order and contraction policy. A rounded dense summary isn't equivalent
  even with a blank overlay. An index is an address, never an identity.
* A transform is active iff overlay a != 1 and W' > 0. Let A count
  active pixel-steps. Both cold and optimized arms skip inactive sites.
  No saved transform for repeatedly seeing the sky or an opaque overlay.
* Let D count pairs of adjacent active steps. Count H_Y when all seven
  f32 words of Y match bitwise, and H when the three actual f32 inputs
  X = S'/W' to the same view transform match bitwise. H_Y ≤ H ≤ D.
  E.g. S'=(1,1,1), W'=1 and S'=(.5,.5,.5), W'=.5 match X but not
  Y. Reuse only the unrounded transform result; the current W', O',
  overlay, sample eligibility and ordered shutter addition still matter.
  Never round a key or retain a half result to raise the rate.
* Exact-key savings are H/A relative to **A**, not H/D, and not H
  divided by every Y10 pixel. Report H/D separately for eligible pairs;
  either fraction with zero denominator is undefined. If actual transform
  results are captured, two different X may still map to identical bits
  after clipping etc.; that oracle equality requires a separate proof to
  exploit. It is not predicted by material, coverage, or equality of
  codes after output encoding.

Let P be pixels and L the number of maximal active streaks summed over
pixels. Then D=A−L. The fresh per-step arm needs A calls and adjacent
exact keys need A−H, at least L. Because L ≥ ceil(A/8), the fraction
saved cannot exceed **7/8** for U8, even with oracle equality. The
conditional H/D could still be anything from zero to one. At 320×180
f17, f51 and f83 each have P=57,600, A≤460,800 and D≤403,200.
Across three frames the ceilings are 1,382,400 calls and 1,209,600
comparisons of triples; these are not estimates of activity.

## Comparison with stock classes

Count R separately by actually closing the stock equal-overlay runs,
not by counting the number of poses. One transform for each run with
nonopaque overlay and positive summed W'. With C adjacent changes of
the four raw overlay words across all pixels, R ≤ P+C. More sharply,
if B pixels are ever active, R ≤ B+C while A−H ≥ L ≥ B. **Even perfect
adjacent transform reuse can beat stock by at most C calls.** It can
also execute up to eight times the stock calls under a constant
overlay. The transforms need not have the same inputs or yield the
same picture: stock applies one transform to each run's pooled ratio.
The ceiling concerns work only.

A sharper readback test: let C_active count overlay changes only
within active streaks. Splitting those streaks at these boundaries
gives L+C_active pieces. Every active stock run contains at least
one piece, but may contain several when W' drops to zero then
returns. Thus R ≤ L+C_active. Since A−H = L+(D−H), **if active
input misses D−H exceed C_active, adjacent key reuse already loses
on call count alone**, before any extra state or comparison work.

For context, at the default 120 frames and U8 the only moving *screen*
draw in `perf/tools/w3d/src/w3d.cpp:463–489` is the bar. At width 320
its ideal right edge is 20/3 + 23f/9 + 23(2k+1)/144, k=0..7, and
y spans 173⅓..174⅔. Its progress uses (k+½)/8, not the camera's
half shutter. Each adjacent swept interval is narrower than one pixel,
so in each of two rows it touches one column plus one per crossed
integer. Summing seven intervals gives the following **geometric**
opportunities for extra splits if Y5 changes only on that support:

| f | floor x at k=0 → k=7 | swept pixel-pairs | distinct pixels |
|---|---|---:|---:|
| 17 | 50 → 52 | 18 | 6 |
| 51 | 137 → 139 | 18 | 6 |
| 83 | 218 → 221 | 20 | 8 |

This is not a measured C or a proof about a particular strip builder's
choice of arithmetic. Count actual Y5 words, including point alpha.
If the workload overrides frame count, bar animation or view, rederive
the support. In-world cards affect Y10 even outside the bar.

## Price versus fresh per-step transforms

With all transforms active at 320×180 U8, at most 403,200 vector
comparisons (1,209,600 u32 component comparisons plus reductions),
validity logic, hit selection and state updates. Both arms normalize
the current S' and consume the current Y10 and overlay. With the same
invocation owning all eight steps, the added persistent live state is
three f32 inputs, three f32 outputs and validity, not necessarily any
global traffic. That organization needs the successive views available
to that invocation; it is not the current pass schedule.

With one dispatch per step and dense state, two float4 slots (one spare
component holds validity) add 1,843,200 B live and **25,804,800 B**
for seven writes and seven reads per frame. No first read or final
write. If validity fits elsewhere and word storage is tight, the six
floats alone cost 1,382,400 B and 19,353,600 B of traffic. At 1080p
the aligned extra traffic is 928,972,800 B per frame. A streaming
per-step sum with one float4 accumulator already costs 12,902,400 B
at 320×180; with the aligned cache that's 38,707,200 B total. For
comparison the dense C12 32 B OpenRun or 64 B Run costs 25,804,800 or
51,609,600 B over the same boundaries. All are logical full-frame
state traffic only, not physical transfers or allocation claims.

Even in the fully active, all-equal case the aligned cache costs 64 B
per avoided transform. For a measured H>0 the dense bill is
25,804,800/H extra bytes per avoided transform at 320×180, plus the
tests and selection. Count transform-issuing groups with at least one
active lane vs at least one active **miss** as well: a single miss
can keep the transform path live. Actual subgroup layout, register
pressure, table reads and compiler predication need native evidence.
Neither total logical hits nor equal output bytes establish speed.
