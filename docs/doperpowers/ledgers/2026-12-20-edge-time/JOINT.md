# Packet-admitted swept RGB

**Does geometry-only time correction survive beyond the tip of the
bar?** The [first sweep](RESULT.md) ran on just 9,061 of 20,337
discovered 1080 pixel-frames. It repaired the known cancellation loss
but refused 76 newly lit cases. This comparison changes who can enter,
holds the clock and spatial reference fixed and splits two responses
to a previously unseen material. No reference samples train a choice.

[Results](PACKET-RESULT.md) and [adjacent peak analysis](NEIGHBORS.md).

## Pins and controls

[Single TU](joint.cpp) and [comparisons](joint_report.h) at 469cdf7db.
Use [the original recipe](README.md#reproduction) substituting
`"$e/joint.cpp"` for `"$e/study.cpp"` in the compiler invocation;
all files are in the pin. No changes to the 448966de6 or 425cd1295
arms. The [packet guard](../2026-12-20-axis-predepth/sweep.h) and
[verifier](../2026-12-20-axis-predepth/joint.h) are byte-for-byte
copies from `9800a3770:docs/doperpowers/ledgers/2026-12-20-axis-predepth/`.
See that pin's README for the exclusion proof and
`e3dcaa3e9:docs/doperpowers/ledgers/2026-12-20-axis-predepth.counts`
for its independent eight-pose triangle audit. This is private CPU
research, not a renderer, timing run or change in default sampling.

1. Discover top, side, end and floor cuts as before. Take each
   occupied 8×8 tile's tight rectangle of discovered pixels.
   The **entire** packet must have a supported finite floor and be
   clear of every other mesh's swept projection, even geometry
   behind the floor. The guard uses conservative moving side-plane
   bounds, not sample depths, IDs or a world-Y threshold. One
   unresolved leaf rejects that packet. Declines retain the ordinary
   path. Their RGB errors are not scored as zero.
2. Only after deciding the sets, label admissions by the old test.
   Require every old admission to be retained; match all six prior
   packet totals, pooled old fixed/one/budget RGB errors, 76 budget
   refusals, the f52 (694,996) repair and (678,1011) residual. Test
   the axis controls, twist, crossing and an occluded negative.
3. Independently project competitor BVH box corners against all
   evaluated squares on **every** original R15 and M192 node. A
   leaf contact, unsupported floor corner or admitted foreign
   foreground lane fails. This is a forward-projected audit on the
   existing BVH, not the candidate's moving plane test or another
   exhaustive triangle pass. Clip each original front triangle of
   the box and check all four fractions on admitted R15 poses.
   Neither audit can add or remove an admission.

## Alternatives

All apply the same film to premultiplied scene light. The material
model lets a virtual +Z top or floor use the pixel-centre view at
existing j=4 even if its area there is zero. It is **not** a traced
visibility hit. A missing material cannot generally be reconstructed
from final RGB. The other two faces share an ambient term.

- **fixed**: all 32 original lane intersections and their light.
- **one**: R15 spatial masses, one shade per represented lit region.
- **budget**: refined time integral with the original policy: reject
  invalid masses; if previously unobserved lit mass exceeds 1/1024,
  revert the pixel to one. Smaller omitted masses go to dark.
- **rescue**: on that missing-light refusal alone keep the first
  seven integrated gaps and hold the last tail. Apply the same
  policy again. No new shade. This is not the globally held arm.
- **lit**: keep the full refined sweep and supply each missing
  positive lit region once at the existing anchor. Charge every
  new shade including for slivers above 1e−9. Do not use these
  colours in budget or rescue. Simplex failures still revert.
- **clip8** and **anchor192** are controls only. The first clips
  original triangles with spatial light integration at the eight
  baseline times. The second gives the virtual shade rule exact
  M192 *reference masses* instead of using a sweep. Both are
  scored against the same M192 clipped RGB, not against each other.
  Thus `vsClip8` measures same-clock lane/one error; `vsAnchor192`
  compares the time-corrected arm to the same shading rule at dense
  masses, including the effect of any refusals.

## Reading the report

Error units are continuous 0–255 film codes. Count per-site absolute
peak changes relative to one with 1e−6 tolerance; `byteOver1` means
an error larger than one after nearest-byte rounding. `legacy` and
`new` partition the active set; `fallback` is a subset of budget
refusals for missing light. Print masses and signed RGB for the
largest missing mass, worst refused outcome, paid peak, new-set
paid peak, largest paid loss versus one and the prior tail failure.

For adjacent-frame scoring attempt the union of both packet masks.
Never expand a packet with neighbours. If one partner was not
selected, it keeps its fixed lanes; evaluating its reference first
requires a separate scalar exclusion test. Report every unsupported
pair and score signed-error differences only when both are certified.
The other reported counts and errors do not use those extra sites.

Keep separate the discovery pieces, grouping and guard bills,
additional swept-triangle cost, virtual lights and common dark,
rejected ordinary path, unchanged neighbours and audits. Only
one **refined** traversal supplies correction and tail in this
comparison. The code repeats the original projections as before.
`anchor192` deliberately evaluates both lit materials again and
bills those calls as oracle-only. The extra f51 geometry fixture,
legacy guard and three-frame retained data are diagnostic costs,
not evidence that a production implementation must store them.
