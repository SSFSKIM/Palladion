# Give an area-filtered card a chance to run

A scalar coverage filter can be correct inside the fragment and miss
the pixel entirely. This is **upstream** of [card × blocker correlation](../2026-12-17-card-joint/README.md)
and does not require occlusion, a perspective camera, animation or
a shader precision failure. It also affects the opening entity.
Private CPU [probe](support.cpp), c1ffc5f45, authored, awaiting check.
In a permitted Linux checkout, run
`bash docs/doperpowers/ledgers/2026-12-17-card-support/run.sh`.
This also runs the separate card/box study in the same process.

## A case independent of the coverage integrator

At #490 (f3bd21b9a), `cpp/render/view3d/src/prepare.cpp:281–308`
uses 1.5 pixels divided by the **shorter projected basis length**,
capped at **half the larger local box side**. Legacy
`cpp/render/tier1/src/tier1.cpp:926–955` has the same limit. The
underlying Slug control box is not padded (`src/slug.cpp:141–150`).
The card pass draws two triangles with that padded box. It intersects
their raster masks with the opaque test before computing the scalar
coverage. A missed sample does not receive that layer.

Take a unit square in local space. Display-white, straight-on, inside
the clip range, over black, centred at the pixel centre and scaled to
11/32 pixel per unit. The padded square reaches [5/32, 27/32] on
both axes. All four standard samples have a coordinate outside that
interval (1/8 or 7/8). Thus neither triangle covers a sample, although
121/1024 of the pixel is white. The *uncapped* margin also has a
failure mode: near-parallel projected basis vectors can both have
large lengths while a normal to either side traverses the whole shape
in less than one pixel.

## Bounds for an affine plane

Let r be one row of the inverse 2×2 local-to-screen linear transform,
and o a sample offset from the pixel centre. A nonzero pixel has a
point in the local control box at some offset t ∈ [−½,½]². The local
coordinate of sample o differs from that point by r·(o−t). Hence pad
each box axis by

    (½ + ε) (|r.x| + |r.y|) + max over samples |r·o|

before rasterization. The test uses ε=1/128 pixel, larger than the
modeled nearest 1/256 vertex snap, not a backend error bound. There
is no cap in local space. A shared box across steps takes the maximum
per axis across steps. Reject singular or unsafe transforms. Count
the resulting work: this box can get very wide under shear.

A different proxy only needs **one** covered point per pixel. Drop the
last term above, shift the proxy in screen space by sample zero's
offset, and emit the pixel only on the triangle owning sample zero.
The shader must then test *all four* card-plane depths, not intersect
against the proxy mask. The probe charges both launched triangles,
even though only one can evaluate coverage. This is only for a flat
unlit source with separately evaluated map and depth and no near/far
cut. It is not valid to move interpolated world positions or skip
per-sample visibility. A second one-owner control is the integer
screen bounding rectangle, which costs more for long diagonal shapes.
It does not imply a screen rectangle can stand in for a lit quad.

## Controls

Isolated, fully opaque display-white square over black, no blocker,
2D affine basis vectors in pixels as specified in `main`. Sweep 16×16
subpixel translations, adjacent sets of eight X offsets also treated as
one exposure. Exact projected ink area clipped to each pixel, snapping
at 2⁻¹⁴ near 0 and 1 as in K6.h. Only the proxy vertices snap to 1/256.
Use closed edges, assign an exact shared diagonal to one triangle;
outer boundary ties therefore favor the old proxy. No reliance on a
device's interpolation, clipping or top-left decisions. Count one
logical launch per triangle with at least one sample, not helper
lanes. No depth rejection. `integrals` are eligible coverage evaluations,
`records` those with nonzero ink, and `pickLoss` counts opening pixels
where the first sample got no record despite positive ink. `peak`
and `U8peak` use integer sRGB8 differences after linear averaging.
No native shader timing, picking policy, or production estimator change.

* path 0: current scalar pad and cap;
* path 1: remove only the cap;
* path 2: full four-sample bound;
* path 3: shifted one-owner bound;
* path 4: one-owner screen rectangle.
