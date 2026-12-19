# W-3d: how much geometry needs a route back behind the pinhole?

**Keep pre-depth geometry reachable. Route missing layers with projected
bounds; don't attach a fixed extra stack to every sample.** At frame 17 a
400-pixel band covers the class of sphere reveals witnessed in the archive.
Widening to all opaque occluders, facing changes and offscreen arrivals
gives a conservative ≤4,027 of 57,600 pixel squares on this shot. The
latter assumes access to **all continuously visible pinhole material at the
same time** outside the mask. Four stored samples demonstrably don't
provide that. Neither count bounds all work required for lens rendering.

Source and arithmetic only. [Existing mesh witnesses](results.txt) at
8ba4bf594, [proof and ray search](witness.h) at 126df7846, same
[geometry](../../shutter/gloss/world.h) and camera. No new mesh run.
Compare `60a36a37b:perf/tools/w3d/src/w3d.cpp:91–99,241–294,357–403`
and `perf/tools/w3d/include/palladion/perf/w3d.h`. All 13 mesh draws,
no cards, ideal pinhole and thin lens, same rigid transforms and continuous
half-frame at 60 fps. This is not a change to the stock camera.

## Information before cost

At f17, 27,236 translucent faces were certified hidden by the sphere's
inner ball **throughout** the pinhole shutter. Raising pupil radius R
from zero to .025 m keeps 26,251 certified and reopens 985. Of those,
703 have a verified interior material point exposed through the pupil.
These are faces, **not** 703 distinct pixels, four-sample hits, or
measurements of energy. No central ray can supply those hidden points.
A change confined to such hidden geometry can change a lens ray without
changing any visible pinhole ray in this direct-visibility model.

At `60a36a37b:shaders/view3d/resolve_store.slang:4–41` even the
16-word spill contains four *finished* sample values, not four layers.
The output depth is opaque sample zero. Neither widening that spill to
every pixel nor reading all visible pinhole fragments recovers the
missing face. Conversely, the archive does not establish a minimum
number of hidden layers for a lens. The [separate motion study](../layer_motion/results.txt)
needed up to three behind the first opaque even with oracle correspondence
at sampled sites, **from an opening pose to later pinhole poses**. That
is a different query, not a safe lens budget.

Take the target distance F=√(7.5²+2²)=7.762087 m and f=247.272976 px
at 320×180. At f17 the moving sphere centre has axial depth 5.284 m.
The defocus radius fR |1/F−1/Z| there is .374 px, or 2.24 px at
1920×1080. This makes .025 m a useful small-footprint control, not
a chosen look. Also retain .1 m as stress and the pinhole as control.
Only the first two have archived pupil searches. The fixed target
distance is a diagnostic setting, not an authored lens.

## A swept band for the inner-ball certificate

Use camera coordinates with transverse vector C=(X,Y), positive depth Z
and screen y down. Put D=√(7.5²+2²), d=πt/2−35° for time t in seconds,
H=2.6 cos d, V=−.3+.3 sin(2πt). The rotating camera gives

    X=2.6 sin d,  Y=(2H−7.5V)/D,  Z=D−(7.5H+2V)/D.
    screen centre = (160,90) + f C/Z.

Use the shutter midpoint (frame+.25)/60. Over ±1/240 s the displacement
of (C,Z) is bounded by e=.0188 m: speed ≤hypot(1.3π,.6π). Let
z=Z−e, ρ=(|C|+e)/z. The centre projection moves by at most

    m = .01 + f e sqrt(1+(|C|/Z)²) / z

pixels, including rounding the midpoint centre to .01 px. This follows
by subtracting the two projected ratios and applying Cauchy–Schwarz.
Use 247.274 for upper and 247.272 for lower focal bounds here.

Use inner radius i=.299678, outer o=.300001 m, rounded conservatively
from the [archived mesh](README.md). For targets behind the sphere
with depth ≤L, the pinhole-to-pupil displacement is at most

    B = f R max(|1/F−1/(z−o)|, |1/F−1/L|).

A pinhole segment meeting the outer ball lies within image radius

    U = f o (oρ + sqrt(z²(1+ρ²)−o²)) / (z²−o²).

Indeed for slope difference h from the centre ray, the transverse
separation at the centre plane is ≥zh and ≤o sqrt(1+(ρ+h)²)
by projecting an offset of length ≤o along that ray. Solve the
quadratic. The destination is therefore within U+m+B of the rounded
centre.

For the **inner** exclusion suppose the destination is closer than
f i/(Z+e)−m−B. Both the pinhole ray to the material and the pupil
ray hit the interior ball on the plane of the centre, if continued:
the pinhole image shifts by at most B and at the centre plane the
pupil shift uses the centre depth, also covered by B. If the target
is beyond that plane the lens ray is blocked. If it is nearer, its
pinhole segment already entered the certified open ball by hypothesis
(use the archive's .2996789029 m ball here; the rounded-down i is
only for the centre-plane test). Convexity between that interior point
and the centre-plane point puts the target itself inside, again
impossible for a reveal. **Do not subtract the
inner disk** for arbitrary shell-only intersections. This distinction
avoids assuming that every target has greater depth than the centre.

For the archived translucent targets L=12.1 m suffices: relative
to the camera target even the wave box has radius ≤√(3²+3²+.35²)
and the other transformed draw bounds are smaller. D plus that radius
is <12.02. At radius .025 m, round the inner mask radius down and the
outer up to .01 pixel, then scale both and the centre by six for 1080.
Counts below are for the conservative mask, not measured occupancy.

| frame | rounded centre | midpoint Z | radii | tested reveals | 320 px / 8×8 tiles | 1920 px / 8×8 tiles |
|---|---|---:|---|---:|---:|---:|
| 17 | 140.70,121.33 | 5.283805 | 12.62–15.76 | 703 | 400 / 21 | 10,766 / 245 |
| 31 | 184.54,135.10 | 5.391029 | 12.38–15.62 | 52 | 403 / 16 | 10,937 / 251 |
| 51 | 231.17,131.77 | 6.030112 | 11.13–14.37 | 0 | 363 / 16 | 9,969 / 222 |
| 83 | 242.60,93.27 | 7.783704 | 8.57–11.15 | 0 | 238 / 12 | 6,241 / 146 |

The two .025 m example destinations logged at f17 and f31 are 13.743
and 13.720 px from the respective centres, inside both bands. The
archive did not retain all coordinates. Zero at f51 is a search result,
not proof of absence; f83 had no pinhole-certified faces. At f17
R=.1 widens to 11.27–17.10 and 638 pixels (3,561 witnessed faces).
Changing focus to 5.2838 m at R=.025 zeroes centre blur approximately
but gives **434** mask pixels: the rear depths can still be defocused.

Counting rule: for each pixel or tile row take the nearest and farthest
vertical distances to the centre. Intersect the row with the outer
circle using the nearest distance; subtract only cells lying **strictly
inside** the inner circle using the farthest. Keep tangencies. Outer
and inner x limits need at most two square roots per row. Cross-checked
by integer squared distances in hundredths of a pixel. At f17 the
320 mask has 57 spans over 33 rows, at most 66 row roots; 1080 has
340 spans over 190 rows. Two 16-bit x endpoints per span need 228
or 1,360 bytes before row indexing, or regenerate them. Whole 8×8
tiles cover 1,344 and 15,680 pixel sites respectively. In contrast
the archived face classifier tested 982,336 faces/frame and the f17
two-radius search made 83,837,265 opaque triangle tests. That search
verified existence; a mask does **not** provide the intersections.

## Wider scope: all opaque blockers in this mesh shot

Use the full outer disk, not the ring, and L=16.4 m including the floor
(D + √(6²+6²+1.2²) <16.34). At f17 the outer radius is still 15.76.
A material point newly visible from the pupil was either unavailable
on the central segment to **that point**, outside the original viewport,
or on a newly facing one-sided primitive. For the first and third
possibilities include the projected supports of the opaque meshes:

- Sphere: a point hidden by it, or on it, is in its projected outer
  disk expanded by B as above. No solid discovery needed for this
  coarser outer test.
- Axis boxes: use line segments from (0,0,.02) to (3,0,.02) and
  (0,3,.02), and (0,0,0) to (0,0,3). The swept camera-space
  radii around the midpoint segments are ≤.0481 m horizontally
  (√2 × .02 plus 3π/480 for camera orbit) and .029 m vertically.
  For each segment let z₀ be the smaller endpoint depth and ρ₀ the
  larger transverse slope norm. Projection of the centreline is a
  segment. Expand by .01 + f b sqrt(1+ρ₀²)/(z₀−b) for radius b,
  plus B with z−o replaced by z₀−b. Use the same .01 rounding.
  This includes both reveals from behind and newly facing axis faces.
- Floor: eyes stay above and targets above it cannot be hidden by it.
  Any nonfloor point below z_world=0 stays above −.56 m and within
  4.3 m horizontally of the origin by the mesh bounds. At a pupil
  eye height ≥3.175 m and horizontal radius ≤7.525 m the intersection
  with the floor has radius ≤4.3+(7.525−4.3)×.56/(3.175+.56) < 6.
  Thus it remains blocked everywhere. The floor itself is always
  front-facing. This argument is specific to the unbroken floor.
  Exclude exact coincident-surface and raster tie questions.
- Translucent mesh faces are two-sided in the archive. Their ordering,
  shading and actual material correspondence are **not** recovered by
  this argument. Central and pupil views use the same axial clip range.

For f17 the midpoint axis segments in pixels and swept radii, including
the .025 pupil, are (160,124.95)→(62.63,146.34) with 2.41,
(160,124.95)→(225.24,171.12) with 2.79, and
(160,125.52)→(160,31.07) with 1.45. A touched pixel square lies in
the capsule dilated by √2 pixels. For segment length l and enlarged
radius w its area 2lw+πw² therefore bounds the count. Sum before
overlap or viewport clipping: ≤809+728+567+927 = **3,031** including
the disk. At 1080 scale geometry first, then add √2: ≤78,952.

Offscreen: nonfloor depth ≥D−4.3, giving ≤.990 px defocus for .025.
For any destination inside the viewport on the floor, downward
displacement per axial metre ≤2/D + (7.5/D)(tan 20° + .025/F) <.614,
so depth ≥3.175/.614 >5.17, also within that blur bound. A one-pixel
frame border (996 pixels), or six pixels at 1080 (35,856), suffices.
Thus ≤4,027 and ≤114,808 pixel squares respectively, before tile
rounding. In particular these are **upper bounds for one shot frame**,
not masks measured on all rays. There is no aperture change at R=0;
skip this routing then rather than charging these loose bounds.

## What the mask buys, and what it does not

With a pre-existing exact, layered, time-matched pinhole surface
representation the outer guard routes returns to previously hidden
geometry. Four finished records fail even away from those returns:
the [spatial census](../visibility/README.md) already has 1,134
positive draw/pixel groups with zero surviving lane on a single
pinhole pose. A stack of arbitrary depth at the same four points
does not cover unsampled rays. Nor can a mask computed from their
agreement tell whether something was hidden.

Minimum useful handoff: analytic or bounded pose and camera transforms,
actual lens and focus interval, conservative **pre-occlusion** mesh bins
or an equivalent resident geometry index (including offscreen reach),
stable triangle, interpolation and material access, and a way to query
all contributors through the first opaque on each repaired ray. Include
all potential competitors, not just the face proving the reveal. An
index supporting those queries can replace dense hidden stacks. The
narrower ring additionally needs the solid certificate and proof that
the relevant central segments enter its inner ball. Without that
provenance use the outer guard. Even within the guard 4,027 pixels ×
32 candidate rays would mean up to 128,864 ray queries before triangle
fan, order or lighting costs; that count is illustrative, not a quality
target. No claim that those rays suffice or that a second traversal
beats fresh rendering. Outside the guard a consumer still needs the
correct spatial footprint, ray correspondence, depth ordering and
view-dependent shading. Reusing the four colours there is not proved.
