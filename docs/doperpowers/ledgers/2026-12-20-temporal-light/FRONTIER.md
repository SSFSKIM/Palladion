# What does cancelling temporal lighting bias cost at silhouettes?

**Keep the common pose times.** On the opening-preserving R15 clock,
removing the first-order bias in every linear light ramp costs at
least 1/420 extra worst-case coverage error. One transfer of weight
achieves that bound. Even moving all seven free times can recover
less than .000003. Requiring cubic accuracy raises the minimum
noticeably. These are mathematical tradeoffs, not observed frame
errors or additional benchmark arms.

Use eight positive weights, total one, u₀=0, u_j increasing in [0,1).
A unit step can be a moving sharp boundary on one fixed ray. Its
worst absolute integration error D is the largest difference between
time and cumulative weight immediately before or after any node.
For any signal of bounded variation this also bounds error by D
times its total variation (integrate its signed increments), not
necessarily its range. Multiple shutter crossings may cost more
than a single jump. There is no guarantee that minimizing D also
minimizes signed error on a particular shot after AgX.

## Fixed clock

For u_j=2j/15, baseline weights (1,2,…,2)/15 have D₀=1/15 and
mean 112/225 instead of 1/2. Let z_i be the change to cumulative
mass just after observation i, i=0…6. The two limiting errors
on the gap to i+1 have absolute maximum D₀+|z_i|. Changing the
weights therefore costs exactly max |z_i| extra worst-case error.
The mean changes by −(2/15) Σ z_i, so linear exactness forces
Σ z_i=−1/60. The optimal choice is z_i=−1/420 throughout:

    weights = (27,56,56,56,56,56,56,57)/420,   D=29/420.

In particular this rule requires no gate, new observation or
per-layer reordering. The exposure time assigned to the opening
pick is still zero; its **lighting weight** need not equal one.
A linear light bias may not be worth removing if coverage dominates.

## Moving the nodes cannot materially improve that bound

Let y=1−w₀. The latest permitted time for each positive-index
node is cumulative mass before it plus D. Hence

    1/2 − Σ w_j u_j ≥ (Σ w_j²)/2 − yD
                   ≥ [(1−y)² + y²/7]/2 − yD.

To make the left side zero requires
D ≥ 1/(2y)−1+4y/7 ≥ √(8/7)−1. Equality is feasible with
y=√(7/8), the seven remaining weights y/7 and times j y/7.
They obey w₀≤D and y/7≤2D. The best free value .069044968
is only .000002651 below the fixed-clock .069047619. The free
schedule also loses the exact integer-Flick grid.

## How much more does a cubic require?

Map the nodes to X_j=2j−7; the target is uniform on [−7,8].
Let x_i=2i−6 denote the midpoint in X of each gap. Summation
by parts makes the moment changes −2Σz, −4Σxz and
−Σ(6x²+2)z. Matching the first three moments gives

    Σ z = −1/60,    Σ x z = 1/30,    Σ x² z = −107/120.

For p(x)=(x+2)(x−4), |Σ p z|=33/40 and Σ |p|=88.
Therefore max |z| ≥ 3/320. The seven shifts
(−9,−9,−1,9,9,−6,−9)/960 meet all constraints and attain it:

    weights = (55,128,136,138,128,113,125,137)/960,   D=73/960.

This proves a **minimum** step supremum .07604167 for any
cubic-exact weights on these nodes. The [probe](shutter.cpp)
uses the different, least squared weight-change projection R15C
(D≈.078615), shared with the silhouette study. Its results should
never be relabelled as measurements of this minimax rule.

## Visible triangles can change the slope without a coverage jump

On a fixed ray, two triangles sharing both edge normals can
transfer continuously while changing the derivative of the lit
normal. Crossing N·L=0 can also make a kink without a silhouette.
For a continuous component f with derivative of bounded variation,
write it as a constant, an initial ramp and hinges (u−s)₊ weighted
by the signed derivative increments. The error kernel for a hinge is

    K(s) = Σ w_j (u_j−s)₊ − (1−s)²/2.

With a linear-exact rule the error is at most sup |K| times total
variation of the derivative. With R15 add the signed ramp bias
−f′(0+)/450. On the common times, **every rule** has
K(14/15)=−1/450: no observation is available on the trailing gap.
On each earlier gap K′=cumulative mass−s. Thus for R15, K is
−1/450 at every node, zero at gap midpoints. The endpoint transfer
adds (14/15−s)/420 on [0,14/15]. This lies in [0,1/450], so
the linear-exact transfer also attains the smallest possible
sup |K|=1/450. It is simultaneously minimax for steps among
linear-exact rules and for hinges among *all* rules at these times.

By contrast the probe's cubic R15C gives
K(4/15)=(2/15)(−5299−2922)/443520 ≈ −.00247144, already
worse than that minimum. The step-optimal cubic above has
K(6/15)=(2/15)(−9−9−1)/960 ≈ −.00263889. On U8 times the
unavoidable last hinge error is 1/128. Cubic precision can be
excellent on an unbroken camera-floor response while losing at
a single *interior shading* kink. This is why the changed-triangle
audit matters even when occupancy and ordering are constant.

## Decision

A change of integration weights can trade off the two objectives
without changing which geometry or light is evaluated. But step
protection and cubic accuracy on this clock are not free together.
Keep R15 as the common comparator unless the actual moving-interior
measure warrants losing coverage robustness. If only first-order
drift is consequential, compare the endpoint transfer before
testing more clocks or introducing a per-pixel adaptive policy.
Any such quality choice is distinct from existing render keys.

### If spatial sample positions also move

For the separate silhouette candidate
`76550c869:cpp/render/view3d/tests/placement/silhouette/balanced.cpp`,
the opening is unchanged. Subsequent shifts in units of 9/256
pixel are (2,−2), (−3,2), (−1,−1), (1,3), (3,0), (−2,−3),
(0,1), or the reverse order. Each coordinate sums to zero and
has zero dot product with the pose index. **Those cancellations
depend on the weights.** R15 keeps them; R15C would shift the
mean location by (−.001290,+.000742) pixel in forward order.
The first-to-last transfer above also disturbs the moments.
If linear-exact lighting were necessary, the unique adjustment
keeping the seven shifted masses equal is opening 1/16 and
15/112 thereafter (mean shifted-node time 8/15). It preserves
the cancellations at D=17/240. No new run proposed.

One useful exclusion on the [clear lit floor](../2026-12-17-shot-ggx/WINGS.md):
applying the R15 shifts to actual lane-hit shading there changes
the unrounded film by **<.001 code** at either resolution.
Every translated lane remains in its pixel. Write the scene-light
difference at one lane as its first spatial derivative dotted
with the shift plus Taylor remainder. The weighted constant
gradient at shutter midpoint cancels. The same .68 bound used
in WINGS applies along any unit sensor direction and to the
mixed derivative with azimuth: V is a rotating normalized ray,
so the mixed V derivative has length ≤1 (rotate the spatial
derivative), and each bilinear chain-rule term uses the same
first and second derivative bounds. In particular the mixed
second derivative of normalization is bounded by its maximal
diagonal norm by polarization. The R15 mean absolute time
offset from the midpoint is <.26, displacement ≤.15 pixel.
With focal f≥247.27 and shutter angle Θ=π/240 the bound is

    600 × .68 [Θ × .26 × .15/f + .15²/(2 f²)] < .00092.

This excludes neither an integer rounding change nor errors on
the curved sheets, depth changes, pixel-rate extrapolation or
any spatial footprint outside the certified region. The shifts
and R15C were not paired in the measured lighting experiment.
