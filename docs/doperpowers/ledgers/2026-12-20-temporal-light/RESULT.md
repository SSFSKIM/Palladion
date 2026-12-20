# One eight-pose clock for visible lighting and moving boundaries

**Carry R15 into a complete-shot comparison.** Keep the opening
and put the other seven poses at 2j/15 of the shutter with weights
(1,2,…,2)/15. No per-pixel routing. It removed the large lighting
bias on the tested interiors while outperforming the cubic version
on total silhouette RMS in eight of nine frames. Cubic weighting
is measurably better on the hardest lights, but here the remaining
R15 lighting error is already below .056 code on four-lane interiors.
This is a recommendation for the next comparison, not a new preset.

[Lighting source](shutter.cpp) `3d86c0f45` passed on the advisor's
serial CPU run. First pin `093297263` failed to compile at
swept.h:42 (`unit` undeclared); the sole source correction was
`normalize`. The independent silhouette comparison is
`3ad07d043:cpp/render/view3d/tests/placement/silhouette`.
Both receipts are preserved under
`f9ff4339b:docs/doperpowers/ledgers/2026-12-20-` with suffixes
`temporal-light.counts` and `silhouette.counts`. Same clocks,
different targets. Untimed, CPU C++20 -O2 -fno-fast-math
-ffp-contract=off. [Methods and reproduction](README.md).

## Which results actually isolate shading?

Of 1,020 pixel-frames, 361 were empty on every sampled clock,
99 failed the sampled stack/normal condition, 41 passed that
condition but failed the [swept check](swept.h), and 519 passed
both. Of the last group, 298 were floor alone and **221 were
nonfloor interiors**. Across all 519, 348 changed triangle,
171 did not, 65 included the torus. No inference that the remaining
shot has these proportions. The fixed screen grid and hard tracks
are not a uniform population. The sweep covers the five *rays*,
not every point between them. Declines are not proof of aliasing.

The table is four standard lanes, actual hit shading, lane means
integrated in scene light before AgX, compared with the same
positions at 192 temporal midpoints. Values are **RGB RMS / peak
absolute component / adjacent signed-error RMS**, continuous 0–255
codes. Each column uses the same sites and within-series adjacent
pairs for all rules.

| rule | 320 designated 19 / 11 pairs | 320 held 88 / 65 | 1920 designated 13 / 10 | 1920 held 101 / 73 |
|---|---|---|---|---|
| U8 | .54646 / 1.56014 / .65940 | .08950 / .53349 / .07279 | .63013 / 1.85887 / 1.00209 | .08973 / .55797 / .07457 |
| U8C | .00296 / .01410 / .00194 | .00144 / .01329 / .00237 | .00214 / .00709 / .00241 | .00050 / .00468 / .00078 |
| R15 | .01725 / .04179 / .02198 | .00324 / .01864 / .00261 | .01932 / .05577 / .02922 | .00322 / .02000 / .00269 |
| R15C | .00049 / .00232 / .00048 | .00026 / .00254 / .00042 | .00040 / .00126 / .00045 | .00045 / .00469 / .00077 |
| Mid8 | .00443 / .01104 / .00913 | .00040 / .00392 / .00064 | .00398 / .01417 / .00626 | .00021 / .00164 / .00027 |
| M96 | .000023 / .000063 / .000046 | .000003 / .000024 / .000004 | .000022 / .000075 / .000035 | .000002 / .000019 / .000003 |

M96 vs M192 was below .000075 peak on these four-lane interior
panels. This is a sensitivity check, not a bound. U8 missed by
more than one continuous code at 10 of the 32 designated interiors
and more than one **rounded byte** at five. The four alternative
rules had zero such misses on the 221 interiors. Do not infer
equal output bytes. Centre rays alone support the same distinction:
at 1920 designated sites U8 peak 1.86526 vs .05636 R15 and
.001465 R15C. Floor-only four-lane U8 peaks never exceeded .00164;
do not dilute the nonfloor result by pooling.

**Which term moved?** At f17 (810,365), 1920, the sampled draw
mask is just the translucent torus. U8 four-lane total miss
1.85887, at that same site substituting only the U8 specular
term into the dense integral misses by 1.90422. Changing only
the non-specular term peaks at .11775 over that entire panel.
At f83 (174,77), 320, total 1.56014 and specular substitution
1.63398. The terms partly cancel; don't add absolute errors.
By contrast on the two held panels U8 specular-only RMS is
.02492/.02728, non-specular .08479/.08466. At 1920 f43
(800,405) the .55797 total peak accompanies .55279 non-specular.
Correcting specular alone is not a defensible general policy.

## Rejects, work and a weak adaptive case

U8's own stack/normal gate appeared stable 563 times. Three fail
on other sampled clocks and 41 more decline the sweep. A practical
R15 screen using its own four lanes only routed 561 to cubic:
42 without the joint interior check, including one mixed case.
The other 519 coincide with the accepted population. This screen
cannot be called a certificate. It pays 32,640 stack observations
(maximum twelve layers), signature retention and a second weighted
sum or deferred reduction. On held 1920 mixed cases it matched
R15 RMS .56481 and peak 3.14158, not a reason to implement it.
On designated 1920 mixed cases it changed 1.41093 RMS to 1.41083
with unchanged peak. Don't add a decision stream for this.

Four-lane mixed RMS U8 → R15 on the four panels in table order:
1.40386→.50028 (7 sites), 1.40548→.24392 (54), 5.54145→1.41093
(4), 1.68522→.56481 (34). **Here the reference is fragile.**
At f11 (800,405) 1920 the R15 peak 3.14158 has M96–M192
difference .99402. R15C's held 1920 RMS .63299 is higher
than R15's, with the same peak. These numbers cannot isolate
lighting, nor settle small differences between clocks. A real
failure for any apparent-stability story is f51 (936,405) at
1920: the sampled coherence test across clocks fails and all
five rules miss the four-lane time integral by .888–.900 despite
a .0000073 or smaller M96–M192 difference at that site.

**Matched work.** For each of U8, R15 and Mid8, 4,152 accepted
pixel-poses meant exactly 7,016 centre shades or 28,064 lane
shades. Each cubic variant reuses its own base observations.
Unique lane faces differed (15,044 / 14,998 / 14,992), so the
equal-shade claim is not about a pixel-rate rasterizer. Across
*all* sites there were respectively 48,428 / 48,423 / 48,422 lane
shades and 1,218,665 / 1,218,090 / 1,219,985 triangle tests
including the centre diagnostic. Mid8 separately charged 1,020
unlit opening queries (150,775 tests), not a free opening pick.

The shared mesh/BVH vectors were 66,704,336 logical bytes, not
peak memory. The M192 oracle alone charged 29,276,155 triangle
tests. The evaluation-only sweep charged 507,434 ray bins,
54,148,043 box tests, 13,410,522 triangle visits and 40,147,035
edge tests; it stops on first decline per site. Do **not** put
that work in a production selector. No timing, spill or delivery
improvement follows from these counts.

## Reconcile with the geometry control

Cinematic-rendering measures coverage **fractions** of the original
moving sphere mesh, not RGB on the same pixels. At f17, 1920,
3,921 boundary sites:

| clock | area time RMS | four-point total RMS | adjacent total RMS |
|---|---:|---:|---:|
| U8 | .055501 | .056788 | .057134 |
| U8C | .026707 | .030407 | .030196 |
| R15 | .006737 | .015095 | .014945 |
| R15C | .007763 | .015619 | .015457 |
| Mid8 | .004342 | .013917 | .013965 |

Total compares four-point coverage to M192 area; time compares
integrated areas at both rates. The adjacent metric uses the
union of the two frames' boundary sets. R15 improves total RMS
against U8 in all nine frames and all six adjacent comparisons.
R15C improves the time-only term at f31 and f51 (320), yet its
total RMS is worse in eight frames out of nine; f50 is the
exception. Even R15 keeps the f17 .130110 total peak at (830,812).
The observations share neither units nor sample populations with
lighting. Do not multiply one RMS by the other or invent a
combined quality score.

**What changes the decision.** The large U8 temporal lighting
loss is real even with continuous hit ownership. R15 addresses
both sides without changing the number of opening-preserving
poses. R15C is a strong smooth-light control, but a poor reason
to spend a new adaptive pass. Mid8 merits comparison if the extra
opening visibility is available anyway. Next test the *same*
moving boundary with actual coloured foreground and background,
all accepted layers, native pixel-rate attributes and existing film
runs. Separate spatial coverage and temporal light **before**
ranking the mixed result. Neither study measures that joint RGB
quantity. For the remaining clock trade see [the analytical
frontier](FRONTIER.md); the 1/420 endpoint transfer is not a
measured arm.
