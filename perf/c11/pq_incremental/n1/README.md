# N1 Resource fills: keep the strip program, not the old paints

[Cross-frame resident slot and grid interface](retained.md): separate
seek controls and measurements beyond the per-exposure comparison below.

**Test final-program sharing first.** A positive opacity change can
alter every pixel, the opaque flag, all four sample transmittances
and the current label. None of those values enters the coverage
sweep. An insertion can instead change the classification of an
*already present* draw. Don't attach one unconditional mask per
path or leave a transparent placeholder in a missing draw's slot.

[Private CPU comparison](resource_test.cpp), [producer and host
pack](resource.h). **Passed on the original comparison pin** (below).
No changes to the frame pipeline, producer, graph, region tests,
package or shader. The independent test fixture [w_math.h](w_math.h)
is blob `607ee97673085e9eb70a4c3933d249a3c9648bfd` from
`a6591bff1:cpp/render/regions/tests/w_math.h`. This is the benchmark's
N1 package with eight within-frame shutter instants, not a PDL.
Use the private ref based on a6591bff1 for comparison; the earlier
research tree has different scene writer and evaluator sources.

## Coordinated CPU results

Advisor report :323, Release CPU, 926dc2861 plus only the CMake
include in 3e2b63ccd. Both primary tests passed; the disabled window
census passed separately. [First-exposure rows](exposure.tsv) are
transcribed from that report, not a second run here. These results
do not test a retained cross-frame program or a compact consumer.

* The first two layers of work really differ. On the insertion,
  Buckets flattened 50 paths (20,864 segments) instead of 2,337
  (934,040), but still executed 13,190 draw-row visits. Rows rebuilt
  six rows, 2,372 visits, reusing 10,818. Single diagnostic samples:
  Program 206,448 µs, Buckets 166,591 µs, Rows 36,579.6 µs.
* Steps 2–7 were palette-only hits in every arm. Program took
  65.28–87.64 µs there, with no bridge or flatten work. Its tracked
  cache was 172,988 B vs 31,563,372 B layered, **excluding** program
  and builder scratch. Shared bank words 11,221,024 B vs 45,258,640 B
  dense, with the same 895,008 B of palettes.
* The separate window saw 4,800 lists and 11,217,100 occurrences.
  All ten non-full lists were 2,287 draws at step zero of frames
  0,60,…,540. Exact ordered-key comparisons gave the counts at the
  end of this document. They measured opportunities, not a functioning
  cross-frame cache. Prioritize a bounded resident program over
  keeping buckets to optimize those ten transitions.

## What to discriminate

* **Program:** compare the ordered positive-alpha list by the full
  resource hash, bitwise Direct affine and fill rule, scoped to one
  immutable package, frame size and fixed context (1920×1080,
  Hybrid64, 64×4 strips, standard samples, default tolerance). No
  pose, frame number or entity in that key. Skip zero by the
  *binary32 product* of straight alpha and opacity, not the fixed
  alpha or rounded output. Empty paths retain a conservative key
  but don't take a paint. Keep every occurrence; even equal keys
  can have different colours and IDs. On a hit, update the current
  palette during comparison, without building a key array, looking
  up a resource, flattening, sweeping or repacking coverage. On a
  miss, overwrite any speculative palette writes and take the full
  stock bridge for the positive list and stock builder. A late
  mismatch can cost almost two list scans.
* **Buckets:** same hit path. On a miss, intern complete keys in
  a map and pass only new ones, batched, through the ordinary
  resource bridge and flatten/bucket stages. Keep segments, contour
  starts and bucket indices. Redo the sweep even for retained items.
  This isolates the price of geometry reuse from reusing coverage.
* **Rows:** same buckets, but skip the sweep when the entire ordered
  geometry list projected on that four-pixel strip agrees. Include
  every bucket participant, even a non-emitting one. The projection
  determines both passes, including the count per 4×4 cell that
  selects analytic vs mask. A changed projection recomputes the
  whole row, including earlier draws, winding from the left and
  implicit closes. A row that becomes empty is cleared. Neither
  an equal set nor the union of visible commands proves this.
  Both layered policies use the [same pinned row code](target.cmake)
  with one change in emission: write the row occurrence rank, not
  the unique item's paint number. Rebind each first command word to
  the current global paint rank at dense assembly. Keep data offsets
  relative to the row and recompute all bases and dispatch lists.
  Identical keys can occur twice in one row, or the same row can
  move to new paint ranks after a disjoint insertion.

Only validated, renderable Direct solid Resource fills are in scope.
A producer belongs to one exposure, one pinned resolver and a serial
caller. It neither validates inactive resources nor preserves error
ordering on malformed inputs. Discard on failure. Unsupported inputs
would need the ordinary path; never silently ignore a stroke, header
or unsupported placement. A borrower must finish with the result
before the next call. No forced preparation on product hits.

## Why the last representation matters

At a6591bff1 `cpp/render/frame/src/frame.cpp:664–675` parses
resources once across steps but prepares distinct strips per step.
`cpp/render/tier0/src/gpu_resolve.cpp:219–273` packs five uint32
arrays and a separate palette per step. The private **WordBank**
copies those five arrays only on a program miss. On a hit reuse the
five bases while appending every step's own paints, including its
current entities, and keep the original output base. Index by offsets
rather than pointers into growing arrays. This lets the serial
producer overwrite its borrowed result. It still keeps the dense
word-count refusal and doesn't model buffer limits, uniform encoding,
residency, GPU access or any change to the opening pick contract.

The [benchmark builder](../../../../cpp/ir/tests/py/bench_builder.py)
sets 47 fixed groups, 2,337 paths, 71 cubics and 214 points per
path; the first 50-path group starts at zero. The prior first-frame
control at a6591bff1 reported 2,287 opening and 2,337 closing draws,
2,337 distinct resources, and 1,157 changed 8×8 blocks before half
packing. Those are not counts from this producer.

If the opening is followed by seven identical full geometry lists
and every step needs strips, the workload prediction is:

| Policy | Draw flattenings | Input points | Complete program packs |
|---|---:|---:|---:|
| Stock | 18,646 | 3,990,244 | 8 |
| Program | 4,624 | 989,536 | 2 |
| Buckets / Rows | 2,337 | 500,118 | 2 |

The program hit still writes 2,337 × 48 = 112,176 palette bytes;
the eight logical palettes total 895,008 B. Six repeated programs
avoid at least 6 × 8,100 × (4+1) × 4 = 972,000 B of header and
dispatch words, plus the actual commands and payloads. They don't
remove a Y5 write or a pixel resolve. Only the two layered policies
can avoid the extra 2,287 flattenings at insertion. Map probes,
retaining segment arrays, projection and command relocation must
earn that difference. If the entire exposure has one geometry list,
they save **nothing** over Program. If both representations pass,
the next question is whether enough *demanded* exposures have more
than one geometry list to retain buckets even temporarily. Count
that before paying the memory cost on every frame.

## Reproducing the first comparison

Use only the prebuilt N1 package (SHA-256
`3ae5f41db69abddc807aaf512f6256a381cca4fd6f3b76e1ea26707d14dcf4e9`;
the test also checks its package key). In a dedicated private build
when released, with `PLD_W_MATH` pointing to that file:

```sh
d=perf/c11/pq_incremental/n1
cmake --preset release -DCMAKE_PROJECT_Palladion_INCLUDE="$PWD/$d/attach.cmake"
cmake --build --preset release --target pq-resource -j1
build/release/bin/pq-resource --gtest_filter='ResourceFills.*'
```

Require all enabled tests to run and pass. The paint-limit control
compares 65,536 nonempty occurrences plus an empty path against
stock and checks genuine overflow on all policies. The incidence
signature alone cannot see empty paths or enforce the paint limit.
The original two-test result predates this additional control.
For the occurrence control take a visible real
resource and test duplicate insertion, a deliberately stale bank,
ID zero overwrite, tiny positive alpha rounding to fixed zero,
zero suppression between raw ranks, opaque/translucent exchange,
removal, an offscreen insertion shifting paint ranks without row
contact, a rule change and an empty list. Then use two independent
opens: compare the N1 description to the evaluator snapshot byte
for byte, prepare all eight reference lists from the latter, and
compare every arm to fresh stock strips and CPU resolves. Check all
word arrays, paint bytes, sample metadata, non-time statistics,
unrounded RGBA, point alpha, entity and overflow counts. Also check
the prior changed-block count and that the opening word slices and
palette survive later appends.

Read the printed quantities separately. Fetches and resource bytes
are actual callback traffic (each bridge deduplicates within its
batch); bridge bytes are serialized subset size. Segments are new
work; fresh segments count every occurrence. A sweep is one
draw-row visit. Dashes mean the stock builder doesn't expose these
internal counters. Row bytes are included in cache bytes: retained
vector capacities and map payload only, excluding ordinary builder
scratch, output, transient allocations and map node overhead. Both
layered arms reuse the row allocations, only Rows reads old content.
Program bytes include sample positions, excluding the palette; bank
totals are the five packed arrays only. Fresh microseconds start
**after** parsing all steps, candidate microseconds include each
needed subset bridge and exclude the bank. Single serial diagnostic
samples, not a throughput comparison. No speed claim without a
matched end-to-end run including the actual consumer and lifetimes.

## Is the insertion case representative?

**Predicted and confirmed by the signature census.** In the M4 verdict window
(`cpp/scene/tools/m4/batch.sh`, frames [0,600)), expect just ten
non-full lists among 4,800 demands. Test that prediction separately
with `--gtest_also_run_disabled_tests --gtest_filter=ResourceFills.DISABLED_OrderedWindow`.
That optional test only reads N1 descriptions. It compares full
ordered signatures and counts positive-alpha occurrences, not
nonempty paths, successful preparations, timing or pixels.

The builder's first ten one-second beats start one 50-path group's
smoothstep at zero apiece. All placements and paths are fixed.
At 60 Hz × 8, times are j/480 seconds. For the five sine opacity
expressions, 2t+i is on the 1/240 grid, i in {0,10,20,30,40}.
The nearest grid points to the nine sine minima in [0,60) radians
have numerators 1,131 + 1,508k for k=0..8. The closest distance
is about 0.000111 radians; even the smallest ideal half-offset
sine is above 3e-9. The first nonzero smoothstep is above 1.29e-5.
Their product remains representable as a positive float, though
not necessarily a nonzero fixed alpha. Eval uses double sine,
then `opacity_shows` tests positive narrowed opacity
(`cpp/eval/src/{expr_ops.cpp,frame_snapshot.cpp}`). Confirm the
actual transitions on the package rather than trusting the clock
or using this calculation as an admission rule.

| Retention under serial demand | Program builds | Draw occurrences on misses |
|---|---:|---:|
| Fresh every step | 4,800 | 11,217,100 |
| Reset program each exposure | 610 | 1,425,070 |
| Last program within one pinned package | 20 | 46,240 |
| Keep one program, bypass shorter misses | 11 | 25,207 |

Length decides **replacement only**; it is never evidence of
equality. The last row needs separate scratch/output for a shorter
miss without evicting the full program. A first short list seeds the
slot, the next full list replaces it, and the nine later short lists
don't displace it. Current palette and IDs still bind each time.
The per-exposure unique shape count is predicted at 1,402,200:
retaining buckets saves just 1.60% of the frame-local Program
flattenings over this window. Test a bounded immutable word-template
slot before a long-lived segment cache. No package-wide retention
is implemented in the producer. The census assumes every step
is actually demanded in sequence; graph pruning, contention or
independent workers change the economics, never the output rule.
