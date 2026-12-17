# Integrate changes of visibility across edges

Private CPU [probe](jump.cpp), 6c5dc8cdb, compared with the
[trapezoid reference](../2026-12-17-stack-area/README.md). Run
`bash docs/doperpowers/ledgers/2026-12-17-stack-jumps/run.sh` in the
assigned checkout. A separate continuous estimator, not a change to
the four-point key. The earlier 2D signed-word precedent is
802a72215:perf/pq_shot/field.h. Here a finite face edge can substitute
one normal for another in the middle of a transparent stack.

## Result: keep the sparse output; do not use unanimity to skip work

[Measured CPU work](observed.txt). All decoded RGB8 pixels and stored
point picks agree with their respective controls. The largest absolute
per-stack area difference was 8.32×10⁻¹³, including the sites that
reverted to the reference. This tests the new integration and storage,
not projection accuracy or the choice of a continuous estimator.

| width / positions | edge pixels | reference ray tests on edges | signed incl. retry | retries | shared first sample tests | packed peak B |
|---|---:|---:|---:|---:|---:|---:|
| 320 / 75 | 10,685 | 1,836,783 | 864,826 | 43 | 113,371 | 619,726 |
| 320 / 120…150 | 325,783 | 57,232,496 | 25,900,252 | 1,355 | 3,434,308 | 623,604 |
| 1920 / 0 | 132,583 | 4,866,913 | 3,493,896 | 0 | 3,233,843 | 4,541,070 |

The orbit includes 492,918 ray tests on retry. The original reference
is cheaper relative to the signed route at 1920: fewer overlapping
edges share a pixel. Its 2,442,406 pieces include 1,941,017 interior
pixels; compare the other 501,389 with 181,129 edge pieces plus
204,838 right-wall intervals. Neither count includes all arithmetic.
For either integrator the 1920 span program is 4.54 MB, down from
47.66 MB with full ranges and weights everywhere, still above the
1.33 MB point program. The saving is from the representation, not
the signed integral.

| width / positions | mixed pixel with four identical labels | of those, >1 code | peak code error there |
|---|---:|---:|---:|
| 320 / 75 | 1,819 | 566 | 39 |
| 320 / 120…150 | 55,321 | 19,857 | 54 |
| 1920 / 0 | 53,468 | 6,349 | 32 |

In **every** case the global four-point peak occurs even within this
subset. Restricting area work to visible disagreement between the
four labels would leave the worst error intact. Use conservative
projected edge incidence, not the existing four-point edge flag.

## Why one set of ray tests gives both incident stacks

Use the same positive, gapped orthographic box model. Each visible
edge knows its one or two incident front faces and their orientation
from projected face centres. Split **only that segment** where another
box edge actually intersects it. Along an open piece every other
box is constant in membership and normal. Classify all those boxes
once at the midpoint. For the known incident box insert its left
and right labels respectively at the same rank, omitting zero.
No epsilon-width spatial offset or marginal opacity product.

In local pixel coordinates, integrate each ordered stack's indicator
over x first. At a fixed y it has length equal to its value just
inside x=1 plus each transition x times (left value − right value).
Integrating over y gives one positive contribution to the right-wall
label per wall interval; add x dy to the left stack and subtract it
from the right on each y-increasing edge piece. Midpoint x is exact
for affine edges. A horizontal segment has no direct area but splits
other segments and can change the wall label. Test that split and
refusal on coincident lines and a short edge limit. Refused sites
use the original arrangement, not a partial signed answer.

Numerical model: clipped doubles, pair determinant and endpoint
tolerances near 10⁻¹³ and 10⁻¹², discard final masses ≤10⁻¹², refuse
large negative mass or failure to sum to one. Check both directions
of per-label membership against the reference, not just total area.
Both share edge projection, bins and ray/box classification. A native
implementation would need robust coincidence rules and separate
bounds on spill, scratch and retry.

## Accounting

* Compare ray tests on edge pixels only: `refTests − interiorTests`
  versus `jumpTests + redoTests`. Both can take the standard first
  sample for interior pixels. Charge `sampleZeroTests` separately to
  both for the point pick; the other three control samples are not
  part of either estimator. The two routes still pay binning and
  pair discovery. Per-fragment signed updates, searching for a label,
  right-wall interval scans and sorting aren't equal to ray tests.
* `conditionalOver1` and `conditionalPeak` restrict RGB8 errors to
  mixed-area pixels where all four point keys agree. They do not
  include pixels with a detected point disagreement.
* Both area evaluators can use the same packed output. An eight-byte
  span stores exclusive x, point draw, singleton ID and membership
  count. Zero count means implicit unit area. Mixed pixels get a
  single-pixel span plus u16 IDs and f64 masses in parallel arrays.
  A pair of u32 row offsets addresses the two streams. The payload
  includes u64 stack keys, not the working hash or hot shading table.
  Decode every span and compare RGB8 and picks. Neither this storage
  measurement nor ray counts imply throughput.
