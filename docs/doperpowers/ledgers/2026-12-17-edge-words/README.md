# Keep the four samples, price the allocation

**For memory pressure, compare a fixed three-sample pool first if the
consumer can take sample zero in the dense planes.** It brings the
modeled combined peak down one frame-pool size class without a selector.
A dictionary almost halves separately published edge storage, but
doesn't save another class in that combined case. Don't infer a bandwidth
win: narrower records crossed *more* sectors and sample zero was an
additional read. If a rounded mean must remain directly accessible,
only compare the all-sample arms.

[Private CPU diagnostic](edge.cpp) at e80e676a7, [Linux observations](observed.txt).
Run `bash docs/doperpowers/ledgers/2026-12-17-edge-words/run.sh` in an
assigned checkout. Same [accepted W-3d fixture and full fold](../2026-12-17-pick-front/README.md)
including moving geometry, half-frame shutter, eight fresh poses and
diagnostic face colours. No GPU timing, actual production allocations,
native pixels, new setting or change to the existing form.

## 1080p frame 51

Of 16,588,800 positions, 12,116,172 had identical words and use no pool.
Of the other 4,472,628, respectively 1,271,511 / 1,085,383 / 2,115,734
had two / three / four distinct rounded samples. Each sample is seven
binary16 values: O.rgb, W, S.rgb. The alpha test for an ID, opaque
depth and the entire visibility computation stay separate and unchanged.

| Arm | Pool bytes/edge (2,3,4 unique) | Sum charged for eight separate pool products, MB | Edge data read, MB | Pool sector incidences, M | Peak isolated / with nodes, MiB |
|---|---|---:|---:|---:|---:|
| 0 current | 64 | 286.25 | 286.25 | 4.47 | 36 / 160 |
| 1 fixed, keep mean | 56 | 250.47 | 250.47 | 7.83 | 30 / 160 |
| 2 fixed, keep sample 0 | 44 | 196.80 | 268.36 | 7.27 | 24 / 144 |
| 3 dictionary, keep mean | 32,44,60 | 215.39 | 215.39 | 7.56 | 26 / 144 |
| 4 dictionary, keep sample 0 | 16,32,44 | 148.17 | 219.73 | 6.51 | 18 / 144 |

* Pool charge assumes exact successful per-pose demand, 256-byte
  aligned **per component**, not per pixel. Before alignment 0 and 4
  use 286,248,192 and 148,168,728 B. A single peak-sized product
  component costs 35,821,312 vs 18,531,584 B. If all poses instead
  use the same peak-sized grant, charge that eight times. Dense planes
  (24 B/pixel including edge and depth as logical data) are not removed.
* The last two numbers use the actual frame-pool function on a
  hypothetical scratch part with only the peak store, then with the
  peak node grant added concurrently, each aligned separately. Peaks
  need not occur at the same pose. Neither is a graph reservation.
  Texture heaps, heads, queue scratch, arguments, other work, alignment,
  placement, growth and previous high-water marks can change or erase
  the saving. At 320 f7 the combined 0,1,2,3 all land at 6.5 MiB;
  4 alone reaches 6 MiB. At 320 f51 these are 7.5,7,7,7,6.5 MiB.
* One full composite read of each differing pixel. Load the pool once
  into registers including the tag. In 2 and 4 add two 8-byte dense
  loads per edge, **71,562,048 B** overall; the producer writes these
  planes in every arm. The 4-byte edge index and the uniform pixels'
  loads are common and excluded. Total pool writes plus edge data reads
  are 572.50 MB in 0, 465.15 in 2, 430.78 in 3 and 367.90 in 4.
  The addresses are not free: sectors count each record's intersection
  with 64-byte sectors independently, 64-aligned pool, raster order,
  no reuse. Actual issue, atomic assignment order, vectorization and
  caching are unknown. Neither a perfect contiguous stream nor these
  individual touches measures device traffic.
* 3 and 4 need 9,540,891 **additional sample-tuple equality tests**
  beyond comparing samples 1–3 to 0, a first-occurrence palette and
  four selector extractions per edge. The first word supplies length
  before the rest of a variable read. 1 and 2 can load a known length
  without that dependency. All compact arms extract packed halves,
  including pairs straddling u32 boundaries; a native test would have
  to charge the instructions and register use. An aligned control for
  4 would instead keep each residual in 16 B, hiding the selector in
  a spare half. From the histogram that would cost **156,631,664 B**
  of pool payload, an extra 4 B per four-unique edge; no run or
  allocation claim for that layout.

## What must be recovered

At fff70c1e1 `cpp/graph/include/palladion/graph/forms.h:1–15` and
`cpp/graph/src/forms.cpp:18–23` specify y10.v1, a 64 B record for each
differing pixel in addition to the dense mean. All compact arms would
need a **different form**, not reinterpretation of those bytes.
`shaders/regions/compose.slang:87–108` reads the dense mean only when
edge is zero. Arms 2 and 4 exploit precisely that consumer: on edges the
dense field is the first sample rather than the mean. Another consumer
would have to reconstruct the mean with the original combine arithmetic.
Dense half storage would have to preserve the sample bits natively,
including signed zeros and subnormals; fall back if not certified.

Fixed arms concatenate the seven halves of each stored lane and pad once
to u32. Dictionary arms build a local list of unique seven-half tuples
in order of first use. The leading half holds four two-bit selectors and
the count. Store the list, skipping entry zero in arm 4. This preserves
**all four ordered tuples**, not just their sum. The decoder was checked
against every input edge and 256 combinations of ordinary, extreme,
signed-zero and subnormal words. Same weighted contribution after decode
using example overlay alphas (1, 0.5, 0.25, 0), no fast math or contraction.
This is a check before tone mapping, not a count of changed final bytes.

Two false shortcuts:

* Reading the rounded mean on edges changed 1,816,292 contributions
  even with uniform quarter weights and 4,472,601 with the example
  overlay. The former loses the bits between a float average and the
  half summary. Correlation with the overlay is an additional loss.
* Decode duplicates and keep the original four ordered multiply-adds.
  With weights 1/4 and the channel (65504, 2^-9, 2^-9, 2^-9), each
  small addition ties and rounds away. Combining the three equal
  weights first changes the result by 2^-9. Storing a palette is not
  permission to sum once per colour.

## Sizing and failure boundary

The stock guarded request is 16 words; stock sizing and retry count
64 B records (`cpp/render/view3d/src/view.cpp:199–202,341–360,514`).
The alternatives price a **new** word-addressed pool and one guarded
request per differing pixel, at most 14/11/15/11 words respectively.
Use zero for no edge, otherwise one plus word offset. Account for the
entire requested length before reading a variable payload. The CPU
model checks word packing locally and simulates allocation separately;
it does not read out of a condemned pool.

Equal initial byte budget (one word/pixel, the current pixels/16
records on these extents), complete links and sufficient ticket queues:
**all 24 poses miss in all five arms**. Even at 1080p arm 4 denies
2,692,894 requests in the serial order vs 3,435,828 stock. No cold
attempt saved. For 336 mixed-length orders/capacities, a straddling
request lost its grant and the partial excess plus subsequent denied
requests gave exact total demand. This mirrors the sequential case of
`shaders/gpu/palladion/gpu/bump.slang`, not a concurrency test. Keep
the maximum-request addressing guard, no reads through failed grants
and stock retries including the incomplete-node exception. Counts from
an incomplete fill must not size the successful edge output.

The script extracts `alignUp` and `framepool::chunkSize` from
`cpp/gpu/src/core.h:24–54`, identical there to fff70c1e1. See also
`cpp/gpu/src/core.cpp:5742–5769` for the product charge. A different
layout would also need compatible learned-capacity units, form splits
and producer and consumer bounds. At
`cpp/render/regions/src/composite.cpp:97–110` the present contiguous
slot check still prices 64 B times **all** pixels, not the measured
number of differing ones. That bound does not improve with a better
average. Arms 2 and 4 have the same 44 B worst case.
