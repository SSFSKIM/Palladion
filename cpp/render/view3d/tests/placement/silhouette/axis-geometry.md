# Sparse geometry for the shared RGB comparator

[Header](axis_geometry.h) at `4716ac3bf9ef5fce6910c61ff3fb12f328377203`.
Use that file verbatim with the light-transport TU; it has no generated
include or renderer dependency. Source-only at preparation. This is a
geometry candidate, **not** an eligibility decision. In particular an
isolated draw can be perfectly integrated and still be the wrong draw.

## Costed support

For width 320 or 1920, frames 50–52, `axis::Frame(frame,width)` maps
integer (x,y) to eight sets of areas at u=2j/15, with the original
opening. The camera over this range is above the box, at negative
world X and beyond its positive Y end. Convexity gives three visible
faces with pairwise disjoint interiors: +Z top, −X side, +Y end.
Project the actual narrowed box corners and split **all three** quad
boundaries, not the six triangle boundaries and not just the outer
perimeter. There are 64 vertex projections and 96 directed segments
per frame. Shared creases are charged twice. The two equal-normal
triangles within each quad need no split between them.

- `pieces`: every grid-split directed segment, including repetitions.
  `sites`: distinct touched pixel-poses. Each cut face uses the
  [oriented sum and wall minimum](boundary.md) for the area inside
  that pixel. An untouched face at such a site must have area zero:
  if it filled the pixel, an edge of a different visible face could
  not cross the interior.
- `cells.size()`: union of touched pixels over the eight poses.
  Any two positive regions in a pixel at one of these poses require
  an edge crossing its interior, hence that pixel is present.
  A face wholly inside the pixel contributes its edges too.
  `uncut` = 8 × union − sites. These pixel-poses require three
  quad containments at one point, not three clips: with no boundary
  in the open square the classification is constant.
- The fourth fraction is the complement (unbounded plane).
  These are analytic polygon areas evaluated in double, **not**
  outward bounds. Numerical area failures set `valid=false`; projection
  degeneracies, grid ties and use outside scope throw instead of
  silently dropping sites. Positive measured slivers must not be
  inferred from roundoff. Occlusion, finite floor extent, unseen
  shades, lighting and independent reference are separate checks.
  Uncut sites outside the union remain on the original lane path.
  No support guarantee for between-pose events or other draws.

For an upper bound independent of a run, put s=width/320. In preview
pixels the root corners lie in (159,161)×(124,126), the end corners
in (102,115)×(173,178). Substitute .915≤sin θ≤.940 and
−.404≤cos θ≤−.342 in the [projection](axis_geometry.h) with
θ∈[110°,113.75°]; for vertical bounds the ratio increases with
vertical distance and decreases with horizontal radial distance.
For a convex face the total absolute x and y changes around it sum
to twice its width plus twice its height. Each edge gives at most
3+|dx|+|dy| pieces. Thus across the eight poses there are at most

    8[36 + 2s(113+113+18)] = 4,192 or 23,712 pieces.

A tighter bound on the **union**, not the stream, follows from the
projected centreline at z=.02 at the middle of each shutter. Its
length is <80s pixels by the same rectangles. In midpoint camera
coordinates every box point is within .045 m of the corresponding
centreline point: horizontal distance ≤.02+3π/480, vertical ≤.020001.
Axial centreline depth >5.3 m by projection, transverse slope norm
<.43. Subtract projected ratios to bound screen displacement by
247.274s × .045 × hypot(1,.43)/(5.3−.045) < 2.31s. Every square
touched lies wholly in the line capsule with radius r=2.31s+√2.
Area 160sr+πr² bounds the union by **640 or 15,397 pixels**,
before eligibility. These are conservative work limits, not device
time, measured coverage or a bound on lighting work per pixel.

## A real refusal, not just a synthetic tie

At f51, 320, the opening near-root top edge runs approximately
(159.42968,124.29382)→(160.57132,124.47011), cutting (160,124).
Lane 2 at (160.125,124.625) intersects the top plane inside draw 3
at X=−.01117382, Y=.01727478. But going back towards the eye from
there, the ray already crosses the upright draw 4. Write E for
the world eye, e=float(.02), H=float(.04). At world Y=e,

    t=(e−Y)/(E.y−Y),
    x=X+t(E.x−X)=−.01224560,   z=H+t(3.2−H)=.04123716.

This lies strictly within its +Y face, closer than the green top,
not on a shared depth. Coordinates follow from the [plane equations](axis-square.md)
using this screen point. Thus the isolated estimator must decline
this site even if a separate foreground layer also contributes.
Rejecting a site means keeping its proper full-scene baseline, not
dropping it from a full-image error total.

For a positive control `axis::check()` independently pins every R15
top and floor area and the weighted end and top at (109,174) f51,
and requires the corner-tie refusal. Charge its extra geometry frame
to verification only. The RGB question calls for the cheaper
**area-only** estimator first: see
`1ee7c912b:docs/doperpowers/ledgers/2026-12-20-temporal-light/CONDITIONAL.md`.
That prior bound on one pixel does not certify this whole cohort.
