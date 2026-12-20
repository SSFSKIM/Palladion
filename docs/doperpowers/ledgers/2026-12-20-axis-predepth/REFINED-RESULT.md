# Refine rejected packets, then stop: the remaining switch is between pose cuts

**Keep the per-cell decision.** It recovered both measured flashes
while matching scalar-all eligibility. Retrying only refusals using
live masks took fewer box visits, plane transforms and support tests
than scalar retries on these inputs. That makes masks the stronger
work-count candidate, not a demonstrated runtime winner. Do not
generalize to all edges, use a scene Y rule, or change a preset.

Coordinator :350, Linux eng1, [recipe](REFINE.md) at
`cb090e2b79413b5f951cfd7f9354616b0cf65225`: **PASS**. Raw receipt
`6243e79d4a96c7f8535789045ca3fbfcd194ae13:docs/doperpowers/ledgers/2026-12-20-refined-time.counts`.
No new poses, no timing. Three frames at each width. Same eight
discovery poses, fixed four rays per pose, signed sweeps, virtual
lights and clipped M192 reference as the [joint run](ADJACENT.md).
The audit projected competitor boxes at all 8+192 times, including
neighbours (250,400 / 6,932,800 evaluated site-poses); zero overlapping
leaves or foreign first hits on evaluated rows. Unsupported neighbours
are **not** in those figures.

## Cost of exclusion

Totals include the initial packet pass **once** on each retry route.
Scalar-all does no packet work. A plane pair tests two endpoint
supports; transformed planes are 8 per scalar/coarse draw or 64 per
mask draw. The two retry routes and scalar-all agreed at every site.
Live bit × box counts in the mask retries equalled the scalar retries'
6,206 / 34,647 box visits, including their early exits.

| Width and route | Admitted | Floor corners | Transformed planes | Box visits | Plane pairs |
|---|---:|---:|---:|---:|---:|
| 320 packet | 795 | 200 | 3,696 | 1,384 | 4,028 |
| + scalar retry | 845 | 764 | 10,504 | 7,590 | 24,296 |
| + mask retry | 845 | 764 | 8,048 | 2,248 | 12,433 |
| 320 scalar-all | 845 | 3,744 | 76,768 | 28,315 | 82,155 |
| 1920 packet | 19,376 | 2,324 | 47,448 | 17,376 | 50,363 |
| + scalar retry | 19,492 | 6,168 | 80,904 | 52,023 | 167,219 |
| + mask retry | 19,492 | 6,168 | 63,896 | 20,050 | 70,753 |
| 1920 scalar-all | 19,492 | 81,348 | 1,738,544 | 557,563 | 1,572,703 |

At 1920, per-cell precision costs **2,674 more box visits** and
20,390 more support pairs over the original packet test. There are
27.8× fewer total box visits and 22.2× fewer support pairs than
scalar-all. The mask arm reindexes 10 / 58 packets containing
141 / 961 sites, uses 2,048 B of wall data per draw in flight and
reaches depth 18. Peak additional tile key + mask payload is 48 /
264 B before map nodes. Still charge sorting, mask construction,
binary searches, recursion, result sets and the shared 66,704,336 B
mesh/BVH payload. Counts do not include the separate projection
oracle, density of unrelated scene work or delivering pixels.

The 50 / 116 recovered pixel-frames contain 12.983 / 44.052 top
and 23.494 / 28.150 floor pixel-exposures by M192. Additional signed
updates: 1,146 / 1,412. Additional virtual shades: 82 / 145, taking
totals to 1,482 / 26,477 plus three shared dark terms at each scale.
At 320 the recovered sites needed one extra floor shade beyond
their eight-area support; the M192 audit independently found one
missed floor mass of about 1e−7. No new budget refusals. Do not
multiply all ribbon work by the number of policies: the comparison
uses one sweep over the superset, with no contribution between cells.

## Quality on matched and enlarged populations

Numbers compare packet-lit **with fixed fallback** to refined-lit on
identical sites within each row. RMS over signed component errors;
peaks are absolute components in continuous 0–255 film codes. Jump is
the difference of signed errors, not a change in adjacent pixel colour.

| Width, cohort | n | RMS packet → refined | Peak packet → refined | Better / worse |
|---|---:|---:|---:|---:|
| 320 recovered pixels | 50 | 5.87155 → .06232 | 25.49737 → .19395 | 49 / 1 |
| 320 expanded pixels | 845 | 1.42971 → .06606 | 25.49737 → .21784 | 49 / 1 |
| 320 original pairs | 738 | .38873 → .08946 | 7.34559 → .36751 | 13 / 1 |
| 320 added pairs | 24 | 9.78760 → .07198 | 35.69158 → .25655 | 23 / 1 |
| 320 expanded pairs | 762 | 1.77865 → .08896 | 35.69158 → .36751 | 36 / 2 |
| 1920 recovered pixels | 116 | 1.58608 → .06647 | 8.68370 → .21025 | 111 / 5 |
| 1920 expanded pixels | 19,492 | .13048 → .04561 | 8.68370 → .21025 | 111 / 5 |
| 1920 original pairs | 20,585 | .05816 → .05725 | 1.51731 → 1.03683 | 5 / 0 |
| 1920 added pairs | 69 | 1.53902 → .07018 | 6.92391 → .21072 | 65 / 4 |
| 1920 expanded pairs | 20,654 | .10623 → .05730 | 6.92391 → 1.03683 | 70 / 4 |

The two f51→52 witnesses themselves fell from **7.34559 to .26461**
at 320 (151,133), and **1.51731 to .02688** at 1920 (922,785).
Their f52 errors fell from 7.16119 to .06891 and from 1.51426
to .03129. Only 14 / 5 originally scored pairs changed. The large
expanded RMS improvement at 1920 is not the result on the original
pairs. Pixel misses over one rounded code fell 30 / 29 → 0 / 0.
Largest pixel losses were .00056 / .07262; largest expanded jump
losses .03720 / .07266. At 320 on recovered sites alone, the cheaper
eight-area `one` estimate actually beats swept-lit (.02898 vs .06232
RMS); admission and temporal integration are separate choices.

No old scored pair was lost. At 320 **8 additional pairs** lack an
isolated reference (4 ending at each frame), 8 of 770 attempted.
At 1920 **54 additional pairs** (39 then 15) join 30 prior refusals:
84 of 20,738. Distinct unavailable neighbour pixel-frames happen to
have the same counts here. They are unscored, not successes or zeros.
Scalar exclusion still refused 91 sites at 320 and 845 at 1920. The study
does not estimate full-clip quality, performance or a cost of zero
for the original renderer on declines.

## Why (649,1049) remains at 1920

The largest scored jump now ends at f52 (649,1049). Its inactive
f51 side had M192 top/floor 0/.192793426 and red error +1.037000261;
the active f52 side had 0/.9999394503 and +.000173750. Every inactive
scored neighbour passed scalar exclusion but was **not discovered**
(the driver checks this). No refinement of rejected packets can select
it. There is no missing intersection at a sampled pose: an end edge
passes across the entire square **between** two poses.

To see this use the [camera equations](ADJACENT.md#why-both-f52-hulls-must-refuse)
at f51, θ=111.5°+.75°u. At the horizontal top and floor crossings
respectively D(Y−3) at opening exceeds 50 and is below −230 over the
square. The derivative magnitude is (π/240)|DX| < 6 at either height
using |DX|<450. So every ray reaches the plane Y=3 between those
heights throughout. There, X increases along the ray; the visible
bar region is the end face if −e≤X≤e, otherwise here the floor.

For the right end boundary evaluate the affine form

    B(X−e) = U(3c−es) + J(3s−7.5+ec).

B is positive. The form decreases with raster x, increases with raster
y, and decreases in shutter time (differentiate with respect to θ).
At j=1 (111.6°) even the minimum at (650,1049) is positive, between
.2 and .5. At j=2 (111.7°) even the maximum at (649,1050) is below
−4. For the left boundary, B(X+e) stays positive even at the minimum
(650,1049) at close. Thus j=0,1 see **all floor** and j=2…7 **all
end**. R15 floor mass is 3/15=.2 even with exact area at those times.
This remaining error is a support limit of selecting only cells cut
at a sampled pose. The packet work cannot repair it, nor does this
example establish that every unchanged neighbour needs correction.
