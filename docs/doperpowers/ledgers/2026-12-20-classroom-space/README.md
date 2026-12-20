# Thirty-two different positions, same R15 shutter

Can the later seven poses break the spatial alias of a repeated
four-ray stencil **without** changing the opening pick or buying a
single additional shade? Compare fixed R15 with one predetermined
table (R15net), not a search on classroom scores. A static edge
should benefit from the pooled spatial positions. A fast moving
edge might instead see only one, less regular pose at a time.
Keep regressions, not just aggregate errors.

Private CPU study of [NovaZeeke's Japanese Classroom](http://www.blendswap.com/blends/view/75940)
via [Benedikt Bitterli's Mitsuba conversion](https://benedikt-bitterli.me/resources/),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Stage
the entire credited conversion and modification notice from
`01fd2283d:perf/c11/library/classroom`; keep AgX assets with their
notice. [Geometry and shading scope](../2026-12-20-classroom/README.md),
[clock comparison](../2026-12-20-classroom-clock/README.md).
Neither pattern changes authored defaults. This is not native
support, timing, a perceptual judgment or a full-frame study.

## Construction and falsifiers

[Pattern](pattern.h) is a constant indexed by pose and lane only.
Every pixel of every frame uses the same ordered table. No target,
motion estimate, seed, history or requested-frame index can change
it. A hold with identical scene and camera at all nodes repeats
the same exposure, including any stationary bias. The opening
locations remain (.375,.125), (.875,.375), (.125,.625), (.625,.875)
in that order. For both alternatives j=0…7, time 2j/15 of the full
frame, weights 1/60 per opening ray and 2/60 per later ray.

The construction starts with 32 equal-rank points. Each axis has
a five-bit stratum index; take the midpoint. Two bits per axis
select quarters and are bijective on the four lanes; the leading
bits together select quadrants. The other three bits spread the
visits to each quarter across poses. Flipping finer bits based on
earlier ones permutes the dyadic subdivisions without changing
their counts; the flips also keep every pose centred. In rank
space, any aligned block of 1, 2, 4 or 8 poses hits each cell of
**every** aligned dyadic rectangular grid with 4, 8, 16 or 32 cells,
respectively, once. [Controls](controls.h) check all 18 prefix
splits and reject a repeated stencil. Equivalently these are the
pose-resolvable prefixes of a base-2 (0,5,3) net: the two unused
time bits could be a XOR h, then a, to distinguish the four lanes.

This count is **not** a discrepancy guarantee after moving the
four opening points by 1/64 on each axis to their exact standard
locations, or with unequal weights. The actual table still has
one point per quadrant, one per x and y quarter and exact centroid
(.5,.5) **at every pose**, so spatially affine signals integrate
exactly at each sampled time. For a static axis-aligned wall, in
each quarter the snap replaces the fourth or fifth of eight
midpoints by the quarter centre; that point weighs half as much.
The quarter still carries 15/60. The worst CDF error is 1/40
(just before or after the centre, 6/60 or 9/60 versus 1/8),
compared with 1/8 for fixed. Oblique directions and motion do not
inherit that result. [Independent wall validation](VALIDATION.md)
checks both handedness and speed, including blind stripes, and
details the constraints that prevent inferring native feasibility.

## Comparison

- Five complete unions, starts 58,59,65,77,89; expected site
  counts 938,905,979,1031,1144. [Sample](sample.h) freezes
  `targetJump` from the old U8 rays, U8 clipped area or M192
  support at either endpoint **before** evaluating either pattern.
  Counts 28,276,771,817,960. Also report the whole union and any
  sampled targets outside this cohort. Frame 59 is shared: do not
  treat these as ten independent frames. Full-pair runs check fixed
  R15 against `e89882c5e` and `8b610dcdb` including the previous
  rounded 16-bit response mismatch counts.
- Compare separate work bills: 32 nearest rays and light evaluations
  per site per arm, no extra opening queries. Check opening face
  and depth for every ordered lane, target ownership against the
  separate projected geometry at all points, and positive support.
  U8, M192, projected R15 area, basis and edit reshades are controls.
  The same R15 area serves both estimates; thus **time is identical**.
- [Scores](report.h) retain component SSE/peak@x,y/number of pixels
  over one rounded level. RMS = sqrt(SSE/(3n)); coverage uses n.
  Base and coral are displayed pictures; effect is coral minus base.
  Jump uses the later signed error minus the earlier one at the
  same pixel. Total = sample − M192; space = sample − R15 area;
  time = R15 area − M192. Add signed vectors, not RMS. Change
  counts better,worse,max loss@x,y in absolute peak channel error
  (1e−6 deadband for counts). Witness fields give target mass /
  original RGB / revised RGB / rounded RGB difference. Keep both
  endpoints of the worst regressions and peaks. Reach distinguishes
  missed support, lost rounded changes and false changes.
- [Response](exact.h): the 16-bit lossy control and two exact
  alternatives compare with **their own** sampled light, not
  M192. For each nonzero response store the actual gain bits and
  recover the exact double mass with an integer numerator over 60
  plus ULP correction. Compare plain 10-byte records (also price
  tightly packed 75 bits) with 8-byte records escaping to 10.
  Verify bit identity before applying the coral edit; the encoder
  does not see the new colour. Include the support bitmap over
  the pair's ordered slice (left then right) or, alternatively,
  an explicit three-byte pixel and endpoint key. Neither includes
  original linear exposure, settings identity or seek structures.

## Coordinator reproduction

Use fresh private staging and the previous guarded serial CPU setup.
From the source repository:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
git archive "$PIN" "$p" "$p-clock" "$p-space" cpp/render/frame/colour | tar -x -C "$ROOT"
git archive 01fd2283dc6a3cd4e1f4551232de73a8c041cbac perf/c11/library/classroom | tar -x -C "$ROOT"
```

From staged root, private TMPDIR:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
python3 -I "$p/fixture.py" perf/c11/library/classroom > "$TMPDIR/room.txt"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p-space/study.cpp" -o "$TMPDIR/space"
for f in 58 59 65 77 89; do
  "$TMPDIR/space" pair "$f" 0 2048 < "$TMPDIR/room.txt"
done
```

Keep all pair outputs; identical `wall` rows need keeping only once.

## Decision from [the complete pair runs](pairs.counts)

Reject this net as a general replacement for fixed R15. At
`4e13197a5`, 319,808 queries in each arm, no observed ownership
disagreement against the independent geometry control. Same opening
and same per-pose weights. Target edit-jump error in display levels
against M192 (RMS / worst channel):

| Pair start | Pixels | Fixed | Net | Better / worse pixels by peak |
|---:|---:|---:|---:|---:|
|58|28|1.021 / 3.38|1.037 / 2.87|9 / 10|
|59|276|1.026 / 7.57|1.307 / 9.69|104 / 124|
|65|771|1.467 / 15.81|1.349 / 11.51|175 / 231|
|77|817|1.353 / 9.85|1.127 / 9.07|194 / 263|
|89|960|1.238 / 10.65|1.368 / 10.44|286 / 328|

Pooling 2,852 pixel transitions gives 1.317 → 1.289 but hides
three worse pairs and more regressions than wins in **each** pair.
At 65 the net loses eight rounded edits vs three for fixed. On
the walls it wins integrated error for all 88 static directions
but loses 351 of 352 translating cases. The largest unseen stripe
at +1 rises from 0.116 to 0.236 of exposure. The static advantage
doesn't justify deploying this in motion.

The response cache is a separate decision. All ten exact streams
reconstructed their own gains and masses and reproduced rounded
edited RGB. At 89 fixed, 11 of 1,790 updates escaped; compact
plus mask costs 117,024 bits vs 231,408 for raw doubles plus mask.
The 16-bit approximation missed 550 rounded results there. Neither
compression nor a fixed sampling table corrects missing visibility.
