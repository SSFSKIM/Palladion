# Before the polygon port: do not pay for opening twice

Follow-up: [scatter, order and full synthetic output with retries](order.md).

**Try a single static raster plus eight explicit mover evaluations first.**
Keep the opening ID from their step-zero merge. A sparse second producer on
top of a whole opening is not an obvious win, even on a fixed camera:
at 4K just 17.8% of pixels were active but they took 83.5% of the swept
triangle/tile pairs. The row packets beat per-tile expansion here; the
untiled control challenges the need to send either list. Compare them on
device before committing to a new estimator. No device, time, image-quality
or production policy result here.

## Replay and scope

Private standalone Linux CPU probe `1540cc78fd183dbe7810f8e85cce3323cccfc928`
on `911273d4a5e44ac05531bcd3615e8e67217c6811`. From that checkout's root,
sequentially, with assertions on:

```sh
d=cpp/render/view3d/tests/shutter
bash "$d/run.sh" build
bash "$d/run.sh" check
bash "$d/run.sh" hd
bash "$d/run.sh" uhd
```

[Observed stdout](observed.txt) excluding date, disk, load and PID headers.
The [driver](run.sh) checks the git blob hash and imports only the geometry
constructors, draw calls and motion lambda of perf/tools/w3d/src/w3d.cpp
(remove the unused capture when hoisting). No FlatBuffers, text library,
graph, TraceDevice, GPU or build-system changes. This is an executable
geometry/cost trace, **not** a run of the native graph test.

- Match [Movers](../pixels.cpp#L945): all 13 mesh draws including coplanar
  panes; fixed opening camera, four moving models, no overlay. Evaluate the
  actual trajectory at (frame + 0.5 j/8) / 60 seconds, j=0…7, plus j=8
  for the fitted bound only. Never reconstruct from a discrete snapshot.
  Omit the nine stationary cards (their glyphs and display domain can still
  interleave), lights and actual radiometry. The model uses float model and
  vertex inputs, double camera/projection and near-plane clipping of the
  static ground, two-sided raster even on opaque faces, top-left ownership
  snapped at 1/256 px, four lanes, reciprocal depth as float then face index
  for ties. Not native front-face, clipping, deduplication or depth rules.
- [Selection](probe.cpp): start/middle/close per moving vertex. Projected
  quadratic Bezier control hull bounded in x, y, x+y and x−y. Pad 4/256 px
  per axis. Verify that every exact U8 vertex lies within that pad of its fit
  (worst observed 2.375/256). This certifies these discrete samples only;
  a three-pose extrapolation is **not** generally safe. Moving near-plane
  crossing, unknown motion and topology changes are outside the trial.
  Static geometry projects once. Charge even the static bins, and intersect
  each span with a tile mask from moving triangles, not just visible hits.
  Compare every row interval against direct tile tests and decode every
  packed active pair against expanded order, including holes and splits.
- [Consumption](consumer.h): the expanded arm consumes a face per active
  tile. The other arms consume a row of up to eight adjacent tiles per
  word (20-bit face, 9-bit x, 3-bit length minus one; abort outside this
  domain). Face order is monotone. For each covered sample record one word
  per primitive with an eight-bit time mask. Fresh deposits each instantaneous
  scan interval immediately, OR-ing into the last word if possible. Events
  sorts endpoints for movers first and deposits constant masks. No eight
  streams of endpoints, no persistent per-time hit array. Both still need
  all instantaneous moving depths. All arms use the same integer half-space
  row solve, not the incremental DDA of the camera study at cd7fcd63b.
- [Untiled](floor.h): scan each face across its own y range, no splitting,
  charge every covered sample even outside active tiles. Report both all
  eight views and static once + movers eight times. Its eligible hit total
  matches the sparse consumer; depositing directly without a tile index
  assumes a scatter destination and ordering solution, **not** free on a GPU.
  Also test packing four lanes into one pixel mask (32-bit face + 32 bits
  lane × time) and check every decoded lane sequence. This prices payload
  after grouping, not obtaining the groups.
- At 320×180 positions 17, 7, 51, independently enumerate integer point
  coverage on all instantaneous triangle boxes, sort all hits per lane
  including hidden ones. Compare the whole sequence at each time with the
  sorted static list merged with current movers on active tiles and opening
  lists elsewhere. Compare opening lane-zero entity, four linear values and
  RGBA8 across the entire output. The depth-tinted base colour, front-to-back
  opacity, black backdrop and sRGB code are diagnostics, not GGX/AgX.
  Shared projection, depth and output functions. Frame 7 clips two ground
  faces at near. Frozen selects nothing. Forcing a view-wide invalidation
  selects everything (selection control, not an orbit).
- At 1080p and 4K, position 17, check complete mask sequences between the
  three consumers and pixel packing, and hit counts against untiled. **No**
  large-frame sort, illumination or output replay. Scratch for the verifier
  includes all controls; the logical bytes below are not allocations.

## Which work actually goes away?

Frame 17. 500,930 indexed vertices (170,244 moving), 993,444 triangles
(336,704 moving). Optimistically share each indexed projection: 4,007,440
vertices over eight independent views, 1,692,638 sharing static vertices,
841,418 for the opening + two additional mover poses **before integration**.
The verified packet consumer actually uses the eight exact samples plus the
close, or 1,862,882. Do not attribute three-pose cost to that result.

Logical list bytes including 32-bit offsets per tile or row plus sentinel,
excluding the active mask and construction. Unpacked spans take eight
bytes; list entries and split packets take four. At 4K, forming the lists
also requires 1,726,436 attempted row intersections, 1,722,772 unsplit
intervals before selection, moving range updates, prefix scans and scatter.
Materializing those intermediate intervals alone takes 13.78 MB.

| width | active pixels | active / all references | list B | span B | packet B |
|---:|---:|---:|---:|---:|---:|
| 320 | 12,672 | 961,625 / 1,168,707 | 3,850,184 | 6,896,168 | 3,448,228 |
| 1920 | 378,880 | 1,882,069 / 2,289,695 | 7,657,880 | 8,652,720 | 4,328,620 |
| 3840 | 1,477,504 | 3,508,299 / 4,201,657 | 14,551,600 | 11,072,108 | 5,598,808 |

Lane rows = triangle × pose × pixel row × spatial lane entering the
interval solve, including empty work. Visits = covered samples before
time-mask merging, counting a static layer once where shared. Add the full
opening to sparse arms to model keeping the current producer and its picks;
this intentionally charges active opening work twice. Untiled shared gets
its opening in the merge. No operation weights or speed ratio.

| 4K strategy | lane rows | visits |
|---|---:|---:|
| Eight fresh whole views | 145,883,356 | 362,841,644 |
| Opening only (no blur) | 18,227,468 | 45,324,850 |
| Opening + expanded, exact U8 | 235,445,708 | 157,435,074 |
| Opening + packed fresh, exact U8 | 88,373,976 | 157,435,074 |
| Untiled shared, exact U8 | 73,080,332 | 132,805,166 |

**Break-even for a different estimator:** after a whole opening, the
remaining allowance to match untiled shared is 54,852,864 lane rows and
87,480,316 visits, separately, before counting bin generation or any new
solver work. These are coordinates, not fungible currency. Reusing opening
static fragments would help, but a resolved opening colour does not expose
layers. At 320 there were 202,888 samples with both kinds visible. The
fresh control had 286 changed picks if read late, 36,317 later samples
with unchanged front face but changed depth and 1,372 pixels with changed
codes against frozen. All three small cases matched the direct reference.

**Do not start with sorted events.** At 4K they cut 112,110,224 sparse
deposits to 81,987,673 but added 82,241,304 endpoints and 119,948,658
insertion shifts. They do not reduce the final word count or depth work.
At 320, 597,462 of 862,033 packets produced nothing. Coverage storage, not
triangle IDs, is the larger risk: 327.95 MB of 4K lane words vs 228.74 MB
of pixel records, before offsets. At 320 that reverses (2.34 vs 3.87 MB).
Streaming one eight-row strip reduces 4K peak payload to 3.24 vs 2.28 MB
but does not solve contention. The 4K peak is 37 distinct faces per lane
across time, or 83 per pixel; an eight-entry lane cache spills 41,232,934
words, not a rare fallback. These include hidden layers, not just visible
depth complexity. Recover exactly or reject the entire attempt.

## Output and failed attempts are not free

At this pin [forms](../../../../graph/src/forms.cpp#L19) require 24 bytes
per Y10 pixel (OW, S, edge index and depth) plus 64 per differing sample
record, plus the opening ID plane (4 per pixel). Just the fixed planes
are 1,592,524,800 B for eight 4K views vs 199,065,600 B for one. These
are cumulative logical writes, not residency; recycling does not eliminate
the writes. Both still pay the opening IDs, [picture and picking](../../../regions/src/composite.cpp#L270)
(16 + 4 B per pixel) and [test encode](../../../../../shaders/view3d/control.slang)
(20 B per pixel including linear words), the latter three together
331,776,000 B. Keep the full output even if the active area is small.
A device-only reader can omit the test encode **on both sides**. No
readback bandwidth, overdraw traffic, edge occupancy or page allocation
inferred here. These counts do not price the omitted cards or shader work.

Retry accounting follows [check_cycles](../pixels.cpp#L1076), not an
executed failure here. One failed view at zero-based k costs 16−k recorded
views stored, 16 recycled; at k=7 that's 9 vs 16. Record both attempts
including output work; only an explicitly carried, accepted opening pick
can survive. A one-unit sparse trial without carry must charge a failed
full attempt plus the successful one, not just rerun the overflowing row.
For example repeating the packed fresh path in full would issue 176,747,952
lane rows at 4K, more than eight clean whole views. Suppression may save
actual work on a failed attempt. Never count partial results as accepted.

**Device falsifier, not authorization:** match full graph inputs including
cards, lists and readback or identical device-local consumers; use stored
and recyclable controls, forced overflow, frozen and nonmonotone positions.
Measure projection, active discovery, scatter/order, all output and growth.
If direct static sharing wins, drop separate swept bins for fixed U8. For
continuous exposure, re-open them only if measured savings can pay for the
new geometry and error controls. No inference about actual continuous
motion, native correctness, or a choice of default from this experiment.
