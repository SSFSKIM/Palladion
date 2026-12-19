# Reusing an exposure for focus and aperture edits

**Cache a function of ray position, not a blurred image.** In the
two-moving-strip example below, seven signed terms suffice for all
columns, all constant focus distances and all pupil radii up to the
declared maximum. An edit needs no new intersections between scene
edges. The same representation can grow quadratically for a grating.
Keep it as a reference for repeated edits of sparse profiles, not a
universal cache.

Analytic follow-up to the [measured local solve](contacts.md). This
is a different construction, not part of those 1,728 checks. Same
ideal disk, fixed camera and shutter, opaque black foreground F,
unit white rear R on black. Vertical edges translate with constant
screen velocities at fixed positive depths. Flat signal; no change to
picking or the discrete resolve. No target workload rate or timing.

## Remove the edit from the geometry

Use q in [−1,1] for physical horizontal pupil position divided by
the **maximum** radius R₀. For a radius edit r=R_actual/R₀ evaluate
q=r u, with u the unit disk marginal. With focal length f in pixels,
focus distance D and depth Z, write

    σ = f R₀ / D,       y = x − σ q,
    edge y = a + v t + b q,       b = −f R₀ / Z.

Thus the common focus shift affects only the destination. This sign
follows the [pupil convention](../aperture/README.md). Never change
the independent variable to a radius-normalized ray *before* caching.
Retain the ray-space prefix

    G(s,q) = integral over t∈[0,1] of visible white length left of y=s.

For boundary k evaluate the disk mean of G(k−σq,q). Subtract adjacent
prefixes for the pixel. Interchanging the integrals is valid for this
bounded flat exposure. A time-varying focus puts t back into the
query, invalidating this particular reduction.

## Build without pixel or pupil sampling

Give each left edge sign +1 and right edge −1. At fixed q,t the
visible signal is a sum of spatial steps. A rear edge has jump equal
to its sign outside F, zero inside. A foreground edge has jump equal
to **minus** its sign inside R, zero outside. For edge coordinate e
and jump w, its spatial prefix is w(s−e)₊. While w is constant and
v nonzero its time primitive is −w(s−e)₊²/(2v). Evaluating it on
successive time intervals and collecting endpoints gives records

    (q_low, q_high, a, b, c)  contributing  c (s−a−b q)₊²
    only on their pupil interval.

1. At t=0 emit w/(2v); at t=1 emit −w/(2v), using the position at
   that endpoint. Gate by the other strip, so an outside test may
   produce two disjoint pupil intervals. With two strips there are
   four rear endpoint tests and four front tests, each comparing
   with two edges, at most 12 nonempty endpoint records.
2. For a rear/front edge pair i,j with Δv=v_i−v_j nonzero, clip
   τ(q)=(a_j−a_i+(b_j−b_i)q)/Δv to 0<τ<1. Emit the affine position
   e_i(τ,q) with coefficient

       sign_i sign_j |Δv| / (2 v_i v_j).

   The two visibility jumps in time are opposite: on the rear it is
   −sign_i sign_j sign(Δv), and on the front its negative. Their
   contributions Δw/(2v) sum to the displayed coefficient. At most
   four such records. No destination gate is needed yet.

This is 16 endpoint inequalities plus four contact lines clipped
against two time limits, and **≤16 records** (640 bytes of five
binary64 values each before indexing). Shared roots can reduce setup.
Nonzero unequal velocities, positive widths and no persistent
coincident constraints assumed. At isolated q boundaries either
one-sided **total** is valid by continuity; choose a consistent side
for the pinhole, never both. An edge stationary in y instead needs a
linear hinge weighted by its active duration, not division by zero.
Decline that case here. Near-zero velocities and large s can cause
severe cancellation; do not claim native accuracy for this polynomial.

## Edit cost and a stronger comparison

Intersect each record with q∈[−r,r]. For r>0 rescale to u, and split
at most once where k−a−(σ+b)r u changes sign. A constant sign needs
no division. Integrate the surviving square by the three disk moments
in [the original solver](../aperture/joint.h#L8). For r=0 use q=0.
There are at most 16 hinge checks per **boundary**, 160 for a
nine-column row, or 70 for the seven-term example. Moment differences
at cached support endpoints can be reused while r is unchanged.
Compared with [the local solve](contacts.md), a fresh pixel-wise
nine-column calculation would visit 396 discovery items plus its
endpoint and polynomial work. These are different operations.

A good fresh implementation can already share the F/R intersections
across columns, or generate exactly these terms once per edit and
stream them without persisting the records. Against that control,
for M edits, persistence avoids **only M−1 builds**, not the queries,
and requires storage and reads. No justification for storing the
table on a single render. At wide image extents, below the minimum
projected knot a term is zero; above the maximum it is quadratic in
integer k. The latter prefix tail can be accumulated by a coefficient
range update followed by a scan. Only boundaries inside the projected
knot span need individual clipping. Large blur can make that span
the full viewport. The cache also needs the entire relevant offscreen
region; cropping to the old image loses arrivals after an edit.

## Exact seven-term example

Take f R₀=1 pixel-metre, Z_R=4 m, Z_F=4/3 m. In y:

    R=[−1+2t−q/4, 0+2t−q/4],     F=[1−2t−3q/4, 2−2t−3q/4].

The layers are disjoint at both ends, and all four crossings are
interior for every q. There are four rear endpoint terms and, merging
the two equal middle knots, three crossing terms. All use [−1,1]:

| b | (a,c) |
|---|---|
| −1/4 | (−1,1/4), (0,−1/4), (1,−1/4), (2,1/4) |
| −1/2 | (0,−1/2), (1/2,1), (1,−1/2) |

Independent check in pixel [0,1], 1/4 ≤ σ ≤ 3/4. At fixed q write
δ=(σ−1/4)q and γ=(σ−1/2)q. The rear alone contributes 1/2−δ²/4:
the full triangular traversal loses one end triangle of base |δ|
and time scale 1/2. For simultaneous overlap put z=x−γ.
At each x the two occupancy intervals have equal half-duration 1/4
and centres separated by |z−1/2|. Their common duration is therefore
(1/2−|z−1/2|)₊, wholly inside the shutter whenever positive. Clipping
this tent to the pixel gives 1/4−γ²/2. Subtract and use E q²=r²/4:

    pixel = 1/4 + (r²/4) [(σ−1/2)²/2 − (σ−1/4)²/4].

Evaluating the seven terms at k=0 and 1 reproduces the same quadratic
for either sign of q. At r=1 refocusing from 4 m to 4/3 m moves
.2578125 → .2421875; at 4 m and r=1/2 the result is .251953125.
The pinhole is always .25. Omitting the crossing records gives .5
at full aperture focused at 4 m. Even two perfectly refocused marginal
layers do not say which times were jointly visible.

## When not to retain it

Use two combs with n disjoint strips per comb, each comb translating
rigidly, opposite velocities, fully separated at the ends with order
reversed and enough slack for every pupil coordinate. Every one of
2n rear edges crosses every one of 2n foreground edges. No other edge
covers the crossing locally within either comb. Choose unequal spacings
and widths so the 4n² crossing offsets are distinct (generic positions
avoid finitely many equalities). All are active and have nonzero
coefficients. At n=64 that is **16,384 terms, 655,360 bytes** for
crossings alone per distinct profile, vs 256 initial edges. They cannot
merge as equal hinges; the second derivative at q=0 jumps at every
distinct knot. This is a limit of the explicit representation, not
an information lower bound: the input combs themselves are small.
A convolution or a sorted prefix scan can beat explicit materialization
on structured inputs. For a single edit, prefer direct streaming;
decline an unbounded persistent crossing table.
