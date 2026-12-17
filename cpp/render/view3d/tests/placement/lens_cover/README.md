# A whole pinhole shutter still misses geometry

**Do not use pinhole-only occlusion to discard geometry for a lens
exposure.** At frame 17 of W3d, 703 triangles hidden behind the opaque
sphere throughout the pinhole exposure each have at least one interior
point visible through a 25 mm radius pupil. This is a geometric witness
count, not a pixel count or a statement about the size of a colour error.

Private standalone CPU probe [126df7846](main.cpp), [results](results.txt).
Frozen W3d generator 55da1ea0c2c92259df459bdbf7563c612a9e3ca3 and the
[existing mesh and camera model](../../shutter/gloss/world.h). Float
mesh positions with double analytic rigid motions, mesh draws only;
no hardware raster, shading, tone, package or picking inference.

## All-times test

Use the [previous solid discovery](../cover_discovery/solid.h) without
changing the opaque geometry. The translating sphere has a guaranteed
inner radius of .29967890 m in the model, and a sphere of radius
.30000002 m encloses all vertices. Behind it, test every translucent
triangle separately, not just the earlier hierarchy's group ranges.

For eye E, blocker centre C and one vertex X, take the vector

    D(t) = C(t) − ((1−q) E(t) + q X(t)).

Use the same q in [0,1] for the entire face, the closest fraction on
the midpoint eye-to-centroid segment. This choice affects usefulness,
not safety. The maximum norm of D for all vertices at the two endpoints,
plus A h²/8, bounds every barycentric point across the entire h = 1/120 s
exposure. This follows by linear interpolation in time with bounded
second derivative, then convexity in space. The acceleration bound A
sums the sphere centre acceleration, (1−q) times camera acceleration
and q times the draw's angular speed squared times its maximum local
vertex radius. [Motion limits](../cones/cones.h) are specific to the
frozen draws. The sphere stays between near and far planes by a
separate motion bound.

Now translate the eye anywhere on the disk. D changes by at most
**(1−q) R**. Hide the triangle only if the bound including that term
is strictly inside the inner radius (with 1e−8 slack). This needs
no focus distance: the lens changes which screen point corresponds
to the material, but this test covers all pupil-to-material segments.
[Hand control](main.cpp): a segment missing the centre by .295 m
intersects a .3 m radius ball, whereas an off-axis eye .02 m away
misses it by .30499939 m centre distance. The unmodified pinhole
criterion falsely discarded this point.

## Searching for actual counterexamples

[Witness search](witness.h) uses the same [lens sign](../aperture/README.md)
with 320×180 projection f = 247.27298 px and F = distance to the camera
target = 7.762087 m. Pupil coordinates in the log are camera right and
**up**, so the latter is negated for screen y. R = .025 m and .1 m
are test radii, not settings read from a package.

For a pinhole-rejected face, try barycentric weights (.96,.02,.02)
and cyclic permutations at start, closing and midpoint. Aim a point at
95% of the pupil radius away from the sphere's projected direction.
Require the segment to clear the **outer** ball by more than 1e−6 m,
project inside the viewport and hit the actual target triangle. Verify
with direct ray/triangle intersections that no front opaque surface
blocks it, and one does on the pinhole segment at the same time.
Transparent intermediates may attenuate it; no claim of a frontmost
hit. Search also covers the newly certified faces as a negative check.
One successful witness per triangle suffices. No hit in the search
does not prove invisibility. Closing samples belong to the continuous
bound, not necessarily a discrete shutter schedule.

- f17: 27,236 pinhole-certified faces. R=.025 retains 26,251 safe
  exclusions, returning 985 faces to consideration; 703 have verified
  reveals. Example at opening: draw 6, triangle 422589 in the private
  BVH order, pupil (.321902,.893800), pixel (144.6645,108.1711),
  outer clearance .002725 m. At R=.1, 23,188 still safe and 3,561
  reveals.
- f31: 3,016 pinhole exclusions, 2,910 safe at .025, 52 reveals.
  f51: 2,364 pinhole, 2,348 safe at .025, none witnessed there but
  23 at .1. f83: zero pinhole exclusions, nothing to salvage.

This is not a performance proposal. For each of four frames 982,336
face tests use three pose descriptions, six endpoint vertex transforms
and a midpoint centroid transform per face. The extra aperture bound is
a scalar multiply and add per candidate per radius. The independent
search at f17 alone charged 461,450 aimed trials and 83,837,265 opaque
triangle tests for the two radii. No fraction of affected imagery can
be inferred from those targeted rays. Building a separate geometry
index for this remains unattractive on this scene.

Reproduce on the admitted Linux CPU lane from the checkout root with
`bash cpp/render/view3d/tests/placement/lens_cover/run.sh build`,
then the same command with `check` and `suite` separately.
