# Replace signed cancellation by a positive strip sweep?

[Private arithmetic discriminator](sector.cpp), `60147af0f` over the
`cbb57ca9b` Boundary staging. NovaZeeke's Japanese Classroom via
Benedikt Bitterli (CC BY 3.0), keep
`01fd2283d:perf/c11/library/classroom/LICENSE.txt` and AgX notice.
Same compile flags as boundary.cpp; run with one film file and
room.txt on stdin. The optional argument `--caps` instead runs
only the analytical controls.

## Why test it

In `cbb57ca9b:docs/doperpowers/ledgers/2026-12-20-classroom-joint/boundary.counts`,
the guarded signed integral used wide retries on 147 of 527
pieces. Of 2,624 edge/piece attempts, 582 were retries. It
reported nine negative mass residues and two first-moment repairs;
the largest combined correction was only 2.09e−34 relative.
That is good numerical agreement, not evidence the path is
suitable for hardware. The smallest positive output was about
1e−40, a scale where one should also look for spurious owners,
not just missing ones.

## Geometry

Use the same signed triangle inputs, with one anchor at (0,0).
Partition directions in the pixel's first quadrant by the rays to
all endpoints. Each active fan extends from the anchor to its edge
throughout an open wedge. A valid noncrossing jump set has fixed
radial order inside that wedge. Start outside at transmission zero;
moving inward, accumulate each jump, combining coincident walls
before emitting a positive strip. A strip is bounded by two rays
and two straight chords (or one chord and the origin). Clip this
small polygon against each visible piece. A radial wall itself is
not needed: the two neighbouring wedges start independently. This
would *not* justify ignoring radial walls in an ordinary horizontal
scan.

The candidate avoids subtracting large signed first moments by
forming the local strip before computing area. This is a different
trade: direction sorting, scanning each edge in every wedge, sorting
active chords, and possible amplification in strip count. Scratch
counts peak dynamic vector capacities per attempted solve, excluding
face maps and caller-owned input/output. This is an arithmetic and
work census, not a hardware cost prediction.

The signed comparator uses the same code for clipping emitted
polygons against each owner. It does not reproduce `integral.h`'s
reverse clipping order, wide retries or repairs. Both arms use an
explicit FMA-compensated determinant and local triangle differences.
Float inputs are rounded **before** all predicates; the float path
does not secretly use double to order directions. Narrowing inputs
can destroy a real wedge. A jump list with unresolved crossings,
or one that does not close to nonnegative transmission, cannot be
relied on by this sweep. A negative level or reversed chord order
is recorded, not evidence of a permissible approximation.

## Evidence boundaries

* The corner cap has legs h = 2⁻ᵏ, area h²/2 and centroid
  (1−h/3,1−h/3). Two artificial owners split off at x=.31 and
  .71 must receive **zero**; only the sky strip at right can see it.
  `sectorCap result=` tuples in order fan32, sectors32, fan64,
  sectors64 report Z/true Z, false-positive mass/true Z, and sky
  centroid peak error (−1 if absent). The sector64 arm must pass
  the 2⁻⁴⁷ area control. Even without arithmetic error, binary32
  cannot represent 1−2⁻²⁵ as distinct from 1 under ties-to-even.
* The replay harness deliberately keeps the *old* sender and
  selection to match 984+80 previously solved steps, not the new
  direct handoff. It regenerates their decoded edges and 3D pieces.
  The four estimators see only those two inputs. Compare to full
  projected-field moments afterwards. No lighting or image error is
  inferred from a raw moment residual; a missing or extra owner
  is relative to that separately clipped reference.
* `invalid` counts site-steps with nonpositive/nonfinite total,
  nonpositive reported owner mass or impossible centroid.
  `suspect` is an overlapping diagnostic (collapsed inputs, reversed
  order or negative levels); it does not censor the scores.
  Extra and missing counts are per owner, even on invalid sites.
  `relativeZ` includes finite bad totals. Only usable estimates
  enter `validL1` and `validOver1e-8`: per-face normalized mass
  and first moments, not owner centroid error. No automatic
  fallback. A PASS confirms controls and cohort, **not** that
  every arithmetic choice worked.

## One correction: reject ambiguous owner masks before clipping

The original `ab358b0e1` run (`c6546681d:docs/doperpowers/ledgers/2026-12-20-classroom-joint/sector.counts`)
had 14 invalid fan32, 10 fan64, three sectors32 and one sectors64
step across both replays. The **valid** sectors32 maximum normalized
mass L1 was 1.00000001 at (1745,557): it passed positivity and
centroid checks. Those checks never required conservation against
the input strips. The signed f32 path also generated a spurious
mass near the size of the entire transmitted pixel.

If a positive 3D polygon rounds to a point, each of its clipping
inequalities becomes 0 ≥ 0. It admits another copy of *everything*,
not a tiny fraction. The synthetic control puts a 2⁻⁶⁰ owner near
(.5,.5) under fully opaque ink, with transmission only at x ≥ .75.
All four of that owner's vertices round together at binary32.

Amendment `d65371cc9` keeps the four comparators and adds one
adaptive sector estimate. Preflight each consecutive turn of each
binary32 mask: a determinant not greater than four float epsilons
times the L1 lengths of the two local vectors sends the whole step
straight to binary64. This scale accounts for uncertainty in
unit-square coordinates. It does not delete a small owner or prove
all later intersections well conditioned.

For this positive-strip arm only, do not accumulate impossible
negative fan triangles from clipping convex polygons. Record every
such triangle and its total magnitude relative to the uncut strip
mass. Independently sum the areas of all emitted strips. Retry the
original inputs in binary64 if physically invalid or suspect,
including when relative mass imbalance plus omitted magnitude
exceeds 8e−6. This is a routing heuristic, not a quality tolerance.
An unresolved binary64 fault remains visible. `sectorGuard` counts
turn tests, early promotions and late retries. Charge **both**
`attempt32` and `attempt64` work rows; the latter includes the
early promotions and the reruns. Binary64 requires retention of
the original inputs. This is not an all-float device path.

The witness address selects extra **reporting only**. `sectorMask`
gives per-piece areas and coordinates but per-face normalized
transmission (repeated for disconnected pieces of that face).
`sectorDisplay` compares base RGB for both eight-step exposures:
original and adaptive sectors on hard steps, unchanged area or
one-line centroid on the others, versus the high projected field.
The same packed records determine maximal runs in all three.
