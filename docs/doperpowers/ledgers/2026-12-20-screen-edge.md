# Compare the screen overlay record before comparing 3D resolves

[Stock CPU coverage control](../../../perf/pq_shot/screen_edge_test.cpp)
in pq-motion-test, ScreenEdge.PackedRunIdentity. [All eight cases](2026-12-20-screen-edge.counts).
Private CPU measure, no change to device, scene, preset or I4.

For the frozen edge trajectory on the 48×24 patch, compare both
normal directions (2,1) and (1,2), both senses and two opacities
(1 and ½). Eight poses. The same overlay repeats on both classroom
frames, so count it **once**. Close each test path outside the
patch and run a full 1920×1080 stock Hybrid64 strip build and
resolve, not a crop-local approximation.

Analytic area straight to binary16 predicted the wrong packed
record 2,322 times (negative dc9182684). At 67710bf8d, round
analytic area to a coverage byte, multiply by the binary32
reciprocal of 255 and the premultiplied paint, then narrow to
binary16. This matched all 73,728 ordered records including all
four point alphas, and all sample-zero owners agreed. This rule
is for this single simple edge, not interacting Hybrid64 masks.

All 2,536 partially covered alpha values changed, by at most
.00174. 214 rounded to clear and 107 to opaque. Of 259 analytically
partial cases where all four point alphas were one, 152 still
needed the uniform fallback after quantization. All 3,672 changes
between consecutive records remained changes. The unchanged run
partition **on this trajectory** does not establish unchanged
pictures: the encoded over operation still uses those rounded
values. A continuous-area control must normalize by actual
transmitted area, not one minus the quantized alpha; point
transmission uses the point fields, never the area byte.

## A downstream-only change cannot recover the missing correlation

ScreenEdge.EqualRecordsDoNotDetermineConditionalLight passed at
771592d74, alongside the coverage comparison. Consider a display
backdrop white for u>v, black elsewhere on the unit square. Draw
opaque black ink on u+2v≤1.5 or 2u+v≤1.5. Both cover exactly half.
The stock 1080p builds produced **the same eight half words** at
(962,500), owner 73, covered-lane mask 5. The same two lanes are
visible, one white and one black. No point fallback and no tiny
geometry. With the measured packed ink and I4's four-point rule,
both give code **93**.

For 2u+v≤1.5 the covered white triangle has area .75×.5/2,
leaving 5/8 white in the open half. Swapping axes makes that 3/8.
Conditioning the backdrop on the open area, still compositing the
same packed ink, gives **103 and 82**. Thus even exact area alpha
and four correct point fields cannot determine this alternative
output. This is a distinction between estimators, not a violation
of the current four-point contract. A future quality experiment
needs joint edge information before it is discarded, or a new
sampling representation. Do not silently change the resolve or
reuse the current render identity for a different picture.
