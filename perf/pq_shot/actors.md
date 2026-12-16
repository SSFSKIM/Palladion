# Can an object-space field handle real parallax?

The [time sweep](README.md) refused W-illus-flat after 14 group reads. Instead
of compiling where a finished sample lands, compile how crossing a piece of
the artwork changes the ordered stack of paints. Query that field on any grid
whose sample rows stay horizontal in the actor's coordinate system. This test
targets the expensive part of that proposal: **finding** where the stack
changes on each projected grid, not storage of finished frames.

## Numerical contract

Private [actors.cpp](actors.cpp), W-illus-flat as in the first probe. An actor
is a contiguous group of draws moving together. Use the fixed polygon after
each draw's local transform (flatten once at 0.05 logical px, snap vertices once
to 1/1024 logical px), then apply an increasing uniform scale and translation:
scale rounded to 2^-20, translations to 2^-30 screen pixel. Use wide integer
intersections without re-snapping vertices. Both fresh and compiled arms get
the same polylines and y bins; **no savings claimed for sharing geometry**.
This differs from flattening and snapping again on every destination grid.
There is no hit on an engine key or on the first study's key. A zoom can magnify
source approximation error; no fidelity claim against the original curves.
Reject rotation, changing group opacity, nonuniform scale and deformation.
A different actor drawing requires recompilation. The comparison here asks
about changing the placement and resolution, not reusing a changed drawing.

## Signed transfer through a vertical slice of the artwork

Within each one-logical-pixel y band, conservatively bound every line's
horizontal extent where it touches the band. Include **horizontal** segments,
even though they never contribute a crossing. Merge overlapping extents
transitively into packets. For any one packet, the signed net change in each
draw's winding across the entire packet is constant throughout that band.
At any vertex in the band both incident edges are in the same packet and
their endpoint changes cancel. A horizontal chain connects endpoints that
otherwise could be put in different packets, breaking this argument. A
closed outline can cross itself: this proof is about **signed** counts before
the fill rule, not the parity or the union of individually covered surfaces.

Project the two bounds. For a given sample lane the two bounds may induce
exactly the same first affected pixel column; if so, the entire packet has
that effect, and the net transition there suffices. This doesn't collapse
two transitions separated by a sample. Two comparisons against a table of
x-offset masks give the stable subsets at once; refine only residual lanes
by individual intersections. A piece spanning many columns may certify
nothing. A packet can have no net change but still require residual work.

Control A is fresh edge crossing on the same band index; control B gives
each **individual** edge its own bound and exact y-lane range. B needs no
packet construction or net map. It spends extra bound lookups but never
has a wider uncertainty interval than the packet containing it. The real
question is whether the field eliminates enough visits or change records to
justify that loss of precision. All arms here still sort change records.
A record is one (draw, x, signed change, 64-bit affected mask). The direct
path buckets **all** lanes of an edge/slab/row by column, independent of
sample order. No artificial gain from adjacent-only coalescing. The two
bounds methods issue their certified and residual records separately.

For every draw, at every union transition on each queried row, compare
the complete **signed winding** for all 64 lanes before any paint, checking
return to zero at the end. This compares even fully occluded and sub-code
differences. The shared stage consumes the resulting masks in paint order
using the unlimited fixed-sample arithmetic of the first study and writes
packed RGBA8 once. Checksums are diagnostics, not the equality test.

## Alternative: compile edge direction, not spatial extent

The line from top to bottom has direction (dx,dy), dy positive. Its sample
crossings in a screen row are ordered by **dx·sy − dy·sx**, independent of
the intercept, output size or placement under uniform scale. For two samples
the order exchanges only at their pairwise slope. Sort and deduplicate the
2,016 cuts of this pattern. Store the 64-lane projection order and all
prefix masks per open interval. At a cut itself, break ties by increasing
y for the slope immediately above. A column test uses the original integer
inequality and includes all ties or none, never an arbitrary subset.

Assign a direction ID once per static edge. For a query find the first and
last possible affected columns by two extremal projections **even if** only
some y strata participate. For each column before the last, find the last
accepted rank with binary search and intersect that prefix mask with the
live lanes. Emit the remainder in the last column. Direct enumeration when
7 × column distance + 2 is at least the number of participating samples;
charge both endpoint projections even on refusal. Projection tests use
integer multiply/compare; enumerating a crossing also needs its column.
This is an exact lookup for this model, not an approximate angle table.
Test it against individual bounds as well as the object-space field.
