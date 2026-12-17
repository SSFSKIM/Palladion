# Integrate memberships, not marginal coverage

**Reject the independent opacity correction.** It removes the error
on one edge and tracks a fade continuously. But inserting an invisible
black edge on black changes a white foreground by 46 codes, and splitting
one translucent drawing into two coincident drawings changes it by 11.
Neither happens with a fixed 64-point policy or with joint area.

[Private CPU probe](joint.cpp) at `eff6790b8`, guest [runner](probe.sh)
at `24a90a1e3`, argument `joint`, GCC 11.4. A synthetic unit pixel,
opaque black base, scalar encoded source-over in double. Not Q24, not
an engine capture, not interchangeable with any existing render key.
The geometry is a full fill or one side of a y-monotone graph, with
all knots strictly between the vertical pixel borders. The earlier
[arc](phase.md) is adapted to integer endpoints at y=0,1024; do not
substitute its old mask count.

## Why the cheap approximation fails

Interpret a source with straight colour c and opacity a as an opaque
source independently included with probability a. Correct the raw
sample estimate **only** for outcomes with one active nonuniform edge
since the most recent included uniform fill. Averaging those outcomes
does not require enumeration. Let P be the probability of no such edge,
B the unnormalized base colour on those outcomes, D the accumulated
correction. Start at (1,0,0). With t = 1−a and e = analytic coverage
minus point population, update simultaneously:

* uniform: (a+tP, ac+tB, tD);
* edge: (tP, tB, tD + ae(Pc−B)).

The probe checks D against explicit subset enumeration through depth 8.
The approximation is in the choice of outcomes, not that recurrence.
An invisible edge uses up the one-edge condition. Splitting coincident
draws misses the correction on joint inclusion, probability a1×a2.
The fade control places a uniform black cover between the invisible
edge and foreground, changing opacity from the previous float below 1
to exactly 1. A hard last-opaque selector would jump 179→133; both
correction and joint integral stay at 133. Fade alone would have passed
the wrong idea.

## Alternative: integrate once per boundary fragment

A bit word identifies the exact ordered subset of draws covering a
point. Its area is independent of the palette. Compile a sparse map of
word → area, then evaluate each nonzero word in draw order and weight
its result. Coincident layers are still separate paints. The point
queries (including labelled alpha) remain point queries.

Within each y slab the right pixel border gives weight 1 to the final
membership, scaled by slab height. Across all slabs here that word is
constant. For each internal edge, order its intersections with other
edges using integer fractions. Start with the membership just to its
left. Until the next intersection, **add** the integral of x dy to
that word and **subtract** it from the word with this edge toggled.
Crossing another edge toggles the corresponding bit in the running
word. The integral is just trapezoid width times height. At any y,
each interval width is the difference of its two endpoint positions:
all boundary contributions telescope. Equal lines use draw order to
make zero-width intermediate states cancel. No global arrangement or
all-pairs order at each y breakpoint is needed.

The independent control recursively splits convex polygons in draw
order, measures each leaf by triangle areas and checks each word and
final value. It uses no pairwise edge events. The sample control also
interns *distinct* point words; counting 64 full blends instead would
weaken it. Numerical cancellation of signed terms and test-only
near-zero pruning make this a proof of concept, not exact predicates
for tiny arbitrary slivers.

## Cost and losing case

1,024 pixels at each random depth, four independently generated
palettes per pixel, plus a 48-line crossing stress. Uniform layers,
duplicate lines and both orientations included. The four evaluations
reuse geometry; a geometric change invalidates the book. No claim of
improvement over a paint-specific opaque cut. Values below are totals
per depth; the last row is **one** pixel.

| Layers | Directed pair tests | Event comparisons in sorts | Signed updates | Joint / sample words | Blends per palette joint / sample |
|---|---:|---:|---:|---:|---:|
| 2 | 1,676 | 0 | 5,102 | 3,101 / 2,974 | 3,265 / 3,139 |
| 4 | 9,818 | 3,289 | 16,400 | 6,538 / 5,691 | 14,036 / 12,301 |
| 8 | 45,456 | 30,665 | 53,872 | 16,521 / 11,552 | 71,411 / 50,292 |
| 16 | 195,074 | 244,506 | 200,196 | 52,537 / 23,437 | 456,517 / 205,075 |
| 48 | 2,256 | 9,997 | 4,120 | 1,077 / 25 | 23,407 / 586 |

Worst scalar difference to clipping under 1e−11 in 20,484 evaluations.
At depth 2 the correction improves mean absolute error from 0.853 to
0.323 code, yet worsens 333 of 4,096 cases. At 16 it only goes from
0.856 to 0.796. Joint weights can represent regions missed entirely by
the point pattern. In the stress pixel they require 17,232 bytes even
at 16 bytes per entry before map overhead, vs 400 at the same stride
for sampled words. Signed updates are map accesses, not comparable in
cost to side tests. A raw mask compiler need not test 64 points
independently either. Test **shallow** multiple-edge pixels on captured
geometry before attributing any product value to this.

## Output

```text
one mask=179.297 prob=132.903 joint=132.903 packed=179/133/133
invisible mask=179.297 prob=179.297 joint=132.903 packed=179/179/133
single75 mask=134.473 prob=99.677 joint=99.677 packed=134/100/100
split50 mask=134.473 prob=111.276 joint=99.677 packed=134/111/100
nearOpaque mask=179.297 prob=132.903 joint=132.903 packed=179/133/133
opaque mask=179.297 prob=132.903 joint=132.903 packed=179/133/133
partition mask=255 prob=255 joint=255 packed=255/255/255
cutSwitch=179->133
n=1 pixels=1024 dense=0 tests=0 events=0 sort=0 fragments=895 updates=1790 peakMap=2 maxAtoms=2 clipVertices=3580 pointTests=57280 atoms=1919/1919 blends=1024/1024 edits=4096 peakRef=0 rawMAE=0.611067 probMAE=0 rawMax=6.42014 probMax=0 win=3135 loss=0 outside=0
n=2 pixels=1024 dense=0 tests=1676 events=716 sort=0 fragments=2551 updates=5102 peakMap=4 maxAtoms=4 clipVertices=10692 pointTests=117440 atoms=3101/2974 blends=3265/3139 edits=4096 peakRef=1.66533e-16 rawMAE=0.852796 probMAE=0.323292 rawMax=8.79806 probMax=7.82434 win=3459 loss=333 outside=0
n=4 pixels=1024 dense=0 tests=9818 events=4804 sort=3289 fragments=8200 updates=16400 peakMap=11 maxAtoms=11 clipVertices=38724 pointTests=233600 atoms=6538/5691 blends=14036/12301 edits=4096 peakRef=2.22045e-16 rawMAE=0.968833 probMAE=0.714726 rawMax=8.6797 probMax=8.676 win=3181 loss=768 outside=0
n=8 pixels=1024 dense=0 tests=45456 events=21564 sort=30665 fragments=26936 updates=53872 peakMap=34 maxAtoms=32 clipVertices=176569 pointTests=465984 atoms=16521/11552 blends=71411/50292 edits=4096 peakRef=4.44089e-16 rawMAE=0.870929 probMAE=0.79144 rawMax=9.79514 probMax=9.78578 win=2709 loss=1112 outside=0
n=16 pixels=1024 dense=0 tests=195074 events=94878 sort=244506 fragments=100098 updates=200196 peakMap=111 maxAtoms=107 clipVertices=1066359 pointTests=933248 atoms=52537/23437 blends=456517/205075 edits=4096 peakRef=5.55112e-16 rawMAE=0.856305 probMAE=0.796194 rawMax=9.23134 probMax=9.23134 win=2451 loss=1147 outside=0
n=48 pixels=1 dense=1 tests=2256 events=2256 sort=9997 fragments=2060 updates=4120 peakMap=1077 maxAtoms=1077 clipVertices=65051 pointTests=3072 atoms=1077/25 blends=23407/586 edits=4 peakRef=5.55112e-16 rawMAE=0.825466 probMAE=0.825466 rawMax=1.39529 probMax=1.39529 win=0 loss=0 outside=0
```
