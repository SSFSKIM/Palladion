# Is a second NV12 readback necessary alongside CPU RGBA?

**Not for a known conversion profile. Keep the GPU path until native
parity is demonstrated.** First compare the simple float table against
the existing conversion on a verified CPU cache hit. A pre-scan to
route a whole frame by absence of rounding ambiguities rejected even
ordinary synthetic noise within the first few KiB. The arithmetic,
not just the matrix and tags, matters.

Private numerical and byte-accounting comparison, not a device test.
The question is specifically a **CPU 4:2:0 sink plus an independently
needed exact CPU RGBA**, e.g. an accepting cache writer. Both want
the *same* final packed image; no alpha inference and no conversion
from an earlier linear or unrounded result. Distinct from the
[shutter experiment](2026-12-17-shutter-delivery.md), where all
inputs were well away from a rounding boundary.

## Where the comparison belongs

* Legacy at `eeb47719f`: [encode_job](../../../cpp/daemon/jobs/src/jobs.cpp#L811)
  actually selects RGBA for "readback". "nv12" is the raw concatenated
  GPU result used as a comparison source. Don't silently replace that
  reference with the CPU algorithm it would be testing. A readback
  sink can also pipe NV12 to FFV1. [Drain](../../../cpp/media/src/readback.cpp#L114)
  waits and maps before delivery; preserve refusal, order and final
  checks. A rendered cache store may independently fetch full pixels
  **after** the callback; no saving unless the full fetch is necessary.
  An uploaded cached frame can stay for a hold, not one upload per
  repeat.
* N4 S15/S16 (`fff70c1e1:docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md`)
  uses distinct output roots, shares one RGBA root with cache write,
  and converts cached RGBA through a small GPU graph. That is the
  baseline, not evidence a dual-root graph is operating here. Matching
  CPU conversion to itself would not prove identical bytes to that
  graph. Keep final verdict/eligibility, commit gates, reservations
  and failure semantics. This study does not change any of them.
* **Not hardware surfaces.** [VideoToolbox and NVENC](../../../cpp/media/include/palladion/media/sink.h#L11)
  already take GPU destinations with no CPU NV12 readback. Converting
  on CPU for those paths invents an upload and does not satisfy the
  ownership and completion protocol. Metal plane arithmetic also has
  a different summation order. Unified memory does not make byte counts
  into PCIe transactions.

## Numerical controls

[Standalone probe](../../../cpp/media/tests/delivery/probe.sh) `--dual`.
As in the shutter comparison, import the production float rows
([convert.cpp](../../../cpp/media/src/convert.cpp#L15)) and arithmetic
and word assembly of [csBuffer](../../../shaders/media/convert.slang#L52).
The CPU adapter computes a left-associated dot and does not contract.
Test two hypotheses for UNORM decoding, float division and multiplication
by a rounded reciprocal. Neither is a claim about a device. Pinning
contraction off alone does not choose texture normalization or
parentheses inside a dot.

The [CPU candidates](../../../cpp/media/tests/delivery/dual.cpp) are:

1. Direct float32 with a 256-entry normalized-code table. For each
   2×2 block in raster order a,b,c,d, sum chroma as (a+c)+(b+d),
   multiply by 1/4, then evaluate the row. The plane diagnostic
   instead accumulates ((a+b)+c)+d. All use the encoded RGB bytes
   and ignore but do not change the alpha byte.
2. Integer row with a near-half guard. Take **the stored float**
   coefficients (not a rederived decimal matrix), divide by 255 for
   luma or 1020 for chroma, and round to Q23. Dot luma codes or three
   integer sums of the four pixels; add the exact Q23 offset. Outside
   a radius of 4096 Q23 units around any half integer, round directly.
   Inside, replay the *original* four pixels in the chosen float tree.
   Don't reconstruct that tree from three sums. The diagnostic also
   evaluates the alternatives everywhere to count disagreements.
   No assertion that adding this guard beats the simpler table.
3. Unknown profile: discovery only, reject the first uncertain block
   **before** submitting any prefix. A full success would cost another
   pass or storage for speculative bytes. A refusal needs a still-valid
   original source and paid fallback. The guard bounds specific
   numerical models, not undocumented shader behaviour.

### What passed

Source `e487fb528` with only ledger prose added at `e5eefa83d`;
[raw counts](2026-12-17-dual-readback.txt). One serial CPU process,
no codec or timing run. All six synthetic frames, including a padded
source, matched the complete packed reference bytes in each tested
comparison: direct table vs division, guarded integers vs division,
guarded integers vs reciprocal, **each against its own** csBuffer
adapter. Original RGBA and padding stayed untouched. All 12 stopped
prefixes and five invalid shape/stride checks passed.

For all 16,777,216 RGB triples, 16,381 hit the luma guard. Unguarded
Q23 differed from division at 128; reciprocal vs division at 73
(reproducing N4's witness); changing only the luma dot parentheses at
30. No disagreement outside the guard. For chroma, count the complete
lattice of 1021³ **sum triples**, not all arrangements of four pixels:
1,038,572 Cb and 1,040,398 Cr triples hit the guard. For fixed R,G
sums, a sorted doubled period of B residues gives the exact count in
the circular near-half interval; this method also matched exhaustive
enumeration on luma. These fractions are not probabilities for a frame.

**Even for one fixed buffer profile the sums do not suffice.** Using
the known N4 tuple in raster order (45,116,103), (166,147,28),
(165,180,171), (19,220,122), the division buffer path returns Cb 109.
Transpose that block by swapping the middle pixels: Cb 108 from the
*same* buffer calculation, same three sums. Q23 without replay gives
108 for both. This extends the earlier plane-vs-buffer order witness
without switching output kinds.

| input | uncertain 2×2 blocks | wrong bytes, Q23 alone vs division | division vs reciprocal | pre-scan B |
|---|---:|---:|---:|---:|
| 1080p constant (113,105,105) | 0 / 518,400 | 0 | 0 | 8,294,400 |
| 1080p noise | 3,138 / 518,400 | 26 | 11 | 1,328 |
| 1080p constant (9,198,149) | 518,400 / 518,400 | 0 | 2,073,600 | 16 |
| 1080p alternating transposes | 518,400 / 518,400 | 259,200 | 259,200 | 16 |
| 1916×1078 ramp, pitch 7680 | 3,057 / 516,362 | 28 | 0 | 304 |
| 3840×2160 noise | 12,015 / 2,073,600 | 84 | 44 | 4,288 |

The 4K frame needed 8,116 Y, 1,899 Cb and 2,033 Cr lane replays;
sequential chroma addition changed five bytes there. The constant
luma witness gives 148 by division, 149 by reciprocal, **at every
pixel**. Small disagreement rates on random data therefore say
nothing about the worst affected area. Unknown-profile pre-scan
bytes assume grouped four-byte loads and stop at the first flagged
2×2. They don't include a conversion pass or recovery. Do not emit
early Y rows and then decide to switch sources.

### Why 4096 ticks suffice in the bounded CPU models

Let u=2⁻²⁴. Use round-to-nearest binary32, no fast math, no overflow
or subnormal intermediates affecting a code. Relative to the same
stored rows on exact normalized codes, each source term sees at most
two roundings for normalization, three for summation, one multiply
and two dot additions. Scaling by 1/4 is exact. Charging ten roundings
per term covers those, offset and final half addition. With absolute
row sums ≤225, offsets ≤128, the standard product bound
(225+128+0.5)·10u/(1−10u) < 0.000211 code includes cancellation by
bounding absolute terms. Quantizing the coefficients adds at most
3·1020/2²⁴ < 0.000183 in the chroma case and 3·255/2²⁴ in luma.
Their sum is below 1/2048. The positive or negative chroma mass is
at most about 112 per side, so intermediate signed accumulations
including offset and final rounding remain below 256·2²³; luma is
at most about 235. This proof does not extend to half arithmetic,
an unbounded texture approximation or a transfer-function change.

## Bytes, including the other side of the trade

P = pixels, R = 4P, V = 1.5P, tight layouts. One fresh dual request
with distinct CPU destinations normally exposes R + V readback bytes.
Keeping only R removes V (3/11 of the total), along with GPU conversion
work where it was a separate pass. A fused producer may already have
the RGB codes in registers; don't count another avoided texture read
there. The host instead reads R and writes V **in addition** to the
existing RGBA consumer and the final V-byte sink read, unless a
measured fused CPU producer shares that traffic. It must execute P
luma and P/2 chroma dot products plus normalization, sums and packing.

| size | R | V | CPU read + write added | V avoided at 60 Hz | CPU added at 60 Hz |
|---|---:|---:|---:|---:|---:|
| 1920×1080 | 8,294,400 | 3,110,400 | 11,404,800 | 186,624,000 | 684,288,000 |
| 3840×2160 | 33,177,600 | 12,441,600 | 45,619,200 | 746,496,000 | 2,737,152,000 |

Units B or B/s, not measured bandwidth. Cache digest/compression,
file writes, synchronization, and transfer staging remain separate.
On a verified CPU cache hit not already on the GPU, the baseline
cost can include R uploaded **and** V read back. That's the stronger
host-conversion case. For a rendered frame with **only** NV12 demand,
switching just to do this would increase readback by 2.5P bytes.

At `fff70c1e1:cpp/gpu/src/core.h:24–54`, isolated class charges
for R and V are 8+3 MiB or 32+12 MiB. An isolated combined readback
part rounds to those same totals here. Removing V from the budget
isn't removing it from process memory: a whole-frame CPU conversion
holds R until last input use and needs a separate V-byte output until
the sink consumes it. Keep charging every required physical chunk,
including siblings and any oversized hold. R may outlive V if a cache
writer still needs it; V may outlive R if a slow sink receives an
independent CPU buffer. Estimate simultaneous lifetimes rather than
summing every historical allocation.

A tight pipe needs **all luma first**. One pass can send two Y rows
at a time and retain P/2 chroma bytes to send last, so CPU scratch
is 2W+P/2. The checked 1080p path took 1,040,640 B and 541 deliveries
instead of 3,110,400 B and one; 4K took 4,154,880 B and 1,081
instead of 12,441,600 B and one. These are payloads, excluding
the 1 KiB normalization table, counters, fixtures and oracle.
A slow Y write then pins the RGBA source; never release
or reuse it early. This trades memory for more deliveries, not a
reduction of wire bytes. A sink requiring a contiguous full frame
cannot use that interface directly. The probe checks output prefixes
against the reference in memory; it doesn't claim an OS write per
call or a codec/pipe measurement. A partially accepted frame isn't
retryable in place; the trial charges its prefix and stops.
