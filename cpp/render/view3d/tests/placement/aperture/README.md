# Lens and shutter must see the same geometry

**A sharp film cannot tell you what is hidden.** Even separately
blurring each complete layer loses which lens rays see them together.
And using the same ordered sequence for aperture and time can turn
constant exposure into a large alternating error.

Private [CPU geometry diagnostic](main.cpp), 40b6ccb69,
[raw measurements](results.txt). Black opaque foreground, unit rear
on black, infinite vertical strips, fixed depths. No shading, additive
lens effects, view transform, renderer changes or native measurements.

## Coordinates and two independent losses of information

Horizontal coordinate increases right. Let u be the x coordinate of a
point on the uniform unit pupil disk, positive right. Its physical x
is R u in metres. For projection focal length f in pixels, focus
distance F and positive forward depth Z in metres, the feature shift
from pinhole is **f R (1/F − 1/Z) u** pixels. A lookup uses destination
minus that shift. This is the same convention as the separate reflection
control. Here f = 500 px, R = .004 m, F = 2 m unless stated. A strip at
1 m shifts by −u px and a strip at 2 m stays put. The probe tests those
signs, zero aperture and exact focus.

1. At the pinhole an opaque black strip [0,1] hides an identically
   aligned white strip at focus. Removing the white strip changes
   neither the pinhole image nor the front depth at any time. With
   aperture open the visible length in pixel 0 is |u|, whose mean
   is 4/(3π) = .42441318. With the white strip absent it is zero.
   Any result based only on the identical pinhole inputs loses at
   least .21220659 in one of the two shots.
2. Keep the black strip and place the rear at 4/3 m vs 4 m, retaining
   identical projected pinhole sizes. Rear shifts −.5u vs +.5u.
   By disk symmetry each layer's separately blurred image is identical
   across the two cases. The common-pupil answers are .21220659 and
   .37989946. A pair of filtered images without signed depth and
   joint ray information does not determine the result.

## Continuous control

[Joint integral](joint.h). Each of six endpoints (two pixel edges and
four strip edges) is affine in normalized exposure time t and u. At
fixed u, split [0,1] at edge contacts. Visible length is affine inside
each interval; integrate by its midpoint. As u changes, a contact time
moves affinely. Split the pupil where two such times exchange order
inside the shutter or meet either end of it. For edges of equal time
slope split at their pupil crossing instead.

Between consecutive pupil cuts the time integral is quadratic in u:
each interval has affine length and an affine midpoint value. Recover
the three coefficients using both endpoints and centre; integrate
against the first three moments of 2 sqrt(1−u²)/π. The structure is
analytic for these ramps, not a precision guarantee. Implementation
uses double contacts, long-double moments and discards half-widths
below 1e−12. Each of 36 control sites is checked independently by
directly clipping the two uncovered regions, sampling time and
u = sin θ with weight 2 cos² θ. 512²→1,024² changes by at most
2.48e−7; fine control differs by <7.67e−8. Controls are x=−1,0,1
on frames 0,1,17,51 for each path, not every site.

## Equal marginals are not equal sampling

[Tracks](track.h): nine columns, 96 frames each. Piecewise constant
velocity within a frame, continuous reversals at frame boundaries.
All spatial overlaps are exact x lengths, so a query here is an
aperture/time configuration, not one point ray. U8 uses full-frame
left times j/8 (integer grid at 30 fps). Compare the pinhole, analytic
disk at each time, eight disk x quantiles paired in increasing order,
the same eight permuted as 0,5,3,6,2,7,1,4, and all 64 Cartesian pairs.
The quantiles are stratum centres in disk marginal probability, not
uniform samples of the diameter. No sample history. `delta` is RMS
change of **signed error** across adjacent frames, not image difference.

- **Locked**: near strip translates −1→1 then back while the rear
  remains at focus. True pixel 0 is .5625 in both directions. Pairing
  in order nearly cancels lens shift with motion in one direction:
  .125 vs .72434416 on return. Permutation gives .60837006 vs
  .55947943. Cartesian gives .56222052 both ways. Exact disk at
  discrete times gives .56511992 both ways. The .59934 fluctuation
  therefore isn't the error of the chosen shutter times alone.
- **Crossing**: ordered→permuted at eight configurations reduces
  RMS .04187→.01689 and adjacent RMS .06437→.02329. Cartesian
  .01291 and .01698, already close to analytic aperture on U8.
- **Wide**: R = .016 m, −4u and +2u, rear only .375 px wide.
  Permutation improves RMS .02016→.01488 but worsens peak
  .05012→.05094. Cartesian peak .01013. No universal sequence claim.

The joint control itself is costly: for 864 wide sites, 90,720 pair
checks, 18,000 internal pupil cuts before deduplication, 14,456
nontrivial pupil intervals, 43,368 slices and 139,716 nonempty time
intervals, plus sorting and moment evaluation. `lensOnlyIntervals`
counts the corresponding time intervals for the repeated static
analytic-disk control, not a cost for the eight-point permutation.
This construction exploits one-dimensional edge motion and fixed
order, not an implementation for arbitrary 3D geometry.

Reproduce on the admitted CPU lane from the checkout root:
`bash cpp/render/view3d/tests/placement/aperture/run.sh build`, then
the same command with `check` and `suite` separately.
