# From a slope strip to two-dimensional lighting

**Keep the light footprint in the event search.** Reusing primary coverage and
then sampling a moving light once inside each visible span fails. Even splitting
at the light's edge is insufficient if its intensity changes rapidly inside.
For a known affine half-vector trajectory, two samples selected from the GGX
lobe's moments beat uniform sampling on *display error* in all three tests.
Not every energy comparison wins. No timings or native code here.

At `5a758f345`, Python 3.10+, from this directory:

```sh
nice -n 18 python3 -B check_transfer.py
nice -n 18 python3 -B transfer.py sharp  # also: beam, steep; bare omits the beam
```

## Reference and scope

[reflector.py](reflector.py) follows [the shutter experiment](README.md) but
uses a 12×8 receiver over six exposures, slope N proportional to (x−6,y−4,1/K)
before normalization, orthographic view V=(0,0,1), and an affine unnormalized
half-vector H whose first two coordinates follow a diagonal sweep across the
same slope field, last coordinate 1. Light direction reflects V around H.
Four moving circles in image space: an opaque disk, a 60%-opaque pane in front,
a cast shadow on the receiver, and a quadratic light footprint multiplying
illumination by 1+12 max(0,1−d²/r²). They move in different directions and
can overlap. A stationary diagonal black Screen stroke uses all 64 S1 coverage
positions with the four corresponding 3D points; one class throughout. All
reported results compare the same spatial samples and scalar display curve,
including the pre-Screen glint energy and Δt definitions in the original study.

Reference: pointwise metal (F0=.75, no diffuse), directional energy .25α
to keep different lobe widths legible. α is the squared roughness after
the floor in `shaders/tier1/tier1_geometry.slang`, not the strip parameter.
Evaluate N·L, normalized half-vector, GGX D, height-correlated Smith, Schlick
and cosine explicitly. No claim of shader parity or a material oracle.
Find all disk crossings independently from perpendicular distance and chord
length. Split further at uniform time panel boundaries and evaluate 8-point
Gauss–Legendre on each piece. This path uses neither the projection below
nor its roots. It shares the scene, film and S1 state. Doubling panels from
32 to 64 for sharp changed at most .000002 codes, and 8 to 16 for beam and
steep changed <.000001 and .000100 respectively (rounded). Independent
implementation within the probe, not an independent review like the 1D replay.

## Sparse rule

Find lane/disk intersections as quadratic roots. On a visible interval use

    Q = |H|² − (1−α²)(N·H)² = A(u−p)² + C
    D = α² |H|⁴ / (π Q²)
    z = atan((u−p) / w),  w = √(C/A)
    du / Q² = w cos²(z) dz / C²

N is unit length. Evaluate C near the peak as |N×H|²+α²(N·H)². No primitive
for the **full** light response is assumed. Integrate the sharply varying
1/Q² analytically, approximate the residual (|H|⁴, Fresnel, Smith, cosine,
beam) within each interval. The first three raw moments in normalized
time (u−p)/w use integrands cos²z, sin z cos z, sin²z. The next uses
−log(cos z)+cos²z/2 as primitive.

- **blind**: split geometry and shadow only; evaluate the beam and residual at
  weighted mean time. **split** adds beam boundaries. **moment** also integrates
  the quadratic gain using the variance; all other residual factors stay at
  the mean. This correction requires a known beam profile.
- **pair**: fit two positive nodes to mass, mean and variance. Given offsets
  −a,b from the mean, weights b/(a+b), a/(a+b) match variance ab. Keep both
  nodes inside the interval, even when the peak is right at its edge.
- **horizon** adds roots for N·L=0. **gauss** also fixes b−a from third central
  moment / variance, integrating cubics under this measure. If the implied
  nodes leave the interval, fall back to the bounded pair. The steep case
  needs the horizon cut; it was superfluous on the shallow shots.

## Measured trade-off

| case (α,K) | schedule | E-frame % | RMS / max codes | Δt | mean / peak shade calls per pixel |
|---|---|---:|---:|---:|---:|
| sharp (.002,.065) | U16 | 13.179 | .189 / 3.688 | .234 | 61.69 / 64 |
| sharp | U64 | .029 | .025 / .187 | .036 | 246.74 / 256 |
| sharp | moment | .0020 | .000013 / .000221 | .000016 | 4.37 / 10 |
| beam (.035,.065) | blind | 13.702 | .539 / 8.383 | .826 | 4.31 / 8 |
| beam | split | 3.627 | .202 / 3.028 | .313 | 4.37 / 10 |
| beam | moment | .0964 | .00369 / .02557 | .00404 | 4.37 / 10 |
| beam | pair | .00045 | .000075 / .00154 | .000114 | 8.74 / 20 |
| beam | U16 | .0582 | .113 / .989 | .168 | 61.69 / 64 |
| steep (.5,.35) | moment | 2.506 | .174 / .612 | .199 | 4.37 / 10 |
| steep | pair | .0958 | .0297 / .183 | .0451 | 8.74 / 20 |
| steep | horizon | .1574 | .0105 / .060 | .0149 | 10.40 / 24 |
| steep | gauss | .0553 | .00345 / .0212 | .00495 | 10.40 / 24 |
| steep | U16 | .0454 | .117 / 1.209 | .176 | 61.69 / 64 |
| steep | U64 | .0113 | .026 / .239 | .0375 | 246.74 / 256 |

A negative control at frame 2, lane (5.875,3.375): blind integrates .19418
glint instead of .09091. On steep, uniform 16 **still wins on frame energy**
over gauss. Frame sums can cancel errors at different pixels.

**Costs outside shading matter.** Beam pair also needs 16 quadratic tests,
.68 internal cuts, .20 sort comparisons allowance, 4.68 span classifications,
4 projections and 4.37 moment solves per pixel. Steep gauss needs respectively
20, 1.53, .47, 5.53, 4, 5.20; its moment solve uses inverse tangents, trig,
log and square root. Uniform 16 needs 64 classifications and no moment solve;
uniform evaluations could share light directions. An equal-count sum peaks
at 85 for beam pair and 93 for steep gauss vs 128 for U16, **not** times or
instructions. Even a small uniform budget can win work (U4 peaks at 32).
The totals describe entire pixels, not pack limits. The sort convention is
the 1D study's. Reference counts exclude its chord search; it isn't a competitor.

Only the slope field, smooth residual and enumerable supports made this sparse.
Normal or roughness animation, view changes, deforming geometry, rapidly
varying shadows or emissive textures require revisiting the projection and
events. Hits can be retained independently of illumination only while
illumination cannot change their set, order or coverage. Recompute shadow
events, lobe measure and times on direction edits; no shaded sample sharing
between intervals or claim about secondary rays. Continuous light times do
not fit a discrete acceleration structure by themselves. Native precision,
especially cancellation in short spans, and throughput remain unmeasured.

## How much work to find events?

[search.py](search.py), same 12×8 and four spatial points, one normalized
shutter. A **separate** CPU broad-phase comparison, not in the lighting rows
above. 128 translating translucent disks with distinct ordered identities.
Do not discard any layer. Run with `nice -n 18 python3 -B search.py`.
`check_search.py` also exercises stationary, tangent and off-image cases.

All-pairs solves 49,152 lane/disk quadratics. The box path enumerates lanes
inside each full swept AABB. For a row-specific bound, first restrict t to
times when |y−cy(t)|≤radius, then project the centre's x extrema on those
times and expand by radius. This is a necessary, not sufficient, hit test;
solve the same quadratic for survivors. Loose guard for these doubles, not a
native floating-point proof. Both paths reproduced the entire ordered list of
(id, entry, exit) of every lane exactly. The comparator deliberately shares
the quadratic solve: this isolates candidate omission, not root accuracy.

| cold shot | rows visited | box → row solves | hit records | missed by endpoints alone | interior cuts | peak records / cuts per lane |
|---|---:|---:|---:|---:|---:|---:|
| short thin | 540 | 643 → 274 | 198 | 154 | 352 | 3 / 6 |
| long diagonal thin | 3,968 | 42,176 → 1,653 | 1,208 | 1,205 | 2,413 | 10 / 20 |
| broad overlapping | 4,096 | 44,928 → 44,927 | 42,684 | 1 | 3,299 | 128 / 19 |

In both swept paths charge 512 disk/lane y-range setups, the listed rows,
and all surviving solves. The row path additionally clips time per visited
row. Long diagonals save 10.21 solves per row clip; short travel saves .68,
broad overlap .00024. The box could also hoist a constant x range per disk
and lane. **Keep row clipping for long thin sweeps, not dense coverage.**
An endpoint-only test is unsafe even when most hits look like holds. Dense
overlap also makes cut count alone a bad cost predictor: a lane can require
all 128 identity records while very few boundaries change. No sorting,
shading or retention benefit is credited in this comparison.
