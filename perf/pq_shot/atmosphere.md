# Equal filtered alpha, different shutter boundaries

**Do not recolour a blurred alpha as a substitute for filtering this
solid's premultiplied RGB under an exact record key.** Share duplicate
lanes (blue and alpha here), or certify the final rounding and repair
exceptions. A discrepancy much smaller than a display code can
change the grouping of a moving background.

## Evidence

The S1 reference arithmetic has maximum RGB drift 0.0000152 of a
code. Yet f49→50 at (218,147) illustrates a nonlocal consequence.
When comparing consecutive projected samples, the baseline has
identical half bits (13100,14058,14367,14367) twice. Recolouring
gives the same first record, then (13101,14058,14367,14367).
**Only red** moved. Using these as two shutter steps over a constructed
black→white background gives **blue 222 vs 206**. Blue, mean alpha
and all four point alphas have exactly the same bits throughout.
The new red bit changes which backdrop values are averaged together.
The case isolates the risk; it's not the delivered W-illus image.

| Arithmetic | Half records changed | Splits erased | Splits added | Blue code changes on changed boundaries |
|---|---:|---:|---:|---:|
| Double dot, float stores | 262 | 79 | 81 | 160 |
| Float | 4,429 | 1,772 | 1,811 | 3,582 |
| Float, byte output | 75 | 39 | 42 | 81 |
| Byte input, float output | 3,538,139 | 39,332 | 40,880 | 78,273 |
| Byte input and output | 474,682 | 74,873 | 73,262 | 145,955 |
| Also round alpha before recolouring | 827,700 | 251,951 | 0 | 238,739 |
| Instead calibrate to full stored colour | 5,018 | 1,776 | 1,855 | 3,461 |
| Half temporaries, byte input/output | 464,779 | 71,519 | 69,686 | 138,611 |

4,285,440 pose-sites and 3,749,760 adjacent site pairs. The last
column is the constructed changing-background test **only on
pairs whose split decision flipped**. On constant grey all 160
such pairs in the double arm match in final RGB; in the float
arm 73 differ, in the byte-both arm 91,251. The peak changing-
background difference on that subset is 16 codes for the double arm,
17 in each other arm. None of these counts estimates incidence
in a real shutter or compares every final frame pixel.

Independent premultiplied byte rounding loses information **before**
the blur. Of 257 possible covered counts, 32 adjacent pairs have
matching stored alpha but different stored RGB. Counts 3 and 4 both
give alpha 3, but green 2 and 3. Full coverage stores (94,182,217,217).
Using those ratios removes most of the byte error, not all. Recolouring
from already rounded alpha instead makes all 251,951 same-alpha
colour-only splits disappear: colour is then a function only of the
stored alpha.

## What was actually evaluated

[Probe](atmosphere.cpp), historical `5197ba019:spikes/s1` display list
and standalone numerical functions. The [prior census](boundaries.md)
found that a large blur on one solid circle was a substantial term in
a dense rectangular schedule. Extract just that group-4 atmosphere
layer (sigma 26, RGB 111/214/255, draw opacity 0.85, no clip).
Reproject the actual cubic path at stored poses 48 through 55 at
1920×1080. Use the S1 reference's double 0.001 px flattening,
R256 sample positions and point-in-fill intervals. For this single
solid over transparent, summing 256 identical-or-zero binary32
values in double then dividing by 256 is the same as multiplying
by the covered count in double and dividing by 256. Use all
744×720 sites in x=[48,792), y=[0,720), checking containment of
the entire radius-78 filtered support intersected with the canvas
at every pose. Transparent outside. This is an isolated layer,
**not** the whole stack, the flattened illustration, a native GPU
result or a new production media path.

Every filter uses the full 157-tap normalized Gaussian, horizontal
then vertical, increasing tap order, no contraction. The rewritten
loops vectorize across components or sites without reordering a dot
product. Compare all four output channels bit for bit at f51 against
the extracted numerical routines; also compare an independent
one-channel float invocation with the alpha lane. For the scalar
proposal, take that same filtered alpha and multiply by the straight
ink (float). Test these distinct representations:

* **double**: S1 `reference/engine.hpp:779–807` double coefficients
  and sums, binary32 source, intermediate and result.
* **float**: binary32 coefficients, products, sums and stores
  (`proto/src/resolve_cpu.cpp:295–318` with no decimation). **post8**
  also quantizes both outputs; **pre8** starts with independently
  rounded premultiplied source channels. **both8** does both as
  in the historical exact-filter CPU prototype, with the same R256
  source supplied here to isolate arithmetic. Byte round trips
  use the prototype CPU's nearest, ties up on nonnegative values.
* **late8** reconstructs from already byte-rounded output alpha.
  **ratio8** uses the ratio of the full-coverage stored channel and
  stored alpha instead of the straight ink. These use the both8
  baseline, not new baselines.
* **temp16** mimics the full-resolution RGBA storage order in
  `proto/shaders/filter.slang` (premultiplied bytes, half after
  loading, half after H and V, output bytes). Emulate nearest-even
  byte rounding and binary32, noncontracted products. Keep the **same**
  half stores on the alpha path, rather than silently promoting it
  to the shader's different scalar shadow format. Not shader execution.

## Why the boundary matters

Use this filtered result as a **hypothetical** overlay over a separate
backdrop. The S1 reference gives all four point records the same
filtered pixel; set all four sample alphas to the filtered mean alpha.
Use [to_half](../../cpp/render/tier0/src/gpu_resolve.cpp#L23) on the
eight components. With equal sample alphas, comparing RGBA halves
suffices to reproduce the [four-word run comparison](../../shaders/frame/composite_common.slang#L154).
Alpha equality by itself does not.

Count split decisions on every **adjacent pair of stored poses**.
For a separate constructed two-step shutter, let those two records
be the steps and use display-linear backgrounds 0 and 1, or constant
0.5. No scene weight or tone map. With one run, average the background
first. With two runs, composite each encoded overlay over its encoded
background, decode and average, then encode and round once. Use the
compositor's zero-alpha identity. Test the blue output separately:
blue is bitwise the alpha here for both methods at both steps.
A blue difference isolates the effect of **where the run closed**,
not a drift in blue paint. This exercise does not turn two captured
frames into an authored shutter schedule.

## When is the reduction exact?

For any nonnegative finite stored input on this path, duplicate lanes
(including this layer's blue and alpha) can share one sequence of
operations when kernel, store precision, boundary handling and
arithmetic coincide. A constant zero lane is free here. Pure black,
white and primaries with only 0 or 1 components are simple cases,
given exact zero or duplicate premultiplied inputs. The strong
unconditional comparator for this atmosphere thus has **three**
lanes, not four. A nonbinary tint does not generally commute with
intermediate rounding. Even in real arithmetic, quantizing the input
before filtering can destroy the constant ratio.

For the two paths **without** byte or half intermediates, try a
different guarantee: recover the exact **final binary16 record**,
not all intermediate floats. Use the scalar product v = fl(alpha ×
ink) and round the two endpoints v(1±ε) to float then to binary16.
If the halves agree, accept that half; otherwise replay just that
component in the original order. Both endpoints and every component
are checked against the baseline. Cache repaired horizontal scalar
values within a channel for the vertical replays, then discard them.

Why these epsilons here? All summands are nonnegative, and the same
stored kernel coefficients are used by the paired paths. Take the
ideal product of the stored ink, opacity, coverage and those stored
coefficients as reference. The smallest positive sample mass is 1/256,
the smallest Gaussian coefficient exceeds 0.0001, and all relevant
nonzero products stay normal. With u=2⁻²⁴ for binary32, each positive
term of a float dot is affected by at most one product and 157 additions
per pass, plus a few source and final roundings. Bounding **each**
arm by 320 such roundings gives relative separation at most
((1+u)/(1−u))³²⁰−1 < 0.000041. For double sums allow 6 float
roundings per arm and 320 with u=2⁻⁵³; the analogous bound is
below 0.000001. Zero support is exact. These conservative intervals
are for the checked straight-ink, alpha, coverage and arithmetic only.
Conversion to float before conversion to half is monotone and fixes
every float in the range. No cancellation, signed filter, subnormal
arithmetic, blend-stack or byte-input extension is intended.

One dense scalar pass pair across these crops is 1,273,458,816
in-bounds tap terms. Against three independent channels, double
repair adds 355,255,814 horizontal and 2,818,190 vertical taps to
one scalar, plus 8,570,880 interval checks. Float repair adds
1,104,653,669 horizontal and 244,299,884 vertical taps. Only
18,501 / 1,579,147 unresolved **channel** sites respectively, but
they demand 2,323,510 / 7,269,361 horizontal values. A sparse
decision can still have a broad support cost. One-channel replay
scratch is 744×720 floats (2,142,720 B), initialized for each
repaired channel. The diagnostic also keeps comparison images
and previous keys. No time or memory-residency win inferred.

## Reproduction and record

Private single process `952a7b22b`. [probe.sh](probe.sh) target
`atmosphere` takes the same two PDLs as [the original study](README.md)
plus these trusted files from the same `5197ba019` archive:
`spikes/s1/common/{pdl.h,samples.h}`, `spikes/s1/reference/engine.hpp`
and `spikes/s1/proto/src/resolve_cpu.cpp`. Extract only the numerical
functions, plus the current half conversion. No renderer build.
The compiler warned Q may be uninitialized in the pinned add_curve;
the caller supplies degree 2 or 3 and the loop fills Q[0..degree]
before the corresponding branch uses it. No source change there.

Counts: floatDiff compares values **at the specified storage stage**,
packedDiff the CPU byte conversion of those values, halfDiff the
run records. maxCode uses 255×float differences (a one-code UNORM
step need not scale back to exactly 1). The four bracketed records
are baseline prev/current, candidate prev/current; c is the selected
peak channel. repairs count channel sites, not pixels.

```text
unormFull 94 182 217 217
sourceCollision n 3/4 alpha 3 rg 1,2/1,3
direct controls passed at f51
poses 48..55 sites 4285440 partial 17387 preLoss 5224 collisionPairs 32 scalarTaps 1273458816
double floatDiff 1465885 maxCode 1.51991844e-05 packedDiff 9 halfDiff 262 pairs 3749760 sameA 1766708 splits 2074237 rgbOnly 91185 lost 79 added 81 flipsOutput 160 flipsSteady 0 flipsBlue 160 peak 16 pose 49->50 xy 218,147 c 2 [13100,14058,14367,14367] [13100,14058,14367,14367] [13100,14058,14367,14367] [13101,14058,14367,14367] codes 222/206 blue 222/206
float floatDiff 3601031 maxCode 0.000243186951 packedDiff 75 halfDiff 4429 pairs 3749760 sameA 1766721 splits 2074198 rgbOnly 91159 lost 1772 added 1811 flipsOutput 3583 flipsSteady 73 flipsBlue 3582 peak 17 pose 49->50 xy 216,148 c 2 [13065,14025,14347,14347] [13066,14025,14347,14347] [13066,14025,14347,14347] [13066,14025,14347,14347] codes 205/222 blue 205/222
post8 floatDiff 75 maxCode 1.0000037 packedDiff 75 halfDiff 75 pairs 3749760 sameA 3187423 splits 813129 rgbOnly 250792 lost 39 added 42 flipsOutput 81 flipsSteady 43 flipsBlue 81 peak 17 pose 48->49 xy 232,131 c 2 [13031,13975,14312,14312] [13031,13991,14312,14312] [13031,13991,14312,14312] [13031,13991,14312,14312] codes 204/221 blue 204/221
pre8 floatDiff 3662559 maxCode 0.45881778 packedDiff 474682 halfDiff 3538139 pairs 3749760 sameA 1766372 splits 2072073 rgbOnly 88685 lost 39332 added 40880 flipsOutput 79023 flipsSteady 42323 flipsBlue 78273 peak 17 pose 48->49 xy 258,107 c 2 [12898,13869,14173,14173] [12897,13869,14173,14173] [12905,13870,14173,14173] [12905,13870,14173,14173] codes 202/219 blue 202/219
both8 floatDiff 474682 maxCode 1.00000751 packedDiff 474682 halfDiff 474682 pairs 3749760 sameA 3187591 splits 814120 rgbOnly 251951 lost 74873 added 73262 flipsOutput 147076 flipsSteady 91251 flipsBlue 145955 peak 17 pose 48->49 xy 403,52 c 2 [12710,13669,13942,13942] [12678,13669,13942,13942] [12710,13669,13942,13942] [12710,13669,13942,13942] codes 198/215 blue 198/215
late8 floatDiff 827700 maxCode 1.00000751 packedDiff 827700 halfDiff 827700 pairs 3749760 sameA 3187591 splits 814120 rgbOnly 251951 lost 251951 added 0 flipsOutput 244918 flipsSteady 144456 flipsBlue 238739 peak 17 pose 48->49 xy 399,52 c 2 [12678,13669,13926,13926] [12678,13653,13926,13926] [12678,13669,13926,13926] [12678,13669,13926,13926] codes 198/215 blue 198/215
ratio8 floatDiff 5018 maxCode 1.00000751 packedDiff 5018 halfDiff 5018 pairs 3749760 sameA 3187591 splits 814120 rgbOnly 251951 lost 1776 added 1855 flipsOutput 3553 flipsSteady 1793 flipsBlue 3461 peak 17 pose 48->49 xy 366,58 c 2 [12774,13734,14007,14007] [12742,13734,14007,14007] [12742,13734,14007,14007] [12742,13734,14007,14007] codes 199/216 blue 199/216
temp16 floatDiff 464779 maxCode 1.00000751 packedDiff 464779 halfDiff 464779 pairs 3749760 sameA 3187565 splits 812854 rgbOnly 250659 lost 71519 added 69686 flipsOutput 139946 flipsSteady 86259 flipsBlue 138611 peak 17 pose 48->49 xy 403,52 c 2 [12710,13669,13942,13942] [12678,13669,13942,13942] [12710,13669,13942,13942] [12710,13669,13942,13942] codes 198/215 blue 198/215
repairDouble checks 8570880 uncertain 18501 wrong 262 horizontal 2323510 hTaps 355255814 vTaps 2818190
repairFloat checks 8570880 uncertain 1579147 wrong 4432 horizontal 7269361 hTaps 1104653669 vTaps 244299884
```
