# Sort source curves once and activate them across all views

**This removes the whole-path memory failure at 1080p on the parallax
example, not at 320 wide.** For the moving illustration, sorting by
source curve cut peak edge payload from 51.91 MB to 3.91 MB at 1080p.
The actual arrays reserved 12.42 MB before the queue and maps, so the
apparent 13× win in edge payload is not a 13× memory claim.

The [whole-path producer](front.md) held hundreds of thousands of
flattened edges because some visible piece kept a large drawing alive.
Instead change the representation **before placement**: a sorted
sequence of source line and cubic references per actor. Multiple
exposure steps read that one immutable sequence at their own rates.
A drawing contributes only curves whose control hulls have reached the
current scanline. This shifts both memory and discovery work.

[Standalone source](cursor.h) included by [cursor.cpp](cursor.cpp).
The placement, strict tie convention, fixed all-mask colour arithmetic,
ordered eight-step reduction and fresh control are the same as in
[the first front](front.md). No package or production keys. CPU numerical
work and payloads only. No timing.

## The necessary property of placement

After each draw's local matrix the screen y must be a nondecreasing
function of actor y alone. For this experiment positive vertical
scale and translation, no cross term into y, finite moderate values.
Within those conditions the x row can shear or scale independently.
The tested art has positive uniform group scale and translation. Use
only active groups. Inputs are lines, cubics and close operations
including implicit close; quadratic degree elevation is not admitted
until its floating-point lower bound has been established. A changing
local shape or local transform requires new sorted references. A group
rotation invalidates the order. The probe asserts these preconditions;
a renderer would have to route such frames to the fresh control rather
than consume the index.

Use the minimum transformed control y of each source curve, after its
local matrix and before group placement. For the interrogated domains
all operations on y through placement, scaling, snapping and subdivision
midpoints preserve this lower bound (no overflow or NaNs). Thus the
rounded lower end of the actual emitted segment cannot precede the wake
row. Check this on every activated nonhorizontal in-frame segment. A
curve whose hull is visible but whose geometry is not can wake early;
all its children still count against storage until retired.

## Discovery and lifetime

Scan the draw bindings for all eight steps and omit only drawings
absent throughout. Sort the source references once per group. A cursor
per active (step, group) holds the projected first row of the next
curve. At that row project and flatten it, appending all relevant
edges under the original draw index. Replay in original paint order
regardless of activation order. Retire each edge immediately after
its last in-view row. Reduction is identical to the first front. The
control builds all eight independently by the scalar sort, and the
job checks every emitted half-state span, linear RGB bit pattern and
packed pixel in order.

Charge both visits to controls (building references, then projection
at activation). A control vertex shared across two adjacent curves can
be loaded twice. An edge emitted in advance of its first row is checked
even when not yet contributing. The test uses growable arrays and a
map by draw. Report both live payload and capacity, including growth
copies, not a hypothetical register-only stream. No sort of flattened
edges is needed; per-row paint events still sort by x. The original
PDL input remains live. Abrupt random access to a later row would
still require discovering earlier curves that reach it.

## Result and limitations

Private `ff68a9a64`, runner argument `cursor`. GCC 11.4, Linux,
one process, untimed. All raw row states and boundaries and all
67,276,800 output bytes matched the independently prepared scalar
reference. The shared placement and colour semantics are not being
validated against the engine. The number of draw events, input and
joint spans matches the whole-path arm on all three examples.

| Bytes | W-math 1080 | Parallax 320 | Parallax 1080 |
|---|---:|---:|---:|
| Previous whole-path edge arrays | 1,280,448 | 26,767,200 | 51,913,548 |
| New peak edge payload | 171,840 | 1,974,144 | 3,912,768 |
| New peak edge vector capacity | 458,752 | 5,746,176 | 12,419,712 |
| Capacity of largest single step at a time | 57,344 | 810,560 | 1,599,744 |
| Entire packed eight-step input | 729,346 | 2,618,646 | 16,384,610 |
| Shared curve queue capacity | 297,472 | 5,366,080 | 5,366,080 |
| Step cursors, logical | 1,044 | 14,400 | 14,400 |
| All paint bindings, logical | 299,136 | 1,287,040 | 1,287,040 |

The single-step comparison gives both schedules the shared queue. A
serial producer with one live step and **all** compact inputs would
need 17,984,354 B of these two payloads at 1080p, more than 12,419,712.
At 320 the figures are 3,429,206 vs 5,746,176. These sums are not
physical peaks. A serial producer could overlap consumption or compress
the spans differently, and a fair competitor on math need not keep
bindings for all eight steps. Count vector capacity on top of the live
queue **instead of**, not in addition to, its logical records. The
map nodes of up to 5,582 concurrently active 1080 art draw instances,
allocation metadata, temporary old storage during growth, paint events,
consumer tables, shared inputs and final outputs are separate. The
largest observed RSS of the verification process including reference
data was 127,460 KiB.

At 1080 art, 191,177 sorted references at 16 bytes each need 3,445,010
order comparisons and 621,786 local control reads to generate. The
eight readers perform 432,000 cursor checks, start 1,522,613 curves with
4,950,528 control reads and generate 5,381,520 segments. They avoid
activating curves wholly below the viewport. Other early activations
are costly: 26,878,272 resident edge visits vs 9,694,587 nonempty
projection requests. Another 2,536,427 edge records moved during growth
alone, excluding erase/compaction. The 320-wide art has fewer live
rows yet more live edges in a single step (5,722 vs 2,766) because
the entire picture is compressed into fewer rows. A low-resolution
preview cannot be assumed to be the easiest case for a scanline order.

Prefer fresh rendering or a compact saved input on small grids and
non-preserving placements. Keep this architecture as an alternative on
large repeated grids, conditional on an executor that does not trade
away all its parallelism. The programme did not solve general rotation,
spatial effects, join/cap expansion, Hybrid64, resource admission,
render-key coverage or concurrent delivery. Only the consumer and
row-generation model have been exercised.

The inherited counters `starts`, `sortScale`, `segmentsAt32` and
`startsAt32` in the raw log describe the disabled whole-path path;
the cursor-specific counters above them are authoritative. `wakeB`
includes the logical source references, reader records and offsets.

```
cursor prepared=172 sourceVerbs=11682 localReads=35612 queue=11487 sortComparisons=190920 capacityB=297472 cursorB=1044 checks=31320 skippedCursor=26937 started=16649 controlReads=55256 ignoredEdges=1631
residentEdgeVisits=181436 activeDrawRows=20586 edgeCapacityB=458752 singleCapacityB=57344 edgeMovesAtGrowth=18523 peakWithBuffersB=474024
math w=1920 boxes=539 off=0 starts=0 empty=0 segments=48418 controlSegments=48418 edges=46787 sortScale=0 maxPath=16
edgeB=64 peakResidentB=171840 maxSingleB=26240 peakShapes=184 peakLiveEdgesOneStep=170 paletteB=299136 wakeB=185624 peakInputRowB=15060 maxEvents=169 peakWithWorkB=181768
segmentsAt32=0 startsAt32=0 projections=98626 fallbackTests=13203 lookups=121942 retests=261269 events=119584 intervals=113576 visits=97668 inputRuns=112051 jointRuns=20432 outputB=33177600 compactInputB=729346
cursor prepared=10055 sourceVerbs=198949 localReads=621786 queue=191177 sortComparisons=3445010 capacityB=5366080 cursorB=14400 checks=72000 skippedCursor=59546 started=1522613 controlReads=4950528 ignoredEdges=153675
residentEdgeVisits=4302658 activeDrawRows=400766 edgeCapacityB=5746176 singleCapacityB=810560 edgeMovesAtGrowth=1579180 peakWithBuffersB=5749208
parallax w=320 boxes=80440 off=0 starts=0 empty=0 segments=2635352 controlSegments=2659225 edges=2481677 sortScale=0 maxPath=32
edgeB=64 peakResidentB=1974144 maxSingleB=392256 peakShapes=5576 peakLiveEdgesOneStep=5722 paletteB=1287040 wakeB=3073440 peakInputRowB=39600 maxEvents=3538 peakWithWorkB=1981784
segmentsAt32=0 startsAt32=0 projections=3022416 fallbackTests=989667 lookups=2654170 retests=3737412 events=1688420 intervals=258259 visits=3451347 inputRuns=202049 jointRuns=30284 outputB=921600 compactInputB=2618646
cursor prepared=10055 sourceVerbs=198949 localReads=621786 queue=191177 sortComparisons=3445010 capacityB=5366080 cursorB=14400 checks=432000 skippedCursor=385310 started=1522613 controlReads=4950528 ignoredEdges=149656
residentEdgeVisits=26878272 activeDrawRows=2013075 edgeCapacityB=12419712 singleCapacityB=1599744 edgeMovesAtGrowth=2536427 peakWithBuffersB=12493368
parallax w=1920 boxes=80440 off=0 starts=0 empty=0 segments=5381520 controlSegments=5439626 edges=5231864 sortScale=0 maxPath=64
edgeB=64 peakResidentB=3912768 maxSingleB=549184 peakShapes=5582 peakLiveEdgesOneStep=2766 paletteB=1287040 wakeB=3073440 peakInputRowB=74080 maxEvents=3820 peakWithWorkB=3982332
segmentsAt32=0 startsAt32=0 projections=9694587 fallbackTests=1533283 lookups=11530877 retests=23525229 events=10760591 intervals=3390560 visits=48145491 inputRuns=1971723 jointRuns=614557 outputB=33177600 compactInputB=16384610
peakKiB=127460
```
