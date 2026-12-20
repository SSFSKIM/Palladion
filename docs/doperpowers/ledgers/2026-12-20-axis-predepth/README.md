# Can the axis isolation test transfer without first doing visibility?

**Candidate:** visit only opaque and transparent *competitor bounds*
for the union of discovered cells. Do not compute a single competitor
depth or inspect a hit when deciding. If any projected leaf could enter
a queried rectangle at any instant, decline. Compare an 8×8 packet
(the bounding rectangle of its actual sites) and individual squares.
Packet rejection keeps the original path for that entire packet; the
scalar control is independent, not a free retry. Do not promote either
on rejection count without its construction and traversal cost.

**CPU controls passed.** See [exclusion counts](RESULT.md),
[why two packets refused](ADJACENT.md) and the [refinement comparison](REFINED-RESULT.md).
No device or throughput result. Private [study](study.cpp), [gate](sweep.h), [independent
audit](audit.h). No change to shared geometry, shading, reference or
preset. Scope is the same 13 W-3d meshes as the joint RGB comparison,
f50–52 at 320 and 1920, no cards or screen. Discovery and all audits
use the existing eight R15 poses. Each guard uses the original shutter
endpoints as bounds; close is not an extra reference sample. No M192,
colour computation or additional reference times.

## What clearance means

The isolated estimator takes draw 1 (finite floor) and draw 3 (convex
bar); **every** other draw, including both coincident panes, is a
competitor, regardless of material or winding. A foreign projection
behind the floor still disqualifies a square. This stronger test saves
reasoning about order, at a potential cost in eligibility. No world Y
threshold or prior list of eligible sites. All eight sparse area
records must also be valid. The separate locked Guard is used only
for scoring.

For these cameras the ray's vertical component and the radius of its
intersection with z=0 are constant in shutter time. Require all four
corner rays descending with z<−.1 and all four floor points inside
the disk of radius 5.99. Perspective on this domain preserves the
convex enclosure. This certifies finite opaque fallback, **not**
absence of competitors. Elsewhere an opaque support proof must come
from the actual backdrop; these tests do not assume arbitrary ground
planes, cards or sky sample like this floor.

For each side plane let n(u) be its inward world normal over normalized
exposure u∈[0,1]. The support expression of a local point transformed
to world X(u) is n(u)·(X(u)−eye(u)). Plane normals are forward plus
basis combinations as in Camera::collect, without the near plane.
Their length is <2 for the whole viewport; they co-rotate with the
eye around Z, so n·eye is constant. A conservative bound on the
absolute second derivative is

    2 (ω² P + 2ω V + A)

where ω is camera radians per exposure and P,V,A bound world position,
speed and acceleration norms. Linear chord excess on a unit interval
is at most this divided by eight. [bound](sweep.h) supplies those
bounds for the input generator's rigid motions from the enclosing
radius of the local root box, translations and angular rates per
1/120 s. Sphere translation separately bounds its circular and
vertical components. A missing envelope fails closed. The 7.9 world
norm limit at camera axial origin depth >8.01 keeps the competitor
boxes in front of near; it never compares two surfaces. A new camera
or motion law needs valid envelopes, not these numerical rates.

Pull each side plane back into local coordinates at both endpoints.
For each BVH box take the maximizing corner separately at each end.
If both maxima on any one side are strictly below minus the chord
excess and 1e−8 arithmetic margin, the entire box misses throughout.
Otherwise descend or refuse at a leaf. Every positive decision accounts
for every competitor face via disjoint rejected subtrees. The argument
is continuous in exact arithmetic. The double margin is for these
small, bounded inputs, not interval-certified GPU floating point.
No endpoint interpolation of projected vertices, centre samples,
normal averaging or extrapolated depth. A synthetic curved-arc control
demonstrates why culling by endpoint signs alone is unsafe.

## Tests that can kill this

* First decide both masks. Independently project every competitor
  vertex and scan **all 7,931,072 competitor triangles per frame/scale**
  (8 × (993,444 − 2,048 − 12)). Cull only disjoint screen ranges,
  not by orientation, BVH, hits or depth. Use inclusive square/triangle
  separating axes including boundary contacts. One foreign overlap in
  an admitted cell fails the study. Report extra and lost sites vs
  the old mask and refusals with no R15 overlap. The latter are not
  proven safe between samples.
* Separately run the full 13-draw Camera::collect and direct ray
  intersection control for every discovered site × 32 rays. Match the
  six union sizes, old guard counts, foreign first hits and hidden-bar
  counts of `c4d71058b:docs/doperpowers/ledgers/2026-12-20-boundary-light.counts`.
  Ensure every lane with any competitor maps to a projected overlap
  at that pose. Preserve the 320 f51 (160,124) wave/upright witness.
  Report overlapping sites missed by all lanes and by opening alone.
* Add a tiny static triangle strictly inside 320 f51 (109,174) at
  opening. A direct interior ray must hit it while **all 32 original
  rays miss it**. Require the original site to pass scalar exclusion,
  and the modified one to fail. The old guard has no competitor input
  and would not change. This diagnostic is outside all estimates.
* Report counters and one-shot CPU microseconds separately for shared
  world/BVH construction, sparse discovery, each candidate including
  its camera pair, grouping and decisions, legacy guard, projected
  brute scan and full-ray audit. The latter reuses audit cameras.
  Order is fixed, no warm/cold or throughput inference. World payload
  includes vertices, indices and boxes. Guard payload counts additional
  vector backing stores, excluding shared site keys, map nodes, stacks
  and allocator overhead. Leaf ambiguity stops the proof; unvisited
  faces do not count as pruned. The opaque/shading work after the test
  and the cost of normal rendering on all declines remain unmeasured.

## Single CPU TU for a coordinated turn

Base tree `448966de6ab02d9451421bdc1c813ff1e99f12a9`. Copy this
directory only into that private comparison, or point `p` at the
separately exported files. No SDK, colour LUT, device or other test
target. Use a fresh private scratch directory, assertions enabled:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-axis-predepth
d=docs/doperpowers/ledgers/2026-12-20-boundary-light
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed -n '1,17p;30,50p' "$d/study.cpp" > "$TMPDIR/shared.inc"
c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic \
  -I"$TMPDIR" -I"$d" "$p/study.cpp" -o "$TMPDIR/predepth"
"$TMPDIR/predepth"
```

The shared excerpt supplies the exact includes, lane layout, area
validity check and old guard. Input blobs: W-3d 55da1ea0c,
study 77084d48d, axis_geometry f8d9bfa6f, reference f3140cb5b,
world e6b7aec7c and film 4611101d8. The shared bodies stay unchanged.
