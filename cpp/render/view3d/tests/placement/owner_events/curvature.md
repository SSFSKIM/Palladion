# What survives curved motion?

**Separate order changes from edge motion.** The same bound on how far a
trajectory deviates from its chord has very different consequences. It
gives an area budget for a moving edge. For a depth crossing it first
has to be divided by a *proven* separation speed, or the order has to
stay unresolved. Two extra evaluations can suffice for a well-conditioned
crossing. Tangency can defeat even the decision that a crossing exists.

Analytic controls for [the local integrator](contacts.md) and the
[depth-cut fixture](README.md), not additional host runs. Real arithmetic
on intervals, not a proof about rounded shader depths or rasterization.
Time here is in shutters. These tests require an evaluable motion and
derivative bounds **upstream**. For example,
`60a36a37b:perf/tools/w3d/src/w3d.cpp:357–403` evaluates analytic motions
at selected times and can collapse matrices. The resulting pose list
alone does not supply those bounds or a new intermediate pose.

## A depth crossing: narrow the uncertain time, not the entire grid

Let g be a signed depth gap on [l,r], h=r−l, with |g″| ≤ A, and m its
secant slope. Given the endpoint values, the pointwise error of the
chord is at most A(t−l)(r−t)/2, hence at most E=Ah²/8. Also
|g′−m| ≤ Ah/2 = D: average the Lipschitz bound A|t−s| over s in the
interval. These are different bounds; the second establishes monotonicity
when |m| > D.

For strictly opposite endpoint signs and |m| > D, the root is unique.
Let t₀ be the secant root, and use the fixed-slope correction

    t_next = clamp(t − g(t)/m, l, r).

The true crossing is a fixed point. By the derivative bound the error
contracts by at most q=D/|m| at each update, including the clamp. Start
with radius E/|m| (the chord value at the true root is at most E in
magnitude). After k updates, intersect [t_k ± qᵏ E/|m|] with the gap.
With nearest-grid query z, use **z − g(z)/m** instead; if |z−t| ≤ δ,
propagate radius q(radius+δ). Include any gap-evaluation error separately
as an additional radius ε/|m| per update, and account for uncertain
endpoint values *before* trusting the sign and slope tests.

**Concrete adversary.** Take l=3/8, r=4/8, c=106/256, A=1/64 and

    g±(t) = (c−t)/4 ± (A/2)(t−l)(r−t).

Both match the [original depth gate](README.md) at the endpoints.
The roots by the quadratic formula are .413957749611 and .414167557723
respectively (minus and plus). At 5,880,000 Flicks/shutter (60 Hz,
half-frame), they are −615.93 and +617.74 Flicks from c. These are
local paths sharing two samples, not evidence about a particular mesh.
In the associated sharp-light control
`0663041be:docs/doperpowers/ledgers/2026-12-17-clipped-light/CUT.md`,
changing just that cut by **one** Flick moves the continuous code from
66.76 to 65.28 or 68.20. The comparison is deliberately more demanding
than the flat coverage calculation. It is not a stock-scene prevalence
claim.

Here E=1/32768, D=1/1024, |m|=1/4 and q=1/256. Conservative figures
below use the slightly looser denominator |m|−D throughout (q′=1/255).
All are **radius**, not total bracket width:

- With only the endpoints: ≤720.59 Flicks.
- One direct gap query: ≤2.826 Flicks. Two: ≤.0111 Flick. Even
  allowing ±.5 Flick in *each query time*, two give ≤.0131 Flick
  for the inferred continuous root, not a finer timestamp grid.
- Bisecting the sign-changing interval and recomputing the chord
  instead divides the initial worst-case radius by four each time,
  using |m|−D as the lower bound for every sub-slope. Four new queries
  bound it by 2.815 Flicks, five by .704.

Two additional **local gap** evaluations are not necessarily two cheap
operations. They can require two private transforms or even two full
scene evaluations per pair if motion cannot be factored. For an opaque
cut of a nonnegative contribution, send the resulting earliest and
latest times to the lighting integral. The time radius does not itself
certify a colour. With two varying materials bracket their difference
or integrate both over the uncertainty interval.

**Refusal.** Put b=7/16 and a=1/256. A constant g=1/256−a² and the
curve g=(t−b)²−a² have identical positive endpoints on this gap,
both satisfying A=2. One never reverses order; the other changes it
for 1/128 shutter. Here m=0. If the chord padded by E excludes zero,
no switch is possible; otherwise retain the ambiguous interval or
subdivide. Sampling only opposite-sign endpoints misses this case.
Do not turn one root of a single pair into a certificate of whole-stack
order, or apply a continuous-time root bound to a packed depth tie.

## A translating projected edge: why the lens can dominate

For a vertical edge x(t,u)=p(t)+b(t)u in pixels with disk marginal u,
approximate p by its chord and b by the mean of its endpoint values.
The result is affine in t,u as required by [the contact formula](contacts.md).
Assume |p″|≤A_p, |b″|≤A_b. A sufficient displacement pad is

    A_p h²/8 + |u| (A_b h²/8 + |b(r)−b(l)|/2).

In camera coordinates p=fX/Z, b=fR(1/F−1/Z) at fixed focal length f,
aperture radius R and focus F. Bound p″ using
f(X″/Z − (2X′Z′+XZ″)/Z² + 2X(Z′)²/Z³), and b″ using
fR(Z″/Z² − 2(Z′)²/Z³). Use a positive depth floor and certified
derivative ranges. A world-space acceleration bound alone is not
a bound after perspective division. For time-varying focus include
the derivatives of 1/F as well.

Each displaced edge changes the measured subset of a unit pixel by
at most its absolute displacement. For fixed-order Boolean visibility,
sum over changed boundaries, clamp to one; no division by edge speed.
Averaging the chord remainder and the absolute linear departure from
the endpoint mean gives a tighter **mean absolute error** per edge:

    A_p h²/12 + 4/(3π) (A_b h²/12 + |b(r)−b(l)|/4).

The factor 4/(3π) is E|u|. Weight by interval length for the total.
This handles even a change of spatial contact topology. For a pointwise
alternative expand the rear interval by its two worst pads and shrink
the blocker to get an upper visible mass; reverse for the lower.
An empty shrunken interval contributes nothing. Use the ordered control
when a resulting track is outside the tested distinct-speed class.
Neither pad handles a change in which layer is nearer.

**Zero pinhole curvature is not enough.** A white half-plane x′≤x
against black, pixel [0,1], p=0, b=2t−1. For example fR=2 pixel-metres,
F=1 metre, Z=2/(3−2t) metres and X=0. The actual clipped length
is max(0,(2t−1)u). One constant pupil coefficient at the midpoint
predicts zero, even though p″=b″=0. The exact exposure is 1/(3π)
≈.106103: E|2t−1|=1/2 and E(u₊)=2/(3π). Averaging endpoint images
instead gives twice the truth. The lost product t u is the whole
effect.

Here the mean absolute bound for n equal panels is 2/(3π n).
A brute application would require 218 panels to certify a flat error
below 1/1024. Yet splitting once at the focus crossing gives the
exact mean with the two midpoint coefficients: the sign is then fixed
and the disk-averaged length is linear on each panel. That shortcut
depends on the edge staying within one pixel and the other layers not
changing the exposed set. It is not a midpoint agreement test.

**Decision:** promote conditioned depth brackets where local motion
is available; keep the per-edge bound as a refusal or routing test,
not a reason for uniform subdivision. Detect focus crossings before
freezing the pupil coefficient. For uncertain order, missing derivatives
or a large sum of pads, decline an error guarantee rather than replay
the same sparse poses as if they resolved the ambiguity.
