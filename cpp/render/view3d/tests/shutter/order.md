# Does sharing static order still help after scatter?

**Fewer scatter and order operations on CPU, equal reservation on Movers,
unknown device speed.** The [validated NVIDIA L4 run](validated.txt)
matched every synthetic output word. Same immutable input for both,
no second opening pass. No production change. [Earlier selection study](README.md) and [raw counts](order.txt).

## Per-frame work: synthetic Movers, 320 × 180, frame 17

| counted unit | fresh U8, streamed | reuse static |
|---|---:|---:|
| input spans visited (count + scatter) | 3,524,938 | 1,655,280 |
| CSR entries claimed, also scatter writes on success | 2,519,861 | 922,314 |
| nonempty pixels claiming a contiguous slice | 279,635 | 112,222 |
| insertion comparisons + merge comparisons | 2,940,558 + 0 | 631,660 + 714,536 |
| shifted references | 2,055,968 | 356,518 |
| keys fetched incl consumption | 6,866,655 | 4,346,697 |
| extra stationary count reads | 0 | 1,023,968 |
| composited/hashed raw hits | 2,519,861 | 2,519,861 |
| trace passes per attempt | 44 | 49 |
| trace scratch bytes | 4,026,112 | 4,026,112 |
| trace total bytes incl stream and readback | 19,111,936 | 19,111,936 |

No weighting or clock. The extra phase also clears 921,600 B of lane
heads, scans empty pixels, stores a temporary word per pixel and reads
one per pixel per step, and requires eight dependent traversals through
the static slices. A key fetch reads a span and reconstructs depth; a
counter read is not a key fetch. Atomic issue order can change insertion
counts: the CPU uses a fixed scramble per batch, static input before
movers, reverse pixel reservation order. Actual device contention, cache
behavior, tails and occupancy could change the verdict.

The earlier two-directory arm at `9f066e933` took 20,033,536 B. Now one
atomic reservation per nonempty pixel assigns four adjacent lane slices
in lane order. Static first: after sorting, the high byte of each first
reference holds that lane's length, the low 24 bits remain the span index.
The future packed output word holds the first base and four occupancy
bits, overwritten only after the final merge. Every later step may clear
and reuse the entire head array. No spare storage assumed from the inputs.
For Movers the sum of static and peak moving capacities exactly matches
peak fresh demand (228,221 + 86,985). Separate rounding or a sentinel
slot still cost 256 extra bytes on the deep and frozen fixtures. Storage
parity depends on having a deferred output word; don't assume it on a
different output path.

## What was actually checked

- [Input and reference](oracle.h): 827,640 shuffled lane spans from all
  mesh draws of the earlier study. Exact eight explicit mover poses, not
  continuous reconstruction. Both arms get the same already projected
  and scan-converted input (16 B per run, residency charged once, upstream
  work excluded). At each position interpolate quantized reciprocal depth
  between span endpoints; decreasing depth then increasing face ID.
  Recompute moving depths. Match a synthetic integer over fold with entity
  and depth tints, alpha one for entities 1…5 and half otherwise. Four
  raw sums, diagnostic packed code, opening lane-zero ID, ordered digest
  and layer count per pixel, 32 B total. Not lights, cards, native raster,
  AgX, sRGB or the graph's Y10. Expect different ties/codes from the
  earlier floating-depth study.
- [CPU](order.cpp): compare every ordered (depth, tag) sequence with
  fresh wide-integer expansion + sort, **including all hidden hits**, then
  every output word. Movers: 157,502 hits behind opaque geometry, 28,366
  adjacent ties, 285 picks change if sampled late. Frozen retains every
  opening ID but changes 5,916 packed pixels. Separate 65-pixel case:
  74 layers at one lane, equal-depth tie won by the lower ID, opaque mover
  uncovers the stack, crossing depth ramps, last partial group occupied.
  Depth limit 96 checked by host before dispatch; unsupported cases are
  outside this experiment, not approximated.
- [Graph](graph.cpp) + [Slang](scatter.slang): actual module compilation,
  VulkanCore **TraceDevice** admission, recording, completion, report
  readback and retry. Trace runs no kernels; inject only demand words, not
  pixels. At `bb4edbfbc9fde5efe2f62cc8db49ff927db34e03`, e4 independently
  ran trace and the Vulkan battery with validation on NVIDIA L4, driver
  615.71.10, Vulkan 1.4.351. Both passed. The 13 native reservations
  matched the trace line for line. The device test required every demand
  and accepted picture word to equal the CPU oracle; digest + count are
  diagnostics there, not a collision-free proof of hidden order. This is
  real GPU consumption of synthetic spans, not native view3d raster or a
  speed measurement.
- Overflow: one slot short, then exact-sized replay. A bad phase is not
  scattered or consumed; later phases may still run. Reject the entire
  output, grow from exact counts, carry nothing. CPU count claims including
  retry: 5,039,722 fresh vs 1,844,628 shared. Both submit all passes and
  copy full output twice in that pair; do not double all work, since some
  phases abort. Separate shared Movers probe with only moving capacity
  short tests the accepted-prefix case. Zero moving demand uses a one-word
  sentinel. No gate, daemon, public job or policy is installed.

## Replay from repository root, Linux

Source pin `44baf69e5edbcdcf9fe8517f6caaff90036f563a`. CPU then trace,
sequentially, in a private checkout with the pinned dependencies:

```sh
d=cpp/render/view3d/tests/shutter
bash "$d/run.sh" order
bash "$d/run.sh" replay
bash "$d/trial.sh" configure
bash "$d/trial.sh" build
bash "$d/trial.sh" trace
```

Only that explicit configure imports the test targets. Private build and
generated files in runtime-580aaa8a. One compile at a time, nice 18.
The earlier 320 study's 26 rows reproduced after extracting projection.h.

**Replay requires a new named L4 booking:** allow five minutes including
sync, configure/build and cleanup; one validation process, no timing,
two-minute timeout. On the booked checkout run the three trial.sh commands
above and, only on success under the named L4 slot with PALLADION_GATE_HOST=l4,
`bash "$d/validate.sh" booked-l4`. One disabled-by-default Vulkan case under
the battery guard, 13 submissions (deep, movers, frozen, two arms, failure
and replay plus one isolated failure). Keep the battery's shared lock.
Stop on any refusal, skip, count/word difference or validation error.
