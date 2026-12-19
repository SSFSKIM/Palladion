# Reusable visibility for translated blockers and edited light boxes

**Cache joint mask products by relative integer displacement, not
shadows per receiver, frame or lamp.** In this bounded domain an
arbitrarily translated rectangle needs at most four continuous
rectangle sums. Fractional parallax is exact. The strongest fresh
rival builds the same prefixes only on the small region touched
by today's light; that can win for many edits.

This is a new analytical visibility fixture. At source pin
`60a36a37b`, `shaders/tier1/tier1_geometry.slang:64–95` evaluates
directional lights without blocker queries. This is not time
removed from that path. No new authoring is needed for the
experiment: the blockers can be ordinary opaque rectangular mesh
panels with holes; the finite light is the same kind of diagnostic
plane as in [SHEETS](SHEETS.md). Exact here means geometric visibility,
**not** exact BRDF integration, native floating-point agreement, or
an accelerated version of current production lighting.

## Inputs and one-time discovery

Receiver r on z=0; emitter point e on z=H. Two parallel, thin
screens at heights λ_i H with 0<λ_i<1. At pose t each translates
by b_i(t) parallel to itself. Arbitrary animation of those two
translations is allowed; evaluate at the requested pose, never
interpolate a shadow in time. Each is a finite **geometric** array
of constant square cells, visibility 0 or 1. Match cell widths
λ_i P so both project to pitch P on the emitter. Include the
grid origin in b_i. Restrict queries to rays within both declared
grids (or pad with the true exterior visibility over the domain).
All blockers affecting a ray must be accounted for.

For a supplied list of opaque grid rectangles, mark four corners
in an integer difference grid per rectangle, scan both axes and
test zero coverage. This resolves overlaps without sorting. For
mesh inputs certify rectangular pairs (coplanarity, consistent
axis-aligned corners, shared diagonal, exact grid coordinates,
complete coverage of input primitives) and rigid translations or
decline. A prescribed consecutive triangle pair layout makes this
linear in triangles; discovering mates on arbitrary meshes costs
extra and need not succeed. Do not quantize unrelated geometry to
make this work. In the worst cell-by-cell 256² construction on
two panels, budget up to 262,144 triangles checked, 524,288
corner increments, two 257² grids scanned twice (one 264,196 B
int32 scratch can be reused), 16,384 B total packed binary masks.
If the cells are already supplied, no triangle pass is needed.
A constant per-cell transmission works too with different arithmetic.

## Reduction

Let u=e/P. The ray crosses each screen at (1−λ_i)r+λ_i e. Its
cell coordinates are u+a_i, where

    a_i = ((1−λ_i)r−b_i(t))/(λ_i P).

Take x=u+a₁, δ=a₂−a₁=d+f with integer floor d and 0≤f<1 on
each axis. At x=i+s, i=floor x, the joint transmission is

    A[i] B[i+d+q],   q_j = 1 if s_j ≥ 1−f_j, else 0.

This gives an O(1) point test for arbitrary moving point samples.
For a directional light use the intersection of the ray with
z=H as e, if upward and in support. Point boundaries use the
same half-open rule in direct and replay. Two mask fetches beat
any integral table for a single ray; keep the actual directions
and shading order for a finite estimator.

For an **area** query precompute, for each needed integer shift k,

    C_k[i] = A[i] B[i+k],    S_k = 2D cumulative sum of C_k.

Each of the four q choices occupies a rectangular phase inside
every unit cell. Per axis q=0 uses [0,1−f), q=1 uses [1−f,1).
Write its origin o and length l. Skip zero lengths. Remove gaps
between these pieces and stretch to whole cells by mapping any
rectangle endpoint z in x coordinates to

    h_q(z) = floor(z) + clamp((fract(z)−o)/l, 0, 1).

Evaluate the rectangle at these remapped endpoints in S_(d+q)
by inclusion-exclusion of four bilinearly interpolated prefix
values. Multiply by l_x l_y and sum over q. Divide by original
rectangle area in cells for mean visibility, or multiply the sum
by P² for visible emitter area. Each covered slice maps affinely
onto its matching cell and gaps collapse to zero measure.
Bilinear interpolation of cumulative area is exact for a
piecewise constant cell, not a filtered shadow approximation.

For fixed-point offsets avoid division by l: use weights l−c,c
on the adjacent integer prefixes, c=clamp(fract(z)−o,0,l);
the omitted denominator cancels the area multiplier. Use wide
signed products. With 16 fractional bits and N=256, each weighted
corner is at most 2⁴⁸ in area units; even summing the 16 signed
corners fits int64. This assumes coordinates are exact on that
grid, not that rounding an arbitrary projection is safe.

**Checks by construction.** Equal even-column openings on a box
of whole two-column periods transmit 1/2 at δ=0 and zero after
a one-cell shift; both individual means stay 1/2. At δ_x=1/4,
box x=[.5,2.25], unit y within support, open intervals are
[.5,.75) and [2,2.25), mean **2/7**, not 9/49 from the two
separate means 3/7. Translate indices by an even number if
padding is needed. The remap keeps .25 from each of the two
even cells. Negative displacement uses floor, not truncation.
These witnesses falsify both multiplying average shadows and
assigning one rounded translation to the pair.

## What it buys, and when not to retain it

Use λ₁=1/2, λ₂=3/4. Per axis r/P ∈ [−2,2], panel translations
after dividing by λ_i P within ±1/4 cell, aligned base origins.
Then δ ∈ [−11/6,11/6], so d+q ranges from −2 through 2.
The same **25** products serve every pose and any rectangle in
support. At two 256² masks:

* Full build: 1,638,400 product cells plus horizontal and
  vertical scans, 6,604,900 B including zero borders at 32 bits.
  Set unused out-of-range cells to a defined pad; never query
  them as if covered. No per-pose or per-receiver table.
* Query: two affine offsets, floors, phase weights and up to
  16 weighted corners, ≤64 prefix reads and corresponding
  arithmetic. At 1,536 receivers × four poses as in the
  [floor archive](SHEETS.md), ≤393,216 32-bit reads per lamp
  revision (1,572,864 logical bytes before reuse). No sorting,
  mesh traversal or resampling on a hit. These are **modeled**
  counts for new screens, not measurements on W-3d geometry.
* Direct joint integration of a 64×64-cell box visits 4,096
  to 4,225 A cells per query, up to four intersected B cells
  each. A much stronger direct control packs aligned rows in
  words: up to 4×65=260 clipped row ranges per query, at most
  1,597,440 total; per range shift and AND the two masks, count
  full bits and weight at most two x end cells and the row
  fraction. A 65-cell range intersects at most two 64-bit words
  in each input. Empty ranges and coherent repeated rows can
  reduce this. Comparing these visits to prefix loads is not
  an instruction or throughput ratio.
* Strong fresh batch: for one common edited box the union of
  A coordinates spans ≤68.5 cells per axis, touching ≤70.
  Construct just these prefixes, even for all 25 shifts:
  ≤122,500 cells, ≤504,100 B. Same query cost. That budget
  fits **13** fresh builds inside the full build's cell count.
  Repeated identical or overlapping lamps favour memoizing
  local products instead. Do not infer a universal 14-edit
  crossover: actual distinct shifts, overlaps, traffic and
  available memory decide it.
* A smaller exact binary option: store a prefix at integer
  corners with either coordinate divisible by eight, omit the
  zero axes, and keep each 8×8 bit tile. For other integer
  corners (i,j), round down to (i₀,j₀). Add S(i₀,j)+S(i,j₀)
  minus S(i₀,j₀) and popcount the masked sub-tile. Per shift
  32×(512−32) stored prefixes plus 1,024 words, total
  1,740,800 B for 25 shifts. More reads and bit arithmetic;
  not a claim that compression improves time.

**Negative.** Allowing every nonempty 2D displacement produces
511² tables. Even trimming each to its actual overlap, the
product cells sum to (Σ_d (256−|d|))² = 256⁴, 16 GiB at four
bytes **before** borders. Rolling, warped or independently
scaled screens do not admit the same four phases. A third
moving grid increases the number of relative shift combinations;
fixed-depth, pitch-matched, parallel translations are material
assumptions. Sampled arbitrary visibility can still use point
tests, but a generic triangle shadow cannot be replaced by a
snapped mask. A changed cell invalidates its affected products
and prefix suffixes; an uncovered receiver requires a fresh
in-domain check. Retain original geometry or a direct path
for declines. Eviction cannot select a different estimator.

**Decision.** Promote the relative-coordinate factorization
for translated panels and the exact point branch for sampled
lights. Use local joint prefixes first for a finite uniform
visibility query. Retain the full bank only for a demonstrated
spread of repeated queries with bounded shift support.
Integrating a textured emitter, inverse-square factor or GGX
against the mask is separate. Neither a visibility fraction nor
a mean per screen is an exact radiance replay.
