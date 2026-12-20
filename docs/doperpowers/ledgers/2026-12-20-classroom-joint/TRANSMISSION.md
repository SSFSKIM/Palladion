# Can a compact boundary replace all the painted regions?

**Yes on these two CPU trials.** A single effective line missed ten
rounded changes. Sending signed edges for the remaining cases recovered
all ten, even when the consumer integrated them only where it couldn't
prove that one surface covered the entire pixel. This does not license
approximating lighting as spatially constant or silently changing I4.
No device or throughput result follows.

Japanese Classroom by NovaZeeke via Benedikt Bitterli (CC BY 3.0).
See [staging and attribution](README.md). Camera 59→60, eight
midpoints; ordered 1080p Screen samples from illustration 200→201
and zoom 535→536 paired by index, not by common absolute time.

## Establish the cost of the missing cases

The [previous comparison](STOCK.md) had two blind spots: all histories
with no single-edge certificate, and its use of a whole-pixel mean as
truth for every uncertified pose. At `8ad9a44bb`, [twelve tests plus
both reference integrations](field.counts) covered all 518,400
sampled pixel-poses for the 2D census. Of the **1,733** uncertified
strictly partial packed records, 119 had constant transmission, 556
were reducible to a line, 1,056 were not, and two were uncertain for
reduction but had complete reference regions. No missing arrangements.
[Method](FIELD.md) · [reference](FIELDREF.md).

Admission to 3D retained 1,121 complete histories, including 152 absent
from the old sample. All were valid. The separate five-site control
at `f43a5c10d` counted three valid jumps, one unknown and one zero-mass
conflict. Removing the [spatial check](film.h) let a deliberately
reversed field with the correct total pass: the negative failed
`exchange.cpp` at `50fac8dea`, then the unmodified reader passed.

## Compare like-for-like pictures

[Signed integration](BOUNDARY.md) at `1d12940cd` rebuilt both
reference files with matching digests. Its baseline reproduced the
line-reduced results. These are original image jumps, not the
eraser recolour signal. RMS pools RGB squared error, the peak is
an absolute channel difference in continuous display codes, and
the right column counts pixel jumps differing after rounding each
endpoint. The two pairs contain 528 and 593 retained sites.

| Method | RMS | Peak | Different |
|---|---:|---:|---:|
| Four point samples | .30777 | 7.498 | 163 |
| Independent whole areas | .16794 | 4.808 | 43 |
| One line if reducible, otherwise whole | .07766 | 2.553 | 10 |
| Same selection with reference quadrature | .07766 | 2.553 | 10 |
| Signed edges on unresolved ownership | .00007081 | .002479 | 0 |
| Signed edges on all remaining cases | .00000173 | .00003443 | 0 |

The zoom peak is at (1263,312). Raising shading order didn't help;
the correct transmitted centroid on the complex pose did. The [signed
packet](boundary.counts) was sent for all 1,064 nonopaque complex or
uncertain poses. Six were packed clear. Of those 1,064, the consumer
proved 906 uniform owners and integrated the remaining 158, including
all 155 mixed poses above the ownership diagnostic threshold. Guarding
does not save any packet or visibility generation here.

The additional hard-case payload was 48,874 B vs 379,120 B for those
cells. This excludes addresses, ordinary screen data, line information
and the cost to **make** the cells. [Numeric caveat](INTEGRAL.md):
147 polygon retries, 582 wide pairs, nine negative residues and two
first-moment repairs even in the guarded comparison. Peak correction
relative to transmission was below 2.1e−34; an unguarded single-precision
implementation is not implied. See [precision controls](sector.counts).

## Separate generation from replay

At the same pin, five synthetic tests and two real `Direct.*` tests
recovered the field from **finite path segments**, with neither oracle
cells nor a preselected visibility list as input. Zero declines. The
hard cases produced 3,877 signed triangles vs 3,933 from cell boundaries.
The direct audit tested interior points and raw moments, not yet their
intersection with 3D. Do not attribute those counts to the packet used
for the table. [Full direct playback](DIRECT.md) makes the stronger
comparison with a fresh sender, all addresses and an independent reader.
