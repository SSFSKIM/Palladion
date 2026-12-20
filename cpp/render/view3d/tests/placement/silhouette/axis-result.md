# Sparse boundary RGB: what the geometry buys

**Keep internal face cuts and a way to shade a region with no lane
hit.** On the eligible 1080 pixels, 45.36% of the net reduction in
squared RGB error came from pixels with an internal normal change
and no appreciable floor at any R15 pose. An outer-silhouette-only
selector would miss that class. The method also **increased** peak
component error at 1,605 of 9,061 pixel-frames. Do not unconditionally
replace the current preset.

The coordinator ran `448966de6:docs/doperpowers/ledgers/2026-12-20-boundary-light/`
on the locked Linux CPU turn. The [header](axis_geometry.h) is identical
(blob `f8d9bfa6f0a97ed73fe48eedcdea73636dcd0e5f`) to the combined source.
All controls passed. Raw receipt:
`c4d71058b:docs/doperpowers/ledgers/2026-12-20-boundary-light.counts`.
Same three frames 50–52 at both scales. No new poses or runs for this
analysis. The independent reference clips the original front triangles,
uses spatial quadrature and M192 time. Its variations are diagnostics,
not error bounds. All errors here use continuous 0–255 film codes.
See `001a9e44b:docs/doperpowers/ledgers/2026-12-20-boundary-light/RESULT.md`
for the companion lighting analysis, including the one-shade replacement
arm, signed cancellation argument and per-cut scene-light increment.

## What passed and what was refused

The [geometric support argument](axis-geometry.md) concerns the
isolated box before occlusion. For every R15 pose the driver scanned
the projected bounding rectangle with six independent front-triangle
tests per pixel. No mixed cell (>1e−9 for two regions) was missed,
even outside the light guard. No invalid areas on admitted pixels.
The discrepancy check skips invalid records; do not deduce their
absence on rejected pixels from the reported maximum.

| Three-frame totals except maximum | 320 | 1920 |
|---|---:|---:|
| Independent rectangle pixel-poses | 68,109 | 2,392,517 |
| Directed edge pieces | 10,342 | 60,834 |
| Distinct cut pixel-poses | 6,359 | 45,281 |
| Uncut completions in pose union | 1,129 | 117,415 |
| Maximum area difference | 8.50e−14 or less | 5.97e−13 or less |
| Discovered pixel-frames | 936 | 20,337 |
| Guarded / declined | 328 / 608 | 9,061 / 11,276 |
| Guarded mixed poses / four unanimous | 2,051 / 896 | 14,008 / 6,846 |
| Guarded pixels with a missing lit region at some pose | 254 | 3,716 |

A cut pose with four unanimous rays is not the same as a pixel where
all 32 rays agree. Membership of a guarded cohort does not make the
other pixels errors of zero. Their full-scene rendering remains due.
At (160,124) f51 320, opening lane 2, the independent ray measured
upright depth 8.038340726 before green 8.041489021; the first hit
was actually wave draw 6. The rejected-ray audit counted 1,229 /
16,730 rays with a bar hit behind another nonfloor, nonbar draw.
This proves genuine obstructions, not that every decline was necessary.

## Which part of the win depends on internal edges?

Compare `fixed` (32 lane shades) with `fill` (same lanes, weight by
visible area per pose, shade an unobserved lit face at the centre
direction). In these guarded pixels only the top and floor are lit;
the side and end share one ambient colour. No extra scene traversal
for a missing state: +702 / +4,432 virtual shades. This requires
known material, normal and area **independent** of the stored hits.
Refusing the entire correction when a shade is missing (`strict`)
leaves the worst fixed error at both scales.

| Cohort | n | RGB RMS fixed → fill | Peak fixed → fill |
|---|---:|---:|---:|
| 320 admitted | 328 | 1.84117 → .10148 | 11.466 → .535 |
| 1920 admitted | 9,061 | 1.36030 → .65463 | 24.595 → 6.258 |
| 1920 internal only | 2,546 | 1.65630 → .66912 | 24.595 → 5.406 |
| 1920 missing light | 3,716 | 1.47376 → .60071 | 24.595 → 6.106 |

For each row n × (fixed RMS² − fill RMS²) is the decrease in
squared error summed over pixel-frames and averaged over channels.
At 1920 the internal-only subset accounts for 5,844.60 of 12,883.64;
missing light for 6,730.15 (52.24%). They **overlap**. The preview
has just one internal-only pixel-frame; do not transfer the subset
mix between scales. At 1920, fixed versus fill RMS against the same
times with high-order spatial integration is 1.29374 versus .000181.
Yet that spatial reference itself misses M192 by .65463 RMS. The
remaining error is predominantly in time on this cohort. Adjacent
signed-error jump RMS on the two-frame guarded union fell 1.51723
to .71677 at 1920 and 2.01580 to .12522 at 320.

## Two observed extremes, explained without changing the reference

Use the [horizontal-plane equations](axis-square.md) in local x,y
on the **1920** square (divide absolute screen coordinates by six for
the preview camera), with azimuth (35+1.5 frame+.75u)°. For pixel row
r write D=1+7.5y/(12f+7.5(r−540)), f the preview focal length.
P=D(X+e) and Q=D(3−Y) on z=H are affine over the square. Here Q
is positive on the top side of the end cut, the opposite sign to
the earlier note. Both sites are entirely to the left of X=e on
the top plane for the exposure.

**The old peak, (652,1048) f51.** Every lane misses the lit top
even in continuous time. Over all four lanes Q≤−.000355 at opening
and ≤−.000309 at 14/15. Y rotates sinusoidally and is positive,
so Q is convex in between. For the last 1/15 the upper bound on
|∂u Q| is .00040 from |X|<.030 and ∂u Y=ΘX, Θ=π/240. In
contrast a triangular piece of the top is visible. Write
Q=k−b(1−x)−cy. For poses 0…6 its area is k²/(2bc); k is positive
and less than b and c. P is positive on the full square through
pose 5; at pose 6 the triangle has y≤.223 and P≥.00072 on it.
At pose 7 even max P is negative. Thus top areas are

    .091754 .088577 .086898 .086669 .087875 .090541 .094723 0

or **.077488** weighted, versus zero observed. This is the
24.59472-code peak in both the internal-only and missing-light
rows; retiming these same points cannot supply the missing top.

**The worst fill regression, (694,996) f52.** Y<2.66 and top
visibility depends on P alone. At opening its coefficients
A−Bx−Cy are (.004491845,.003534891,.003804133). Area .698583,
but only lanes 0 and 2 hit. At 2/15 even max P is −.00013469,
and P decreases thereafter. R15 top fractions are therefore
**.033333** from fixed lanes and **.046572** from area. Which
is closer to the intended dwell?

On the first interval, −∂u P=ΘDY lies between .03466 and .03483
by the four corner endpoint values and the rotation chord error
(Θ² max(DY) (2/15)² / 8 for DY). The integral of the positive
part of P at opening is

    [A₊³−(A−B)₊³−(A−C)₊³+(A−B−C)₊³]/(6BC) = .0011083955.

Divide by the two speed limits: continuous top fraction
.03182–.03198. Even relative to M192 the single-exit timing
discrepancy is ≤.698583/384, integrating the pointwise bound over
the opening support. The fixed spatial undercount compensates for
temporal overcount; correcting just space loses that cancellation.
This explains the sign of the geometry trade, not a conversion
from coverage to code. The measured peak-error increase is 4.03415
codes. The f52 RGB RMS between fill and the independent spatial
control at the same times bounds every component difference by
√(3×3,050) × .000191222 < .01830. So the latter also loses at
least 4.0158 codes here, without assuming which channel peaks.

## Transfer and a smaller representation

- The local wall integral needs the **oriented visible region**
  boundary, including creases, not a particular mesh generator.
  Shared edges cancel only between regions with the same relevant
  response. An arbitrary projected triangle soup is not such a
  boundary. Clipping, overlaps, holes without wall events, changes
  in depth order and intersecting translucent sheets need separate
  evidence or a fallback.
- The whole-square and shutter guard is the scene-specific part.
  Here it can exclude all competitors using the rotating footprint
  on z=0, Y>2.30, finite floor and a height bound on the wave.
  Elsewhere use conservative pre-depth candidate bounds over the
  actual footprint; admit only where one can certify the same
  visible partition and retrieve a shade for every required region.
  Missing, uncertain or unbounded competitors invalidate isolation.
  Even all 32 hits cannot certify their absence. For moving
  textures, shadows or curved normals, a virtual centre shade need
  not approximate a cut region.
- For `fill` as an **add-on** to fixed shading, an uncut pose has
  one visible region filling the pixel. Its observed four-ray mean
  already has weight one, including the constant dark case. Thus
  in real arithmetic one may correct only cut poses before film:
  for each lit region take the difference of area and lane fraction
  times the difference of its mean light and the dark constant.
  This does not hold for the `one` arm replacing the lane path.
  It also does not authorize changing reduction order for a fixed
  bitwise preset.
- Example unmeasured payload: a 32-bit pixel index with invalid
  flag, 32-bit base and 8-bit cut mask in separate arrays per
  union entry; four doubles per set bit in pose order. At 1920
  f51, 9×6,800+32×15,098 = **544,336 B** versus 2,230,400 B
  of full union key/areas. This also avoids 39,302 uncut pose
  reclassifications in that add-on design. Still charge prefix
  construction, guard, mask lookup, all baseline lane contributions
  and the cut-cell scratch. This is not a timing or total memory
  result. No new preset, poses or device assumptions follow.
