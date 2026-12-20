# Carry the cut; don't infer it from packed colour

Keep the geometry-bearing **area** path as a quality experiment. Do
not promote the sparse repair of four-point pictures or change I4.
This is a private CPU comparison on the [same classroom
crop](README.md), not a native profile, timing result, or a whole
frame. See [canonical discovery](CANONICAL.md) for costs and the
original batch-layout failure.

## What crossed the boundary

The [analytic link](link.h) carries eight binary16 words for every
pixel-pose. An auxiliary pair of bitset directories addresses only
blocks with cuts, then cuts within those blocks. Count set bits
before the address and add the stored base. Each code indexes an
exact signed local binary32 plane, never a screen-state key. This
fixture has one shared binary32 opacity. The deliberately linear
dictionary search is only for its twelve planes per case; real
scene edges do not share that alphabet.

The [reader](bridge.cpp) visits the records backwards. At
`843cf94de` the packed-only control could not recover either
orientation or the two tiny caps. At `12f244a6d` [all 73,728
records](bridge.counts) replayed, including 321 partial cuts at
packed zero or one. Both caps have area 1/4096. Identical packed
black edges gave 103 and 82 rather than the shared four-point 93.
The eight packets carry 12,784 additional bytes on 1,179,648 packed
bytes (1.08%), versus 40,608 extra bytes for one 32-bit address
and three floats per cut plus eight opacities. These are logical
payloads, not peak memory, writes to a device, or savings over an
existing production wire. The second exposure rebuilds everything.

## What improved

[Canonical run](canonical.counts), `69cbba7d3`. Across 1,088 case-pixels
with at least one cut, compare the **change from frame 59 to 60 in
the effect of recolouring the eraser**, in display codes. RMS pools
RGB sums of squares, peak is absolute channel error, and the last
column counts different rounded RGB jumps, not channels.

| Shading choice | RMS | Peak | Different |
|---|---:|---:|---:|
| Four points | .504900 | 5.254573 | 306 |
| Four points except mixed-owner cuts | .405264 | 5.254576 | 225 |
| Whole visible areas, ignoring ink position | .205028 | 3.145634 | 119 |
| Area, condition mixed-owner cuts | .00000235 | .00004164 | 0 |
| Area, condition every visible cut | .000000015 | .000000104 | 0 |

Repairing a cut doesn't repair the rest of its shutter. 721 of 1,700
mixed cases had equal four-lane IDs. Conversely even an exact proof
of one owner need not mean uniform shading. Conditioning every cut
uses the same 177,367 area shade calls here as conditioning mixed
ones but combines more weighted parts. Keep both costs visible.

Two intersecting translucent inks are a separate [analytic control](MULTI.md).
Even with equal per-face marginals the synthetic pair differs by
1.08249 continuous codes. On 11 real-background sites the product
approximation's peak edit-jump error was only .07594. That is not a
general bound, or evidence about how stock overlapping paths are
packed.

## Applicability

The [pre-quantization sweep](../../../../perf/pq_shot/illustration.md)
ran at `9f8ef3ca3` on original SDK packages. The empty emitter
`6f4abd9ff` failed the equal-record return; all five positive
controls and censuses passed. [Full rows](../2026-12-20-stock-cut.counts)
include all eight poses even where states repeat. The 28-byte direct
records cover 236,373 of 424,698 partially transparent pixel visits
on illustration frames 200 and 274 and 608,820 of 622,810 on zoom
frames 535, 575, 605, 978 and 1010. Partial alpha includes translucent
interiors; the contact denominator is different. Of 2,962,938
conservative illustration contacts, 2,607,499 were declined for
overlap. There is no basis to extrapolate the simple-edge claim to
that population.

Never reconstruct the packed colour or point alphas from the plane:
79,182 sites differed from ideal single-area quantization and 25
individual taps disagreed even away from exact mathematical ties.
The supplementary record describes the continuous crossing only.
