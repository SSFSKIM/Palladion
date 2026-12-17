# Can repeated shading classes predict changed encoder histories?

Private [producer-only CPU check](slices.cpp) 6c3d74d7b, authored.
From a permitted checkout:
`bash docs/doperpowers/ledgers/2026-12-17-stack-delivery/run.sh`.
No codec, GPU calls, package reads or clock measurements. The
[box model](../2026-12-17-stack-classes/README.md) supplies the
visibility and final colour. This does not establish a delivery
rate or change any accepted output.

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
