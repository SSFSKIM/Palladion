# Moving cuts, not extra scene samples

**Try integrating the signed sweep of each already discovered edge.**
At f52 1920 (694,996) the top was visible only near the opening.
Exact area **at** eight poses made the image worse there: it removed
spatial error that had accidentally compensated temporal error.
[Prior comparison](../2026-12-20-boundary-light/README.md);
see also `bd631bd94:cpp/render/view3d/tests/placement/silhouette/axis-result.md`
and `001a9e44b:docs/doperpowers/ledgers/2026-12-20-boundary-light/RESULT.md`.
Compare against the old `one` arm (loss 4.08901 codes versus fixed),
not the `fill` arm (4.03415). They use different light data. The
[motion bound](loss.md) predicts less than .00069 top-fraction
error at this site without assuming an RGB win.

[Standalone source](study.cpp) at 425cd1295, directly descended
from the original 448966de6. No change to earlier sources, opening
pick, preset, shading function, device or reference nodes. Only the
exposure fractions change. Use the original 320 and 1920 f50–52
guarded boundary sets; no event outside the discovered set earns
credit. The coordinator ran this exact pin; [controls passed](RESULT.md).

## What the geometry estimates

Let A(u) be the fraction of a pixel on the inside of a moving
oriented region. For a gap of width h, let t in [0,1] be **local**
time. Integration by parts gives the interval exposure

    h (A(0)+A(1))/2 + h ∫ (.5−t) dA(t).

R15 is exactly the seven endpoint trapezoids (h=2/15), then
a held tail of width 1/15 starting at u=14/15. For the tail add
h ∫ (1−t) dA(t) to the hold instead. This means a signed correction
to existing areas is sufficient. Interpolating only the two endpoint
areas is the very baseline being challenged.

[Flux implementation](flux.h). If directed edge a→b moves to c→d,
sweep two triangles (a,c,d), (a,d,b), with time values (0,1,1)
and (0,1,0). Their signed projected area is positive where the
region grows: e.g. a right wall directed downscreen moving right.
Clip each triangle to pixel rows then columns, interpolating time
along the cuts. A clipped fan triangle contributes its signed area
times the offset minus mean vertex time (multiply the area by the
whole difference). The area derivative is the signed flux through
the boundary: integrating the time-weighted crossing of each point
of the square and interchanging integrals gives this rule. No
sort by event time is needed; opposite crossings cancel with their
own weights. The rule is exact for the piecewise planar sweep in
(x,y,t), not necessarily for the underlying curved motion.

Only two independent masses are needed, top and floor. Orient each
edge canonically and combine incident face coefficients before
triangulation. The top crease remains even where both sides belong
to the same opaque draw. The side/end seam cancels because both have
the same shade. The floor gets the opposite of total bar flux.
Nine unique edges per interval, eight contributing. Last gap:
extend the last measured projected displacement by half, forming
a chord endpoint, **not** a new scene or light evaluation.

- `single`: one diagonal per edge per interval, including the tail.
- `held`: spatial refinement below on seven gaps, but keep the
  original last hold. Read from the same refined pass.
- `sweep`: spatial refinement plus tail extrapolation. If endpoint
  displacement difference has norm B, split the edge into
  max(1,ceil(64 B)) equal pieces. For bilinear interpolation the
  only nonplanar term is the mixed parameter product. Its deviation
  from the chosen diagonal's linear interpolant is ≤1/4 on the
  unit parameter square. The edge error is thus ≤1/256 pixel
  relative to the bilinear chord, regardless of length. This does
  not bound camera acceleration or changes in visibility.

[Controls](controls.h) include a crossing whose endpoint trapezoid
is five times the true area, orientation reversal and a tilted edge
whose single diagonal introduces .05 error despite linear area.
A real identifiability limit: a cut at x=.25 throughout and a cut
that leaves for x=.75 and returns in the first gap give identical
R15 positions, yet a triangular excursion adds 1/30 exposure.
Reject reliance on endpoint motion alone without a trajectory
bound. A fold, new occluder or nonpersistent material requires
independent evidence before treating the flux as **visible** mass.

## Comparison and failure policy

[Driver](study.cpp) and [scoring](measure.h) reuse the original
guard, geometry, active-site and adjacent-union definitions, virtual
centre shade of each represented lit material at j=4, common dark
term and AgX. Even an altered onset does not authorize a new light:
if an absent top or floor would gain mass, fold ≤1/1024 total into
dark, else revert to `one`. This is a deliberately limited sliver
approximation, **not** a bound on radiance. Reject masses outside
the simplex beyond 1e−9 and revert; numerical ties in the original
geometry still throw. Report both kinds of reversion and slivers.
No new corrected sites appear in the adjacent-only control.

The only dense query is the original M192 clipped spatial reference;
no extra density. Record top and floor RMS, RGB RMS and peak,
nearest-byte errors above one, signed-error jumps, worst increase
in peak RGB error relative to `one`, and individual signed errors
at the two prior losses and two other controls. Require original
fixed and one pooled errors, cohort counts, one jump RMS and the
old cancellation to reproduce. A control pass alone does not imply
quality. Look for reducing the actual f52 loss without introducing
larger peaks or adjacent error elsewhere. Keep the coarse and held
controls to separate geometric twist from tail behaviour.

Charge original discovery and guard, the diagnostic reprojection
of 64 vertices per frame (shareable), edge matching, triangle row
clips and cell integrations **even outside the eligible set**,
candidate lookups, two signed accumulators per active pixel for a
single correction, normalization and failure checks. The diagnostic
keeps both orders and tail terms for comparison. `used` counts
nonzero signed cell updates that survive active-set lookup. The
old fixed-ray audit, adjacent-only extension and M192 are billed
separately. No device-time inference from counts.

## Reproduction

From the pinned checkout root on a separately authorized CPU turn,
fresh private scratch. The extra include is the unchanged original
driver up to its main, including the light and geometry headers.

```sh
set -eu
b=docs/doperpowers/ledgers/2026-12-20-boundary-light
e=docs/doperpowers/ledgers/2026-12-20-edge-time
w=perf/tools/w3d/src/w3d.cpp
test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed -n '1,380p' "$b/study.cpp" > "$TMPDIR/axis_base.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$b" -I"$TMPDIR" "$e/study.cpp" -o "$TMPDIR/timeStudy"
"$TMPDIR/timeStudy"
```
