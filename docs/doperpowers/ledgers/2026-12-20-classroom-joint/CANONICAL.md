# Batch-independent decisions: what they cost

**Use the canonical bounds for further comparisons.** On 4,858
visible screen cuts, changing the discovery batch no longer changed
a decision (previously 34). Both routes selected the same 1,700
cuts for area conditioning, with bitwise equal ordered records
even on the other 3,158. This is a correctness result, not evidence
that computing the patch is cheaper than the point baseline.

Coordinator CPU receipts at `66fd615f436db4b36fc821a8177742b91f8d975e`:
`docs/doperpowers/ledgers/2026-12-20-classroom-joint/{crop,canonical}.counts`.
Sources `6065653b8` and `69cbba7d3` respectively; the latter takes
[sparse.h](sparse.h) from `737f356d2` plus the actual replay assertion
in `frame.h:145`. Both pass the same projected oracle. NovaZeeke’s
Japanese Classroom via Benedikt Bitterli (CC BY 3.0), converted
asset and full notice at `01fd2283d:perf/c11/library/classroom/`.
48×24 crop, f59 and f60, eight uniform midpoints, eight styles of
the same moving edge. Counts sum the eight **case workloads** per
route, not distinct scene samples; peaks take the maximum. The
two-ink control is not included.

## Failure and correction

The first joint run at `1211d6338` stopped on routing inequality.
The instrumented baseline found 34 **fused-only** replacements,
none sparse-only, with no mixed owner missed. First witness:
(959,512) at 59.5625, normal (2,1), ink on the greater side,
opacity one. The projected oracle and all three candidate
partitions have one owner there. With different rectangle sizes
the old BVH test could admit an extra triangle that failed the
joint aperture test while passing every edge test separately.
That could defeat a sufficient depth proof. The two decisions
were compatible with the geometry, but they select different
shading, so request layout cannot be an invisible input.

The synthetic negative demonstrates this mechanism, not the ID
of the particular extra triangle on the real shot. For the unit
pixel, a nearer wedge with projected vertices (9/8,1/2),
(13/8,1/4), (13/8,3/4) is outside, but its slanted sides individually
admit y≥9/16 and y≤7/16 at x=1. The wider old query sees the
rival and refuses; the narrow one skips its leaf and certifies.

The correction amortizes a site test over each triangle. Project
enclosing camera-coordinate intervals for nodes and triangles,
expand **outward** by 1e−9 m, intersect depth with the positive
clip slab and round the raster bounds outward. Each node's signed
corner dots bound the corresponding descendant vertex dots;
division by positive depth intervals preserves inclusion. For a
given triangle and row, use the same triangle endpoints for all
five padded gates. Intersect with the request only **after**
determining that span. The best full-face tie and the subtraction
order use source ordinals. Thus local candidate membership and
the order of numerical operations no longer depend on other sites.
This is for the fixed strict floating-point model and finite fixture,
not an exact-real or device-raster guarantee.

The narrow, wide and reordered sparse-with-holes controls pass on
both the wedge and a foreground triangle of area 2⁻⁴⁷ px² missed
by every lane, split equally by the ink. On the full crop, compare
the uniform flag and each whole/in/out record's order, face ID,
mass bits, centroid bits and tag at every shared cut. The oracle
also compares whole moments for nonopaque sites and both sides
of visible cuts (247,582 comparisons, peak owner L1 <2.90e−13,
first-moment L1 <3.61e−13). Of the 1,700 mixed cuts, 721 have four
equal point IDs and 983 have a reference owner above 1e−9 missed
by all lanes. Neither threshold nor point IDs enter admission.

## Alternative bills

Patch requests only geometrically cut sites where packed alpha <1;
fused requests every nonopaque site. Both scan 147,456 records in
128 pose batches each. Compare columns within an arm; do **not**
add the two routes. Fused discovery also serves the diagnostic
moving-centroid estimator. Independent area has its own equivalent
visibility discovery without edge intersections.

| Work | Patch old | Patch canonical | Fused old | Fused canonical |
|---|---:|---:|---:|---:|
| Requested sites | 4,858 | 4,858 | 111,646 | 111,646 |
| Rectangle slots | 47,904 | 47,904 | 122,280 | 122,280 |
| BVH nodes | 104,172 | 102,334 | 108,624 | 106,480 |
| Old frustum plane tests | 329,125 | — | 347,263 | — |
| New node + triangle support dots | — | 993,102 | — | 1,103,433 |
| New bound projections | — | 144,456 | — | 158,097 |
| New projection divisions | — | 570,144 | — | 624,708 |
| Leaf triangle visits | 45,348 | 42,122 | 55,341 | 51,617 |
| Triangle gate setups | 45,348 | 12,337 | 55,341 | 20,446 |
| Triangle-row attempts | 889,808 | 78,292 | 1,277,306 | 120,034 |
| Row gate tests | 1,875,119 | 368,808 | 2,802,937 | 571,956 |
| Emitted spans | 68,431 | 50,498 | 118,387 | 89,969 |
| Summed span lengths | 485,591 | 452,250 | 1,204,540 | 1,132,431 |
| Active-list expiry tests | 461,958 | 430,189 | 1,185,238 | 1,114,585 |
| Local triangle setups | 53,343 | 49,704 | 1,097,692 | 1,033,020 |
| Depth dominance tests | 37,632 | 35,986 | 842,365 | 807,377 |
| Unresolved single-owner sites | 358 | 0 | 7,557 | 108 |
| Visibility splits | 64,830 | 62,038 | 990,171 | 940,165 |
| Ink-straddling polygons | 3,842 | 3,484 | 3,876 | 3,484 |
| Peak queue bytes | 17,456 | 11,312 | 34,048 | 21,632 |
| Peak returned bytes | 15,768 | 15,768 | 267,048 | 267,048 |

The 108 remaining conservative refusals in fused discovery are not
on visible cuts. Fewer row attempts do not make the projections
free: the new node test costs six signed dots, each leaf triangle
nine, plus four divisions per nonempty depth interval. The old
plane test could exit early. These counts omit allocator overhead,
transient polygon storage and the common control harness. Queue
peaks exclude compaction (10,240 / 73,728 B peak), returned parts,
the input geometry and the separate opening picks.

Patch replaced 2,058 → 1,700 point steps. It spent 438,352 →
439,784 rays and 5,124 → 4,766 area shades: **443,476 → 444,550**
total shades against 446,584 point-only. It now visits 152,619,820
ray boxes vs 151,686,650 previously, before discovery. Fused
replacements fell 2,092 → 1,700 but shades stayed at 177,367:
a single owner still needs one shade at either centroid. For the
1,088 case-pixel edge transitions, patch edit-jump RMS remains
.405264 vs .504900 point-only. Fused RMS went from 2.11e−6 to
2.35e−6 vs the same clipped reference; moving even uniform
centroids gives 1.48e−8. Uniform ownership does not imply uniform
light. No timings or claims about unsampled motion follow.

## Risk on wide, sparsely sampled footage

The canonical patch still walks **43,046 empty slots**. Subtract
local setups from summed span length: **402,546 of 452,250**
face-position visits land in holes. Fused has 99,411 of 1,132,431.
For a full-width 96-row band the current queue needs 184,320
slots (1,474,560 bytes at two 32-bit integers) before a single
span or active ID. A far-separated pair can force most of that
rectangle. Banding caps peak storage, not density or cumulative
work. Up to 12 nonempty bands at 1080p also repeat traversal and
projection. These are structural risks, not measured footage costs.

If holes dominate, keep the same canonical gates but index requested
x positions per row. Convert each clipped span [l,r) to
[rank(l),rank(r)), counting requested columns strictly before each
endpoint. Discard empty intervals, sweep only requested positions
and scatter by original site index. A 64-bit mask and 32-bit prefix
per 64 columns cost 34,560 payload bytes for a 1920×96 directory
before compact site storage. Charge build, two endpoint queries per
span, mapping and repeated traversal. A span covering k requested
sites then needs at most k expiry tests (k−1 inside and at most one
after). On the crop this would bound patch expiry work at 49,704
instead of 430,189, plus 100,996 rank lookups. Fused would have
between 943,051 and 1,033,020 expiry tests (subtract at most one
per span), instead of 1,114,585, plus 179,938 lookups. Prefer
the dense sweep there unless a measured comparison says otherwise.
Check any changed enumeration against both decisions and ordered
float bits, not just RMS.
