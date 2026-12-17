# Consume track coverage without a merged coverage buffer

Private CPU test. Same opening-step inputs and exactness criteria
as [dual encoding](dual.md). The question is whether its 36,725,048
coverage-word copies are needed. Replaying those copies with a shorter
memcpy isn't the interesting option: the strip layout already has
offsets. Use them to address the source pages.

## Ownership and publication boundary

Inputs are a fixed program, stable original draw ordinals, one static
track and two regenerated moving tracks. Retain both encodings per
track. Retain the static Hybrid64 command sequence with paint indices
rebound to source ordinals once. Rebuild the paint table by source
ordinal every pose (unused slots are inert); entity labels come from
the current draw even on an entirely static tile. This only works
while membership, ordering and the static track's non-ID fields
are fixed. The table fits the 16-bit command field here.

Reserve the static hybrid and mask data first in a logical linear
word space, followed by the four current dynamic data pages. The
first page begins at zero; everything static keeps its address. The
probe reads the original vectors with checked address translation;
there is **no** new physical contiguous allocation of those words.
A producer that cannot supply a resident common address space would
still have to publish the source pages. No device or contract change.
All reads finish before rebuilding or recycling any input.

A wide tile needs a remixed command tail if any moving track has
commands in either form **or just touches it**. Even an empty edge
can change a different track's encoding. Recompute the global class
and splice the command sequence there; a clipped command stores the
absolute offset of its first surviving column in its original data
page. Everywhere else use the static header and command prefix.
Overwriting all headers each pose restores static tiles after a
mover leaves. This keeps interleaved paint order without a per-lane
merge or a cross-group prefix dependency.

## Consumer model

Match shaders/tier0/tier0_resolve_common.slang at this pin: full
64×4 tiles, 256 logical lanes, chunk size 64. All groups are full;
no edge-lane extrapolation. The CPU executes [the staged loop](stream.h)
for the direct arm. For each wide tile, choose the prefix or the new
command tail once. For each chunk load the two-word commands and then
their 48-byte paints. Translate every non-fill address to a page once
at that stage. All 256 pixels loop over the staged commands, testing
their own column and doing the original CPU arithmetic in paint order.
No selection is repeated per lane. The reference layout has three
group barriers per chunk (before command staging, after commands,
after paints). Page lookup can run with paint staging. The test models
those synchronization points, not the cost of real barriers.

* Each chunk needs 128 command words and 64 paints (3,584 B at full
  width), plus 64 data pointers in this CPU realization. The one
  command/paint read per staged entry is separate from 256 span tests
  per command and the shared-memory reads in those tests. Coverage
  costs two words per covered lane in a non-fill span. Mask halves
  belong to one pixel; **Alpha reloads the same two words for each
  of four rows**. These counts are logical requests, not hardware
  transactions, cache statistics or timing.
* All 256 CPU pixel states survive between chunks. Colour and four
  sample alphas, IDs, overflow counts and the simple/complex lists
  must agree with stock. A post-consumption, validation-only flatten
  of the virtual address spaces maps live ordinal slots back to
  active ranks and checks the ordered per-cell command and data
  sequence including hidden paints. That copy is not an input to
  the tested consumer. The two reference arms' staging counts are
  calculated directly from the actual lists and span widths.
* The test-only builder pins both strips.cpp and resolve.cpp by SHA
  and imports the original Pixel math. No actual compute dispatch,
  memory aliasing capability, GPU residency, or asynchronous
  publication is demonstrated.

## Outcome and charges

**Keep coverage resident and merge only command addresses.** On
the generated local sheet and revision (32 poses, excluding the small
control), the candidate never writes a merged coverage word. The two
track builds per regenerated track still produce **4,743,648** source
data words. Assuming the static pages survive, publishing those,
the prefix once, the command tails, all headers, both lists and the
current slotted paints costs **7,668,692 u32 words**, compared with
43,700,658 for publishing the materialized dual result or 43,599,626
for fresh stock. That is a size model, not a measured transfer or an
end-to-end speedup. In particular:

* **Selection.** All 259,200 wide tiles are tested. Per tile check
  two moving tracks × (one u16 touch field plus two u32 header counts)
  even if the patch is empty. Reuse the four-word static header
  otherwise. Redirect 20,708 tiles. The hot path then rechecks global
  class and eligibility (three tracks × three u16 fields per hot tile),
  opens 85,752 candidate headers and inspects 840,938 cursor heads.
  Rebind 70,707 prefix commands once and write 261,319 tail commands
  across the pair. Commands are two words. All original source track
  preparation and storage in [dual](dual.md) remain. The prefix adds
  565,656 logical bytes beyond that storage. The two lists together
  still take one word per tile. The 80,416 slotted paints take 12
  words each, including disabled positions. The prototype still makes
  the ordinary active-rank pass before installing the ordinal mapping.
* **Consumption.** Stage 2,357,537 commands and as many paints, the
  same as packed dual (2,307,021 fresh). That is 4,715,074 command words
  and 28,290,444 paint words, plus header/list reads. A tile selects
  one command source. The CPU does 1,450,791 page boundary comparisons
  on 1,338,978 payload commands; a single contiguous device allocation
  would not need that decoding. Within chunks there are 603,529,472
  lane span tests, including 12,932,096 more than fresh because of
  splitting. The same 153,480,960 lane applications and 27,693,920
  mask plus 36,124,512 alpha word requests as fresh. Nothing skips
  resolve or output stores.
* **Synchronization.** 259,456 chunks of up to 64 commands × three =
  778,368 modeled group barriers on all three arms. A group staging
  527 commands needs nine chunks. This saves publication bytes, not
  group work. The next decision is residency and generation lifetime:
  absent reuse across submissions, a producer that has to republish
  all six pages per pose may lose. Don't infer GPU feasibility from
  an unbounded lifetime or promise it without a slot/fence policy.
* **Negative case.** A moving edge of width .0001 at x=11.5 touches
  the stationary edge's cells but emits **zero commands** in both
  forms. The direct path redirects two tiles then restores them when
  the mover is disabled. Publishing this two-pose example needs 252
  words vs 192 fresh. Setup can dominate tiny scenes.

The initial packed-only attempt failed the zero-copy assertion.
The completed direct consumer passed all exact checks and the prior
dual comparison reproduced byte-for-byte. No oversize or simultaneous
reader case; the CPU's absolute offsets are for these bounded inputs.
Neither the diagnostic flatten nor the materialized control occurs
on the candidate's path to an answer.

[Table](stream.tsv): stage, arm, tiles, chunks, group barriers, staged
commands, lane span tests, applies, mask and alpha word reads, page
tests, redirected tiles, initial prefix commands, source data words to
publish, new tail (or conventional full) commands, longest list,
merge headers opened, cursor heads inspected, discarded commands,
paint slots, staged non-fill commands and publication words. Publication
omits constant uniforms, alignment, allocator, copies due to growth
and transfer commands. Structures and counters belong to this CPU
experiment only.

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh" stream
build/stream | cmp - "$d/stream.tsv"
```
