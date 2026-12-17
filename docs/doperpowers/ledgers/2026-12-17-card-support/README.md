# Give an area-filtered card a chance to run

A scalar coverage filter can be correct inside the fragment and miss
the pixel entirely. This is **upstream** of [card × blocker correlation](../2026-12-17-card-joint/README.md)
and does not require occlusion, a perspective camera, animation or
a shader precision failure. It also affects the opening entity.
Private CPU [probe](support.cpp), [observations](observed.txt) at c1ffc5f45.
In a permitted Linux checkout, run
`bash docs/doperpowers/ledgers/2026-12-17-card-support/run.sh`.
This also runs the separate card/box study in the same process.

**Compare the inverse-axis support with the current proxy, not just
an uncapped pad.** In 256 phases the tiny square lost all samples 85
times and at least one on every other positive pixel. Centre placement
was code 0 vs 96. The shear case lost 60 codes even with the cap removed.
Both inverse bounds and the screen rectangle got full support on every
active pixel. No test of a changed rendering default. A native comparison
must report the intentional colour *and* ID changes as well as check the
cases expected to be unchanged. Do not silently switch picking rules.

| square bases in px | positive pixel-poses | no lanes / partial now | opening ID misses | peak now / 8-step | peak uncapped |
|---|---:|---:|---:|---:|---:|
| 11/32 on each axis | 441 | 85 / 356 | 53 | 96 / 51 | 0 |
| 8 on each axis | 20,449 | 0 / 0 | 0 | 0 / 0 | 0 |
| (8,0), (7.875,.75) | 5,871 | 144 / 5,454 | 389 | 60 / 59 | 60 |
| (9,9), (−.75,.75) | 8,517 | 0 / 3,278 | 127 | 25 / 17 | 0 |

Coverage evaluations in the same sweep:

| case | current | uncapped | inverse, full | inverse, one | rectangle, one |
|---|---:|---:|---:|---:|---:|
| tiny | 466 | 4,881 | 2,361 | 441 | 441 |
| regular | 38,361 | 38,361 | 30,881 | 21,025 | 20,449 |
| shear | 9,425 | 9,425 | 36,407 | 9,121 | 7,263 |
| diagonal | 23,506 | 68,319 | 18,391 | 9,149 | 29,241 |

Correctness can increase raster work. On shear, one owner per inverse
proxy still launches 21,777 triangle/pixel pairs for its 9,121 integrals.
The screen rectangle launches 10,400, but wastes more work on diagonals.
The regular inverse one-owner arm emits 20,449 records instead of
22,673: one logical card layer need not take two physical slots at a
quad diagonal. These counts omit vertex and early-return costs. A first
native test should use the full bound on flat, unclipped affine geometry,
then isolate ownership. Changing proxy location can change a lit
varying, and reducing physical links can change overflow behavior.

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
