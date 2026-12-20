# Reuse the original render across a Screen-only revision

Private CPU workload for one change to the moving illustration,
APPROACH_LIFT 35 → 105, on the same Classroom. Measure an actual
retained cold result plus sparse overlay, not the intersection of
pictures selected after a full comparison. No inferred reuse from
the previous pose or a screen-space reprojection.

## What is unchanged

The room, original and coral eraser colours, camera, shutter,
lighting, transfer, resolution, sampling grid, 3D pose times,
geometry policy including the axis tie fix, and host arithmetic
are fixed. Stock slots 200/201 are paired by index with Classroom
59/60 as before. One deterministic address per 128 display pixels,
16,200 addresses per pair. The input files must refer to this same
edit, base and address selection. The runner supplies that binding;
the patch is **not** an independently keyed persistent cache.

## [Playback](revision.cpp)

First load COLD and render both exposures. Use the direct **All**
signed-boundary path, not classification by the old arrangement,
guarded whole-centroid approximation or a fallback to point
colour. Keep the exact decoded original source including labels,
point words and oriented edge/weight bits; both final pictures;
and all four underlying ID and depth queries at the two integer
openings. Opening uses nearest BVH queries, not the span hierarchy:
on this dispersed sample in `15fdb32cc` the latter used 4.44 billion
sign dots and 710 million lane tests per pair. The dual-picture
test also retains display-linear RGB for the bitwise verifier.

Decode PATCH against that immutable source. Distinguish producer
damage from changes surviving a source comparison. Use the exact
changed-site list in input order. **Recompute both endpoints and
all eight steps of each**, even for owner-only or single-pose
changes. Packed-opaque steps still enter maximal runs but skip
backdrop work. Changed sites use a fresh ranked visibility search,
not an old triangle list. Reuse the original four opening hits,
even for reveals. Select the current resolved Screen label at
step zero if nonzero, else the underlying sample-zero triangle
(ordinal + 1, zero for sky). Tag namespaces to distinguish a
numeric collision.

`revisionSealed` denotes the complete revised result as immutable
base plus sorted whole-site replacements. Reads outside that list
inherit both data and pictures. No dense copy, address scan of a
fresh render or assumption of a one-to-one match between changed
records and changed output is needed for repair.

## [Independent audit](revision-check.h)

Only after sealing, open FRESH, run the full solver and all
opening queries anew, then walk the entire ordered address list.
Compare the reconstructed source and independently derived masks,
all four underlying IDs and depth bits per opening, selected tagged
picks, both display-linear sums and continuous display codes by
binary64 bits, and rounded RGB. No tolerance. The source check
includes unobserved poses and the ordering and signs of all
edge coordinates and weights. Check the *cold → fresh* impact
separately: unchanged rounded colour does not establish unchanged
picks, or vice versa. A new pixel value is not a detection signal.

Controls include a moved boundary with identical packed state,
a relabel with identical colour, a tagged-ID collision, an edge
signed zero, point alpha changes, and real in-memory sparse packet
round trips including the empty delta. The revision tests retained
versus fresh **under this same estimator**; independent geometric
truth was a different test, not an input here.

## Reading the bills

* Keep COLD, PATCH and FRESH separate. Charge a cold build once;
  compare the incremental cost including damage discovery, sparse
  2D reconstruction, transport, decode and sparse 3D work against
  another complete build. FRESH is also verification. Neither a
  ratio of sites nor a ratio of wire sizes is a frame speedup.
* `revisionColour` charges all touched steps, one live run per
  touched site per frame, ranked traversal, visibility, retained
  polygons, fan intersections including retries, actual shading
  and views. The deferred-aperture shadow check does not drive
  the picture. `revisionOpening` is charged only on full runs.
* `revisionFull` reports decoded source and nested edge capacities,
  retained hits and both outputs (including linear audit values).
  The separate proof/single masks are diagnostic only.
  `revisionSealed` charges the sparse replacement, coordinate
  index and masks; delta storage moved into the replacement must
  not be charged again as a second retained receiver buffer.
  Excludes allocator overhead and geometry temporaries, which
  have separate peak counters. Old plus patch remains resident;
  wire bytes are not decoded memory.
* `revisionOpportunityOnly` runs **after** exact verification
  on changed sites only. It prices no work as saved. Among revised
  nonopaque poses distinguish reveals, exact repeated light inputs,
  and changed transmission (both previously and currently visible).
  A positive constant multiplies all 3D samples equally and cancels.
  Otherwise require identical ordered boundary bits. The latter
  change group also records old proof / late single / multiple
  ownership. A whole owner need not have constant light.
* A previously resolved **backdrop before overlay** could be reused
  on a current nonopaque run only under the measured sufficient
  condition: identical start and end in the *same exposure*, and
  every member previously visible with identical light inputs.
  The packed overlay itself can differ. Re-composite with the new
  record; do not merge equal nonconsecutive runs or subtract old
  floating-point sums. No light, polygon or backdrop reuse is
  implemented by this census.

## Coordinator staging

Japanese Classroom by NovaZeeke via Benedikt Bitterli, CC BY 3.0.
Keep the conversion and full licence notice with the fixture and
the AgX notice with colour assets. Stage as for [direct](DIRECT.md),
using `5ee3e016c` plus `8ddb411dd` beam reader and controls,
`5ad23b9c2` revision driver and verifier and the matched
`perf/c11/pq_incremental/n1/beam_patch.h` sender/receiver. Build
`revision.cpp` with the same strict C++20 flags. Use one private
invocation, COLD PATCH FRESH in that order with the converted
room stream on stdin. No film input. Keep full receipts through
the final PASS or failure.

## First measured edit

Assembled `a5f977790` with the receiver from `cc4c4e19d` and the
extra geometry-intersection counters, receipt
`fb5f9e368:docs/doperpowers/ledgers/2026-12-20-classroom-joint/revision.counts`.
COLD, PATCH, FRESH, controls and revision passed. All 259,200 source
records, 129,600 underlying hits and 32,400 endpoint outputs and
selected picks matched. Of 1,233 changed picks, **53 had no rounded
colour change**. Of 1,352 endpoints whose rounded colour changed,
172 had no pick change. Output colour alone is not a damage key.

The 48,730-byte patch covered 1,108 sites. Source comparison found
755 changed sites (658 both frames, 97 one), 10,452 different records,
including 709 owner-only changes and 12 transmission changes with
identical packed colour/point fields. Repair inherited 15,445 sites
untouched and processed 12,080 steps vs 259,200 fresh. Of those,
3,286 were visible vs 135,718 fresh. It paid 209,960 row gates vs
58,472,444, 3,707 base shades vs 173,332 and 587 base views vs
19,228. No opening rays were recomputed vs 129,600 fresh. Counts
exclude the separate 2D work and are not elapsed time.

The first method **retained 18,551,216 bytes** before patching,
including 13,107,968 decoded source bytes, 2,073,624 hit bytes and
3,369,624 paired output bytes. Sparse replacement added 1,902,584
bytes. The 64,800-byte diagnostic masks were not used for repair.
Do not count patch decode capacity again after moving its vectors.
This single-level result does not price carrying that state through
a second edit.

Of 3,286 visible repaired steps, 2,412 were reveals. An ideal
same-input per-step light cache could recover 686 steps versus
320 members of 40 unchanged-extent runs, only 366 more. Both
figures include unchanged endpoints. Another 188 steps changed
transmission while staying visible, 22 turning an old mixed
constant into a boundary. None of these prospective cache hits
were used here. This evidence favors measuring a compact donor
and a real second edit before paying for richer geometry or
lighting retention.
