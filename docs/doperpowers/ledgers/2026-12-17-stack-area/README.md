# What the four stack labels miss between sample points

A separate quality experiment on [the same orthographic box diagram](../2026-12-17-stack-classes/README.md).
Instead of interning just the four labels, integrate the area of
**every** distinct ordered stack in the pixel. Keep the original
opening-pick sample independent. No production change. A new
estimator would require its own key and explicit comparison.

Private CPU [driver](area.cpp), [geometry](arrange.h) at 6c3d74d7b,
[verified on CPU](observed.txt). In an assigned checkout:
`bash docs/doperpowers/ledgers/2026-12-17-stack-area/run.sh`.

## Result: point agreement cannot admit an interior fast path

| width, positions | mixed pixels | all four agree but area mixed | >1 code, 4 / 16 | mixed RMS, 4 / 16 | peak, 4 / 16 |
|---|---:|---:|---:|---:|---:|
| 320, 75 | 10,685 | 1,819 | 3,420 / 986 | 2.16 / 0.97 | 39 / 17 |
| 320, 120…150 | 325,783 | 55,321 | 147,480 / 73,218 | 2.50 / 1.45 | 54 / 33 |
| 1920, 0 | 132,583 | 53,468 | 21,312 / 8,980 | 1.62 / 1.23 | 32 / 24 |

During the orbit, the largest frame-to-frame jump in signed error
falls from 63 to 36 codes with sixteen points. Even at 1920, four
points entirely miss at least one stack in 68,424 pixels. That is
3,842.79 pixels of area, not that many missing objects. Both integration
axes agree within 1.4×10⁻¹⁴ on individual stack areas; they share the
projected edges and classification and cannot certify them independently.
The revised light changes 13,478 area pixels at 75, versus 13,398 in
the separately resolved point model.

At 1920 only 4,370 unique stacks need 40,355 folds, but discovering
2,241,108 memberships takes 2,442,406 pieces and 6,888,951 candidate
tests. Retaining the area program takes 47.66 MB (compact estimate
16.01 MB), versus 1.33 MB for point spans. The orbit reaches 301
pieces in one 320 pixel. Keep this as a quality reference. For a
bounded implementation, identify actual projected edge incidence
before taking a point-only fast path; don't infer it from sample
agreement, and price dense arrangement fallback.

## Continuous reference under the model

The useful special case is not just transparent boxes. It is that
lighting is constant for a given ordered stack, and disjoint convex
cells have a known depth order. Each box contributes exactly one of
three near faces at points on its projection. Project their **nine**
unique boundary edges, including internal normal discontinuities. No
ordering crosses between cells; no perspective or light-dependent
support. Keep candidate ranks in visibility order, including hidden
layers. All draws are translucent. A geometry or camera edit invalidates
the arrangement. At fixed geometry and changed light, repaint each
stack exactly once and reuse its weights.

Clip actual segments to a unit square. Split vertically at the heights
of endpoints and pairwise intersections lying in *both* finite ranges.
Between consecutive heights the active x order is fixed. Width is
affine, so the width at the middle height times slab height is the
area; a ray at the middle of that interval identifies the whole
piece. Sum pieces with the same **ordered** label, not equal average
colour. Retain background area too. Compare all masses against the
same arrangement transposed, before shading. The numerical check
drops extents and areas near 10⁻¹² and 10⁻¹³, with a 10⁻⁸ area-sum
guard. Parallel and near-coincident segments require care on device.

The fresh controls take the four standard points or the centres of
a regular 4×4 grid. Where no edge enters, use the centre and verify the
standard four have its label. Otherwise take all sixteen grid points.
Order and fold the same per-stack half words for every arm. Average
them in double with their spatial weights, then apply one AgX view and
sRGB8 encode. This is a **spatial** comparison at shutter opening;
no temporal supersampling, camera blur, overlay or opaque-depth
representation implied. Per-pixel IDs come from the first standard
sample, never the largest covered region.

## Comparisons and cost

Width 320: original at position 75, counting changed RGB8 pixels
under a light revision on that same area program (`revisedChanged`);
spatial errors are measured at original lighting only. Then
the 31-position camera motion 120…150 at original lighting. Width
1920: original opening. Errors include blank pixels. `multiRms`
restricts to more than one positive-area stack. `adjRms` differences
successive signed code errors at fixed pixels; `over1` counts pixels
with at least one channel above one code. `uniform4MixedArea` is
the witness against using equal point labels as an interior test.
`lostMass` is the sum of areas of stacks unknown to all four points
(including background), in pixel units. It is not luminance error.

`bins` is the number of conservative cube/pixel candidates,
`rowEdges` counts edges considered for row incidence, `pairs` the
segment pair tests after clipping, `candidateTests` ray/box tests at
piece representatives. The orthogonal verification sweep and point
controls are additional. No claim about timings or parallelism.
Peak logical program: two u32 range words and u16 pick per pixel,
a u32 ID and f64 weight per membership in separate arrays, plus the
8 B keys. The hot sample table is 14 B per distinct stack. A smaller
**estimate** uses one u32 directory entry per pixel (singleton ID
or offset), counts on multi-stack pixels only, u16 IDs and unchanged
f64 weights. Compare to the point program with its own ordered-tuple
table and pick-bearing spans. Dense final writes remain. No scratch
or hash table allocator overhead included in payload figures. The
bounded host dictionaries reject on exhaustion. A native path must
also bound intersections, pieces, program records and retries;
never omit hidden intervals to fit a fixed budget.
