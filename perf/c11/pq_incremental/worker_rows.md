# Sparse strip preparation at the FrameDescription boundary

Private CPU producer; same inputs and admission as the [Worker replay](description.md).
Keep the existing colour-only contract, with an independently checked old
source and fixed epoch, sample pattern, extent and preset. A hit needs the
old image, **not** the old evaluator. This comparison stops before the
device consumes the program. No timing, codec or source-access credit.

The earlier `grid` counter measured dense construction **before** compaction.
A local hit actually wrote both that entire intermediate and the final
packed headers. Dense misses write a single full grid, not two. Here every
alternative with a local patch uses the [direct assembler](rows.md). No
policy changes, including for a complete selection with a small output.

### Interface for a private delivery comparator

Use the private [CMake include](targets.cmake) with the pinned Tier 0
source. Link `pq-worker` and include [consumer.h](consumer.h); neither
replay driver is needed. Use a single definition of the private producer
headers throughout the binary: the earlier Y5 test tree has distinct
`pq::` definitions in plan.h, prefilter.h and support.h. In namespace
`palladion::pq`:

* Construct `ConsumerBook(w,h,n,4194304,16,true)` once for the original
  shot. Seed slot i from `Consumer input(*frame)` with
  `book.add(i,input,frame->digest,list,charges)` using the display list
  already expanded for fresh production. Use `book.hold(i,frame->digest,charges)`
  for an immediate repeat. Missing metadata is allowed.
* On the revision use the same N1 hit policy first. For a changed
  non-hold call `book.witness(i,input,get,&checked,frame->digest,16384,charges,false,true)`
  with **current** input and resource accessor. The caller supplies the
  original checked description digest, not an IR frame key or an image
  digest. Absence of a checked source means fresh. Empty optional means
  fresh; empty dirty set on a returned revision means use the old colour.
* For a nonempty revision `p`, use `Rank((w/64)*(h/4),p->dirty)` for
  indexed access, or the strictly increasing unique dirty IDs for scatter.
  Then `Rows stats; auto packed = assembler.assemble(p->selected,p->dirty,stats);`
  with one `LocalRows assembler(pool)` per serial producer. Keep the
  revision alive through assembly. The owning packed program and rank
  survive independently; consume them in place of dense-then-compact.
  Empty replacements are explicit. Do not carry an override forward as
  a new seed, use a compact strip as if its x coordinates were absolute,
  or treat any colour shortcut as a pick result.

### Why no second geometry walk?

The proof already chose every changed draw and overlapping current draw.
The resulting list can contain invisible records. Stock preparation skips
zero-alpha and empty-path draws, so indexing masks by the original slot
would silently shift all later masks. Derive one u64 per **active** paint
from the control bounds already computed by stock flattening, using the
same whole-pixel horizontal guard as the support test. Outside its finite
range, keep all columns. Omit only complete draw-rows with disjoint masks,
never individual lateral edges. No support book fields added. All selected
draws still undergo expansion, flattening and bucketing.

### Replay and delivery pins

6bf4d6202, commands mode on the [same package pairs](description_inputs.tsv)
as c64ae70fc. Build `pq-description` as in [the previous replay](description.md).
Use the label rd and pass `--direct` to description_totals.py; earlier
dense-grid logs use the original reducer interface. The deliberately red
control on the previous builder reported `assembled headers outside the
local override`. `--controls` now also covers introducing inactive and
active records ahead of an unchanged paint, moving an occluder and removing
a stroke in one edit. For every local hit, compare the entire packed
program (including paints, data, complex bits, offsets, order, empty
headers, index lists and samples) with stock preparation plus compaction
on the same selection. Independently verify the composed result against
fresh. Neither reference is part of the producer count.

For delivery, physics 612..629 inclusive at 1080, pixels mode, position
index 0..17 in an 18-entry 4 MiB book. SHA256 over each ordered sequence
of 18 lowercase hex description digests (1,152 ASCII bytes, no separators
or newline), and the number of requested overrides, **not** occupied tiles:

```
original  06344f5b7c873d72ebe76939e16b5c6ffd88c4babe84a2f85bd524464811c96f
revision  5630a4f887d80cb280b22207c9043314f6ed42084781e2b28249ddf799db737a
dirty     565,573,578,581,502,547,547,551,515,523,535,537,553,567,569,574,575,624
```

18 local. **10,016 headers** instead of a 145,800-header intermediate plus
10,016 packed. 443 clears; 1,335 / 4,860 requested strip rows; 26,709 /
86,526 draw-row sweeps. The row processor still emits 53,371 commands
of which only 21,539 survive packing. 663,588 bytes peak additional
assembler workspace, 7,440 temporary assembly bytes, 2,032 rank bytes.
No admission or proof change: 1,706 encodings (200,854 input bytes),
3,342 group comparisons, 29,553 row probes, 63,720-byte original book.
The camera_pixels negative at 121..165 still does 364,500 headers plus
proof, zero direct rows. All 45 are real dense fallbacks.

### How to compare complete timelines

Use the same 1080 paired commands, one rd-NAME.log per shot as above,
including zoom; for example, in bash with the working directory at checkout root:

```sh
p=perf/c11/pq_incremental
names=$(awk 'NR>1 {print $1}' "$p/description_inputs.tsv")
python3 -I "$p/description_totals.py" "$r" rd $names --direct > "$r/rd.tsv"
python3 -I "$p/worker_rows.py" "$r/rd.tsv"
```

The second command checks each column shared with the earlier baseline
except the replaced grid count, including every shot's matching, proof,
fallback, gather, memory and segment totals. It checks direct headers
against requested output cells and cold and fresh counts against the old
producer. Only revision deltas appear in the resulting table. `old_grid`
counts 8,100 per local and per dense miss. `old_packed` counts only the
second write on locals; add these for total old headers. `headers` includes
the new packed headers and every dense miss. Row counters cover locals
only. `sweeps` counts actual draw-rows after filtering, `all_sweeps` the
bucketed total before it, both **only on the selected lists**. `emitted`
and `packed` count row and final commands, not headers. `max_workspace`
counts retained direct-builder capacities in bytes, measured separately
per arm; `max_temp` covers row, palette, slot and derived column buffers.
`max_rank` is the optional rank vector. These are separate peaks, not
summable estimates of RSS; they exclude the selected lists, verification,
proof vectors and packed output.

### 16 complete development revisions, plus the separate zoom challenge

[Direct vs previous assembly](worker_rows.tsv) at 6bf4d6202: 17 pairs,
23,801 positions on each pass. All 136 shot/pass/arm rows match the
c64ae70fc counters outside the one replaced grid column. This includes
unchanged proof work, hashes, 28,758 clears on the 16 consumer revisions,
and every refusal. All admitted packed programs matched the older
producer and the fresh composition checks passed.

* Consumer and auto, 16 revisions: 67,408,200 intermediate headers before,
  **plus 3,806,491 packed**. Now just 5,377,891 (3,806,491 packed and
  1,571,400 from dense misses). Removing 65,836,800 intermediate 16-byte
  headers avoids 1,053,388,800 logical header bytes. This is not measured
  memory traffic. Prior (f48) now writes 4,960,878 instead of 70,789,578
  combined. Fresh needs 67,424,400. Add 117,352,800 to each arm for
  original production, including the common hold policy.
* Consumer executes 428,551 / 2,194,560 local strips and **3,574,711 /
  8,333,726 draw-row sweeps** of those selections (57.1% fewer). Prior
  executes 3,367,593 / 8,131,820. Peak additional direct workspace on
  consumer 2,120,612 bytes, temporary assembly 265,528, rank 2,032;
  original metadata still at most 4,163,640 bytes per shot.
* The gain varies: physics sweeps 1,305,774 / 4,356,182; recap still
  sweeps 175,503 / 175,515. The direct producer still makes 10,025,524
  commands in local rows but packs only 7,667,631. Physics accounts for
  1,421,566 of the 2,357,893 discarded commands. This is the next place
  to measure if CPU preparation is limiting; dropping arbitrary pieces
  left of an override would lose winding.
* Separate zoom: only four local probes; 28 rows, 120 / 972 draw-rows.
  Headers fall from 2,089,800 + 56 to 2,057,456. No change to the
  [four additional IR-only hits](description.md), no improvement to
  all-changed camera misses or the cost of acquiring the original image.

### 4K cross-check

Replaying the same physics window at 3840×2160 (`pixels 612 18`,
`--height 2160 --first 612 --count 18 --direct`) exercises 60 columns
per row. All 18 local programs and resolved colour and point alpha matched
fresh. Consumer writes 35,843 / 583,200 headers including 6,233 clears;
51,971 / 172,180 selected draw-row sweeps. 416,195 / 570,267 segments
remain. Peak direct workspace 956,448 bytes and rank 8,104 bytes.
This does not project the 18-entry budget onto a complete shot.
