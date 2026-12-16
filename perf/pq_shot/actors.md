# Can an object-space field handle real parallax?

**Stop the merged-packet field. Keep the angular ordering result, not a
general recommendation for cached actors.** The uncertainty of a packet
includes the union of its edges. On full-size views this lost much of the
benefit of precomputing the interior, with more change records than direct
bucketed crossings. The smaller angular table can reduce projection work on
dense grids without adding records, but loses on the 320-wide queries.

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

## Evidence

Private CPU probe `c8be145b9` (GCC 11.4), same [runner](README.md) and
inputs, argument `actors` after `probe.sh`. A load refusal before compilation
and a name collision in the first compile were resolved before measurement.
Five non-sequential queries against one immutable field; the camera edit
translates every actor by (+38.375, −14.625) logical units. Winding matched
for all three alternatives against fresh intersections. The shared finish
wrote 25,344,000 bytes. That equality tests the field, not the shared
clipping, coordinate convention, flattening or output conversion.

| Position 51, 1920×1080 | Exact sample crossings | Other discovery | Change records | Logical retained B |
|---|---:|---|---:|---:|
| Direct | 37,441,782 | 2,487,202 edge visits | 3,393,502 | 18,775,376 |
| Merged packet | 19,889,062 | 384,173 packet tests, 2,164,858 residual edge visits | 3,860,648 | 27,698,568 |
| Individual bounds | 13,658,723 | 2,487,202 edge visits and bounds on nonempty lanes | 4,629,176 | 28,938,672 |
| Angular order | 5,458,056 | 2,487,202 edge visits, 10,749,366 projections | 3,393,502 | 20,895,504 |

Logical record sums, not capacity or allocation measurements: 20 per directed
edge with draw ID, 4 per edge reference, 8 per strip start/key. Individual
bounds add 8 per reference. Packets add 24 per packet, 8 per signed delta
and 8 per strip. Angular adds 2 per edge, 16 per distinct knot, and 584 per
order including all prefix masks. Excludes one-past sentinels, paints,
group directories, transforms, the source, scratch and allocator overhead;
the final line below is peak KiB of the combined verification process.

Charge construction at cold contact. The angular arm performed 543,887
sample-order sort comparisons plus sorting 2,016 pairwise slopes, then
6,878,557 direction comparisons to assign the 679,672 edge IDs. A pattern
change invalidates all of those. The packet arm sorted 1,270,412 references
separately by strip before computing connected sets and maps. The query
counts include refusals: 749,840 edge/row/slab overlaps at f51 needed
direct enumeration after endpoint projection. For 320×180 f17,
3,527,147 projections + 3,635,175 residual crossings exceed the entire
direct count of 6,183,208. Individual bounds instead require 505,295
crossings there but emit 2,151,829 records for just 57,600 pixels. Neither
the sum of unlike operations nor the savings on enumeration alone predict
time. Division, dependent gathers in a binary search, sorted emission,
compositing and complete output remain to be costed in a real executor.
No reason here to displace C12 on cold playback or on a sparse contact sheet.

Raw counts in slash pairs are direct/packet except stable, which is
certified lanes/all packet lanes. Rank projections include the binary
search tests, not the fallback enumerations.

```
actors=50 edges=679672 refs=1270412 strips=12536 sortScale=10692845 packets=199578 single=57609 delta=504129 controlB=18775376 fieldB=27698568 singleB=28938672
orders=1268 tablesB=740512 buildCmps=543887 directionCmps=6878557 rankB=20895504
w=1920 f=51 pan=0 directory=106276 hit=22676 packets=384173 skip=103893 stable=5986909/12490916 edges=2487202/2164858 tests=38091050/20441969 crosses=37441782/19889062 records=3393502/3860648 singleCross=13658723 singleRecords=4629176 spans=423042 rgbaB=8294400 checksum=7889363215565868357
rank edges=2487202 nonempty=1773566 direct=749840 ranked=1023726 fallback=5458056 queries=1191725 tests=7202234 projections=10749366 records=3393502
w=320 f=17 pan=0 directory=61803 hit=13102 packets=221788 skip=101739 stable=1698175/2065142 edges=1439263/1036021 tests=6819785/1419954 crosses=6183208/1152718 records=1817884/1712723 singleCross=505295 singleRecords=2151829 spans=32186 rgbaB=230400 checksum=1647515347353172213
rank edges=1439263 nonempty=1185340 direct=927195 ranked=258145 fallback=3635175 queries=192245 tests=1156467 projections=3527147 records=1817884
w=320 f=51 pan=1 directory=61295 hit=13226 packets=222962 skip=101722 stable=1719904/2096082 edges=1442839/1037502 tests=6908612/1441237 crosses=6271422/1173713 records=1833632/1740098 singleCross=518906 singleRecords=2179789 spans=32901 rgbaB=230400 checksum=12786985915496223738
rank edges=1442839 nonempty=1191358 direct=929050 ranked=262308 fallback=3652472 queries=193253 tests=1160742 projections=3543458 records=1833632
w=1920 f=17 pan=0 directory=106803 hit=22665 packets=383311 skip=102174 stable=5949553/12390337 edges=2482859/2165777 tests=37749599/20232521 crosses=37099028/19678715 records=3390097/3856930 singleCross=13475687 singleRecords=4629859 spans=423885 rgbaB=8294400 checksum=9318890485331069917
rank edges=2482859 nonempty=1770179 direct=761012 ranked=1009167 fallback=5535298 queries=1178074 tests=7117139 projections=10657497 records=3390097
w=1920 f=51 pan=1 directory=106305 hit=22924 packets=386957 skip=104007 stable=6019222/12576804 edges=2496247/2174087 tests=38279147/20560988 crosses=37628006/20006876 records=3413297/3889022 singleCross=13762726 singleRecords=4655986 spans=428519 rgbaB=8294400 checksum=16849891757012068408
rank edges=2496247 nonempty=1780582 direct=748985 ranked=1031597 fallback=5496837 queries=1204617 tests=7280354 projections=10841518 records=3413297
peakKiB=94172
```
