# The expensive fallback, not the hidden centroid, sets the tail

**Retain per-face area, but change how shades are allocated.**
Compared with fixed R15, the [moment estimator](README.md) reduces
RMS for both pictures and the edit on all five transitions while
using about half as many shades. It does not uniformly improve
peaks. At each of the two increased edit peaks the first endpoint has reverted
to the four-lane stencil for **all seven later poses**.

Private CPU source `912f03bd3`, raw coordinator receipt
`a2146c97a:docs/doperpowers/ledgers/2026-12-20-classroom-moments/pairs.counts`.
Five complete pairs PASS; Japanese Classroom by NovaZeeke, via
Benedikt Bitterli, CC BY 3.0. No timing or native inference.

## Matched targetJump, displayed edit

RMS and worst channel in continuous code levels. Opening and
fallback are the signed replacement terms in [the decomposition](README.md);
their norms do **not** add. Last column counts rounded jump errors
over one level. The budget count is across both complete endpoints,
not only the targetJump cohort.

| Start | n | RMS fixed→moments | Peak fixed→moments | Opening RMS | Fallback RMS | Poses reverted | >1 rounded |
|---|---:|---:|---:|---:|---:|---:|---:|
| 58 | 28 | 1.021→.394 | 3.381→1.168 | .0002 | 0 | 0 | 10→1 |
| 59 | 276 | 1.026→.468 | 7.566→4.027 | .179 | .218 | 47 | 72→27 |
| 65 | 771 | 1.467→.572 | 15.813→11.796 | .214 | .488 | 308 | 141→55 |
| 77 | 817 | 1.353→.887 | 9.854→9.908 | .242 | .844 | 1,039 | 198→99 |
| 89 | 960 | 1.238→.678 | 10.649→10.920 | .282 | .724 | 615 | 214→66 |

Pooled RMS over 2,852 site-transitions: base .72906→.43802,
coral 1.44460→.78740, effect 1.31683→.70088; rounded effect
outliers 635→248. At f59 the three lost rounded edits disappear;
f60 drops 23→12 but adds one false rounded change. The algorithm
still cannot recover a change between all sampled instants.

- f77→78 (956,520) reference blue effect −56→−2, fixed −46→−1,
  moments −46→−2. Correcting only the second frame increases
  jump error. The budget fallback masks are 254 and 6 (bit j).
- f89→90 (934,506) masks 254 and 30. The corresponding jumps
  are +49, +59, +60. The fallback term alone peaks at 12.655
  here, partly cancelled by other terms.
- f66 (952,500) has no fallback but a hidden centroid at pose 7.
  Reference target mass .938881, R15 area and moments .939451,
  nearest-substituted .967010. Blue effect −74, −75, −75, −80
  respectively. Reassigning owners at centroids changes the
  continuous jump by up to 6.555 on this pair.

## Work and controls

Across 9,994 endpoint jobs (59 repeated), 39,976 opening lanes
match exactly. All 69,958 cone solves returned a partition.
Of 2,867 over-four sets, banking rescues 858; the other 2,009
are budget fallbacks, not geometry failures. 112,641 accepted
representatives + 39,976 opening lanes + 8,036 fallback lanes
= 160,653 shades vs 319,808. Paying all 125,376 returned parts
plus opening would cost only 4,699 more **in aggregate**, but
violates the **per-exposure** cap. Discovery costs 50,647,724
box and 16,156,783 leaf tests before the fallback/opening
rays. Largest plan storage observed 983,712 bytes per endpoint,
4,688 per site. These are partial bills, not memory peaks.

All accepted per-face aggregate area and first-moment L1 gaps
are below 3e−13. Of 112,641 audit rays, 1,749 find another face;
1,632 disagree with the local hidden tag. Counts do not imply
large weights. The original log does not isolate disagreement
mass; eight wrong substitutions change weighted linear light by
more than 1e−10. Neither tag nor nearest hit affects selection.
With the correct owner, full-union jump peaks are <3e−12 for the
geometry substitution, <4e−9 for hidden lighting and <5e−7 for
other centroid lighting across both pictures and their effect.

The fixed-direction illumination check on moments has zero rounded
disagreements, versus 9,884 under the deliberate yaw negative.
The fixed-direction edit changes 4,884 pixels with no sampled
target. This response is not local to the edited mesh.

[Ordered counts and witnesses](pairs.counts). The moment light
control retains 319,808 B for pre-film energy and weight. The
additional field takes 59,410 B rather than 239,856 B raw; 7,935
records have one material, 2,059 require the mixed form. This is
**not** a 59,410 B standalone relighting cache.
