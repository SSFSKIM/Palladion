# Two translucent layers: what independent cuts lose

**A single straight cut is not a general overlay record.** Even
separate coverage, point masks and per-owner means for both inks
can leave their intersection with the backdrop unresolved. This
is a limitation of an area estimator, not a failure of I4.

[Private discriminator](multi.h), source `3b92c60ea`. Uses the
analytical [transfer](../2026-12-20-classroom-ink/TRANSFER.md) and
the credited Japanese Classroom by NovaZeeke via Benedikt Bitterli
(CC BY 3.0). Retain the adaptation notice at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt` and AgX notice.
No implication that stock interacting Hybrid64 masks flatten to
these unquantized records.

## Equal records with distinct answers

Make the upper-left and lower-right quarters bright, the others
dark. Use two independently editable surface classes, bright and
dark, each covering half the pixel. Paint half-opacity A on the
left half and half-opacity B on either the top or bottom 3/32.
The first straight edge is identical. B misses all four lanes.
The flattened silhouette, **as seen by area and point fields**, is
identical: B covers 3/32, A∩B covers 3/64 and the lane alphas are
(½,0,½,0). Each colour class has area 1/4 in A and 3/64 in B in
both examples. Yet only one case puts A∩B entirely on bright.

Transmission is (1−A/2)(1−B/2), using binary indicators. Total
transmitted mass is 183/256 in either case. The bright part has
mass 93/256 or 90/256, giving conditional weights **31/61 vs
30/61**, while independent marginals give 1/2 for both. `multiAlias`
runs the actual double view and encoded overlay transfer on a
neutral bright radiance .5 and black, holding the state for eight
steps. This example concerns per-*class* marginals, not a claim
that the four disconnected quarters are two individual triangles.

## Same two layers on actual moving geometry

Superimpose the two previously frozen half-planes, each with
opacity 1/2 and the nonnegative-inside convention. A uses normal
(2,1), encoded RGB (.125,.75,.9375); B is **over** A with normal
(1,2), RGB (1,.25,.125). For every pixel compute exact area fields
by clipping the unit square. If x,y,c are areas A,B,A∩B,

    o = rgbA (x/2 − c/4) + rgbB y/2,    a = (x+y)/2 − c/4.

All arms use this same state, including the four exact lane alphas.
Restrict to the union of sites where both edges geometrically cut
the pixel at any one pose. This selection sees neither depth nor
the edit. Keep those sites for all eight Mid8 poses on f59 and
f60. This is a small diagnostic of simultaneous partial cover,
not a full-crop rate or a new clock.

For each projected nearest-owner cell the joint reference splits
at B and then A, accumulating high-order integrals over the four
regions with weights 1, 1/2, 1/2 and 1/4. The low-order reference
uses the same regions. The competing estimate gets the whole and
two **independent single-cut** integrals per visible triangle,
aggregated even across disconnected visible pieces. It does not
receive the doubly clipped regions. Let u,v be the face means of
transmissions U,V. Approximate their product by

    UV ≈ v U + u V − u v.

This drops exactly (U−u)(V−v), retaining both single-layer changes
in weighted radiance. For any integrated field X the approximate
numerator on the face is (u+v−uv)∫X − v/2∫A X − u/2∫B X.
Its transmitted area is face area times uv. Normalize each arm
by its own summed transmission, **not** overlay alpha. Otherwise
constant fields could brighten or darken from a mass error alone.
When at most one layer varies the missing term vanishes; check
target and total transmission agreement there. High vs low
quadrature is a sensitivity check, not an accuracy bound.

## Reading the work

Four distinct pairs of plane offsets (1,58,155,287)/32 share
an index sequence 0,0,1,2,3,2,1,0. Build them once per selected
pixel; replay twice. This key is exact only because normals, paints
and order are fixed. `bytes` charges the eight integer indices and
live values (two lines plus analytical overlay per entry), not
allocator reserve, site lookup, scratch or the compact one-edge
format. `reads` counts one paired record per step shared across
arms. Repetition saves Screen construction, not 3D work or a run
closure when an old state returns.

The projected visibility bill is shared. Cuts, fan triangles and
shades are separate; each high fan takes 12 shades and its low
check takes three. `multiSpareLow` is charged even though only
the joint low control is compared. `inkRuns` bills the maximal
run transfer for each arm. `multiScore` uses component SSE,
peak@pixel, count of rounded errors above one level. The jump is
the later minus earlier signed error. `peakZ` and `peakTarget`
are instantaneous transmission and normalized target-mass gaps,
not final display errors. No speed or stock packing claim.

## Observed, not extrapolated

Joint source `69cbba7d3`, PASS receipt
`66fd615f4:docs/doperpowers/ledgers/2026-12-20-classroom-joint/canonical.counts`,
`multiAlias` through `multiScore`. The band alias differed by 1.08249
continuous codes. For the actual moving geometry there were only
11 selected sites, 48 dual cuts among 176 site-steps. Four distinct
plane pairs took 44 builds, 4,960 bytes including indices, 176
reads and 98 maximal runs over 22 exposures.

The separate estimate saved polygon divisions (1,428 vs 1,525), but
integrating overlapping single-layer regions plus the whole required
2,884 fans vs 1,899 disjoint joint fans. That meant 34,608 vs
22,788 high shades, plus 8,652 vs 5,697 low checks. Savings in
cuts alone did not carry over to shading work in this implementation.
Peak transmission and conditional target gaps were .0295043 and
.00827872. The paired edit jump peaked at .07594 codes
at (962,500), vs 8.53e−14 for low vs high joint quadrature. No
rounded jump residual exceeded one level; that does not establish
byte equality. The real-site effect here is much smaller than the
synthetic alias and does not estimate a failure rate on other ink.
