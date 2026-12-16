# Price Encoder and the local Leaf4Hasher independently

Follow-up on the same private 595c88aaa M4 [two-scene screen](narrow.md).
**Test Encoder before considering an arena.** Many small *parts*
concatenated into a modest record trigger the same allocation as the
point arrays. This includes a sections digest with eight overlay hashes.
A generic fix has a larger opportunity than the Path32-only row, but
also a greater SIMD risk: kLeafGroup can feed 512 separate 32-byte
hashes and the ordinary encoder batches up to 16 KiB.

[All totals](wide.tsv); ordinary new calls / requested bytes per later
describe, not elapsed cost. The first column is the prior stock price;
the remaining columns all use the new Encoder. Compare horizontally
only within a row.

| Job | Prior stock | Encoder only | + lazy local | + direct instead | All three |
|---|---:|---:|---:|---:|---:|
| morph 1 | 123.61 / 71,522 | 120.39 / 18,896 | 119.39 / 17,808 | 87.78 / 14,511 | 86.78 / 13,423 |
| morph 8 | 856.47 / 572,687 | 830.05 / 139,695 | 825.22 / 134,438 | 568.05 / 104,459 | 563.22 / 99,203 |
| vertex 1 | 75.50 / 44,889 | 74.43 / 27,341 | 73.43 / 26,253 | 63.29 / 23,853 | 62.29 / 22,765 |
| vertex 8 | 519.99 / 367,892 | 510.49 / 212,260 | 502.98 / 204,082 | 421.32 / 184,353 | 413.80 / 176,175 |

The [private link](wide.cmake) compiles all scene translation units
against one generated header. Neither a production target nor the
earlier Path32 experiment sees that header. A 256-byte coalescer
flushes when full or an incoming part won't fit. A part larger than
256 bytes goes to BLAKE3 in one direct update, not through a vector.
This removes the Encoder's **own** heap scratch, not allocations for
a caller-requested tap or any other vector. The original stock
kPiece remains N1's size constant, no longer an update ceiling. A
separate diagnostic switch takes the Worker's existing hasher if
present without first constructing the unused local fallback (both
branches still handle a missing worker hasher).

The stock header failed the leaf scratch assertion. [Controls](wide.cpp)
compare the optional preimage taps and digests with the original
Encoder under a distinct class name: zero and short records, medium
and multi-piece inputs through 65,537 bytes, and 0–512 hash groups
including full and boundary cases. Check no ordinary new inside
non-tapped group hashing. This is a semantic and allocation check;
**do not** infer that batching a full group into 256-byte updates
is as fast as a whole-piece SIMD batch. Include full groups and
large contiguous arrays in N1's paired timing alongside later frames.

All 16 scene/step/arm runs compare both key streams to the original
stock pld-scene keys. A second Worker in this private executable
shares the **new** Encoder; only the stock keys and original tap
controls are independent of it. [Reducer](wide.py) demands identical
non-allocation counters against the original conversion arm and
exact agreement of later-frame allocation deltas with the
[prior call-site counts](sites.md) for Path32, groups, sections
and, separately, lazy fallback. First frame totals kept but not
attributed by the site profiler. No change to a hash domain, public
file, or measurement head. No claim of whole-corpus verification.

Reproduce after [narrow](narrow.md) and [sites](sites.md) on the assigned
CPU lane. Stage wide.cpp, wide.cmake, wide.py and wide.tsv in the same
build/pq-price from this pin, including its matching price.cmake and
narrow.cpp. Reconfigure the private injection then build pq-wide
under the host limits.

```bash
set -e -o pipefail
build/release/bin/pq-wide --controls
for n in morph_algebra vertex_form; do
  for k in 1 8; do
    for a in stock direct; do
      for mode in eager lazy; do
        build/release/bin/pq-wide "$r/src-$n/scene.pldn" "$k" "$a" "$mode" > "$r/wide-$n-$k-$a-$mode.log"
      done
    done
  done
done
python3 -I -B "$p/wide.py" build | cmp - "$p/wide.tsv"
```
