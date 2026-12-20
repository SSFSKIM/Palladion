# Packet exclusion and moving cuts: where the quality improvement stops

**Keep the swept correction with a light for newly exposed floor.
Refine rejected packets before doing more lighting work on accepted
pixels.** At 1080p this corrected 19,376 pixel-frames with RGB RMS
.04546 and peak .20585, using 215 extra floor light evaluations
over the one-shade budget. The largest adjacent change still had
1.51731 codes of error. At 320 the corresponding peak was 7.34559.
[Both peaks](NEIGHBORS.md) are changes of eligibility: the bar cuts
were found at both times, but one endpoint kept fixed lanes after
a packet rejection. This is not a promise about a full shot.

[Joint source and definitions](JOINT.md), 469cdf7db, coordinator's
Linux CPU run under the same C++20 settings as the original arm.
Receipt `4bdc80606a9726eb2e33c1d5e24eb3b1bc9dfa9e:docs/doperpowers/ledgers/2026-12-20-packet-time.counts`.
All controls passed. Mesh-only W-3d at f50–52. Same M192 and eight
R15 nodes; no new reference samples or rerun. Units below are
continuous 0–255 codes after film. Byte counts are pixels where
**some** rounded component missed by **more than one**.

## Paired results

| 1920, 19,376 admitted | RMS | peak | bytes | adjacent RMS | adjacent peak |
|---|---:|---:|---:|---:|---:|
| Fixed 32 lanes | 1.41497 | 24.59472 | 4,597 | 1.59679 | 24.59471 |
| One shade per R15 lit region | .55708 | 6.25849 | 894 | .62023 | 6.32102 |
| Sweep, original budget | .12883 | 5.42250 | 34 | .13997 | 5.44424 |
| Rescue first seven gaps | .05742 | 1.79800 | 4 | .06965 | 1.79798 |
| Sweep, pay missing light | .04546 | .20585 | 0 | .05816 | 1.51731 |
| Clipped R15 RGB | .55250 | 6.25748 | 884 | .61342 | 6.30098 |
| M192 masses, same anchor light | .03054 | .10616 | 0 | .04209 | 1.51641 |

| 320, 795 admitted | RMS | peak | bytes | adjacent RMS | adjacent peak |
|---|---:|---:|---:|---:|---:|
| Fixed 32 lanes | 1.87694 | 11.46596 | 283 | 2.10617 | 13.27473 |
| One shade per R15 lit region | .09386 | .53618 | 0 | .39682 | 7.22773 |
| Budget or rescue | .06627 | .21784 | 0 | .38873 | 7.34559 |
| Sweep, pay missing light | .06629 | .21784 | 0 | .38873 | 7.34559 |
| Clipped R15 RGB | .08168 | .53516 | 0 | .39165 | 7.22269 |
| M192 masses, same anchor light | .01987 | .08121 | 0 | .37792 | 7.16604 |

The earlier guard admitted 328 / 9,061 pixel-frames, all retained
with the original fixed, one and budget metrics. On the **additional**
467 / 10,315, fixed→lit RMS was 1.90166→.07061 / 1.46130→.04692.
They account for 60.3% / 56.8% of the net squared-error reduction
by n × difference of squared RMS. If the rest of the raster stays
identical, total raster MSE per channel drops .016188 / .006230
code²; absolute full-image RMS is unknown. At 320, five extra
floor shades do **not** improve on budget, even though both beat one.

Losses remain. At 1920, lit improves 15,067 sites and worsens
4,235 against one (74 ties at 1e−6). Worst increase .11229 f50
(893,821). At 320, 524 improve, 271 worsen, worst increase .12578
f51 (151,134). On admitted pixels only, lit versus anchor192
RMS .05445 / .02162 isolates mass substitution with the anchor
rule held constant; anchor192 itself still misses by .01987 /
.03054. At 1080 smooth shading is now comparable in scale to the
mass error. Do not add RMS values; signed errors can cancel.

## What the tail exposed

The 81 original-budget refusals at 1080 all lack **floor**, not
top. Of these, 76 were on the old guard. Although just .42% of
admissions, they contribute 87.6% of budget squared error and all
34 byte misses. No simplex errors. No first-seven-gap rescue needed
an unsupported light above threshold. On those same 81 pixels:

| Arm | RMS | peak | bytes |
|---|---:|---:|---:|
| Budget, revert whole pixel | 1.86473 | 5.42250 | 34 |
| Rescue, hold only tail | .54384 | 1.79800 | 4 |
| Pay missing light | .06859 | .13465 | 0 |

At the [original peak](RESULT.md), f52 (678,1011), R15 masses
(top, floor)=(.03883271,0), refined (.02144339,.00278387),
M192 (.02131392,.00280749). A missing floor of just .00278
caused budget to **discard the much larger top correction**.
The error goes 5.42250→.83474 with rescue, then .06576 with
the floor light. The largest missing mass, .00622734 at f50
(680,1051), is a different site. Charging **all** missing lights
includes 134 smaller cases previously assigned to dark. There is
no paid-only-on-81 arm in this comparison.

## Cost and transfer

All numbers below are three-frame counts, not timings. Include the
guard even where it fails. Include the original ordinary path on
declines. The candidates share fixed input geometry and camera
assumptions, not a measured ability to skip the existing render.

| Work | 320 | 1920 |
|---|---:|---:|
| Discovered / packet rejected | 936 / 141 | 20,337 / 961 |
| Packet queries / box visits / plane pairs | 50 / 1,384 / 4,028 | 581 / 17,376 / 50,363 |
| Edge pieces / uncut pose completions | 10,342 / 1,129 | 60,834 / 117,415 |
| Swept triangles / row clips | 2,132 / 9,596 | 11,408 / 57,815 |
| Swept cell clips / admitted updates | 17,660 / 14,355 | 119,681 / 105,224 |
| Fixed lane shades on admitted sites | 25,440 | 620,032 |
| Anchor / additional lit / shared dark | 1,395 / 5 / 3 | 26,117 / 215 / 3 |

Per frame also charge 64 original projections plus the 64-vertex
replay in this diagnostic, incidence and map work, sorting, masks,
light resolution and any opening/identity requirements. The
virtual shade count can replace fixed shading **only** if earlier
work can be avoided; as an add-on both are due. The forward
exclusion audit found zero unresolved leaf contacts across 200
poses/frame, independently checked floor corners and included
all neighbour partners. Maximum disagreement with triangle
clipping at the candidate times <6e−13 in area. Additional scalar
neighbour checks, 13,184 / 484,256 fixed neighbour rays, clipped
lights and anchor192 are diagnostic work. The 738 / 20,585 scored
adjacent pairs exclude 0 / 30 without a certified partner.

The scalable unit is a **persistent visible boundary with bounded
motion and accessible light on either side**. Packet rejection
works cheaply where projected competitors are sparse. It cannot
clear a rectangle crossed by a real foreign surface even if a
particular pixel inside would clear. The independent derivation at
`31ebb7048:docs/doperpowers/ledgers/2026-12-20-axis-predepth/ADJACENT.md`
locates real wave intersections inside both rejected hulls. Individual retry on rejected
cells can address that grouping error, not actual overlaps, missing
normal partitions, unknown light or motion absent from the input
poses. The earlier scalar experiment at
`2892149ee:docs/doperpowers/ledgers/2026-12-20-axis-predepth/RESULT.md`
admits at most another 50 / 116 cells with that exact gate. Use a
bounded refinement path; do not charge all 15,163 adjacent scalar
audits as a necessary production pass. In genuinely overlapping
areas either prove and integrate the joint visible layers, including
their order, or retain the general renderer. The bar trajectory,
constant dark term and virtual floor light are not such a proof.
