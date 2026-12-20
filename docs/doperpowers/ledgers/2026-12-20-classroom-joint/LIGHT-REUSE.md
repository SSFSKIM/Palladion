# What a Screen edit can leave immutable

**Measure exact run-backdrop reuse before retaining every pose.**
For the private Illustration 200/201 over Classroom 59/60 pair the
extra run table would be 605,788 bytes vs 4,457,636 bytes for the
visible-pose table. The latter avoids more recomputation if a moving
edge changes run boundaries. No edit hit rate follows from the cold
counts. This is a design comparison, not a new experiment or a
change to the coordinator's full replay of changed sites.

Sources: `5ee3e016c` classroom-joint/directpath.h and classroom-ink/transfer.h;
`15fdb32cc:docs/doperpowers/ledgers/2026-12-20-classroom-joint/direct.counts`,
**first=200 direct** only. NovaZeeke's Japanese Classroom via
Benedikt Bitterli (CC BY 3.0); retain the conversion notice at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt` and AgX notice.

## Equality at a pose, not between poses

The donor and revision need the same backdrop geometry, materials,
lighting, exposure, camera at this **same** shutter position, pixel,
visibility and tie rules, shade path, arithmetic and precision.
Hold the full rendering settings fixed, including sky and film when
retaining post-view data. No extrapolation from an adjacent pose.
Tests of reuse must read the donor and the current sparse inputs,
not the independently built fresh result.

A nonopaque donor with a valid response can furnish its pre-film
scene contribution on a nonopaque revised step if either:

* both transmissions are positive Constant, or both are Boundary
  with exactly the same ordered decoded vertices and jump bits;
  equal Y5 alone cannot establish this, and mathematically equal
  but reordered sums need not be bitwise equal;
* **only on Guarded**, the same exact geometry had a strict
  single-owner proof. This path deliberately shades the same whole
  aperture even if a boundary moves or becomes constant. The proof
  must be invariant under the different repair batch. A count of
  one surviving owner is not a substitute. **All** can move the
  centroid with the edge even on one face.

Opaque to visible is a miss: no donor light was paid for. Visible to
opaque needs no new light. A visible Zero is a conflict, not a
constant response. Recompute labels independently; opening 3D hits
and depths can be retained for an unchanged opening query, but the
combined owner uses the revised Screen. Do not let ownership changes
silently invalidate or change a colour-run boundary.

## Two bounded cuts

Keep old packed state and ordered edge identity for comparison in
both cases. Resolve equality uses all consecutive overlay fields,
including four sample alphas. The original state order also gives
the local ranks of visible steps or runs. Prices below are **in
addition** to existing site addressing, donor overlay, final outputs
and picks. They include one uint32 prefix offset per pixel-frame and
one sentinel, i.e. (32,400+1) × 4 = 129,604 bytes. No compression
or allocator cost is assumed. Binary64 scalar arrays avoid padding.

1. **Run backdrop.** Capture display-linear RGB B at the end of
   `ink::Runs::close` just before the encoded over operation. There
   were 45,453 maximal runs, 25,612 opaque. The 19,841 visible
   backdrops take 476,184 bytes plus offsets. Reuse B when the
   revised run occupies exactly the same interval and every
   member passes the pose test. The overlay itself may change;
   redo over, decode and final ordered accumulation. Recompute
   every member of a changed extent. Do not combine old run means,
   even with correct weights: the view is nonlinear.
2. **Per-pose light.** Save the exact input RGB S and scene weight W
   consumed by `Runs::add` before any run accumulation. The constant
   sky contribution is implicit. There were 135,251 visible of
   259,200 steps, costing 4,328,032 bytes plus offsets, vs
   8,294,400 bytes dense. On an affected pixel-frame replay all
   eight additions in the original order, reusing or freshly shading
   each member. This also handles boundary splits and merges.
   Subtracting deltas from previous sums can break exactness.

If a concurrent second colour is also required, share W but add
one RGB per row: totals with offsets become 1,081,972 and
7,703,660 bytes respectively. A Guarded proof bit per visible step
adds 16,907 bytes (or 32,400 bytes dense) if not already retained.
Of 111,819 strict proofs in the illustration pair, 2,940 were on
visible Boundary steps; 325 unresolved singles did not qualify.
The proof counts are not automatically savings.

The geometry peer's `6925db400:docs/doperpowers/ledgers/2026-12-20-classroom-joint/SELECT.md`
prices the second option's companion data: 1,036,800 bytes for
the owner directory (including the proof, no extra bit), at most
192,808 for unresolved boundary records, and 2,073,600 for four
opening queries per pixel-frame. With the pose-light table this is
at most **7,760,844 bytes** before keys, Screen, final results and
scratch. A run-only table does *not* buy the same geometry reuse:
if a run splits we may need unchanged members' individual light,
requiring ordered whole geometry or a refill.

A fair revision receipt would split unchanged endpoints, label-only
changes, visible pose hits by reason, same-extent run hits, shifted
boundaries, reveals and newly opaque steps. Charge cold writes and
resident bytes, addressing, proof and identity reads, retained data
reads, actual visibility misses, shading, views and ordered resolve.
Freeze all revised colours and picks before fresh comparison. The
cheaper alternative, if intermediate reuse is negligible, is to
retain only final untouched endpoints and replay changed ones.
