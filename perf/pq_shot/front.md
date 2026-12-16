# Can a producer actually stream eight exposure rows?

**Yes, but stop the whole-path version.** Its small table and row buffers
hid a much larger retained set of partially consumed paths. All three
examples required more edge-array payload at the busiest scanline than a
single front plus the entire compact input. This compares specific payloads
and does not measure simultaneous process peaks of separate implementations.

The first [exposure consumer](channel.md) held little state, but its
test harness still created the whole eight-step atlas. Here a producer
has to make every input row and hand it to the consumer **without reading
that atlas**, and pay for all eight simultaneous positions. Its independent
fresh control keeps the compact atlas and uses a scalar crossing sort
instead. The two approaches share placement, flattening and finite colour
semantics; the winding and exposure implementations differ. No renderer
keys or plan decisions are changed.

## Private numerical experiment

Use the same authored PDL positions grouped as eight synthetic steps,
not a claim about a scene shutter. [front.cpp](front.cpp) joins the
[strict winding derivative](winding.md) to the [bounded exposure
transfer](channel.md). The reference uses that same strict tie convention
in its independent crossing sort (`FRONT_STUDY`), not the inclusive one
in the earlier exposure control. Both use the standalone all-mask six-slot
model over a constant nonblack backdrop, no 3D. As before, the point
alphas participate in class identity even for a backdrop without a view.

The producer schedules one wake event per visible draw and step. Use all
four transformed corners of the path's control box to find a conservative
first row, with a guard row on each side. This test uses the finite
moderate coordinates of these PDLs; one row isn't a general proof for
unbounded floating-point transforms. Flatten on activation, sort
nonhorizontal segments of this draw by first contributing row, and keep
a set of live edge indices until their lower ends pass. New segments
join before generating the row; a whole draw's array retires immediately
after the last row it can touch. No clipping in x before winding.
The test asserts no activated nonhorizontal segment starts before its
wake and checks that all active sets empty at the end.

At one position and row the derivative produces ordered changes of the
64-bit coverage word per draw. Gather the row's events, sort by x,
maintain the current ordered paints and resolve once per interval,
including the labelled transmittances. Output spans of eight raw half
components; adjacent equal states coalesce. Consume all eight span
streams for that row by minimum next boundary, using the channel close
table and bounded mixed cache. Produce one line of linear float32 RGB
and packed RGBA8, then reuse the line space. No earlier output is read.

The diagnostic retained full reference programmes separately to verify
every span endpoint and half state, and the uncached reference reduction
checks every emitted linear channel and packed word. The maximum RSS
therefore includes both the reference and candidate; it is **not** the
residency charge used to compare them. On this route a sparse preview
request of a later row still owes finding the relevant draws. A geometry,
time or opacity change requires another sweep, as does a revision after
discarding all rows. There is no retained edit cache on this arm.

## Result

Private CPU probe `be93784db`, GCC 11.4, use `front` in the [same
runner](README.md). The first attempt completed math but failed an
active-set assertion on art: edges extending below the viewport were
assigned a clipped last row but did not retire there. Retire them on
the last delivered row. All three cases then passed, including every
source endpoint and half state and 67,276,800 bytes of linear RGB and
packed output. No hardware, file or speed claim.

| Payload or work | Math 1080 | Parallax 320 | Parallax 1080 |
|---|---:|---:|---:|
| Peak arrays over eight fronts, B | 1,280,448 | 26,767,200 | 51,913,548 |
| Largest individual front arrays, B | 160,056 | 3,474,340 | 6,542,156 |
| Whole compact eight-step input, B | 729,346 | 2,618,646 | 16,384,610 |
| Peak input row across eight steps, B | 15,060 | 39,600 | 74,080 |
| Flattened segments | 48,418 | 2,652,818 | 5,423,699 |
| Modelled 32-row whole-path regeneration | 200,150 | 3,464,217 | 15,346,161 |

Per stored edge: 64 B of intersection setup including geometry, 4 B each
for the slope cell, first row and reserved live index. This is the tested
layout, not a lower bound. The single-front figure uses this same layout:
for each step take its maximum stored edge count before retiring that
row, then take the maximum over steps. The position-after-position
competitor could retain all the compact input, 6 bytes per span plus
4 per row offset and 16 per distinct rounded state, at the price of
an interning pass, a hash table, storage and rereading. The 32-row
comparison charges a complete re-flatten for each band touched between
the exact first and last vertically relevant edge. It uses privileged
support and omits empty draws; it is a work estimate, not an execution.

Both paths need a coverage engine and exposure finish. In addition
to the tables in [channel.md](channel.md) and [lattice.md](lattice.md),
the 1080 illustration front examined 80,440 source boxes, stored
1,287,040 B of dense paint bindings and 355,200 B of logical start
records. Its heaviest per-step row had 3,820 paint events. Include
10,760,591 events across **all** rows and steps, sorting within each
row, 48,145,491 interval × draw visits, 9,694,587 edge projections,
1,533,283 scalar fallback intersections and 23,525,229 residual side
tests. `peakWithWorkB` is sampled array payload plus current span rows
and either the activating path or row events at selected checkpoints,
not an upper bound. It excludes spare capacity, allocator overhead,
active maps, wake queues, the source, paints, scalar checks, derivative
scratch and final destination. `peakKiB` includes both controls together.

The key issue is not just the record width. In that same case one step
had at most **2,766** currently live edges, but eight fronts held as many
as **683,073** edge records because entire flattened paths were active.
Any stronger producer needs a representation that can start subpath or
curve work near its first affected row, or needs to retain compressed
step products instead. Merely charging row spans misses this distinction.

```
math w=1920 boxes=539 off=0 starts=539 empty=0 segments=48418 controlSegments=48418 edges=46787 sortScale=379647 maxPath=1180
edgeB=76 peakResidentB=1280448 maxSingleB=160056 peakShapes=184 peakLiveEdgesOneStep=170 paletteB=299136 wakeB=36748 peakInputRowB=15060 maxEvents=169 peakWithWorkB=1294112
segmentsAt32=200150 startsAt32=1174 projections=98626 fallbackTests=13203 lookups=121942 retests=261269 events=119584 intervals=113576 visits=97668 inputRuns=112051 jointRuns=20432 outputB=33177600 compactInputB=729346
parallax w=320 boxes=80440 off=249 starts=80191 empty=216 segments=2652818 controlSegments=2659225 edges=2481677 sortScale=18873914 maxPath=7787
edgeB=76 peakResidentB=26767200 maxSingleB=3474340 peakShapes=6112 peakLiveEdgesOneStep=5722 paletteB=1287040 wakeB=326556 peakInputRowB=39600 maxEvents=3538 peakWithWorkB=26784304
segmentsAt32=3464217 startsAt32=89534 projections=3022416 fallbackTests=989667 lookups=2654170 retests=3737412 events=1688420 intervals=258259 visits=3451347 inputRuns=202049 jointRuns=30284 outputB=921600 compactInputB=2618646
parallax w=1920 boxes=80440 off=288 starts=80152 empty=32 segments=5423699 controlSegments=5439626 edges=5231864 sortScale=45234601 maxPath=14752
edgeB=76 peakResidentB=51913548 maxSingleB=6542156 peakShapes=5720 peakLiveEdgesOneStep=2766 paletteB=1287040 wakeB=355200 peakInputRowB=74080 maxEvents=3820 peakWithWorkB=51966200
segmentsAt32=15346161 startsAt32=139184 projections=9694587 fallbackTests=1533283 lookups=11530877 retests=23525229 events=10760591 intervals=3390560 visits=48145491 inputRuns=1971723 jointRuns=614557 outputB=33177600 compactInputB=16384610
peakKiB=137240
```
