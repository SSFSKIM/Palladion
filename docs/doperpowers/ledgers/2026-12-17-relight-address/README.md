# Compiling a relight without copying the factors

The [forward-stream test](../2026-12-17-relight-order/README.md)
saved retained bytes, but materialized the reordered factors beside
the raw ones. Can we trade one indirection at replay for a smaller
publication peak? Private [CPU address model](address.cpp), f266a6ef3.
From a permitted Linux checkout:
`bash docs/doperpowers/ledgers/2026-12-17-relight-address/run.sh`.

## Representation and fallbacks

* Capture into two arrays with the same ordinal: **discardable**
  next/plane (16 B) and **kept** tag + four shading factors (20 B).
  Together they cost the same raw 36 B as interleaving. This needs
  a different physical form, not an alias into an immutable product.
  Emit a separate contiguous program per pixel and its start/count
  directory. Each operation is a **28-bit global factor index** and
  **four active-lane bits**. Zero is a valid address. The input count
  must not exceed 2²⁸; a larger capture falls back, never masks an
  out-of-range ID. Keep the original 4096 guard per pixel.
* A split operation has a different mask from its source, but the
  end-of-tie annotation belongs to the source: every original hit
  appears exactly once per covered lane. Set four spare tag bits 5–8
  during compilation and read only those for the operation's lanes.
  Preserve original draw, mask and facing. One compiler owns each
  pixel and each of its hits, reading raw links until publication. An
  actual shader would first collect the bits locally per hit then make
  one final store, ordered before any replay. No scatter to a different
  pixel, no inter-thread read/modify/write across pixels.
* A program miss condemns the *whole* candidate. The original fields
  remain available to the ordinary linked resolve, including where a
  previous pixel already had tie bits filled. A device implementation
  needs a distinct guard and final admission decision, bounded 16,384
  operations per pixel, read before any use. The artificial 4/5-slot
  case tests complete-range refusal and preservation of all raw tag
  fields and factor colours, not GPU allocation, session invalidation
  or graph retry scheduling. Partial views are never reused. An older
  published capture must not be patched.
* Release next/plane and raw head/count only once the compiler is
  known to have succeeded and their last users have drained. The
  retained form must keep the original relight identity, current IDs,
  device arithmetic and coverage obligations. Do not infer an ability
  to relight a pose change. A compatibility test on the actual device
  must include moving a tie winner.

## What is measured

Same all-translucent W-3d fixture and ordered compiler as the first
test; frame zero only. Recompute three factor colours through the
new address stream and compare every nonempty pixel's accumulator,
layers, front draw and packed sample words to the copied program. The
latter was compared with the fresh full sort in the first probe.
Recheck hit/operation counts across probes. The checker exercises
32-row bands with stripe-relative offsets and a separate logical
global prefix for the cost calculation. Real code must rebase and
validate each ID before packing. Sizes are logical bytes, not actual
reservations. No allocation or bandwidth result.

For H=8×pixels, N hits and M emitted operations: raw H+36N.
Copied peak raw+H+20M, retained H+20M. Address peak raw+H+4M,
retained H+20N+4M. No private sorting scratch or final outputs
in those figures. The capacity comparisons assume N is already
known; a forecast that knows it is favorable, not a device method
of obtaining N. The actual allocation would need to budget for the
published *capacity*, even if few of its extra slots are populated.

The replay proxy executes groups of 32 adjacent pixels. At each
loop iteration count distinct aligned 64-byte sectors containing any
requested word of the 20-byte records, plus sectors for the 4-byte
instructions in the address variant. No cross-iteration reuse,
no cache effects. The copied control lays records out in pixel order.
The address program gathers either in face order within a stripe,
breaking ties by pixel, or in pixel order before reordering the
hits. These bracket qualitatively different localities, not guaranteed
extrema. Ordering in the native raster is unknown. Both arms would
also read the pixel directory and write the result.
