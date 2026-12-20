# What the isolated rim says about lighting behind the wave

**Do not spend the next shade on the isolated sphere.** For the
321 corrected sites, same-clock RGB RMS falls from 5.31134 to
.00308 codes, versus .26967 RMS from shutter timing alone. But the
admission rule strongly selects the unlit part of an emissive rim.
It does not establish accuracy on the 255 refused cuts. At the
existing wave negative, the sphere hides **a transmitting torus**,
not just floor. Restoring the wave while retaining the old exposed
floor estimate would still use the wrong light.

## Receipt and split

Private CPU `13ff03c36`, unchanged [lighting](light.h) from
`5668bd78b`; `e57717232:docs/doperpowers/ledgers/2026-12-20-rim-census.counts`,
lines 25–30, 36–41, 56–65, 77–97. W-3d mesh draws, 320×180,
f30–32. After selection, classify each corrected pixel-frame using
the range of sphere N·L **sampled** by both triangle quadratures
at both clocks. No threshold other than the shader's zero.

| Sampled on sphere | Counts f30 / f31 / f32 | Largest absolute spatial error after correction |
|---|---:|---:|
| Nonpositive throughout | 90 / 95 / 86 | .00000557 or less |
| Positive throughout | 2 / 9 / 19 | .00957 or less |
| Both sides of zero | 3 / 7 / 10 | .03962 or less |

Only 30 entirely lit and 20 crossing the terminator. Dark here means
emission plus ambient, not zero. At f32 (175,142), the worst spatial
blue residual −.03962 partly cancels the +.03404 timing term; total
−.00558. Conversely f31 (170,138) loses .50443 in peak across RGB
because the fixed bias happened to cancel much of the timing error.
On corrected sites, 292 improve and 29 worsen, with rounded misses
over one dropping 123→5 compared to M192. The largest scored jump
left, 2.72766 at (202,136), has **neither** endpoint corrected.
The incoming sphere mass is zero at all R15 poses vs .00183623 at
M192. There is no R15 sphere light there to refine.

The 321 corrected sites cost 2,008 sphere and 2,010 floor shades,
192,020 sphere box and 125,308 leaf face visits, no centroid
fallbacks. Four lanes on those sites used 10,272 shades and 220,860
triangle tests after collection. Different work, not a speed ratio;
add discovery, moments and guard. The reference, including clear
misses and neighbours, scanned 5,414,400 faces across poses and
retested 1,679,775 in bins. Retained index capacities peaked at
79,920 bytes excluding containers, copied vertices and world.
High vs low spatial sensitivity stayed below .00018 codes at either
clock. This is not a bound against continuous space or time.

## Minimal transport information

Use the ordered scene-only convention in
[the CPU control](../2026-12-20-temporal-light/mixed.cpp#L78):
each layer adds incoming transmission times opacity times shaded
radiance. Stop at opaque; take the film transform after integrating.
This is not a native half-precision or mixed-domain comparison.

Let S be the sphere indicator, C sphere colour, B the ordered
background without it, P the premultiplied front prefix and T its
remaining transmission. If the prefix is defined before either
choice, the exact mean radiance on a pixel-pose is

    E[P] + E[T S C] + E[T (1−S) B].

For a single full wave P = α W, T = 1−α with α the float .45.
The wave colour W can vary; its integral is needed but can be
taken independently. No wave colour can be read from opacity.
For the other two terms one needs conditional integrals, not a
single background sample inherited from the sphere side. First
moments suffice for affine light on each region, not for arbitrary
GGX or a discontinuous background stack.

A partial front wave with mask M has T = 1−α M. Even with constant
colours and E[S] = E[M] = .5, coincident vs disjoint masks differ
by .5 α (C−B) in magnitude per signed component, despite identical
marginals. One needs joint coverage E[MS] even in that toy case.
With varying light, use the corresponding weighted integrals; for
affine light, transmission-weighted first moments as well. If order
changes, split at order changes first. This applies across time too.
A full wave at one lane does not certify a whole-pixel prefix.

## Why f31 (190,122) is a useful discriminator

The following bounds are for this **one square**, not all refusals.
Use `13ff03c36:perf/tools/w3d/src/w3d.cpp` lines 92–100, 241–294,
374–386. Write θ = 81.5°…82.25°, h = (x−160)/focal, k = (y−90)/focal,
D = hypot(7.5,2), a = (7.5−2k)/D, b = (2+7.5k)/D. Parameterizing a
ray by increasing world Y gives

    dX/dY = (a cos θ + h sin θ)/(a sin θ − h cos θ) ∈ [.268,.293]
    dZ/dY = b/(a sin θ − h cos θ) ∈ [.420,.430].

Eye X ∈ [1.010,1.110], Y ∈ [7.417,7.432]. At Y=3, X ∈ [−.29,−.07],
Z≥1.294; wave height ≤1.234 including the grid step. At Y=2.5
Z<1.136. From Y=2.5 to 3 both wave slopes are negative (so too the
narrowed triangle edge slopes), and its height exceeds 1.2. Thus
one crossing, above every sphere point (Z<1.169). Down to Y=1.8
the sheet stays above 1.2, then the ray is below .841, below even
the global minimum. There is no second wave. The other high
objects are out of this front interval and the low axes cannot
intervene. This agrees with opening lane 2, depths 5.07192 then
5.38161, line 9.

Now extend every ray to Z=.55, ignoring the sphere. Here X lies in
[−.84,−.54] and Y in [1.10,1.27]. Relative to the torus centre take
v=(X,Y,−.75). The rotated axis n from Rodrigues' formula at
279°…283.5° lies in [.015,.045] × [.407,.430] × [.902,.914].
Thus |n·v|<.276 and the radial distance
sqrt(|v|²−(n·v)²) is between 1.40 and 1.698. Distance to the major
circle is below hypot(.276,.298)<.410, inside tube radius .45.

This survives triangulation: the torus parameter directions are
orthogonal, with speeds ≤1.85 and .45. Each triangle interpolates
three samples within one cell. Its distance from the smooth point
at the same parameters is at most
hypot(1.85·2π/384, .45·2π/192) plus vertex rounding, below .034.
The straight deformation to the closed mesh avoids the tested point,
so it stays inside. Eye and floor are outside (minimum torus height
above .24 even before accounting for the mesh's vertex interpolation).
All torus Y≤1.851, behind any sphere hit with Y>2.277. For Y≤3
the ray has X<−.07, missing the opaque axes, and the floor is finite.
The exposed path therefore has at least two torus crossings, **not**
a proof of exactly two, constant colour, or absence of other
translucent layers. The [mixed probe](../2026-12-20-mixed-rim/light.h)
resolves the actual ordered suffix and shades the wave separately
at each conditional centroid. This is a new test, not a result of
the isolated census.
