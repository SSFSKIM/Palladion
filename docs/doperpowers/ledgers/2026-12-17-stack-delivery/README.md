# Can repeated shading classes predict changed encoder histories?

Private [producer-only CPU check](slices.cpp) 6c3d74d7b, [results](observed.txt).
From a permitted checkout:
`bash docs/doperpowers/ledgers/2026-12-17-stack-delivery/run.sh`.
No codec, GPU calls, package reads or clock measurements. The
[box model](../2026-12-17-stack-classes/README.md) supplies the
visibility and final colour. This does not establish a delivery
rate or change any accepted output.

## Result: the threshold changes the delivery question

All 174 lagged and 180 revision comparisons agreed with the dense
oracle. A 46-history strip cannot carry even one of the nonempty
revision cuts sparsely. **79** carries every nonempty revision and
every lagged cut after opening. Increasing to 113 changes nothing.
The 79 row is a workload endpoint, not an optimized capacity.

| path | cap | dense / sparse / clean positions | staged cells | codec cells | implied calls |
|---|---:|---:|---:|---:|---:|
| all dense | — | 180 / 0 / 0 | 980,100 | 1,458,000 | 180 |
| lag6 | 46 | 108 / 24 / 48 | 799,632 | 880,632 | 162 |
| lag6 | 79 | 6 / 126 / 48 | 276,336 | 329,616 | 954 |
| lag6, no span merge | 79 | 72 / 60 / 48 | 663,120 | 744,120 | 582 |
| revision | 46 | 150 / 0 / 30 | 980,100 | 1,215,000 | 150 |
| revision | 79 | 0 / 150 / 30 | 320,472 | 393,552 | 1,122 |

Each selective row has one held-position staging recovery at 30:
the cut includes the next five moving positions. The corner alone
needs only 5–8 histories against lag6 in cuts 96…114, but 72 against
the light revision. Use the actual source relation. The steep call
increase makes grouping and state costs part of the next codec
comparison, not an inferred throughput win.

Follow-up: delivery's private
`546bc2da4:docs/doperpowers/ledgers/2026-12-17-ffv1-bank.md`
replays these pre-cap counts. Filling a local 9×9 group for widths
70–79 projects 162 lagged and 150 revision calls at cap 79 with
unchanged staging but 22,248 and 43,848 extra codec cells. The bank
was tested on synthetic pictures, not these scene pixels.

Across 61 builds, 8,429,633 span marks construct 1,356,370 class
supports. The rolling peak is 15,739,652 B versus 123,794,028 B for
all placement programs. The light revision uses 3,976,850 terminal
comparisons and 3,226,196 unions; lag6 uses 2,416,270 comparisons,
1,364,795 unions and 11,674,325 old/new span intersections. Declining
those intersections forfeits most of the staging reduction at 79.

## Why the comparison can skip the full image

One terminal class is an **ordered tuple** of four stack programs.
In a shared, fixed view it occupies identical positions on both
sides of a light edit. Associate a 225-bit spatial support with each
such class at compile time. Repaint all classes on each side of the
comparison. Union supports of exactly those whose final RGB8 differs.
This precondition is **identity of the placement program**, not the
same number of entries or the same draw order. Unchanged material
and angle can still have different projected support.

Where geometry changes, intersect each row's two span lists in order,
checking the terminal colour of the old and new class on each overlap.
A competing lower-storage policy declines all these pairs. A revision
compares the same position between the original and brighter-light
version; a rolling cold-render control compares the current position
with the same offset six positions back in the original. Don't
substitute the immediately preceding picture for the latter.

The oracle independently expands both maps into dense RGBA with alpha
255, derives changed slices from every pixel and compares the entire
bitset, not just its population. This verifies classification given
the program and its colour, **not** the upstream renderer. The same
bitset could be conservative for a local NV12 transform with aligned
2×2 footprints; RGB change need not imply a Y or UV change. It is
not a certificate for a different film, spatial filter, dither
history, encoder input, picking request or packet.

## Accounting

1920×1080. Thirty cuts of six. Slice (x/128,y/72) contains 36 cells
of 64×4 pixels. Union across all six phases, not just those actually
rendered or changed. The first cold cut is dense. Over capacity the
whole cut is dense, never a partial replacement. Count the 46-slot
control and larger thresholds 79, 113 and the no-cap bound 225. The
last is analytical only: 114 histories × 36 cells × 4 pixel rows
already exceed the 16,384-pixel height limit of a vertical strip.
Codec input charges every position, including holds. Fresh staging
charges every nonhold plus a held position needing a nonempty, changed
ordinal set, even immediately after a clean cut. The implied packet
counts for sparse positions assume greedy 16/4/1 grouping as in the
separate delivery trial. No proof of codec or file parity.

A one-step dense reference charges 180×8,100 input cells and
121×8,100 staged cells. The synthetic +1 ID control stays entirely
outside this colour proof. Camera/corner changes rebuild the current
program from position 91 through 150 inclusive. The cold comparator
holds six earlier maps, aliasing only the very same placement, plus
the incoming map. Report peak logical bytes for this rolling state
including class supports, old/current RGB words and the simultaneous
revision's current palette. `bookTotal` sums unique constructed maps.
An edit without access to their exact old programs would need to
retain a separate edit book or rebuild them; no credit for recovering
them from a six-position rolling window. The test stores dense images
for verification only. Retained counts exclude those images, compiler
tables, temporary events, codec buffers, concurrent submissions and
any checks on publication. Every timing comparison must include
this preparation and failed work.
