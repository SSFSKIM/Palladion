# One retained Resource program, independent of step role

[Interface](retained.h) · [implementation](retained.cpp) ·
[seek and compact controls](retained_test.cpp). The original two
controls **passed on 4bbdb371f** (same retained source as 03d129b61).
The [earlier results](README.md#coordinated-cpu-results) cover only
the exposure-local arms and a signature census.

## Seek result

Coordinated CPU report :328. Both original Retained tests passed.
On that pin the *separate* grid test was still red at eight builds
instead of two. The timings below are individual producer calls,
not grid or frame times; no local rerun. Positions are frame:step.

| Position | Result | Resource fetches | Retained B | Materialized B | µs |
|---|---|---:|---:|---:|---:|
| 0:0 | Install | 2,287 | 5,904,044 | 5,657,864 | 226260 |
| 0:1 | Install | 2,337 | 6,032,092 | 5,785,112 | 227479 |
| 599:0 | Hit | 0 | 6,032,092 | 112,176 | 54.75 |
| 120:0 | Shorter | 2,287 | 6,032,092 | 5,658,040 | 204695 |
| 60:0 | Shorter | 2,287 | 6,032,092 | 5,656,464 | 200217 |
| 1:7 | Hit | 0 | 6,032,092 | 112,176 | 48.81 |
| 0:0 | Shorter | 2,287 | 6,032,092 | 5,657,864 | 198785 |
| 60:1 | Hit | 0 | 6,032,092 | 112,176 | 49.1 |
| 1:0 | Hit | 0 | 6,032,092 | 112,176 | 49.69 |

The 120:0 and 60:0 lists have equal lengths and fetch counts but
different program sizes. Keeping the donor is useful here; treating
the two short programs as interchangeable would not be safe.

## Grid integration

Link the private target `pq-retained` and include `"retained.h"`.
At 3e2b63ccd the private target file is already included at the root;
don't add a second include. Keep one producer per serial owner,
constructed with a live pool and the same immutable package resolver
as the description. For example, in the N1 fixture:

```cpp
palladion::pq::retained::Producer producer(pool, paths(opened));
// Only when the grid actually needs a new product:
auto s = producer.build(*description, k);
grid[k] = produce(s, pool, plan, k);
```

The existing private grid in `cpp/render/regions/tests/grid_test.cpp`
takes a StripBuffer by value and overwrites it. For this arm accept
`palladion::pq::retained::View` **by value** instead. Keep the
dimensions check and the current address calculation. Initialize
`U bits = s.columns[t];` in place of the command scan. Clear bits in
that local integer for the current plan, role and edge only. The
cached byte is a conservative projection of **all** commands onto
eight 8×4 cells; it is not an equality test, an ID mask, or a previous
non-opening plan. It costs 8,100 bytes at this size. No pruning on
a later step can hide a future opening pick.

Keep copying selected four-word headers into local storage. Assign
`s.tiles = headers;` (a span), set dimensions exactly as before and
omit worklist clears. Keep the local vector alive through raster.
Use `Image raster(const auto& s, ThreadPool& pool, bool opening)`
and an unqualified `resolve(s,pool,pixels)` to get the right overload
for each input via ADL. The private resolver changes only the input
type and namespace of the SHA-pinned CPU pixel body. There is no
copy of the full tiles, commands, coverage data, worklists or palette.
Use `s.paints`, never `s.program.paints`: the resident program's
paint vector is empty. A view expires on the **next build**, even
if it fails. Do not queue it. Keep the existing dense unprepared
branch on a graph hit; never fetch resources to discover support.

## Cache and cost contract

Fixed context: Direct solid Resource fills from a validated successful
package, 1920×1080, width 64, Hybrid64, standard pattern and default
tolerance. No stroke, header, camera placement or generated path
support. Change of input frame size is a key miss. A new package
requires a new producer. The complete positive list is compared in
order by hash, transform bits and rule, preserving duplicates. Empty
paths conservatively stay in the key but not the current palette.
Every hit writes every active paint, including its current ID, even
after a partial prefix match on a failed request.

* Installed (0): first eligible result, or a different equal/longer
  key sequence. Hit (1): no resource lookup, allocation, assembly or
  rescan of span words. Shorter (2): build fresh without displacement.
  Oversize (3): same bypass regardless of length. An equal length is
  **never** itself admission. Each bypass owns its transient output
  through the view. The donor never points at current descriptions.
  Failed (4): no result, no output bytes. Report actual fetch attempts
  and the intact donor's capacity even on input or resource errors.
* The configurable limit defaults to 8 MiB. It covers one entry's
  object and dynamic vector capacities: keys, rank map, columns,
  all program arrays, positions and the separate current palette.
  No second retained slot or retained builder/buckets. It is not a
  peak RSS limit. Excluded: producer/pool/resolver and package,
  allocator overhead, temporary snapshot and builder scratch, in-flight
  replacement or returned bypass result, consumer storage.
* `last()` reports disposition, resource callback count, retained
  capacity bytes and logical materialization bytes. The last counts
  just paints on a hit, plus the five packed word arrays on a miss;
  it excludes metadata, lookup traffic, columns and any grid work.
  A miss uses a disposable stock builder so its high-water bucket
  storage is released even if the candidate doesn't fit.

## Next authorized comparison

With the [same pinned input](README.md#reproducing-the-first-comparison)
and private build on the 3e2b63ccd-based ref:

```sh
cmake --build --preset release --target pq-retained-test -j1
build/release/bin/pq-retained-test --gtest_filter='Retained.*'
```

Require all tests. The nonmonotone seek sequence covers promotion,
two different short openings, returning to a previous opening,
and a program first seen later in the shutter becoming opening.
Compare with a second package open's uncached evaluator snapshot,
all stock words, non-time counters, current paint bytes and full
unrounded channels, overflow count and IDs. Recompute the columns
independently and compare each selected compact page to the original
pixel rows. Synthetic edits of actual Resource draws check duplicate
labels, tiny positive alpha, zero suppression, reorder, frame size,
short and empty bypasses, failed lookup recovery and zero capacity.
The two additional boundary controls exercise a completely empty
resource beside 65,535 move-only draws and one visible paint at
rank 65,535, true overflow by one more nonempty occurrence, and
failure reporting. Use the same tests on the red and fix pins;
the original two-test receipt does not cover these cases.
A separate integrated test verifies plan-specific pruning, final
fold and opening picks. No GPU or speed claim.
