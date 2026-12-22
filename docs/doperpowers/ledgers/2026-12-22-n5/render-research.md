# N5: what crosses an isolated group's edge

**Reasoned: (a), pack fragments for every complex pixel.** A lone edge
in a child still needs its mask when a parent edge meets it. Keep its
coverage independent of paint and parent demand.

**Measured counts:** selective flattening (b) saves only 2.9% / 1.7%
of packed bytes on W-illus at 1080p / 4K. Always flattening (c) saves
4.7% / 2.3% but brings seams back. Revisit (b) if device gains including
classification, packing and reads justify the extra context.

## What can be averaged?

**Read: root I4 and 5bbf22547, G2 model.cpp:290–370,885–904.** The
64 points estimate 2D antialiasing coverage. Average premultiplied
**sRGB-encoded** RGBA by fragment population at 2⁻²⁴ before background:
half-covered white on black reads 128, not 188. 3D light and shutter
averages stay display-linear. Neither area nor six-slot colour replaces
the four exact alphas.

**Reasoned.** For uniform D, `mean(C + (1−α)D) = mean(C) + (1−mean(α))D`.
So test (b) only for normal over: uniform surroundings below **and above**
(no other edge or clip even through ancestors up to the next resolve),
affine readers, mean in that same space. A later edge could select the part
averaged away. Do not generalise to averaging after decode, nonlinear blends
or point-colour consumers.

**Measured control.** Two opaque half-pixels with red words 1 and
131583 under uniform half-opaque black yield 32897 after over then mean,
32896 in reverse: codes 1 and 0. Thus (b) can define a function, not
substitute byte-for-byte for (a).

## CPU model, frame 0

**Measured**, one CPU thread. W-illus: 10,055 draws, 4,890 centre
gradients, 52 layers including 9 blurs, 41 shadows and two clips.
F-abut: isolate each even-index draw at opacity one (544 children).
Compare a/b/c using G2's six slots to **uncapped on identical hybrid
coverage**, not continuous geometry: split masks without merging, fixed
over on each, verify a partition of all 64 lanes. Same paints, promotions
and filters. Peak = max absolute RGB8 channel difference.

| Frame | Arm | Fragment pixels / handed pixels | Packed MB incl. index | RGB8 errors (of which >1) | Worst group edge, reference → arm |
|---|---|---:|---:|---:|---|
| W-illus 1080p | a | 284,831 / 11,445,851 (2.49%) | 192.27 | 109 (48) | 7 at 1382,739: 157,166,180 → 150,162,175 |
| | b | 87,581 (0.77%) | 186.70 | 109 (48) | same |
| | c | 0 | 183.32 | 2,665 (1,387) | 35 at 1632,702: 141,76,61 → 106,63,70 |
| W-illus 4K | a | 554,996 / 45,702,878 (1.21%) | 749.20 | 74 (39) | 8 at 875,494: 185,224,191 → 193,228,197 |
| | b | 100,766 (0.22%) | 736.74 | 75 (39) | same |
| | c | 0 | 731.97 | 2,576 (1,350) | 36 at 299,1450: 190,169,162 → 154,139,144 |
| F-abut-white 1080p | a,b | 115,371 / 1,983,079 (5.82%) | 35.93 | 0 (0) | exact, including fixed words |
| | c | 0 | 31.77 | 94,644 (94,634) | 83 at 1717,212: white → 172 grey |
| F-abut-color 1080p | a,b | same as white | 35.93 | 0 (0) | 15 pixels off by one fixed unit |
| | c | 0 | 31.77 | 94,645 (94,629) | 71 at 1792,275: 228,200,44 → 162,129,28 |

**Measured.** A vs B: 28,080 / 60,511 fixed pixels differ by ≤3 units;
zero / one RGB8 pixels by ≤1 code. A had 2,688 / 2,209 fragment overflows.
All RGB errors were on child or clip edges, including interior boundaries.

**Priced from counts.** Count once over each screen-clamped effect
rectangle including holes. Blur resolves colour; shadow blurs alpha
under sharp content. Then clip, opacity, parent over. Simple 16 B;
otherwise live slots in order (8 B mask + 16 B colour, missing bits
transparent). Per target-local 16² block add a 4 B tagged offset,
plus 128 B if mixed (3-bit tags: simple, 1–6, empty; 16 two-byte row
offsets). Reserving six slots instead costs a/b/c 219.59/194.34/183.13 MB
at 1080p and 802.29/744.14/731.25 MB at 4K before indexing.
Logical payload only; excludes scratch, coverage, picks and point products.

## Record, key and promotion

**Reasoned design, agreed with the GPU executor.** KC v2 words: u32
entry count, flags (bit 0: eight complexity words present, bit 1: extension
array present, others zero), optional complexity, n unchanged rank-ordered
entries (31 edged, 30 cut-eligible opaque solid, 0–29 list index), optional
n extension refs (zero ordinary, otherwise 1 + canonical per-target descriptor
index), then G2 chunk tables and payloads with record-local offsets. Group
entries use full/touch rows only; inherit internal complexity even for one
child entry. Preserve the flat ≥2-edged flag rule; allow inherited complexity
and clip demand. A blur ends sharp-edge propagation, a shadow does not.
Cut only per target at a safe opaque normal solid. For point transmission
nest one accumulator per depth: group transmits `1−o(1−Π)` at each point.

**Reasoned.** Key coverage by the ordered inputs from the cut
(grid/pattern, extent, tolerance, rules, backdrops and snapped segments),
entry type, target and clip structure, child coverage keys by value and
effect footprint including contributing neighbours. Rebind ranks to current
draws. Only visible-set and cut changes from paint affect coverage. A resolved
tile additionally needs ordered paints, group opacity, blend/domain, filters
and parameters, mask demand and resolved child dependencies; never trust
an old entity id. Fragment colours and their counts are paint-dependent.

**Measured counts, priced alternatives (1080p / 4K).** A parent-dependent
replacement of one analytic word by two mask words adds 4 B ×
47,912 / 55,992 promotions = 191,648 / 223,968 B before demand metadata;
it loses the intrinsic word and keys the variant by parent demand.
Instead keep that word. Lazily build a **separate** store on the first
promotion of a child tile, keyed only by its own coverage. Include every
simple touched pixel there (at most one touched draw each): eight presence
words then masks low/high by pixel rank. Descend through a group entry to
its owning draw. No allocation on a flat frame. Parent edits can add
tiles but never alter stored masks. 5,592 / 10,762 tiles, 147,145 /
246,862 masks: 1,356,104 / 2,319,280 B plus 141,344 / 540,156 B for
4-byte offsets over participating target tile rectangles. On a miss regenerate from geometry.
Effective complexity flows top-down without changing the intrinsic record.

**Clip (reasoned).** Flatten and bin one path. Intersect its mask with the fragments
and the point bits at pop, not their means. **Measured:** W-illus gave
276,208 / 1,108,368 uniform full pixels and 3,206 / 6,406 touches;
64 B of full/touch rows per edged tile plus 8 B per touch costs
38,192 / 76,592 B before solid entries and addressing. A live dense clip
mask costs 8 B per pixel per depth; clips needn't be dense frame surfaces.

**Measured motion discriminator.** Promotion changes analytic area to
sample count, by up to 2,882 / 3,272 units of 2⁻¹⁶ on W-illus. On 16,512
stationary white edges (129 slopes × 128 phases), move a black parent
shape on black underneath by 1/32 px per frame. True visible colour never
changes. Of 37 frames, only entry and exit at frames 2 and 35 jump:
15,686 pixels each, peak **11 codes**. All 610,944 checks match ordinary
G2 with the same two draws and no group. This is inherited flicker, not
an extra seam from isolation. Keeping both payloads does not remove the
switch. This is not a bound on arbitrary motion, filters or nesting.

**Reproduction / limits.** Private source and raw counters at
`b3ab43d328158737b75adea099998fd4ab317ab9`, this directory's `groups/`.
On Linux stage its files at the root of a clean scratch export with
`5197ba019:spikes/s1/{common/pdl.h,data/*.pdl}` (only the three named inputs)
and `5bbf22547:spikes/tier0n/{g2/src,common/src/judge.cpp}`,
`cpp/curve/{include,src}`, `cpp/render/tier0/{include,src}` from the latter.
Run `bash probe.sh` (clang++-20), then `./groups spikes/s1/data/W-illus.pdl 0 1`,
also scale 2, both F-abut inputs at 0 1 and `./groups motion`. Arm 0 is
uncapped, 1–3 a–c, diff 12/13 compare to a. The probe taps G2 before
composition, disables opaque cuts for all arms, and uses a common CPU PDL
paint and separable float filter implementation. No production C2 match,
device identity, arbitrary nonlinear blend, Y5 or timing claim.
