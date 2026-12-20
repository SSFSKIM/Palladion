# Is the pattern trading one orientation or static alias for another?

[Validation](validation.h) reads only the ordered positions and the R15
rule. It neither generates nor adjusts the table. It is independent of
the scene, materials, projection, triangle classification and film. Run
once with the joint comparison; repeated `wall` rows on other pairs do
not supply new observations. This is coverage error for unit contrast,
not a count of wrong display levels.

## Analytic negatives

Consider a stationary half-plane 2x + y ≤ h in one unit square. Even
with 32 queries, standard 4× repeated eight times only tests 7/8 and
17/8. Immediately after 7/8, true area is 49/256 but the estimate is
1/2. An open stripe **between** the two levels contains 79/128 of the
square and not a single sample. A slightly narrower closed stripe
approaches this loss with no edge ties. Transposing x,y separates
all four levels and reduces the peak to 3/16; rotating by 90° merely
permutes the same pattern. A test restricted to axis-aligned walls
would see peak 1/8 and miss both the alias and its handedness.

These controls assert the fixed answers, not a win for the candidate.
A repeated table on a held image has the same bias every frame: no
synthetic flicker, but **no further temporal averaging**. Distinct
locations do not imply distinct levels along every normal.

## Independent phase sweep

Take 88 primitive integer normals (a,b) with max norm ≤8 modulo
negation. Reflect y for b<0; let L=a+|b|, v be 0, ±1/2 or ±1
projected spans per exposure and t in [0,1]. Threshold the quantity

    z = (a x + |b| y_reflected + L (max(v,0) − v t)) / (L (1 + |v|))

at phase h. Positive velocity grows the covered region. The reference
F(h)=Pr[z≤h] for continuous uniform x,y,t is the sum-of-uniforms
CDF, computed by translated simplex volumes (drop zero dimensions).
The two estimates use the R15 times 2j/15 with weights 1/60 per
opening point and 2/60 per later point. Scale by 30 before division
to group coincident levels of the dyadic patterns; never visit a
partial tie. This moving test includes time error as well as space;
the classroom comparator separates them on the actual image.

* `integral=fixed,new`: sum of phase-integrated squared errors over
  the stated orientations. RMS = sqrt(integral/orientations).
  Per-normal static rows are individual cases. Split at all events
  and all box-spline knots. Four-point Gauss integrates the squared
  residual (degree ≤6) exactly in real arithmetic. `betterWorse`
  counts normal-wise integral changes beyond 1e−14.
* `peakFixed`, `peakNew`, `loss`: largest absolute residual in
  each arm and largest **increase** in absolute error at the same
  edge, written value@a,b,h±:signedFixed,signedNew. The suffix −/+
  means just before/after the event. Between events each estimate
  is constant, F is monotone, and |new−F|−|fixed−F| is monotone
  (in either direction), so both limits suffice. This searches
  continuous offsets, not continuous choices of angle or velocity.
* `blindFixed`, `blindNew`: largest reference mass of an open
  stripe containing no sample, written mass@a,b,h0,h1. Cut the
  interval only at that arm's sample levels. For v≠0 this is a
  translating stripe. A lower mean error can hide a worse peak, a
  missed stripe or a regression at a particular orientation.

## Native constraints, not a native result

At `01fd2283d`, `cpp/gpu/include/palladion/gpu/device_class.h:75`
reports **standard** locations. Metal checks the ordered defaults
(`cpp/gpu/metal/device_mtl.mm:872`); Vulkan checks the standard-location
fact (`cpp/gpu/vulkan/device_vk.cpp:971`). Neither establishes support
for programming this table. `off16` counts points off a 1/16 grid,
not a capability test. `tier0ConflictPoses` counts poses with duplicate
1/64 rows, 1/64 columns or 8×8 cells, which would violate the general
pattern builder in `cpp/render/tier0/src/pattern.cpp:93`. Even zero
conflicts do **not** suffice: `cpp/render/tier0/src/gpu_resolve.cpp:207`
requires the standard positions in order.

Changing the positions needs matching raster coverage, depth,
transparency ordering, lighting and correlated overlay alpha. In
particular `shaders/common/palladion/msaa.slang:33` and
`shaders/tier1/tier1_depth.slang:6` evaluate depth with the fixed
table. A shader-only change to lighting or a lane permutation leaves
the visibility alias intact. One common projection shift moves all
four lanes equally and cannot express arbitrary constellations.
Keep the opening lanes and depths for ownership, and key any future
variant on ordered positions, shutter and weights, not the requested
frame sequence. Identical poses at different offsets need distinct
sample work unless an equivalence is established; 32 nominal shades
does not imply unchanged native cost.
