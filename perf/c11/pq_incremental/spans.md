# Share whole coverage spans inside one ordinary strip buffer

**Try this first on repeated 2D art, not as a rule for all scenes.**
In the [contact sheet](sheet.md), publishing all 32 poses afresh
costs 43,599,626 u32 words. Interning identical coverage spans in
each fresh frame brings that to **8,133,906**. Doing it with a
host-side static prefix costs **8,112,022**. The 0.27% difference
is not a reason to choose the latter. Its advantage is avoiding
most of the repeated preparation, **including the index work**.
These are operations and sizes, not timings or measured transfers.

Unlike [page binding](stream.md), neither option needs persistent
device storage, multiple addresses for coverage, a page reader or a
change to a shader. Everything the consumer sees is paid again
each pose. CPU study only; no changes to the shipping producer,
allocation limits, graph or store.

## The opportunity and the contract

A strip command for a 4-column-aligned span names one contiguous
array of per-column coverage words. The location, paint, layer
order, entity and geometry aren't part of the array. Two commands
can therefore refer to exactly the same **entire** payload without
merging those commands or changing the resolve. No approximation,
cross-frame pixel match, reinterpretation or partial overlap search.

[Implementation](spans.h) and [measurements](spans.tsv). Keep the
existing op, bounds and paint in word zero. Fills stay offset zero.
For Alpha (two words per column) and Mask (eight), hash every u32 in
order. A 16,384-head table links records of (op and length, relative
offset, previous link). Probe at most 16; require identical shape
and compare **every word** before reusing an address. Append to
the single vector on miss, even if a duplicate may lie deeper.
The all-zero payload and another with distinct last two words
canceling in the hash force a same-length collision. Also check
different shapes, a true hit behind a collision and a forced chain
overflow. The initial append-only version failed the true hit.

Offsets are absolute within the frame's data section (tile base
zero), aligned to eight words because every payload covers whole
4×4 cells. The **section** need not start on that boundary.
Mirror c16551c37 overlay2d/src/frame_data.cpp's layout: headers,
commands, data, simple list, complex list, then a **separate** paint
allocation. Data starts at an even word offset from the stream
base. The probe materializes that flat stream, checks the u32
limit, range, shape, alignment and payload at the packed addresses,
and runs stock CPU resolve on the corresponding StripBuffer.
Compare with unmodified fresh Hybrid64: ordered per-cell op, paint
and all coverage words including hidden commands, complexity and
both lists, exact RGBA and four point alphas, IDs and overflows.
Only the offsets and span coalescing can differ after translating
the incremental arm's live slots back to current active ranks.
This does not validate any backend's allocation or GPU execution.

## Two ways to pay for the index

* **Fresh**: build stock, compact its coverage into a new vector
  and replace offsets. Across original and edit, scan 2,307,021
  commands and hash 36,725,048 words in 1,334,924 spans. Of those,
  1,313,217 hit. Pay 1,332,782 link probes and 35,466,241 word-pair
  comparisons, including 521 rejected same-shape candidates, to
  emit 1,259,328 data words. No cap misses. No geometry work saved.
  The hash and equality reads can outweigh the smaller publication;
  the benchmark keeps a validation copy, not required for compaction.
* **Shared**: the [one-build host route](patch.md) retains segment
  buckets and a mask cache. Compact the static Hybrid64 data before
  building its prefix. Save index heads and keep the initial links;
  restore both logical lengths and heads each pose. Republish
  **all** 27,712 compact static data words each time, even if unused.
  Bulk-copy only live, untouched command ranges; on remixed tiles
  keep static offsets (including clipped spans) and intern moving
  and recovered payloads against the same vector. No page lookup
  remains at consumption. Host sharing requires exactly the fixed
  source and mutable labels of the prior experiment.
* The latter processes 20,836 segments vs 321,512 fresh. It builds
  3,262,688 source words including patch data and still pays the
  [recovery](patch.md) and merge charges. The compactor scans
  286,564 commands including bootstrapping, bulk-copies 2,096,218
  clean commands, avoids rehashing 90,392 static payloads in the
  remixed tails and tests 111,813 page boundaries. It hashes
  2,437,840 words, probes 76,836 links and compares 2,070,093 word
  pairs. 76,354 hits on 83,947 requests. Index capacity peaks at
  143,552 B vs 78,016 B fresh. Neither index figure includes
  strip storage, vector growth, output, temporary reassembly,
  or oracle copies. The shared figure includes its saved heads.
  The source prefix and final frame both exist on the host.
* Staging is not cheaper: 2,312,075 commands vs 2,307,021 fresh;
  no lanes, coverage applications or output writes removed. Use
  the same current-slot paint and full command charges as before.
  The smaller byte count is not a frame rate prediction.

## How much survives outside the sheet?

[Capture table](spans_captures.tsv). First, middle and last frames
at 1920×1080, scale 1, independently cold. No inferred track
identity; use just stock and fresh compaction. Both original PDL v1
files from 5197ba019. W-math is the captured play (0,60,119).
W-illus-flat (0,30,59) is **not** the full illustration: the
5bbf22547 recipe substitutes rounded gradient stop means, folds
layer opacity and drops isolation, filtering and clipping. The
stock and compact arms consume the same flattened list. No modern
package rebuild and no selection based on savings.

* Math: 272,298 → 219,602 total words, **19.4%** saved. Hash
  139,672 words and compare 52,711 word pairs for 1,349 hits.
  Resetting 49,152 head words alone costs nearly the word count
  saved; don't assume this is worth it.
* Illustration: 25,528,058 → 11,204,786 words, **56.1%** saved.
  Hash 23,717,712 words, inspect 511,803 links and compare 14,665,623
  word pairs. Of 385,532 payload commands, 243,875 hit, 68,864
  same-shape comparisons reject, no probe caps. Peak index 852,160 B.
  This is the case to take to a real producer measurement. A CPU
  reading so much just to avoid a write may lose, especially with
  shared memory. Test cost through the actual pack and submission
  against ordinary fresh, not a hypothetical slow copy.
* In the sheet's broad zero-area-line control, fresh compaction
  publishes 272,018 words vs 272,622 shared and 2,195,378 stock.
  The shared route additionally suffers 38,567 recovery misses.
* Failure case: 4,096 individually jittered triangles on a 512×128
  grid, then empty moving lines through every row. **Zero hits**
  in both fresh builds. Shared still ships 108,248 static data words
  on the second pose, even though 951 promoted cells obsolete
  7,608 words. It publishes 197,316 words vs 189,708 stock; index
  capacity reaches 229,568 B. This is not a universal compact format.

## Reading and reproducing

After case and arm: segments, source data built, published commands,
published coverage words, total publication words including paints,
head initialization/save/restore words, commands inspected by the
compactor, payload lookups, words hashed, chain probes, word-pair
comparisons, rejected same-shape candidates, cap misses, hits,
words saved by hits, newly inserted words, peak index capacity B,
static data words copied to current frames, bulk-copied commands,
static payload offsets carried in tails, moving/patch page tests.
Index head counts are logical operations (one table for a fresh
reset, two for shared initialization and snapshot, one per restore).
Zero counts for stock mean no compaction work. The shared recovery
row uses [patch](patch.md)'s columns; merge gives opened headers,
cursor inspections, skipped commands, owner-checked spans, owner
tests, maximum part capacity B. Index plus parts isn't peak RSS.
No previous frame can change chosen offsets; the retained prefix is
immutable and the dynamic chain heads and length reset before use.

On the assigned Linux CPU from this pin:

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh" spans
build/spans | cmp - "$d/spans.tsv"
# In fresh scratch under the dedicated build, unpack the two git archives:
# 5197ba019 spikes/s1/data/{W-math.pdl,W-illus.pdl}
# 5bbf22547 spikes/tier0n/tools/{pdl.py,flat_illus.py}
p=build/captures/spikes/s1/data
f=build/flatten/spikes/tier0n/tools
python3 -I -B -c 'import runpy,sys;sys.path.insert(0,sys.argv.pop(1));runpy.run_module("flat_illus",run_name="__main__")' \
  "$f" "$p/W-illus.pdl" build/W-illus-flat.pdl
build/spans "$p/W-math.pdl" build/W-illus-flat.pdl | cmp - "$d/spans_captures.tsv"
```

The flattened PDL SHA256 was
`0fdc98c694fabc1cc458e63b1631f6cf966625bbc2c514f9bdb733173c4254df`.
Capacities and sort comparisons can depend on the ABI and library.
