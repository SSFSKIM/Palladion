# Packet exclusion passes on the axis; a missing terminal shade can discard a good opening

**Use packets for the joint test.** At 1920 they certify 19,376 of the
20,337 discovered pixel-frames, retaining every previous admission and
adding 10,315. Running the same swept test per pixel instead adds just
116 further admissions while visiting 557,563 boxes rather than 17,376.
Keep the original fallback, not a four-lane absence test. At 320 the
packet loss vs scalar is larger (50 of 845), worth keeping visible.

## Independent CPU receipt

Coordinator :338, Linux eng1, `b56ec138ab292cc4f57341269d5edf459e62c548`
plus unchanged `448966de6ab02d9451421bdc1c813ff1e99f12a9` as in the
[methods](README.md). PASS. Raw counts, **no timings**:
`e3dcaa3e907ea24d755993f31f07755641d3fd72:docs/doperpowers/ledgers/2026-12-20-axis-predepth.counts`.
Three frames at each scale, denominator is the union of R15 cuts in
each frame. No new dense poses. No card, overlay, RGB or GPU result
for this test.

| Cost or outcome | 320 | 1920 |
|---|---:|---:|
| Discovered pixel-frames | 936 | 20,337 |
| Old / packet / scalar accepted | 328 / 795 / 845 | 9,061 / 19,376 / 19,492 |
| Packet rejects / touched by competitor at R15 | 141 / 88 | 961 / 831 |
| No R15 touch but refused, packet / scalar | 53 / 3 | 130 / 14 |
| Admitted with any projected competitor at R15, either arm | 0 | 0 |
| Packet queries / box visits / pairs of plane supports | 50 / 1,384 / 4,028 | 581 / 17,376 / 50,363 |
| Scalar queries / box visits / pairs of plane supports | 936 / 28,315 / 82,155 | 20,337 / 557,563 / 1,572,703 |
| Peak packet / scalar extra payload B | 6,454 / 3,910 | 64,936 / 10,408 |
| Brute competitor triangle projections tested / sparse box pairs | 23,793,216 / 12,846 | 23,793,216 / 36,122 |
| Direct full-scene rays / candidate triangle intersections tested | 29,952 / 271,104 | 650,784 / 4,652,632 |

The packet mask did not lose any old site at either scale. Both 1920
witnesses (652,1048) f51 and (694,996) f52 passed. There were zero
invalid area or domain refusals. These costs are different operations:
the packet arm also groups and sorts sites, pulls back four planes per
visited draw at two times and checks floor support. The brute audit
projects vertices once per pose and prunes by screen ranges; it does
not multiply all faces by all sites. Both guard arms borrow the
66,704,336 B mesh/index/BVH payload and the sparse geometry discovery
(10,342 / 60,834 directed pieces). Only the gate uses the BVH for
competitor exclusion; the direct-ray audit independently uses it to
find candidates. No CPU rate or delivered-work speedup follows.

Whole-square projections found 1 / 8 touched sites with no competitor
in **any** of the 32 stacks and 3 / 56 missed by testing only opening
square support. These cohorts can overlap. The added subpixel triangle
also escaped all lanes but forced refusal. The unknown-motion and
curved-chord negatives passed. Discrete noncontact does not prove
absence in time: the [continuous argument](README.md#what-clearance-means)
uses motion bounds. The R15 audit checks this implication, not its
converse. Newly admitted sites do not inherit the old RGB score.

## The 5.4225-code witness has two different events

The separate `425cd1295` receipt at the same evidence pin,
`docs/doperpowers/ledgers/2026-12-20-edge-time.counts`, gives the
largest 1920 sweep residual at **f52 (678,1011)**, in the subset with
no appreciable R15 floor. Of 9,061 old admissions 76 lost the correction
to missing shades. The following independent geometry calculation
predicts why reverting a whole pixel for a missing shade can be costly.
It does not assume the unreported raw flux or fallback flag at this site.

Let x,y,u range from 0 to 1 within the pixel and exposure.
Use f=540/tan(float(40π/180)/2), d=√60.25, e=float(.02),
θ=(113+.75u) degrees, v=471+y and D=2f+7.5v. At height h let L=3.2−h.
The camera ray meets the horizontal plane at

    N = 7.5D − L(7.5f − 2v),   M = Ld(x−282)
    DX = N cos θ − M sin θ,    DY = N sin θ + M cos θ
    S = D(X + e),               −∂u S = (π/240) DY.

These are the world-plane equations, not a fit to code errors. The
ray moves towards increasing X and decreasing Y from the camera.
Both horizontal crossings have 0<Y<3; the upper one stays at X<e.
Top is visible for S≥0 at h=float(.04); floor for S<0 at h=0;
the rest enters the −X side. Ignore zero-measure ties.

Substitution using 1483.637<f<1483.639 and endpoint bounds on sin
and cos gives these loose intervals (speed bounds cover all x,y,u):

| Positive part of | A | B | C | speed |
|---|---:|---:|---:|---:|
| Top S at opening: A−Bx−Cy | 25.44–25.51 | 22.56–22.60 | 24.28–24.32 | 233–238 |
| Floor −S at close: A−B(1−x)−C(1−y) | 13.02–13.09 | 22.72–22.76 | 25.06–25.10 | 228–234 |

Thus the top vanishes before 2/15, whereas floor first appears
**after 14/15**. The positive area at the indicated endpoint is
`[A²−(A−B)₊²−(A−C)₊²]/(2BC)`; the missing fourth term is zero here.
The exact top R15 mass is between .0384 and .0393, floor zero.
For the continuous shutter replace squares by cubes and divide by
6BC times either speed bound. This integrates each point's maximum
possible duration, or minimum at the opposite bound. Top mass lies
between .0208 and .0219, floor between .00274 and .00289. Even M192
midpoints cannot erase that floor event: a single monotone crossing
has duration error ≤1/384 times support area, below .00040 here.

Consequently even an accurate tail estimate would ask for more than
the old 1/1024 unresolved-mass budget. Reverting to `one` also restores
an opening top excess >.016. Test pricing a virtual floor shade only
where swept support needs it; keep a no-new-shade arm and report both
against fixed and M192. This is not a proof of any colour improvement.

## Independent check for the joint comparison

[joint.h](joint.h) at `9800a3770` with the original [sweep.h](sweep.h)
is included byte-for-byte in cinematic-rendering’s joint source
`469cdf7db:docs/doperpowers/ledgers/2026-12-20-edge-time/joint.cpp`
via header blobs `54a6b8a27` and `b4becd1b3`. The
selection stays on discovered pixels only. Do not expand its packets
for adjacent diagnostics; check such unchanged neighbours separately
by scalar exclusion or report unavailable pairs. The verifier uses a
summed-area table over **all evaluated sites**, not just the original
cohort. At each already requested pose project the eight corners of
each visited BVH node explicitly, test its padded screen extent against
the table, and refuse any overlapping leaf even before triangle tests.
This follows from positive projection denominators and the candidate's
strict separation by one square side at each pruned ancestor. It shares
the BVH but not swept inverse planes, motion envelopes, packet grouping
or floor-disk test. Check all four floor corners against the actual
finite square. Expect 198,276,800 competitor faces accounted per frame
for 8+192 cameras, no added poses. A separate opening negative at 320
f51 must be refused. No joint execution result claimed here.
