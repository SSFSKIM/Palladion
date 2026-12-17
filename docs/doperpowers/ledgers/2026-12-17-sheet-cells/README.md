# Read only what a review sheet needs

Private CPU [producer model](cells.cpp) at 784c31094. From the
assigned checkout run
`bash docs/doperpowers/ledgers/2026-12-17-sheet-cells/run.sh`.
The [runner](run.sh) imports the actual spread and downscale bodies
from [jobs.cpp](../../../../cpp/daemon/jobs/src/jobs.cpp#L623)
(blob f42a5bbfc); synthetic inputs, no daemon, driver, GPU kernel,
PNG encoding or timing. The matched output is the complete row-major
sheet RGB, including order, unused cells, border and gaps of value 48.
The delivered frame list and the sidecar are not changed.

## Result: ask for the cell only when it is the last CPU product

[CPU checks](observed.txt) matched the imported loop for all 23,902
small source/cell combinations, reverse-cut probes and complete
sheets. All full-resolution opaque RGB24 round trips restored the
original RGBA bytes. The varying-alpha control preserved the sheet
but **not** the full frame, so do not infer opacity from sheet equality.

Twelve synthetic 1920×1080 renders, distinct frame keys, 480×270
cells. The final 1940×826 RGB sheet requires 4,807,320 bytes including
gaps. These are logical readback bytes, not measured bus traffic:

| consumer | stock | proposed | restored RGBA | CPU box taps |
|---|---:|---:|---:|---:|
| only sheet, early decline or other GPU reader | 99,532,800 | 4,665,600 | 0 | 0 |
| accepting cache writer or other CPU reader | 99,532,800 | 74,649,600 | 99,532,800 | 24,883,200 |
| late writer decline after full packing | 99,532,800 | 74,649,600 | 99,532,800 | 24,883,200 |
| full CPU, no alpha guarantee | 99,532,800 | 99,532,800 | 0 | 24,883,200 |
| twelve CPU cache hits | 0 | 0 | 0 | 24,883,200 |
| five distinct frames spread to twelve, cell-only | 41,472,000 | 1,944,000 | 0 | 0 |

The first three rows each model **24,883,200 GPU texel loads** in
addition to rendering. An accepting writer still consumes 99,532,800
bytes. Late rather than early decline costs 69,984,000 extra readback
bytes. The GPU-only reader still requires all full target images.
Drawing the cell only in the callback while leaving the writer's
unmodified full fetch enabled would cost **104,198,400** bytes, worse
than today. Prefer the cell route where the CPU does not need RGBA;
test full packing against an ordinary copy before adopting it.

| source → cell | cut | split boxes | partial sums | boxes wrong with early rounding |
|---|---|---:|---:|---:|
| 1920×1080 → 480×270 | 64×4 | 0 | 0 | 0 |
| same | 127×17 | 25,704 | 52,560 | 14,338 |
| 3840×2160 → 480×270 | 64×4 | 129,600 | 259,200 | 76,388 |
| 1919×1079 → 479×269 | 64×4 | 88,000 | 183,200 | 49,792 |
| 311×701 → 93×210 | 13×7 | 8,844 | 19,878 | 4,201 |

Thus a 64×4 producer can own the default 4×4 boxes locally. At 4K
choose whole 8×8 box owners or gather after composition rather than
rounding two halves. Three u32s per split box already require
1,555,200 B there, four times the packed transfer. At 160×90 → 480×270
the 43,200 B of source RGB suffice; don't transfer 388,800 repeated
bytes. One interrupted attempt consumed eight source pixels; the
retry consumed all 32 and matched new input after the old work was
discarded. Duplicate and missing tiles refused.

## Producer → file boundary

The independent file experiment at
`f1dcb1e9a:cpp/media/tests/delivery/sheet.cpp` consumes the same cell
shape. A cell lends 270 rows from the top, 1,440 bytes each, RGB
interleaved left to right. The final sheet stride is 5,820 B before
PNG's per-row filter byte. With 826 rows the file arm handles
4,808,146 filtered bytes, not just the 4,665,600 cell bytes. Charge
the producer's transfer **once**: delivery's fresh input counts
consumption of those bytes, not another GPU readback. With a mapped
single-cell staging buffer keep its 388,800 B live until the row
consumer releases it. Borrowed rows cannot outlive that mapping.
Do not add a resident full RGB sheet to a streaming design; the
checker materializes full images only for comparison.

For twelve distinct 4K frames the measured single-frame layout
projects to 398,131,200 B stock, 4,665,600 B cell-only or 298,598,400 B
full opaque RGB with 398,131,200 B restored. The cell reader and file
shape do not change. With eleven **verified** prior cells at the same
filter/geometry and render identities, a one-cell edit instead needs
388,800 fresh cell bytes and consumes 4,276,800 old cell bytes. A
pure permutation needs zero fresh cells. These are conditional input
counts, not a promise that reading discontinuous PNG ranges is free,
that the present sheet request supplies those identities, or that
old RGB can satisfy a cache write. The synthetic bytes are different
in the two probes: this joins costs, not an end-to-end file test.

## Decide before asking for pixels

* **Rendered, only cells required:** reduce final encoded bytes on
  device. The same applies to a store *known* to be declined and
  to another consumer that only needs the full **GPU** image.
  Keep the texture alive for that consumer; don't claim its readback.
  Model an additional pass reading the final texture once. A fused
  implementation could consume identical final codes, but cannot
  average unclamped, pre-encoding, pre-shutter or pre-rounded values.
* **Rendered, accepting writer or other full CPU consumer:** share
  a single full readback and reduce on CPU, as today. A second cell
  readback loses. A separate alternative here packs full-resolution
  RGB24, then restores every RGBA byte and uses stock downscale. This
  relies on [FrameOutput](../../../../cpp/render/frame/include/palladion/render/frame/frame.h#L22)
  guaranteeing alpha 255 ([final store](../../../../shaders/frame/composite_common.slang#L138)).
  Without that guarantee use RGBA. Do not change the cache entry,
  digest, keys or the writer's pixels. The separate RGB pass, packing,
  staging, host unpack, full CPU allocation, reduction, compression
  and disk work all still count. A late decline cannot retroactively
  save bytes. A backend failure isn't permission to publish a sheet.
* **Cache hit:** validated RGBA already on CPU. No GPU round trip.
  **Adjacent repeat:** reuse the last cell, not just the last source;
  copy it to this position too. The legacy sheet requests reuse but
  not the nonadjacent repeat callback. No speculative cross-job cell
  cache, no alias of incompatible cell geometry, no pick data inferred
  from the sheet. Full-resolution entity and sample-zero logic stay
  independent. An entity request does not use the legacy frame cache.

The [legacy request](../../../../cpp/daemon/jobs/schema/jobs.fbs#L107)
and runner default to a 4×3 layout of 480-wide cells, with cache on
when configured. [render_options](../../../../cpp/daemon/jobs/src/jobs.cpp#L468)
uses [cache_write=true](../../../../cpp/render/delegate/include/palladion/render/delegate/delegate.h#L209).
The [delegate](../../../../cpp/render/delegate/src/delegate.cpp#L363)
can call fetch **after** the callback; replacing the callback alone
does not avoid it. The [N4 loop plan](../../plans/2026-12-14-p1-c12-n4-frame-loop.md#L272)
instead distinguishes always, never and auto. Auto without a cost row
caches nothing. With a row, draw, load and incremental store costs
matter; changing readback changes that comparison. No assumption about
what fraction of a real job takes each route.

## Exact boxes, cuts and transport

One axis of length S requests D positions. For D≤S, distribute
the remainder in S/D by integer carry; edges are floor(i S/D).
When D>S the job clamps an empty interval to one source pixel,
so reducing to min(S,D) first and repeating floor(i S/D) on the
host is exact. The two axes factor independently. Area is an
integer sample count, not overlap weights. Sum RGB codes only and
round **once**, (sum + floor(n/2))/n. Recovering a code from a sampled
UNORM value means a point load and rounding, not a filtered sample or
sRGB texture decode. The probe checks the 256 scalar conversions in
float, not a backend's sampler.

Compare a gather owner per output box against source cuts processed
in reverse order. Each cut contributes a sum for every box it touches.
Only split boxes need a cross-cut accumulator. With known geometry n
is implicit; the direct representation is three u32s per split box
plus indexing. `partials` counts all contributions to those boxes,
not just the later ones. A scatter implementation needs ownership
or atomics, initialization and a final barrier. The checker stores
extra counts, rounded negative controls and all sums for verification.
Interrupted or duplicate cuts refuse; restart with fresh state, never
add a superseded attempt to an accumulator. Wait for the final clean
producer and read the slot before reuse. Neither route changes the
full-resolution rendering work. A source-load count is not a memory
transaction count or a claim about cache locality.

Pack four consecutive RGBs into three little-endian u32s, with one
writer per word and zero padding only at the very end. This models
a tight **buffer**, not a texture copy. The legacy
[read](../../../../cpp/render/frame/src/frame.cpp#L842) allocates
256-byte aligned rows, then copies tight pixels. Report that span
separately from logical RGBA. No inference about actual bytes on
a bus or unified memory. Full sheet assembly and PNG work remain.

## Bounds

Compute bounds in u64 before choosing a route. The largest possible
box count is ceil(W/min(W,cw)) × ceil(H/min(H,ch)).
For W≤16,384, cw≥8 and ch=max(1,round(cw H/W)), W/cw≤2,048
and H/ch≤1.5 W/cw≤3,072. Thus n≤6,291,456 there. The general
u32 limit is floor((2×UINT32_MAX+1)/511), **including rounding**.
A larger unsafe case falls back to the original operation instead of
silently switching to wide arithmetic. The 32,768-wide virtual white
inputs exercise the original loop without a GPU or a full allocation.
They are arithmetic witnesses, not claims a preset or device accepts
those sizes. The sheet-side and pixel limits constrain output cells,
not all possible source dimensions.

The safe maximum is **16,810,048** samples. White 32,768×4,104 → 8×1
returns 255; at height 4,105 the sum still fits but the rounding bias
wraps, and the stock loop returns 0 rather than 255. At 4,113 even
the sum wraps. This is why the optimized domain is guarded; repairing
the original on larger-capability hosts is a different decision.
