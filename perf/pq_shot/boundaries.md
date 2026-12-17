# What survives the original W-illus layer boundaries?

**Keep the co-moving clip test. Do not move finished filtered pixels.**
The large map really is fixed inside its moving clip; one source-space
test removes over half of its control points before any placement.
It does not remove gradients, isolation, the masked composite or the
two independent device-space filters on that motion group. For the
question about actual poses see [eligibility](eligibility.md); the
flat-render centre counts there are not used to price this stack.

## Boundary census

All 10,053 draws under a layer use that layer's group and both nested
layers share the enclosing group's track. 52 isolation boundaries:
50 outer filters (9 blurs, 41 shadows of which 40 have nonzero offset)
on 49 distinct groups, plus two unfiltered clipped children. Two more
gradient draws are at the root. All 2,950 adjacent filter placements
change scale. A cache keyed by group alone would incorrectly merge
the globe's atmosphere and shadow.

| Direct owner (no double count) | Draws | Control points | Gradient draws |
|---|---:|---:|---:|
| Root | 2 | 17 | 2 |
| Clipped child | 4,722 | 328,098 | 249 |
| Blur | 468 | 10,873 | 430 |
| Shadow | 4,863 | 91,621 | 4,209 |

## What the input specifies

This is the **original pinned PDL**, not a product capture and not a
reconstruction of source SVG filters already discarded by the spike's
import. [boundaries.cpp](boundaries.cpp) reads the raw nodes, stops,
paths, matrices and group tables directly. Source at `5197ba019`:

* `spikes/s1/common/PDL-FORMAT.md`: draw into an isolated transparent
  layer, apply its filter, **then** its clip, layer opacity and
  source-over onto the parent. Gradient coordinates derive from the
  inverse device transform at pixel centres. Multiplying a layer by
  clip coverage is not the same as clipping every path geometrically.
* `spikes/s1/workloads/src/illus.rs:150–201,313–342`: the globe and
  aquarium have clipped children **inside** a shadow parent. Parent
  input uses the post-clip child, but parent shadow may extend outside
  the clip. The aquarium also draws after that child. The atmosphere
  is not a draw in the globe's clipped content; it is an earlier
  blurred sibling with the same group. No cross-boundary folding.
* The PDL Gaussian is separable with radius ceil(3σs), transparent
  outside the image. s is the **render preset scale**, here 1. It is
  not the zooming group's scale. Only the shadow
  alpha is blurred for a drop shadow; offsets are also preset-scaled.

## What can stay local

A stack scan checks draw group against enclosing layer group and
child against parent, plus unit group and layer opacities and uniform
positive scale at each stored pose. These are sufficient checks on this
file, not a general equivalence detector. Node order, path controls,
local paint and gradient transform data, and clip-to-content registration
survive unchanged. Per-centre gradient values, device coverage, clip
coverage and resolved colour do not follow. A fixed palette **does not**
reduce the original stack to a field of constant visible colours.

For each draw below a clip (the two such layers have neither intervening
filters nor child layers), compute the axis-aligned enclosure of the
local transform of the stored path control box. Check each stored box
against its controls. Include 0.01 unit numerical slack on each side:
the float inputs are evaluated with double products and sums of
magnitude <10⁸. This diagnostic assumes ideal filled curves and
coverage confined to the unit pixel; a concrete rasterizer with
different spatial support or numerical errors must supply its own
conservative expansion. It is **not** a render-key certificate.

A common positive uniform scale ≥1 makes two pose-independent tests possible:

1. Separation by more than a cell along an axis rules out a common
   pixel. Allow the whole cell: disjoint continuous sets can both
   contribute coverage to the same pixel.
2. Also test the nearest point of the draw box against an enclosing
   disk for the clip enlarged by 1.415 (>√2). Do not assume ideal
   circular paths. Verify the pinned four-cubic paths, identity local
   placements and closure. Subdivide each cubic to depth six; maximum
   control radius bounds the hull from outside. Minimum projection
   of controls onto the first endpoint's radial direction bounds the
   curve from inside. Positive projection also permits replacing the
   piece by its chord to check winding about the centre. Use 0.001
   slack per radial bound. In these inputs control coordinates between
   16 and 2,048 and the short dyadic subdivides fit double; axis
   crossings are at the quadrant joins. The centres are taken from
   the builder and checked by the path tests.

Compare with a fresh per-pose projection of the same boxes onto
the viewport, then the clip's integer support rectangle, then a
device-space disk rejection. Assert that every fresh survivor also
survives the one-time local test. This is not a comparison against
per-frame re-flattening of offscreen geometry. Count control points
as input work, **not** edges or blends. No path is skipped because a
later layer merely appears opaque in a previous picture.

## Clip-local exclusions

* Globe child [258,4668) in zero-based draw order: **4,410 draws,
  321,502 control points**, including a bottom ocean radial gradient,
  4,408 solids and a top radial gradient. There is **no internal
  relative motion** of the draws or the clip in the stored transforms.
  The box test alone excludes 3,060 draws (155,974 points). Adding
  the disk test excludes 3,465 in total (174,210 points), leaving
  945 (147,292 points) per pose including both gradients. That is
  78.6% of the draws but only 54.2% of the control points.
* Aquarium child [7029,7341): the box excludes none. With the disk
  test, exclude 28 draws with 487 points including 26 gradient draws;
  284 draws and 6,109 points remain. The rim and highlight are two
  more draws outside the clipped child but inside its shadow parent.
* Across 60 poses on the globe, fresh viewport bounds alone retain
  235,804 draw instances, clip rectangles 80,584, and the fresh
  disk test 56,700. The latter visits 8,837,520 potential control
  points, **identical survivor set** to the one-time test here.
  The aquarium also has no extra fresh rejection. Neither test
  proves surviving draws visible.
* Identification reads the original 10,159 nodes, verifies 3,060
  group records and the stored control bounds, and needs only the
  4,722 clipped draw boxes for that rejection step. A possible one-bit
  keep mask for those two contiguous child intervals takes 591 B
  if packed together (or two lists of 945+284 32-bit ordinals take
  4,916 B). Charge the two clip path checks (512 cubic pieces) and
  radial/box tests up front, versus 283,320 draw-pose checks if
  repeated literally. A strong fresh renderer could already cache
  exactly this exclusion. It is not a reason by itself to replace a
  renderer. Changing the relative transform, support, path, clip
  or minimum display scale invalidates the proof.

## A more specific separation than “reuse geometry”

The ocean backing path has radius parameter **267**, its radial gradient
and the clip have radius parameter **265**. The gradient is padded,
with its focus inside, opacity one and all stops opaque. Check the
actual cubic control hulls rather than treating those parameters as
exact radii. The resulting lower bound on backing radius exceeds
the upper bound on clip radius by at least 1.8279, more than the
diagonal of a unit pixel. Common scale ≥1 preserves the gap. Thus if a cell can sample
the clip, every point of the cell lies in the backing fill (verified
winding ±1). This argument allows independent within-pixel positions
for clip and draw. The map's other source-over draws cannot change
that unit alpha in real arithmetic.

The globe shadow parent has no other direct draws or children; its
input alpha therefore reduces to **clip coverage** in this geometric
model. The shadow can be planned from the freshly placed mask without
depending on map colours. Not the aquarium: two extra draws follow
the clip, and the same containment proof has not been made. Nor
does the argument make stored floating-point alpha exactly one
under arbitrary finite-precision blend implementations. Require
the actual raster support and arithmetic contract before exploiting
this on an exact key. Recompute filtered values on the device grid.

## Why not warp each finished layer?

The coordinates in a pattern may scale together but the filter
kernel does not scale with them. Transporting a continuous isotropic
Gaussian blur through a zoom z would give it standard deviation zσ
and transport a shadow offset Δ to zΔ. That is already the wrong
operator. At the last stored globe pose z≈1.0035: a transported σ=14
would be about 14.049 pixels, the (10,16) shadow offset about
(10.035,16.056). The PDL still specifies 14 and (10,16). Finite
support, sample phase, pixel integration, clipping to the canvas and
separate shadow compositing add further differences.

A discrete falsifier: centre a narrow opaque strip on sample x=0;
make it narrow enough that only this one column is covered and still
so after a 1.0035 zoom about zero. For unit impulse samples, a
normalized σ=1 radius-3 Gaussian recomputed at x=4 is zero. Bilinear
transport of the old blur samples x=4/1.0035, which includes some
of x=3 and gives 0.0000618462. Equivalently use centre sampling of
the strip for this witness; it is not a claim about its area coverage
or the visible size of a glitch in W-illus.

## Pricing the work left

Count one explicit rectangular schedule at 1080p, not a lower bound.
For each isolated layer, union the outward-rounded viewport bounds
of its direct draws and the **post-clip** rectangles of child layers.
For the two clipped children, intersect the aggregate with the
projected clip box. For the 50 filtered parents, enlarge x by the
kernel radius for the horizontal pass, then y for the vertical pass,
intersecting with the canvas. A shadow moves the blurred result by
its integral offset and unions it with the unshifted input for final
composition. The reported output counts are rectangle sites, not
distinct nonzero pixels. Count (2r+1) taps per pass site per filtered
channel, four for premultiplied blur and one for shadow alpha. No
fusion, separability shortcuts beyond two passes, zero-tap skipping,
tile sparsity, or charge for lookups, compositing, reads of original
colour, cache or output encoding. Disconnected objects and empty
space between them can make a single rectangle expensive. Compare
with applying those same kernels to the whole canvas per layer;
neither schedule is a native timing.

The static mask does **not** shrink this box schedule by definition.
It can reduce geometric candidates without changing the full
clip rectangle, the need to evaluate gradients or the cost of
filtering that rectangle. The shadow alpha result above is an
opportunity to decouple dependencies, not credit for avoiding colour
work already needed for the picture.

Across all placements: 603,180 direct draw box projections and 120
clip projections for this schedule. 528,578,202 horizontal sites and
595,248,729 vertical sites, **123,764,050,354 tap-channel terms**
versus 937,350,144,000 on full canvases. Final layer rectangles cover
598,151,533 sites counting repeats. This does not include the work
inside the layers. Do not convert this ratio to a speedup.

The expensive part by this metric is not necessarily a dense drawing:
the globe shadow costs 3,605,638,460 terms but its **single solid
atmosphere sibling** costs 35,482,317,140 (28.7% of the entire
rectangle budget). A stronger control in real arithmetic: the
builder's single constant RGB paint over transparent has premultiplied
RGBA = α × (R,G,B,1), including coverage. Blur only α and multiply
the result by that fixed vector. Same spatial kernel, 8,870,579,285
terms for that layer plus final colour products. Changing only this
layer would bring the modeled total to 97,152,312,499 terms. This is
algebraic accounting, **not tested float equivalence or a recommendation
to change the exact preset**: the PDL specifies float filtering,
multiply and rounding order can matter, and a vectorized four-channel
tap need not cost four scalar taps. Neither the general multicolour
blur case nor a gradient inherits this factorization.

The important remaining practical comparison is with an actual
renderer’s coverage support, arithmetic, sparse filter scheduling and
costs. No additional image transport or trajectory variants would
establish those. No new capture, engine build, product default, shutter
eligibility or adoption estimate.

## Reproduction

Untimed guest CPU, `22b32bc38`, [probe.sh](probe.sh) target
`boundaries`, same fixture archive as [the first study](README.md).
At `ab23b7c83` a check assumed a 267-unit gradient radius and failed.
The builder at `illus.rs:162–164` distinguishes the 265-unit gradient
from its larger path. Corrected and reran from the start. The role
of pad spread and stop alpha is material here. Synthetic checks also
cover a common pixel with disjoint subregions, shadow extension and
image-edge clipping. Each slash triple is draws / points / gradient
draws, except radius (inner / outer). View and clip tests count
draw-poses. `rejectUnion` includes the box rejects.

```text
controls ok freshAt4=0 warpAt4=6.18462e-05
clip g=26 draws=[7029,7341) radius=134.954/135.042 parentDirect=2 parentChildren=1 all=312/6596/247 rejectBox=0/0/0 rejectUnion=28/487/26 view=18720/395760/14820 clipBox=18720/395760/14820 clipDisk=17040/366540/13260 furtherFreshRejects=0 partial=0 boxSites=21581851 clipSites=21121582
clip g=4 draws=[258,4668) radius=264.911/265.082 parentDirect=0 parentChildren=1 all=4410/321502/2 rejectBox=3060/155974/0 rejectUnion=3465/174210/0 view=235804/18025922/120 clipBox=80584/9923480/120 clipDisk=56700/8837520/120 furtherFreshRejects=0 partial=0 boxSites=108091364 clipSites=65734786
globe backing radius=266.91/267.083 opaqueStops=3 minMargin=1.82793 leaves=512
layers=52 outside=50 filteredGroups=49 extraBoundaries=1 blur=9 shadow=41 shifted=40 clips=2 sameGroupChecks=10055 zoomedFilterPairs=2950
 root=2/17/2 clip=4722/328098/249 blur=468/10873/430 shadow=4863/91621/4209
boxProjects=603180 clipProjects=120 canvasTapChannels=937350144000
blur poses 540 input 81617268 H 93183915 V 116056426 tapChannels 85612391876 output 116056426 peakOutput 535680
shadow poses 2460 input 424181142 H 435394287 V 479192303 tapChannels 38151658478 output 482095107 peakOutput 1234560
atmosphere poses 60 input 19907730 H 25298466 V 31202039 tapChannels 35482317140 output 31202039 peakOutput 522648
globeShadow poses 60 input 16976668 H 19657444 V 22761832 tapChannels 3605638460 output 22761832 peakOutput 380689
aquariumShadow poses 60 input 4718972 H 5930372 V 7453028 tapChannels 976988200 output 7453028 peakOutput 126025
```
