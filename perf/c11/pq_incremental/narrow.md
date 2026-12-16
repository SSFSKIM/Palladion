# What a changing Path32 costs on M4

Private count-only study at **595c88aaa52ca6aabfc6c5cf5fac845f75d6a333**
(c12/n1-m4-506). Not the surrounding corpus checkout, not a hybrid
of two N1 lines and not a proposed landing. No timer, hardware or frame
contract change. A later-frame number here divides by **all** frames
after the first, including holds and zero-work frames. Default scene
open, default Worker and memos, one in-order pass at 1 or 8 shutter
steps with a new Worker per row. [Full totals](narrow.tsv), first
positions included separately. The two inputs follow M4's prep, not the
older C11 SDK.

### Is there a later-frame problem?

The shipped cost tool does not isolate this part of describe. Observe
the exact call to make() after a miss in Writer::narrowed, not all the
paths visible at output. Keep live reads, geometry generation, bounds,
clip/weld, memo keys and the choice of form in stock code. Require the
instrumented misses match Worker counts. All probed misses produced
a path and none was clipped. Zero outgoing EvaluatedPath conversions
via the same function outside this miss on the two cases. This is
not an observation about every possible generated geometry.

| Later positions | Steps | Hits / misses | With products | New payload B/f | Path hash B/f | Reachable B/f | Snapshot B/f |
|---|---:|---:|---:|---:|---:|---:|---:|
| morph_algebra 533 | 1 | 214 / 1,491 | 260 | 1,651 | 1,788 | 10,172 | 5,394 |
| morph_algebra 533 | 8 | 3,223 / 11,972 | 260 | 13,260 | 14,361 | 32,694 | 28,820 |
| vertex_form 521 | 1 | 3 / 712 | 437 | 1,657 | 1,724 | 10,096 | 6,600 |
| vertex_form 521 | 8 | 3 / 5,710 | 439 | 13,255 | 13,792 | 30,586 | 47,058 |

Payload = verb bytes + 8 bytes per point. Hash = the exact stock
preimage, another 49 bytes including domain and three u64 lengths.
Reachable = within-frame logical C++ value inventory: section and frame
objects, vector elements, pin handles, pointer lists, Draw2 and Path32
objects and their contents, once per live identity in the result, not
recursing into open-scene or retained block owners. No spare capacity,
control blocks or allocator metadata. Snapshot = to_snapshot FlatBuffer
bytes, **not** that inventory. A byte ratio is not a time share: work
made can even be dropped before the returned description. The positions
with products are particularly concentrated for morph_algebra. At eight
steps 11,502 hash spills / 533 = 21.58 per later frame or 44.24 per
affected frame.

### Separate the two interventions

Whole describe ordinary new: calls / requested bytes per later frame,
rounded independently. **Not** resident size, elapsed time, page faults,
or all forms of allocation. No charging oracle work as a saving.

| Job | Stock | Stream hash only | Direct only | Both |
|---|---:|---:|---:|---:|
| morph 1 | 123.61 / 71,522 | 120.92 / 27,473 | 90.99 / 67,137 | 88.30 / 23,087 |
| morph 8 | 856.47 / 572,687 | 834.89 / 219,125 | 594.48 / 537,452 | 572.90 / 183,889 |
| vertex 1 | 75.50 / 44,889 | 74.96 / 36,020 | 64.36 / 41,400 | 63.82 / 32,532 |
| vertex 8 | 519.99 / 367,892 | 515.66 / 296,947 | 430.82 / 339,985 | 426.49 / 269,040 |

1. **First test a streamed Path32 hash.** The standard Encoder::raw
   resizes a vector to 16 KiB on crossing its 256-byte small buffer.
   This is exactly one 16,384-byte request per large Path32 here. A
   fixed 256-byte coalescer for short parts and direct BLAKE3 updates
   for larger parts removes those requests. At morph 8 this accounts
   for 188,448,768 bytes of 305,242,312 total requests, **not** 62%
   of the calls or time. No generic change to other encodings. More
   updates or smaller SIMD batches can cost time, especially on long
   arrays. Keep medium and larger-than-piece cases in a paired timing.
2. **Separately test avoiding the intermediate inline form.** After
   the same evaluation and all decisions leading to the narrowed path,
   verify normal verb order/arity and narrow points directly into
   Vec2, preserving signed zero. A nonfinite narrowed coordinate, a
   broken run, segment after Close, missing Move, or malformed tail
   returns to stock repair. Pay for any attempted scan and reservation
   before a refusal. No clip cases were measured and no clipping rules
   change. Avoid the cost of growing both inline arrays and transferring
   the points again; the final verbs, points, shared object, and hash
   all remain. At morph 8 a further 139,642 requests disappear across
   the later frames (not the bytes of the hash row).

[Narrow driver](narrow.cpp), [hook](price.cmake). Only the private
executable supplies an instrumented, pinned writer object at static link.
In that executable, Linux --wrap counts ordinary operator new references
resolved at link, not aligned operators, C malloc or shared-library
internals. The nested conversion count includes hashing, excludes the
memo insertion and is added back into the describe total. Preimage taps,
stock recomputation, inventories and reference checks run outside this
count. Require the stock row to match the ordinary allocation calls and
bytes of a second Worker using the stock conversion and path maker, frame
by frame. The reducer checks all deltas in whole-describe totals against
the corresponding stage deltas, and the hash saving with conversion on
as well as off. Leaf input is actual records encoded in the two writer
callbacks, excluding padding and length fields; it is not all frame hashes.

[Remaining allocations by site and lifetime](sites.md) use a separate diagnostic link.

### Controls and replay

The unmodified hash first failed the no-scratch control. Require identical
ordered preimage bytes including the optional tap, hashes and path
payloads, with boundary probes at 255/256/257 and 16383/16384/16385
bytes and a 3,500-point line. Also test nonfinite gap repair, a closure
restart, multiple subpaths and malformed tails. Each of four arms
matched a second independent open's description digest and projected
snapshot bytes plus **all** original pld-scene keys lines (including
legacy IR keys), 2,112 positions per arm. This is a screen, not N1's
whole key corpus or all-modes verify.

On an assigned private Linux CPU checkout synced at the SHA above,
build pld-scene, palladiond and palladion in release under tools/env
and the host's load/job limits. Stage just narrow.cmake, price.cmake,
narrow.cpp, narrow.py and narrow.tsv from this folder under build/pq-price.
Use a fresh build/corpus-runtime for outputs and a short, separate,
new build/pqr for the daemon. No other checkout's daemon. Example inside
the same environment, with L set to the build load limit:

```bash
set -e -o pipefail
r=$PWD/build/corpus-runtime
export PALLADION_RUNTIME_DIR=$PWD/build/pqr
mkdir -m700 "$r" "$PALLADION_RUNTIME_DIR"
trap 'build/release/bin/palladion daemon stop >/dev/null 2>&1 || :' EXIT
python3 -B cpp/scene/perf/morph_algebra/scene.py --build --out "$r/src-morph_algebra"
python3 -B examples/vertex_form/scene.py --build --size 640x360 --out "$r/src-vertex_form"
p=$PWD/build/pq-price
cmake --preset release -DCMAKE_PROJECT_Palladion_INCLUDE="$p/narrow.cmake"
cmake --build --preset release --target pq-price -j4 -- -l "$L"
build/release/bin/pq-price --controls
for n in morph_algebra vertex_form; do
  for k in 1 8; do
    f="$r/src-$n/scene.pldn"
    build/release/bin/pld-scene keys "$f" --steps "$k" > "build/pqr/keys-$n-$k.log"
    for a in stock stream direct fused; do
      build/release/bin/pq-price "$f" "$k" "$a" > "$r/price-$n-$k-$a.log"
    done
  done
done
python3 -I -B "$p/narrow.py" build | cmp - "$p/narrow.tsv"
```
