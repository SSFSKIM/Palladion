# Compiling a relight without copying the factors

The [forward-stream test](../2026-12-17-relight-order/README.md)
saved retained bytes, but materialized the reordered factors beside
the raw ones. Can we trade one indirection at replay for a smaller
publication peak? **Yes, at the cost of more retained data and
additional gathers on every edit.** Private [CPU address model](address.cpp),
[observations](observed.txt) at f266a6ef3.
From a permitted Linux checkout:
`bash docs/doperpowers/ledgers/2026-12-17-relight-address/run.sh`.

## Results

Both sizes reproduced the prior operation and hit counts exactly.
The address plan matched 101,583 and 3,642,984 nonempty pixel-edits
respectively. The four-slot negative control refused its second
pixel without losing the original tag or shading values. Five slots
admitted both pixels including the inversion and late winner change.

| f0 | raw | peak copied / addresses | warm copied / addresses | copied sector visits | addresses + face / local gathers |
|---|---:|---:|---:|---:|---:|
| 320 | 8.28 MB | 13.08 / 9.61 MB | 4.80 / 5.67 MB | 255,197 | 390,268 / 419,127 |
| 1920 | 187.55 MB | 299.15 / 223.14 MB | 111.61 / 130.57 MB | 5,178,468 | 7,157,483 / 7,851,127 |

An interesting admission boundary: a raw capture plus its existing
half4 array costs raw+8N. A separate address program fits **within
those bytes** when H+4M≤8N, or N≥2×pixels+(M−N). Both poses pass
that test; 1920 has only 2,398,928 B to spare. A compiler's private
scratch, simultaneous final colours, additional reservations or a
sparse scene could erase that margin. Even a perfect hit-count
forecast alone failed: exactly N slots miss by 23 and 1,942. Adding
1/1024 rounded up fit these two, not the 4096 adversary in the
preceding test. Treat it as speculation, never an upper bound.

For repeated edits, test the **copied** stream first if its capture
fits. The two locality models both favored it and the address form
has an extra dependent read. Keep addresses as a separate admission
option. Where neither fits, preserve the raw sort rather than losing
the whole capture. These are work and storage results, not a hardware
comparison, and the precomputation may not repay a single edit.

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
