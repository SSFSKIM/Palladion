# Exact response storage at fixed R15 weights

**The eraser response can be stored without losing either binary64
input.** This is a feasibility measurement, not a reason to ship a
custom format. Most of the saving comes from the simple mass encoding,
not the exponent scheme. The [earlier 16-bit control](../2026-12-20-classroom-clock/RESPONSE.md)
is not lossless. It still changes 368 / 540 / 550 rounded pixel results
on the three later fixed-pattern pairs.

Private [encoder and decoder](exact.h) `23464baef`, integrated
`4e13197a5`, all five PASS receipts at
`defb31d83:docs/doperpowers/ledgers/2026-12-20-classroom-space/pairs.counts`.
Japanese Classroom by NovaZeeke via Benedikt Bitterli, CC BY 3.0;
retain `01fd2283d:perf/c11/library/classroom/LICENSE.txt` with the
adapted geometry.

## What survives the round trip

On every nonempty pixel exposure, encode the actual eraser mass m
and integrated gain g before seeing the replacement colour. Check
both bit patterns on decode, including a sequential read through
the support mask. This retains the same response to **any** base RGB
replacement in the [dielectric model](../2026-12-20-classroom/RELIGHT.md).
It does not recover the base pre-film exposure, change the sampling
rule, or guarantee pixel identity with a different order of computation.

* Per pose the four quarter-weights sum exactly. The temporal
  weights make mathematical m = k/60, where 1 ≤ k ≤ 60. Merely
  **redividing** k by 60 is not bit-exact: e.g. 1,583 of 1,790
  positive fixed records at 89→90 differed. The plain control stores
  k in six bits and a signed five-bit correction in binary64 steps.
  Each positive term passes through at most nine rounded operations
  including clock division and accumulation. No cancellation or
  underflow. Including the predictor rounding, the relative gap is
  below 11 × 2⁻⁵³, even allowing for the smaller spacing immediately
  below a power of two. Check the signed range explicitly.
* Plain adds g verbatim, 75 bits before padding. Compact keeps the
  52 fraction bits of g. A 3-bit tag encodes zero or the exponent
  distance 1–6 below k/60; 3 bits encode the mass correction.
  Otherwise two more bytes supply the full exponent and wide
  correction. The gain is finite nonnegative. Synthetic controls
  include zero, a subnormal, both wide offset extremes and a normal
  record after escapes.
* Support is a separate bit per tested exposure, never gated on the
  chosen coral changing a rounded byte. This assumes known ordered
  pixel keys. A sparse explicit alternative costs three bytes per
  update (21 raster bits plus one endpoint bit) instead of the bitmap.
  Neither total includes original linear RGB/coverage, headers or
  random-access indexing.

## Receipts

Bits including the byte-padded support mask. Plain uses 10 bytes per
record; compact uses 8 plus 2 per escape. Rows are separate tests;
the first two pairs share a frame. Net is the spatial alternate.

| Pair start | Fixed updates / escapes | Fixed raw | Fixed plain | Fixed compact | Net updates / escapes | Net compact |
|---:|---:|---:|---:|---:|---:|---:|
| 58 | 20 / 0 | 4,440 | 3,480 | 3,160 | 20 / 0 | 3,160 |
| 59 | 252 / 2 | 34,072 | 21,976 | 17,976 | 253 / 3 | 18,056 |
| 65 | 1,415 / 7 | 183,080 | 115,160 | 92,632 | 1,411 / 5 | 92,344 |
| 77 | 1,525 / 7 | 197,264 | 124,064 | 99,776 | 1,523 / 8 | 99,664 |
| 89 | 1,790 / 11 | 231,408 | 145,488 | 117,024 | 1,791 / 10 | 117,072 |

The maximum escape rate was 3/253 (1.19%). For fixed 89→90, tightly
packing even the plain stream would give 136,544 bits, versus 117,024
compact. At 58→59 the explicit-address alternative costs 1,760 bits
instead of 3,160. All ten streams reproduced the stored coefficients
bit-for-bit. Against fresh coral shading the worst continuous film
difference was below 2.28e−13 codes, zero rounded mismatches. Decode,
storage traffic and the temporal accuracy of these samples are
separate questions.
